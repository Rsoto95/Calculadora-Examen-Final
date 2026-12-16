/* voice.c - see voice.h. The club's voice chat, the game's side.
 *
 * Its own thread does everything slow: it opens the microphone (SDL3's recording device, 48 kHz mono; never the game's
 * threads: opening a device can take seconds), takes 40 ms frames from it, lets them through a gate (this player speaks:
 * louder than the room's own noise, and than the echo of the voices playing here), encodes them with libopus (the one
 * the music uses) and sends them to the club's voice server (net_voice_send). The frames of the others come on the
 * network thread (voice_rx), are decoded at once into a ring of each speaker, and the sound thread adds the rings to the
 * game's sound (voice_mix, called by nnaudio.c beside the Rocola's). Who hears whom is the server's word; this side only
 * closes the microphone and plays nothing when the screen says so (voice_frame: a fight being played).
 * SSBU_VOICE_LOOPBACK=1 (a test, offline too): this player's own voice comes back a second later, without any server. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <windows.h>
#include <SDL3/SDL.h>
#include "voice.h"
#include "net_stats.h"

int nnaudio_opus(int (**get_size)(int), int (**init)(void *, int, int), int (**decode)(void *, const unsigned char *, int, int16_t *, int, int));
int net_online(void);                                 /* net_relay.c / net_off.c */
int nnaudio_opus_enc(void *(**create)(int, int, int, int *), int (**encode)(void *, const int16_t *, int, unsigned char *, int),
                     int (**ctl)(void *, int, ...), void (**destroy)(void *));

#define RATE 48000
#define FRAME 1920                      /* 40 ms */
#define PKT_MOST 180                    /* bytes of one encoded frame (20 kbit/s: ~100) */
#define RING RATE                       /* a speaker's ring: 1 s */
#define START (RATE / 10)               /* played once this much is here (100 ms: two frames and the network's jitter) */
#define KEEP_MOST (RATE * 4 / 10)       /* more than this waiting: the oldest is skipped (the delay never grows) */
#define HANG_MS 500                     /* the gate stays open this long after the last loud frame */
#define LOOP_IP 0x0A0D0001u
#define LOOP_DELAY_MS 1000

typedef struct {
    uint32_t ip;
    void *dec;
    int16_t *ring;                      /* RING samples, indexed by sample number % RING */
    LONG64 w; double r;                 /* written up to w; played up to r */
    int playing, have_seq; uint16_t seq;
    ULONGLONG rx_ms;
    float gain; int level;
} Talker;

static SRWLOCK g_lock = SRWLOCK_INIT;
static Talker g_talk[VOICE_TALKERS];
static volatile LONG g_where, g_mic_on, g_listen, g_vol = 100, g_started, g_loop = -1;
static volatile LONG g_mic_state, g_speaking, g_level, g_can = -1, g_out_level;
static ULONGLONG g_frame_ms, g_out_ms, g_pong_ms;
static int (*p_dec_size)(int), (*p_dec_init)(void *, int, int), (*p_decode)(void *, const unsigned char *, int, int16_t *, int, int);
static void *(*p_enc_create)(int, int, int, int *); static int (*p_encode)(void *, const int16_t *, int, unsigned char *, int);
static int (*p_enc_ctl)(void *, int, ...); static void (*p_enc_destroy)(void *);

static void vlog(const char *fmt, ...) {
    char b[400]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a);
    printf("voice: %s%c", b, 10); fflush(stdout);
}
static int voice_can(void) {
    if (g_can < 0) {
        int ok = nnaudio_opus(&p_dec_size, &p_dec_init, &p_decode) && nnaudio_opus_enc(&p_enc_create, &p_encode, &p_enc_ctl, &p_enc_destroy);
        if (!ok) vlog("libopus (with its encoder) is not here: no voice chat");
        InterlockedExchange(&g_can, ok ? 1 : 0);
    }
    return g_can > 0;
}
static int loopback(void) {
    if (g_loop < 0) { const char *e = getenv("SSBU_VOICE_LOOPBACK"); InterlockedExchange(&g_loop, e && *e && *e != '0' ? 1 : 0); if (g_loop) vlog("TEST: loopback: your own voice comes back a second later, no server"); }
    return g_loop > 0;
}

/* ---------------------------------------------------------------- the others' voices */
void voice_rx(const uint8_t *b, int n) {
    if (n < 7) return;
    uint32_t ip = (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
    uint16_t seq = (uint16_t)(b[4] << 8 | b[5]);
    ULONGLONG now = GetTickCount64();
    if (!ip) { g_pong_ms = now; return; }                /* (the voice server answers this game) */
    n -= 7; b += 7;
    if (n <= 0 || n > 400 || !g_listen || !g_where || !voice_can()) return;
    static int16_t pcm[5760];
    AcquireSRWLockExclusive(&g_lock);
    Talker *t = NULL, *spare = NULL;
    for (int i = 0; i < VOICE_TALKERS; i++) {
        if (g_talk[i].ip == ip) { t = &g_talk[i]; break; }
        if (!g_talk[i].ip || now - g_talk[i].rx_ms > 3000) { if (!spare || !g_talk[i].ip) spare = &g_talk[i]; }
    }
    if (!t && spare) {
        t = spare;
        if (!t->ring) t->ring = (int16_t *)calloc(RING, sizeof(int16_t));
        if (!t->dec) t->dec = malloc((size_t)p_dec_size(1));
        if (!t->ring || !t->dec || p_dec_init(t->dec, RATE, 1) != 0) { t->ip = 0; t = NULL; }
        else { t->ip = ip; t->w = 0; t->r = 0; t->playing = 0; t->have_seq = 0; t->gain = g_where == VOICE_WATCHING ? 1.0f : 0.6f; t->level = 0; }
    }
    if (t) {
        int gap = t->have_seq ? (uint16_t)(seq - t->seq) : 1;
        if (now - t->rx_ms > 1000) gap = 1;              /* (a new sentence: nothing to fill) */
        if (gap >= 1 && gap < 0x8000) {
            for (int k = 1; k < gap && k <= 3; k++) {    /* (lost on the way: libopus fills the hole) */
                int m = p_decode(t->dec, NULL, 0, pcm, FRAME, 0);
                for (int i = 0; i < m; i++) t->ring[(t->w + i) % RING] = pcm[i];
                if (m > 0) t->w += m;
            }
            int m = p_decode(t->dec, b, n, pcm, 5760, 0);
            for (int i = 0; i < m; i++) t->ring[(t->w + i) % RING] = pcm[i];
            if (m > 0) t->w += m;
            t->seq = seq; t->have_seq = 1; t->rx_ms = now;
            if ((double)t->w - t->r > KEEP_MOST) t->r = (double)(t->w - START);
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
}
int voice_running(void) {
    if (g_started <= 0) return 0;
    for (int i = 0; i < VOICE_TALKERS; i++) if (g_talk[i].ip && (double)g_talk[i].w > g_talk[i].r) return 1;
    return 0;
}
void voice_mix(int16_t *out, int frames, int rate) {
    if (rate <= 0 || frames <= 0) return;
    ULONGLONG now = GetTickCount64();
    double step = (double)RATE / rate;
    float vol = g_vol / 100.0f * 1.6f;                   /* (a voice is quieter than the game's sound) */
    int silent = !g_listen || !g_where, peak_all = 0;
    AcquireSRWLockExclusive(&g_lock);
    for (int k = 0; k < VOICE_TALKERS; k++) {
        Talker *t = &g_talk[k];
        if (!t->ip || !t->ring) continue;
        double have = (double)t->w - t->r;
        if (have <= 0) { t->playing = 0; t->level = t->level * 3 / 4; continue; }
        if (!t->playing && (have >= START || now - t->rx_ms > 150)) t->playing = 1;
        if (!t->playing) continue;
        float g = silent ? 0 : vol * t->gain;
        int peak = 0;
        for (int i = 0; i < frames; i++) {
            LONG64 a = (LONG64)t->r;
            if (a + 1 >= t->w) { t->r = (double)t->w; t->playing = 0; break; }
            double f = t->r - (double)a;
            float s = (float)(t->ring[a % RING] * (1 - f) + t->ring[(a + 1) % RING] * f);
            int v = (int)(s * g), raw = (int)fabsf(s);
            if (raw > peak) peak = raw;
            if (v > peak_all) peak_all = v; else if (-v > peak_all) peak_all = -v;
            int l = out[i * 2] + v, r = out[i * 2 + 1] + v;
            out[i * 2] = (int16_t)(l > 32767 ? 32767 : l < -32768 ? -32768 : l);
            out[i * 2 + 1] = (int16_t)(r > 32767 ? 32767 : r < -32768 ? -32768 : r);
            t->r += step;
        }
        peak = peak / 160; if (peak > 100) peak = 100;
        t->level = peak > t->level ? peak : (t->level * 3 + peak) / 4;
    }
    ReleaseSRWLockExclusive(&g_lock);
    if (peak_all > 200) { InterlockedExchange(&g_out_level, peak_all); g_out_ms = now; }
}
void voice_gain(uint32_t ip, float g) {
    if (g < 0) g = 0; if (g > 1) g = 1;
    AcquireSRWLockExclusive(&g_lock);
    for (int i = 0; i < VOICE_TALKERS; i++) if (g_talk[i].ip == ip) g_talk[i].gain = g;
    ReleaseSRWLockExclusive(&g_lock);
}

/* ---------------------------------------------------------------- this player's microphone (the voice thread) */
/* (2026-12-16, owner: the microphone chosen in F1 > Audio) the name asked for, its generation (the thread opens the
 * microphone again when it changes) and the name of the one open now */
static SRWLOCK g_pick_lock = SRWLOCK_INIT;
static char g_pick[VOICE_MIC_NAME], g_used[VOICE_MIC_NAME];
static volatile LONG g_pick_gen;
void voice_mic_pick(const char *name) {
    if (!name) name = "";
    AcquireSRWLockExclusive(&g_pick_lock);
    if (strncmp(g_pick, name, sizeof g_pick - 1)) { snprintf(g_pick, sizeof g_pick, "%s", name); InterlockedIncrement(&g_pick_gen); }
    ReleaseSRWLockExclusive(&g_pick_lock);
}
void voice_mic_used(char *out, int n) {
    AcquireSRWLockShared(&g_pick_lock);
    snprintf(out, (size_t)n, "%s", g_used);
    ReleaseSRWLockShared(&g_pick_lock);
}
int voice_mics(char (*names)[VOICE_MIC_NAME], int max) {
    if (!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) return 0;
    int n = 0, k = 0;
    SDL_AudioDeviceID *ids = SDL_GetAudioRecordingDevices(&n);
    if (!ids) return 0;
    for (int i = 0; i < n && k < max; i++) {
        const char *nm = SDL_GetAudioDeviceName(ids[i]);
        if (nm && *nm) snprintf(names[k++], VOICE_MIC_NAME, "%s", nm);
    }
    SDL_free(ids);
    return k;
}
/* the device of the name asked for (the system's default one: none asked, or it is not there any more) */
static SDL_AudioDeviceID mic_device(char *used, int nused) {
    char want[VOICE_MIC_NAME];
    AcquireSRWLockShared(&g_pick_lock);
    snprintf(want, sizeof want, "%s", g_pick);
    ReleaseSRWLockShared(&g_pick_lock);
    SDL_AudioDeviceID dev = SDL_AUDIO_DEVICE_DEFAULT_RECORDING;
    snprintf(used, (size_t)nused, "the system's default microphone");
    if (!want[0]) return dev;
    int n = 0;
    SDL_AudioDeviceID *ids = SDL_GetAudioRecordingDevices(&n);
    for (int i = 0; ids && i < n; i++) {
        const char *nm = SDL_GetAudioDeviceName(ids[i]);
        if (nm && !strncmp(nm, want, sizeof want - 1)) { dev = ids[i]; snprintf(used, (size_t)nused, "%s", nm); break; }
    }
    if (ids) SDL_free(ids);
    if (dev == SDL_AUDIO_DEVICE_DEFAULT_RECORDING) vlog("the microphone chosen (%s) is not there: the system's default one", want);
    return dev;
}
static struct { ULONGLONG due; int n; uint8_t b[PKT_MOST]; } g_lq[64];      /* (loopback) frames waiting to come back */
static int g_lq_w, g_lq_r;
static void loop_tick(ULONGLONG now) {
    while (g_lq_r != g_lq_w && g_lq[g_lq_r % 64].due <= now) {
        uint8_t p[7 + PKT_MOST]; int k = g_lq_r % 64;
        p[0] = (uint8_t)(LOOP_IP >> 24); p[1] = (uint8_t)(LOOP_IP >> 16); p[2] = (uint8_t)(LOOP_IP >> 8); p[3] = (uint8_t)LOOP_IP;
        p[4] = (uint8_t)(g_lq_r >> 8); p[5] = (uint8_t)g_lq_r; p[6] = 0;
        memcpy(p + 7, g_lq[k].b, (size_t)g_lq[k].n);
        voice_rx(p, 7 + g_lq[k].n);
        g_lq_r++;
    }
}
static void send_frame(void *enc, const int16_t *pcm, unsigned *seq, ULONGLONG now) {
    uint8_t pkt[PKT_MOST];
    int n = p_encode(enc, pcm, FRAME, pkt, PKT_MOST);
    if (n <= 2) return;                                  /* (an error, or silence the encoder leaves out) */
    if (loopback()) { if (g_lq_w - g_lq_r < 64) { int k = g_lq_w % 64; g_lq[k].due = now + LOOP_DELAY_MS; g_lq[k].n = n; memcpy(g_lq[k].b, pkt, (size_t)n); g_lq_w++; } }
    else net_voice_send((*seq)++, pkt, n);
}
static DWORD WINAPI voice_thread(LPVOID unused) {
    (void)unused;
    SDL_AudioStream *mic = NULL;
    void *enc = NULL;
    static int16_t pcm[FRAME], prev[FRAME];
    int sdl_ok = 0, have_prev = 0, said_err = 0, last_flags = -1, was_open = 0;
    LONG pick_gen = g_pick_gen;
    unsigned seq = 0;
    ULONGLONG want_ms = 0, try_ms = 0, hello_ms = 0, here_ms = 0, loud_ms = 0, sent = 0, said_ms = GetTickCount64();
    double floor_ = 300;
    for (;;) {
        Sleep(10);
        ULONGLONG now = GetTickCount64();
        int loop = loopback();
        int where = now - g_frame_ms > 2000 ? VOICE_NOWHERE : (int)g_where;
        if (loop) { where = VOICE_WATCHING; loop_tick(now); }
        if (!where && g_where) InterlockedExchange(&g_where, 0);
        NetVoiceInfo vi; int have = net_voice_info(&vi);
        int flags = (g_mic_on ? 1 : 0) | (g_listen ? 2 : 0);
        if (!loop && flags && (now - hello_ms > 4000 || flags != last_flags)) { hello_ms = now; last_flags = flags; net_voice_hello(flags); }
        if (!loop && have && vi.port && where && now - here_ms > 1000) { here_ms = now; net_voice_send(0xFFFFFFFFu, NULL, 0); }
        int want = voice_can() && where && g_mic_on && (loop || (have && vi.port && !(vi.flags & 1)));
        if (want) want_ms = now;
        if (pick_gen != g_pick_gen) {                    /* (another microphone chosen: this one closed, the new one opened at once) */
            pick_gen = g_pick_gen; try_ms = 0; said_err = 0;
            if (mic) { SDL_DestroyAudioStream(mic); mic = NULL; vlog("another microphone was chosen: the open one is closed"); }
        }
        if (want && !mic && now - try_ms > 5000) {
            try_ms = now;
            char used[VOICE_MIC_NAME] = "";
            if (!sdl_ok) sdl_ok = SDL_InitSubSystem(SDL_INIT_AUDIO) ? 1 : -1;
            if (sdl_ok > 0) {
                SDL_AudioSpec spec; spec.format = SDL_AUDIO_S16; spec.channels = 1; spec.freq = RATE;
                mic = SDL_OpenAudioDeviceStream(mic_device(used, (int)sizeof used), &spec, NULL, NULL);
                if (mic) SDL_ResumeAudioStreamDevice(mic);
            }
            if (mic && !enc) {
                int err = 0;
                enc = p_enc_create(RATE, 1, 2048 /* OPUS_APPLICATION_VOIP */, &err);
                if (enc) {
                    p_enc_ctl(enc, 4002 /* OPUS_SET_BITRATE */, 20000);
                    p_enc_ctl(enc, 4024 /* OPUS_SET_SIGNAL */, 3001 /* OPUS_SIGNAL_VOICE */);
                    p_enc_ctl(enc, 4012 /* OPUS_SET_INBAND_FEC */, 1);
                    p_enc_ctl(enc, 4014 /* OPUS_SET_PACKET_LOSS_PERC */, 8);
                    p_enc_ctl(enc, 4010 /* OPUS_SET_COMPLEXITY */, 5);
                } else { vlog("the Opus encoder could not be made (error %d)", err); SDL_DestroyAudioStream(mic); mic = NULL; }
            }
            AcquireSRWLockExclusive(&g_pick_lock); snprintf(g_used, sizeof g_used, "%s", mic ? used : ""); ReleaseSRWLockExclusive(&g_pick_lock);
            if (mic) { vlog("the microphone is open (%s): %s", where == VOICE_ROOM ? "in a room" : "watching a fight", used); said_err = 0; have_prev = 0; floor_ = 300; was_open = 1; }
            else if (!said_err) { said_err = 1; vlog("the microphone could not be opened: %s", sdl_ok > 0 ? SDL_GetError() : "SDL has no sound here"); }
            InterlockedExchange(&g_mic_state, mic ? 1 : -1);
        }
        if (!want && mic && now - want_ms > 3000) {      /* (a fight being played, the setting turned off: closed, a Bluetooth headset goes back to its music mode) */
            SDL_DestroyAudioStream(mic); mic = NULL;
            vlog("the microphone is closed (%s); %llu frames sent since the last line", !g_mic_on ? "turned off" : !where ? "not in a room, or fighting" : "no voice server", sent);
            sent = 0;
        }
        if (!mic) { if (g_mic_state > 0 || (!want && g_mic_state < 0 && !g_mic_on)) InterlockedExchange(&g_mic_state, 0); InterlockedExchange(&g_speaking, 0); InterlockedExchange(&g_level, 0); continue; }
        while (SDL_GetAudioStreamAvailable(mic) >= (int)sizeof pcm) {
            if (SDL_GetAudioStreamData(mic, pcm, (int)sizeof pcm) != (int)sizeof pcm) break;
            double sum = 0;
            for (int i = 0; i < FRAME; i++) sum += (double)pcm[i] * pcm[i];
            double rms = sqrt(sum / FRAME);
            if (rms < floor_) floor_ = floor_ * 0.9 + rms * 0.1; else floor_ += (rms - floor_) * 0.004;      /* (the room's own noise: down fast, up slowly) */
            if (floor_ < 20) floor_ = 20;
            double thr = floor_ * 3.0; if (thr < 250) thr = 250;
            if (now - g_out_ms < 300) { double e = g_out_level * 0.5; if (thr * 3 > e) e = thr * 3; thr = e; }      /* (voices play here: only a louder voice passes, not their echo) */
            int lv = (int)(rms / 40); InterlockedExchange(&g_level, lv > 100 ? 100 : lv);
            if (rms > thr) loud_ms = now;
            int open = want && loud_ms && now - loud_ms <= HANG_MS;
            if (open) {
                if (!g_speaking && have_prev) { send_frame(enc, prev, &seq, now); sent++; }      /* (the start of the word) */
                send_frame(enc, pcm, &seq, now); sent++;
            }
            InterlockedExchange(&g_speaking, open);
            memcpy(prev, pcm, sizeof prev); have_prev = 1;
        }
        if (now - said_ms > 60000) { said_ms = now; if (sent) { vlog("%llu frames sent in the last minute (room noise %d, microphone %s)", sent, (int)floor_, was_open ? "open" : "closed"); sent = 0; } }
    }
    return 0;
}

void voice_frame(int where, int mic_on, int listen, int volume) {
    g_frame_ms = GetTickCount64();
    InterlockedExchange(&g_where, where); InterlockedExchange(&g_mic_on, mic_on ? 1 : 0); InterlockedExchange(&g_listen, listen ? 1 : 0);
    InterlockedExchange(&g_vol, volume < 0 ? 0 : volume > 100 ? 100 : volume);
    if (!g_started && (mic_on || listen) && (net_online() || loopback()) && voice_can()) {
        if (InterlockedCompareExchange(&g_started, 1, 0) == 0) {
            HANDLE th = CreateThread(NULL, 0, voice_thread, NULL, 0, NULL);
            if (th) { CloseHandle(th); vlog("on (microphone %s, listening %s)", mic_on ? "on" : "off", listen ? "on" : "off"); } else InterlockedExchange(&g_started, -1);
        }
    }
}
void voice_status(VoiceStatus *o) {
    memset(o, 0, sizeof *o);
    ULONGLONG now = GetTickCount64();
    NetVoiceInfo vi; int have = net_voice_info(&vi);
    o->can = g_can != 0;
    o->server = loopback() ? 2 : !have || !vi.port ? 0 : now - g_pong_ms < 4000 ? 2 : 1;
    o->admin_muted = have && (vi.flags & 1);
    o->mic = (int)g_mic_state; o->speaking = (int)g_speaking; o->level = (int)g_level;
    o->radius = have && vi.radius ? vi.radius : 160; o->full = have && vi.full ? vi.full : 48;
    AcquireSRWLockShared(&g_lock);
    for (int i = 0; i < VOICE_TALKERS; i++) {
        const Talker *t = &g_talk[i];
        if (t->ip && now - t->rx_ms < 400 && g_listen && g_where) { o->talk[o->n].ip = t->ip; o->talk[o->n].level = t->level; o->n++; }
    }
    ReleaseSRWLockShared(&g_lock);
}
