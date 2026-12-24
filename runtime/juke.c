/* juke.c - see juke.h. The Ranked Room's jukebox, the game's side.
 *
 * A song plays from its own thread: the whole file is read (a Smash song: its stream file from data.arc, a NUS3 holding an
 * "OPUS" header and Nintendo's Opus packets; a club song: an MP3 fetched once), an index of its packets / frames is made
 * (to start anywhere), and it is decoded into a ring of 48 kHz stereo frames numbered by their place in the song. The
 * mixer (the sound thread, juke_mix) plays the frames of "now": (clock - start) seconds into the song, the same moment as
 * every game in the room (the lobby's elapsed time); off by more than RESYNC_S it jumps there, and when that place is not
 * in the ring it asks the thread to start decoding from it. Contains no game content: the titles and the sound are read
 * from the player's own files (juke_songs.inc holds ids, label numbers and lengths). */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <windows.h>
#include "juke.h"
#include "arc_read.h"
#include "tv_stream.h"                  /* (perf_proc: the perfroom line) */
#define MINIMP3_NO_SIMD
#include "minimp3.h"                    /* (declarations: the code is in nnaudio.c) */

#include "juke_songs.inc"
#define JK_SONGS ((int)(sizeof k_juke_songs / sizeof k_juke_songs[0]))
#define JK_SERIES ((int)(sizeof k_juke_series / sizeof k_juke_series[0]))

int nnaudio_opus(int (**get_size)(int), int (**init)(void *, int, int), int (**decode)(void *, const unsigned char *, int, int16_t *, int, int));
void nnmisc_language(char out[16]);

#define RATE 48000
#define RING (RATE * 4)                 /* frames held ahead (a power of nothing: indexed by song frame % RING) */
#define RESYNC_S 0.25
#define FADE_IN (RATE * 3 / 10)
#define FADE_OUT (RATE * 3 / 2)
#define IDLE_STOP_S 3.0                 /* no room frame this long: the song's thread ends (a fight started) */
static volatile LONG g_light;                  /* (2026-12-15) the rooms' light mode: the cache 100 MB instead of 400 MB */
#define CACHE_MOST (g_light ? (100ll << 20) : (400ll << 20))
void juke_set_light(int on) { InterlockedExchange(&g_light, on ? 1 : 0); }

static void jk_log(const char *fmt, ...) {
    char b[400]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a);
    printf("jukebox: %s\n", b); fflush(stdout);
}
double juke_now_s(void) { LARGE_INTEGER f, t; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t); return (double)t.QuadPart / (double)f.QuadPart; }

/* ---------------------------------------------------------------- the Smash songs' titles (msg_bgm, msg_title) */
static volatile LONG g_cat;                     /* 0 not asked, 1 loading, 2 ready, -1 failed */
static char *g_title[JK_SONGS], *g_sname[JK_SERIES];

static int lang_region(void) {
    char l[16]; nnmisc_language(l);
    static const struct { const char *code; int r; } m[] = {{"ja", 1}, {"en-US", 2}, {"fr-CA", 3}, {"es-419", 4}, {"en-GB", 5}, {"fr", 6}, {"es", 7},
        {"de", 8}, {"nl", 9}, {"it", 10}, {"ru", 11}, {"ko", 12}, {"zh-Hans", 13}, {"zh-CN", 13}, {"zh-Hant", 14}, {"zh-TW", 14}};
    for (size_t i = 0; i < sizeof m / sizeof m[0]; i++) if (!strcmp(l, m[i].code)) return m[i].r;
    return 2;
}
static uint32_t rd32le(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t rd32be(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint16_t rd16le(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

/* one MSBT text (UTF-16LE, its control tags left out, line breaks as spaces) -> UTF-8 (malloc'd) */
static char *msbt_text(const uint8_t *p, const uint8_t *end) {
    size_t cap = 64, n = 0; char *o = (char *)malloc(cap);
    while (o && p + 2 <= end) {
        uint32_t c = rd16le(p); p += 2;
        if (!c) break;
        if (c == 0x0E) { if (p + 6 > end) break; uint16_t sz = rd16le(p + 4); p += 6 + sz; continue; }      /* a tag: group, type, size, its bytes */
        if (c == 0x0F) { p += 4; continue; }                                                                 /* a tag's end */
        if (c >= 0xD800 && c < 0xDC00 && p + 2 <= end) { uint32_t d = rd16le(p); if (d >= 0xDC00 && d < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00); p += 2; } }
        if (c == '\r') continue;
        if (c == '\n' || c == '\t') c = ' ';
        if (n + 5 >= cap) { char *q = (char *)realloc(o, cap *= 2); if (!q) { free(o); return NULL; } o = q; }
        if (c < 0x80) o[n++] = (char)c;
        else if (c < 0x800) { o[n++] = (char)(0xC0 | c >> 6); o[n++] = (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { o[n++] = (char)(0xE0 | c >> 12); o[n++] = (char)(0x80 | ((c >> 6) & 63)); o[n++] = (char)(0x80 | (c & 63)); }
        else { o[n++] = (char)(0xF0 | c >> 18); o[n++] = (char)(0x80 | ((c >> 12) & 63)); o[n++] = (char)(0x80 | ((c >> 6) & 63)); o[n++] = (char)(0x80 | (c & 63)); }
    }
    if (o) { while (n && o[n - 1] == ' ') n--; o[n] = 0; }
    return o;
}
/* calls fn(label, text) for every message of an MSBT file (little-endian only: the game's are) */
static int msbt_each(const uint8_t *d, size_t n, void (*fn)(const char *, int, const uint8_t *, const uint8_t *)) {
    if (n < 0x20 || memcmp(d, "MsgStdBn", 8) || d[8] != 0xFF || d[9] != 0xFE) return 0;
    int nsec = rd16le(d + 0x0e);
    const uint8_t *lbl = NULL, *txt = NULL; uint32_t lbl_n = 0, txt_n = 0;
    size_t p = 0x20;
    for (int s = 0; s < nsec && p + 16 <= n; s++) {
        uint32_t size = rd32le(d + p + 4);
        if (p + 16 + size > n) return 0;
        if (!memcmp(d + p, "LBL1", 4)) { lbl = d + p + 16; lbl_n = size; }
        if (!memcmp(d + p, "TXT2", 4)) { txt = d + p + 16; txt_n = size; }
        p = (p + 16 + size + 15) & ~(size_t)15;
    }
    if (!lbl || !txt || lbl_n < 4 || txt_n < 4) return 0;
    uint32_t groups = rd32le(lbl), count = rd32le(txt);
    if (4 + (size_t)groups * 8 > lbl_n || 4 + (size_t)count * 4 > txt_n) return 0;
    int got = 0;
    for (uint32_t g = 0; g < groups; g++) {
        uint32_t k = rd32le(lbl + 4 + g * 8), off = rd32le(lbl + 8 + g * 8);
        const uint8_t *q = lbl + off;
        for (uint32_t i = 0; i < k && q + 1 < lbl + lbl_n; i++) {
            int len = q[0]; if (q + 1 + len + 4 > lbl + lbl_n) break;
            char name[256]; memcpy(name, q + 1, (size_t)len); name[len] = 0;
            uint32_t idx = rd32le(q + 1 + len);
            q += 1 + len + 4;
            if (idx >= count) continue;
            uint32_t a = rd32le(txt + 4 + idx * 4), b = idx + 1 < count ? rd32le(txt + 8 + idx * 4) : txt_n;
            if (a > b || b > txt_n) continue;
            fn(name, len, txt + a, txt + b);
            got++;
        }
    }
    return got;
}
static void cat_bgm(const char *name, int len, const uint8_t *a, const uint8_t *b) {
    if (len < 11 || memcmp(name, "bgm_title_", 10)) return;
    for (int i = 0; i < JK_SONGS; i++)
        if (!g_title[i] && !strcmp(name + 10, k_juke_songs[i].title)) g_title[i] = msbt_text(a, b);
}
static void cat_series(const char *name, int len, const uint8_t *a, const uint8_t *b) {
    (void)len;
    for (int i = 0; i < JK_SERIES; i++)
        if (!g_sname[i] && !strcmp(name, k_juke_series[i])) g_sname[i] = msbt_text(a, b);
}
static DWORD WINAPI cat_thread(LPVOID unused) {
    (void)unused;
    int region = lang_region(), ok = 0;
    for (int pass = 0; pass < 2 && !ok; pass++) {
        int r = pass ? 2 : region;
        uint8_t *d = NULL; size_t n = 0;
        if (arc_read_region("ui/message/msg_bgm.msbt", r, &d, &n)) { ok = msbt_each(d, n, cat_bgm) > 0; free(d); }
        if (arc_read_region("ui/message/msg_title.msbt", r, &d, &n)) { msbt_each(d, n, cat_series); free(d); }
        if (!ok) jk_log("the song titles of region %d could not be read%s", r, pass ? "" : ": US English then");
    }
    int named = 0; for (int i = 0; i < JK_SONGS; i++) named += g_title[i] != NULL;
    jk_log("%d Smash songs (%d with their titles), %d series, region %d", JK_SONGS, named, JK_SERIES, region);
    InterlockedExchange(&g_cat, ok ? 2 : -1);
    return 0;
}
int juke_catalog_ready(void) {
    if (InterlockedCompareExchange(&g_cat, 1, 0) == 0) CloseHandle(CreateThread(NULL, 0, cat_thread, NULL, 0, NULL));
    return g_cat == 2 ? 1 : g_cat == -1 ? -1 : 0;
}
int juke_songs_count(void) { return JK_SONGS; }
int juke_series_count(void) { return JK_SERIES; }
int juke_song(int i, uint64_t *id, const char **title, int *series, uint32_t *ms) {
    if (i < 0 || i >= JK_SONGS) return 0;
    static char fallback[JK_SONGS][16];
    if (id) *id = k_juke_songs[i].stream;
    if (title) {
        if (g_cat == 2 && g_title[i]) *title = g_title[i];
        else { if (!fallback[i][0]) snprintf(fallback[i], sizeof fallback[i], "Song %s", k_juke_songs[i].title); *title = fallback[i]; }
    }
    if (series) *series = k_juke_songs[i].series;
    if (ms) *ms = k_juke_songs[i].ms;
    return 1;
}
int juke_song_find(uint64_t id) {
    for (int i = 0; i < JK_SONGS; i++) if (k_juke_songs[i].stream == id) return i;
    return -1;
}
const char *juke_series_name(int s) {
    if (s < 0 || s >= JK_SERIES) return "";
    return g_cat == 2 && g_sname[s] ? g_sname[s] : k_juke_series[s] + 4;
}

/* ---------------------------------------------------------------- club songs: the local copies */
void juke_dir(char *out, size_t n, const char *sub) {
    char p[MAX_PATH]; DWORD k = GetModuleFileNameA(NULL, p, sizeof p - 32);
    char *s = k ? strrchr(p, '\\') : NULL; if (!s && k) s = strrchr(p, '/');
    if (s) s[1] = 0; else p[0] = 0;
#ifndef _WIN32
    /* GetModuleFileNameA emulates Windows, but curl and rename need native paths. */
    for (char *q = p; *q; q++) if (*q == '\\') *q = '/';
#endif
    snprintf(out, n, "%s%s", p, sub);
}
static void cache_dir(char *out, size_t n) {
    juke_dir(out, n, "jukebox_cache");
}
static void cache_path(uint32_t n, char *out, size_t cap) { char d[MAX_PATH]; cache_dir(d, sizeof d); snprintf(out, cap, "%s/%u.mp3", d, n); }
int juke_cached(uint32_t n) {
    char p[MAX_PATH + 32]; cache_path(n, p, sizeof p);
    FILE *f = fopen(p, "rb"); if (!f) return 0;
    fseek(f, 0, SEEK_END); long l = ftell(f); fclose(f);
    return l > 0;
}
static void cache_trim(void) {                  /* oldest copies out past CACHE_MOST (2026-12-15: Linux too) */
    char d[MAX_PATH], pat[MAX_PATH + 8]; cache_dir(d, sizeof d); snprintf(pat, sizeof pat, "%s/*.mp3", d);
    for (int round = 0; round < 64; round++) {
        WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA(pat, &fd);
        if (h == INVALID_HANDLE_VALUE) return;
        long long total = 0; unsigned long long old = ~0ull; char oldest[MAX_PATH] = "";
        do {
            total += ((long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
            unsigned long long t = ((unsigned long long)fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime;
            if (t < old) { old = t; snprintf(oldest, sizeof oldest, "%s", fd.cFileName); }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
        if (total <= CACHE_MOST || !oldest[0]) return;
        char p[MAX_PATH * 2]; snprintf(p, sizeof p, "%s/%s", d, oldest); remove(p);
    }
}
static SRWLOCK g_dl_lock = SRWLOCK_INIT;
static int cache_fetch(uint32_t n, volatile long *count) {      /* 1 = the copy is here */
    if (juke_cached(n)) return 1;
    char d[MAX_PATH], p[MAX_PATH + 32], part[MAX_PATH + 48];
    cache_dir(d, sizeof d); CreateDirectoryA(d, NULL);
    cache_path(n, p, sizeof p); snprintf(part, sizeof part, "%s.%lu.part", p, (unsigned long)GetCurrentThreadId());
    int st = net_juke_get(n, part, count);
    int ok = st == 200;
    AcquireSRWLockExclusive(&g_dl_lock);
    if (ok && !juke_cached(n)) ok = rename(part, p) == 0;
    remove(part);
    ReleaseSRWLockExclusive(&g_dl_lock);
    if (ok) cache_trim();
    jk_log("club song %u: %s (HTTP %d)", n, ok || juke_cached(n) ? "downloaded" : "download failed", st);
    return juke_cached(n);
}
static volatile LONG g_pf_busy; static uint32_t g_pf_want;
static DWORD WINAPI pf_thread(LPVOID a) { (void)a; uint32_t n = g_pf_want; cache_fetch(n, NULL); InterlockedExchange(&g_pf_busy, 0); return 0; }
void juke_prefetch(uint32_t n) {
    if (!n || juke_cached(n) || InterlockedCompareExchange(&g_pf_busy, 1, 0)) return;
    g_pf_want = n;
    HANDLE h = CreateThread(NULL, 0, pf_thread, NULL, 0, NULL);
    if (h) CloseHandle(h); else InterlockedExchange(&g_pf_busy, 0);
}

/* ---------------------------------------------------------------- a song's source: source-rate stereo frames, from anywhere */
typedef struct {
    int kind;
    uint8_t *data; size_t n;
    int rate;                           /* the source's (Opus 48000) */
    uint64_t total;                     /* frames at the source's rate */
    /* Opus */
    const uint8_t *pk; size_t pk_n; int ch, npk; uint32_t *pk_off; uint64_t *pk_at; void *dec;
    int (*o_init)(void *, int, int); int (*o_decode)(void *, const unsigned char *, int, int16_t *, int, int);
    /* MP3 */
    mp3dec_t mp3; uint32_t *fr_off; uint64_t *fr_at; int nfr;
    int next;                           /* the next packet / frame to decode */
    int16_t pend[2 * 5760]; int pend_n, pend_at;      /* decoded frames not handed out yet */
} Src;

static int opus_frames(const uint8_t *p, int len) {     /* an Opus packet's frames at 48 kHz, from its TOC */
    if (len < 1) return 0;
    int cfg = p[0] >> 3, code = p[0] & 3, per;
    if (cfg < 12) { static const int d[4] = {480, 960, 1920, 2880}; per = d[cfg & 3]; }
    else if (cfg < 16) per = (cfg & 1) ? 960 : 480;
    else { static const int d[4] = {120, 240, 480, 960}; per = d[cfg & 3]; }
    int count = code == 0 ? 1 : code < 3 ? 2 : len >= 2 ? (p[1] & 63) : 0;
    return per * count;
}
static void src_free(Src *s) { free(s->data); free(s->pk_off); free(s->pk_at); free(s->fr_off); free(s->fr_at); free(s->dec); memset(s, 0, sizeof *s); }

static int src_open_opus(Src *s) {               /* NUS3 -> "OPUS" (big-endian) -> Nintendo Opus (0x80000001 / 0x80000004, little-endian) */
    const uint8_t *d = s->data; size_t n = s->n, p = 8, pack = 0;
    if (n < 64 || memcmp(d, "NUS3", 4)) return 0;
    while (p + 8 <= n && p < 8192) {
        if (!memcmp(d + p, "NUS3", 4)) { p += 8; continue; }
        if (!memcmp(d + p, "AUDIINDX", 8)) { p += 12 + rd32le(d + p + 8); continue; }
        uint32_t sz = rd32le(d + p + 4);
        if (!memcmp(d + p, "ADOF", 4) && sz >= 4) pack = rd32le(d + p + 8);
        if (!memcmp(d + p, "PACK", 4)) break;
        p += 8 + sz;
    }
    if (!pack || pack + 0x30 > n || memcmp(d + pack, "OPUS", 4)) return 0;
    const uint8_t *o = d + pack;
    uint64_t samples = rd32be(o + 8); int ch = (int)rd32be(o + 12);
    size_t lo = pack + rd32be(o + 0x20);
    if (lo + 0x20 > n || rd32le(d + lo) != 0x80000001u || (ch != 1 && ch != 2)) return 0;
    size_t dc = lo + rd32le(d + lo + 0x10);
    if (dc + 8 > n || rd32le(d + dc) != 0x80000004u) return 0;
    size_t dn = rd32le(d + dc + 4); if (dc + 8 + dn > n) dn = n - dc - 8;
    s->pk = d + dc + 8; s->pk_n = dn; s->ch = ch; s->rate = RATE;
    int cap = (int)(dn / 16) + 16;
    s->pk_off = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)cap); s->pk_at = (uint64_t *)malloc(sizeof(uint64_t) * (size_t)cap);
    if (!s->pk_off || !s->pk_at) return 0;
    uint64_t at = 0; size_t q = 0;
    while (q + 8 <= dn && s->npk < cap) {
        uint32_t len = rd32be(s->pk + q);
        if (len == 0 || q + 8 + len > dn) break;
        s->pk_off[s->npk] = (uint32_t)q; s->pk_at[s->npk] = at; s->npk++;
        at += (uint64_t)opus_frames(s->pk + q + 8, (int)len);
        q += 8 + len;
    }
    s->total = samples && samples < at ? samples : at;
    int (*gs)(int);
    if (!s->npk || !nnaudio_opus(&gs, &s->o_init, &s->o_decode)) return 0;
    s->dec = malloc((size_t)gs(ch));
    return s->dec && s->o_init(s->dec, RATE, ch) == 0;
}
static int src_open_mp3(Src *s) {
    const uint8_t *d = s->data; size_t n = s->n, p = 0;
    if (n > 10 && !memcmp(d, "ID3", 3)) p = 10 + ((size_t)(d[6] & 0x7f) << 21 | (size_t)(d[7] & 0x7f) << 14 | (size_t)(d[8] & 0x7f) << 7 | (d[9] & 0x7f));
    int cap = (int)(n / 96) + 16;
    s->fr_off = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)cap); s->fr_at = (uint64_t *)malloc(sizeof(uint64_t) * (size_t)cap);
    if (!s->fr_off || !s->fr_at) return 0;
    mp3dec_init(&s->mp3);
    uint64_t at = 0;
    while (p < n && s->nfr < cap) {
        mp3dec_frame_info_t info;
        int k = mp3dec_decode_frame(&s->mp3, d + p, (int)(n - p > 16384 ? 16384 : n - p), NULL, &info);   /* (no PCM: only the frame's size and samples) */
        if (!info.frame_bytes) break;
        if (k > 0) {
            if (!s->rate) s->rate = info.hz;
            if (info.hz == s->rate) { s->fr_off[s->nfr] = (uint32_t)(p + (size_t)info.frame_offset); s->fr_at[s->nfr] = at; s->nfr++; at += (uint64_t)k; }
        }
        p += (size_t)info.frame_bytes;
    }
    s->total = at;
    mp3dec_init(&s->mp3);
    return s->nfr > 10 && s->rate >= 8000;
}
/* starts handing out frames from source frame `at` */
static void src_seek(Src *s, uint64_t at) {
    s->pend_n = s->pend_at = 0;
    if (s->kind == 0) {
        int k = 0, lo = 0, hi = s->npk - 1;
        while (lo <= hi) { int m = (lo + hi) / 2; if (s->pk_at[m] <= at) { k = m; lo = m + 1; } else hi = m - 1; }
        int k0 = k > 2 ? k - 2 : 0;             /* (two packets before, decoded and thrown away: the decoder settles) */
        s->o_init(s->dec, RATE, s->ch);
        int16_t tmp[2 * 5760];
        for (int i = k0; i < k; i++) { uint32_t len = rd32be(s->pk + s->pk_off[i]); s->o_decode(s->dec, s->pk + s->pk_off[i] + 8, (int)len, tmp, 5760, 0); }
        s->next = k;
        uint64_t skip = at > s->pk_at[k] ? at - s->pk_at[k] : 0;
        s->pend_at = -(int)skip;                /* (negative: frames still to throw away) */
    } else {
        int k = 0, lo = 0, hi = s->nfr - 1;
        while (lo <= hi) { int m = (lo + hi) / 2; if (s->fr_at[m] <= at) { k = m; lo = m + 1; } else hi = m - 1; }
        int k0 = k > 4 ? k - 4 : 0;             /* (the bit reservoir: a few frames before) */
        mp3dec_init(&s->mp3);
        int16_t tmp[MINIMP3_MAX_SAMPLES_PER_FRAME]; mp3dec_frame_info_t info;
        for (int i = k0; i < k; i++) mp3dec_decode_frame(&s->mp3, s->data + s->fr_off[i], (int)(s->n - s->fr_off[i]), tmp, &info);
        s->next = k;
        uint64_t skip = at > s->fr_at[k] ? at - s->fr_at[k] : 0;
        s->pend_at = -(int)skip;
    }
}
/* up to `most` source frames (stereo) -> how many; 0 = the end */
static int src_read(Src *s, int16_t *out, int most) {
    int got = 0;
    while (got < most) {
        if (s->pend_at >= 0 && s->pend_at < s->pend_n) {
            int k = s->pend_n - s->pend_at; if (k > most - got) k = most - got;
            memcpy(out + got * 2, s->pend + s->pend_at * 2, (size_t)k * 4);
            s->pend_at += k; got += k;
            continue;
        }
        int skip = s->pend_at < 0 ? -s->pend_at : 0;
        s->pend_n = 0;
        if (s->kind == 0) {
            if (s->next >= s->npk) break;
            uint32_t len = rd32be(s->pk + s->pk_off[s->next]);
            int16_t tmp[2 * 5760];
            int f = s->o_decode(s->dec, s->pk + s->pk_off[s->next] + 8, (int)len, s->ch == 2 ? s->pend : tmp, 5760, 0);
            s->next++;
            if (f < 0) f = 0;
            if (s->ch == 1) for (int i = 0; i < f; i++) s->pend[i * 2] = s->pend[i * 2 + 1] = tmp[i];
            s->pend_n = f;
        } else {
            if (s->next >= s->nfr) break;
            int16_t tmp[MINIMP3_MAX_SAMPLES_PER_FRAME]; mp3dec_frame_info_t info;
            size_t off = s->fr_off[s->next];
            int f = mp3dec_decode_frame(&s->mp3, s->data + off, (int)(s->n - off > 16384 ? 16384 : s->n - off), tmp, &info);
            s->next++;
            if (f < 0 || info.channels < 1) f = 0;
            if (f > MINIMP3_MAX_SAMPLES_PER_FRAME / 2) f = MINIMP3_MAX_SAMPLES_PER_FRAME / 2;
            for (int i = 0; i < f; i++) { s->pend[i * 2] = tmp[i * info.channels]; s->pend[i * 2 + 1] = tmp[i * info.channels + info.channels - 1]; }
            s->pend_n = f;
        }
        if (skip >= s->pend_n) { s->pend_at = -(skip - s->pend_n); s->pend_n = 0; }
        else s->pend_at = skip;
    }
    return got;
}

/* ---------------------------------------------------------------- the playing song */
static int16_t g_ring[RING * 2];
static volatile LONG64 g_seg, g_wend;          /* the ring holds song frames [g_seg, g_wend) (48 kHz) */
static volatile LONG64 g_mixpos;               /* where the mixer reads */
static volatile LONG64 g_seek = -1;            /* the mixer asks: decode from this frame */
static volatile LONG64 g_total48;
static volatile LONG g_gen;                    /* +1 per song: an older thread stops */
static volatile LONG g_have;                   /* a song's thread runs */
static volatile LONG g_ready;                  /* its source is open (frames can come) */
static volatile LONG g_vol_milli = 500;
static double g_start, g_last_frame = -100, g_last_room_frame = -100;
static int g_room, g_kind = -1; static uint64_t g_id;
static SRWLOCK g_st_lock = SRWLOCK_INIT;
static JukeStatus g_st;
static float g_gain = 1.0f;
static int g_fail_kind = -1; static uint64_t g_fail_id; static double g_fail_at = -100;      /* (a song that failed: not tried again for 15 s) */

static void set_state(int st, const char *msg) {
    AcquireSRWLockExclusive(&g_st_lock);
    g_st.state = st; if (msg) snprintf(g_st.msg, sizeof g_st.msg, "%s", msg);
    ReleaseSRWLockExclusive(&g_st_lock);
}
typedef struct { LONG gen; int kind; uint64_t id; } Job;
static DWORD WINAPI song_thread(LPVOID arg) {
    Job j = *(Job *)arg; free(arg);
    Src s; memset(&s, 0, sizeof s); s.kind = j.kind;
    char why[96] = "";
    if (j.kind == 0) {
        set_state(JUKE_LOADING, "loading the song");
        if (!arc_read_stream(j.id, &s.data, &s.n)) snprintf(why, sizeof why, "this song is not in your game's files");
        else if (!src_open_opus(&s)) snprintf(why, sizeof why, "this song could not be read (libopus missing?)");
    } else {
        set_state(JUKE_DOWNLOADING, "downloading the song");
        AcquireSRWLockExclusive(&g_st_lock); g_st.bytes = 0; ReleaseSRWLockExclusive(&g_st_lock);
        if (!cache_fetch((uint32_t)j.id, (volatile long *)&g_st.bytes)) snprintf(why, sizeof why, "the song could not be downloaded");
        else {
            char p[MAX_PATH + 32]; cache_path((uint32_t)j.id, p, sizeof p);
            FILE *f = fopen(p, "rb");
            if (f) { fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET); s.data = l > 0 && l < (32l << 20) ? (uint8_t *)malloc((size_t)l) : NULL; if (s.data && fread(s.data, 1, (size_t)l, f) == (size_t)l) s.n = (size_t)l; fclose(f); }
            if (!s.n || !src_open_mp3(&s)) { snprintf(why, sizeof why, "the song's file is not a playable MP3"); if (f) { char p2[MAX_PATH + 32]; cache_path((uint32_t)j.id, p2, sizeof p2); remove(p2); } }
        }
    }
    if (why[0] || j.gen != g_gen) {
        if (why[0]) { jk_log("%s %llx: %s", j.kind ? "club song" : "Smash song", (unsigned long long)j.id, why); set_state(JUKE_FAILED, why); g_fail_kind = j.kind; g_fail_id = j.id; g_fail_at = juke_now_s(); }
        src_free(&s);
        if (j.gen == g_gen) InterlockedExchange(&g_have, 0);
        return 0;
    }
    uint64_t total48 = s.rate == RATE ? s.total : s.total * RATE / (uint64_t)s.rate;
    InterlockedExchange64(&g_total48, (LONG64)total48);
    jk_log("%s %llx: %.1f s at %d Hz%s", j.kind ? "club song" : "Smash song", (unsigned long long)j.id, total48 / (double)RATE, s.rate, s.kind == 0 ? (s.ch == 1 ? ", mono" : "") : "");
    set_state(JUKE_PLAYING, "");
    InterlockedExchange(&g_ready, 1);
    /* the resampler (an MP3 not at 48 kHz): source frames in `sb`, the next output frame at source place `sp` */
    int16_t *sb = (int16_t *)malloc(sizeof(int16_t) * 2 * 8192); int sb_n = 0;
    if (!sb) { src_free(&s); if (j.gen == g_gen) InterlockedExchange(&g_have, 0); return 0; } double sp = 0, step = (double)s.rate / RATE;
    int16_t out[2 * 2400];
    uint64_t src_at = 0;
    double pf_st[2] = {0, 0}, pf_t0 = juke_now_s(), pf_ms = 0; uint64_t pf_frames = 0;      /* (2026-12-15) the perfroom line */
    { double c0, w0; perf_proc(pf_st, &c0, &w0); }
    while (j.gen == g_gen) {
        if (juke_now_s() - pf_t0 >= 30.0) {
            double cpu, ws, el = juke_now_s() - pf_t0; perf_proc(pf_st, &cpu, &ws);
            printf("perfroom: juke: %s, decode %.1f ms per second of sound (%.2f%% of one core), ring %.1f s ahead, game CPU %.0f%%, RAM %.0f MB%s\n",
                   s.kind == 0 ? "Smash song (Opus)" : "club song (MP3)", pf_frames ? pf_ms / (pf_frames / (double)RATE) : 0.0,
                   pf_ms / (el * 10.0), (g_wend - g_mixpos) / (double)RATE, cpu, ws, g_light ? " (light mode)" : "");
            fflush(stdout);
            pf_t0 = juke_now_s(); pf_ms = 0; pf_frames = 0;
        }
        if (juke_now_s() - g_last_room_frame > IDLE_STOP_S) break;      /* (the room is not shown: a fight) */
        LONG64 sk = InterlockedExchange64(&g_seek, -1);
        if (sk >= 0) {
            if ((uint64_t)sk > total48) sk = (LONG64)total48;
            src_at = s.rate == RATE ? (uint64_t)sk : (uint64_t)sk * (uint64_t)s.rate / RATE;
            src_seek(&s, src_at);
            sb_n = 0; sp = 0;
            InterlockedExchange64(&g_seg, sk); InterlockedExchange64(&g_wend, sk); InterlockedExchange64(&g_mixpos, sk);
        }
        LONG64 w = g_wend, rd = g_mixpos;
        if (rd < g_seg) rd = g_seg;             /* (2026-12-15: a read place from before the seek or from the last song let the
                                                   decoding run far past the ring, which then held another part of the song:
                                                   a few seconds heard again and again) */
        if ((uint64_t)w >= total48 || w - rd > RING - 4800) { Sleep(10); continue; }
        int n = 0;
        double pd0 = juke_now_s();
        if (s.rate == RATE) n = src_read(&s, out, 2400);
        else {
            while (n < 2400) {
                int a = (int)sp;
                if (a + 1 >= sb_n) {            /* more source frames: the used ones out first */
                    int keep = sb_n - a; if (keep < 0) keep = 0;
                    if (keep) memmove(sb, sb + (sb_n - keep) * 2, (size_t)keep * 4);
                    sp -= (double)(sb_n - keep); sb_n = keep;
                    int got = src_read(&s, sb + sb_n * 2, 8192 - sb_n);
                    if (!got) break;
                    sb_n += got;
                    continue;
                }
                double f = sp - a;
                out[n * 2] = (int16_t)(sb[a * 2] * (1 - f) + sb[a * 2 + 2] * f);
                out[n * 2 + 1] = (int16_t)(sb[a * 2 + 1] * (1 - f) + sb[a * 2 + 3] * f);
                n++; sp += step;
            }
        }
        pf_ms += (juke_now_s() - pd0) * 1000.0; if (n > 0) pf_frames += (uint64_t)n;
        if (n <= 0) { InterlockedExchange64(&g_total48, w); total48 = (uint64_t)w; continue; }      /* (the source ended early: that is its length) */
        for (int i = 0; i < n; i++) { long k = (long)((w + i) % RING); g_ring[k * 2] = out[i * 2]; g_ring[k * 2 + 1] = out[i * 2 + 1]; }
        InterlockedExchange64(&g_wend, w + n);
    }
    src_free(&s); free(sb);
    if (j.gen == g_gen) { InterlockedExchange(&g_ready, 0); InterlockedExchange(&g_have, 0); set_state(JUKE_IDLE, ""); }
    return 0;
}

void juke_frame(int room, int kind, uint64_t id, double start_s, float volume) {
    double now = juke_now_s();
    g_last_room_frame = now;
    g_room = room;
    if (volume < 0) volume = 0; if (volume > 1) volume = 1;
    InterlockedExchange(&g_vol_milli, (LONG)(volume * 1000));
    if (room != 1 || kind < 0) {
        if (g_kind >= 0) { InterlockedIncrement(&g_gen); InterlockedExchange(&g_ready, 0); InterlockedExchange(&g_have, 0); g_kind = -1; set_state(JUKE_IDLE, ""); }
        return;
    }
    g_last_frame = now;
    if ((kind != g_kind || id != g_id || !g_have) && !(kind == g_fail_kind && id == g_fail_id && now - g_fail_at < 15.0 && kind == g_kind && id == g_id)) {
        int same = kind == g_kind && id == g_id;
        LONG gen = InterlockedIncrement(&g_gen);
        InterlockedExchange(&g_ready, 0);
        g_kind = kind; g_id = id; g_start = start_s;
        InterlockedExchange64(&g_seg, 0); InterlockedExchange64(&g_wend, 0); InterlockedExchange64(&g_total48, 0);
        InterlockedExchange64(&g_mixpos, (LONG64)fmax(0.0, (now - start_s) * RATE));
        InterlockedExchange64(&g_seek, (LONG64)fmax(0.0, (now - start_s) * RATE));
        AcquireSRWLockExclusive(&g_st_lock); memset(&g_st, 0, sizeof g_st); g_st.kind = kind; g_st.id = id; ReleaseSRWLockExclusive(&g_st_lock);
        Job *j = (Job *)malloc(sizeof *j);
        if (!j) return;
        j->gen = gen; j->kind = kind; j->id = id;
        InterlockedExchange(&g_have, 1);
        HANDLE h = CreateThread(NULL, 0, song_thread, j, 0, NULL);
        if (h) CloseHandle(h); else { free(j); InterlockedExchange(&g_have, 0); }
        if (!same) jk_log("now: %s %llx, %.1f s in", kind ? "club song" : "Smash song", (unsigned long long)id, now - start_s);
    } else if (fabs(start_s - g_start) > 0.5) g_start = start_s;      /* (the lobby's time, a packet's delay apart: only a real change) */
}
int juke_room_shown(void) { return juke_now_s() - g_last_room_frame < 0.3; }
int juke_running(void) { return g_ready && g_room == 1 && juke_now_s() - g_last_frame < 0.3; }
void juke_status(JukeStatus *o) {
    AcquireSRWLockExclusive(&g_st_lock); *o = g_st; ReleaseSRWLockExclusive(&g_st_lock);
    o->pos_s = (float)fmax(0.0, juke_now_s() - g_start);
    o->len_s = (float)(g_total48 / (double)RATE);
}
void juke_mix(int16_t *out, int frames, int rate) {
    if (!g_ready || rate <= 0) return;
    static double p = -1; static LONG last_gen;
    double now = juke_now_s(), target = (now - g_start) * RATE;
    if (target < 0) target = 0;
    LONG64 seg = g_seg, wend = g_wend, total = g_total48;
    if (last_gen != g_gen) { last_gen = g_gen; p = -1; }
    if (p < 0 || fabs(p - target) > RESYNC_S * RATE) p = target;      /* (start, a jump, or drifted: to "now") */
    if (total && p >= (double)total) return;                          /* (its end) */
    LONG64 lo = wend - RING + 2 > seg ? wend - RING + 2 : seg;         /* (the ring holds only the last RING frames written) */
    if (p < (double)lo || p + 2 >= (double)wend) {                    /* (not decoded there: ask for it; silence meanwhile) */
        if (p < (double)lo || p > (double)wend + RATE * 0.5) InterlockedExchange64(&g_seek, (LONG64)p);
        p += (double)frames * RATE / rate;
        InterlockedExchange64(&g_mixpos, (LONG64)p);
        return;
    }
    double step = (double)RATE / rate;
    float vol = g_vol_milli / 1000.0f * g_gain;
    for (int i = 0; i < frames; i++) {
        long k = (long)p;
        if (k + 1 >= wend) break;
        double f = p - k; long a = k % RING, b = (k + 1) % RING;
        float g = vol;
        if (k < FADE_IN) g *= (float)k / FADE_IN;
        if (total && k > total - FADE_OUT) g *= (float)(total - k) / FADE_OUT;
        if (g < 0) g = 0;
        int32_t l = out[i * 2] + (int32_t)((g_ring[a * 2] * (1 - f) + g_ring[b * 2] * f) * g);
        int32_t r = out[i * 2 + 1] + (int32_t)((g_ring[a * 2 + 1] * (1 - f) + g_ring[b * 2 + 1] * f) * g);
        out[i * 2] = (int16_t)(l > 32767 ? 32767 : l < -32768 ? -32768 : l);
        out[i * 2 + 1] = (int16_t)(r > 32767 ? 32767 : r < -32768 ? -32768 : r);
        p += step;
    }
    InterlockedExchange64(&g_mixpos, (LONG64)p);
}
