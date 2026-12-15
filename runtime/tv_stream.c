/* (2026-12-15) The Tournament Room's giant screen: see tv_stream.h.
 *
 * Two threads while it plays:
 *   - the reader: the HLS playlists (index.m3u8 -> its stream's playlist, read again every half piece), the init piece
 *     (EXT-X-MAP: the tracks' timescales, the H.264 avcC, the Opus dOps) and every new piece (moof / mdat: tfhd, tfdt,
 *     trun) cut into samples, queued per track with their decode time in microseconds;
 *   - the player: a clock started once a second of samples is here; every sample whose time has come is decoded (only the
 *     last picture of a frame's batch is scaled to RGBA and handed to the menu), the sound goes into a ring tv_mix empties.
 *     No samples when the clock needs them: the clock stops ("buffering") and starts again with a second held.
 * OBS's WHIP sends H.264 without B-frames and Opus, which the movies' FFmpeg decodes (an RTMP stream's AAC sound is not:
 * picture only). The first pieces asked are the newest two: about 2-4 s behind the streamer. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <psapi.h>
#include "tv_stream.h"
#ifndef _WIN32
#define strtok_s strtok_r                              /* (Linux / Mac: the same, by another name) */
#endif

int net_web_fetch(const char *path, uint8_t **out, size_t *len, uint32_t most);      /* net_shop.inc */

/* the decoders (plat_mf.c, Windows: inside mf_ffmpeg.c): only where FFmpeg's headers were at the build, as the movies */
#if !defined(_WIN32)
#define TV_DECODE 1
#elif defined(__has_include)
#if __has_include(<libavcodec/avcodec.h>)
#define TV_DECODE 1
int ffmf_available(void);
#endif
#endif
#ifdef TV_DECODE
typedef struct TvDec TvDec;
TvDec *tvd_open_video(const uint8_t *avcc, int n);
TvDec *tvd_open_audio(const uint8_t *opus_head, int n, int out_rate);
void tvd_close(TvDec *d);
int tvd_video(TvDec *d, const uint8_t *p, int n, uint8_t *rgba, int ow, int oh);
void tvd_video_size(TvDec *d, int *w, int *h);
int tvd_audio(TvDec *d, const uint8_t *p, int n, int16_t *out, int max);
#endif

#define TV_MAX_W (g_light ? 640 : 1280)              /* (2026-12-15: the rooms' light mode, tv_set_light) */
#define TV_MAX_H (g_light ? 360 : 720)
static volatile LONG g_light;
void tv_set_light(int on) { InterlockedExchange(&g_light, on ? 1 : 0); }
void perf_proc(double st[2], double *cpu_pct, double *ws_mb) {
    static int threads;
    if (!threads) { SYSTEM_INFO si; memset(&si, 0, sizeof si); GetSystemInfo(&si); threads = si.dwNumberOfProcessors > 0 ? (int)si.dwNumberOfProcessors : 1; }
    FILETIME c, e, k, u; double cpu = 0;
    if (GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u))
        cpu = ((double)(((uint64_t)k.dwHighDateTime << 32) | k.dwLowDateTime) + (double)(((uint64_t)u.dwHighDateTime << 32) | u.dwLowDateTime)) / 1e7;
    LARGE_INTEGER f, t; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t);
    double wall = (double)t.QuadPart / (double)f.QuadPart;
    *cpu_pct = st[0] > 0 && wall > st[0] ? 100.0 * (cpu - st[1]) / (wall - st[0]) / threads : 0;
    st[0] = wall; st[1] = cpu;
    PROCESS_MEMORY_COUNTERS pm; memset(&pm, 0, sizeof pm); pm.cb = sizeof pm;
    *ws_mb = GetProcessMemoryInfo(GetCurrentProcess(), &pm, sizeof pm) ? pm.WorkingSetSize / 1048576.0 : 0;
}
#define TV_RATE 48000                     /* the sound ring's rate (Opus's own) */
#define TV_RING (1 << 17)                 /* stereo frames in the ring (2.7 s) */
#define TV_START_S 2.0                    /* seconds of samples held before the clock starts (over the internet: a margin for a late piece) */
#define TV_AHEAD_MOST_S 12.0              /* more than this queued (a long stall of the clock): jump to the newest */

static void tv_log(const char *fmt, ...) {
    char b[512]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    printf("tv: %s\n", b); fflush(stdout);
}
static double now_s(void) { LARGE_INTEGER f, t; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t); return (double)t.QuadPart / (double)f.QuadPart; }

/* ---- state shared by the threads and the menu (g_lock) */
static CRITICAL_SECTION g_lock; static volatile LONG g_lock_init;
static void lock(void) { if (!InterlockedCompareExchange(&g_lock_init, 1, 0)) { InitializeCriticalSection(&g_lock); InterlockedExchange(&g_lock_init, 2); } while (g_lock_init != 2) Sleep(0); EnterCriticalSection(&g_lock); }
static void unlock(void) { LeaveCriticalSection(&g_lock); }

typedef struct Smp { struct Smp *next; int64_t t_us; int key, n; uint8_t d[]; } Smp;
typedef struct { Smp *head, *tail; int count; int64_t last_us; } SmpQ;
static SmpQ g_vq, g_aq;                   /* video / sound samples, decode order */
static TvStatus g_st;
static char g_want_sid[16];
static volatile LONG64 g_want_at;         /* GetTickCount64 of the last tv_want */
static volatile LONG g_vol_milli = 1000, g_duck_milli = 1000;
static HANDLE g_rd_thread, g_pl_thread;
static volatile LONG g_stop_flag, g_running;
static char g_sid[16];
/* the picture */
static uint8_t *g_vid; static int g_vw, g_vh; static unsigned g_vgen;
/* the init piece's tracks (the reader writes them before it queues a sample; g_init_gen tells the player) */
static uint8_t g_avcc[512]; static int g_avcc_n; static uint8_t g_opus[64]; static int g_opus_n;
static volatile LONG g_init_gen;
/* the sound ring */
static int16_t g_ring[TV_RING * 2]; static volatile LONG g_rw, g_rr;

static void q_push(SmpQ *q, Smp *s) { s->next = NULL; if (q->tail) q->tail->next = s; else q->head = s; q->tail = s; q->count++; q->last_us = s->t_us; }
static Smp *q_pop(SmpQ *q) { Smp *s = q->head; if (s) { q->head = s->next; if (!q->head) q->tail = NULL; q->count--; } return s; }
static void q_clear(SmpQ *q) { Smp *s; while ((s = q_pop(q)) != NULL) free(s); q->last_us = 0; }

/* ---- the fMP4 boxes */
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint64_t be64(const uint8_t *p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
/* the box at p (inside [p, end)): its type and payload; 0 = no whole box there */
static int box(const uint8_t *p, const uint8_t *end, char type[5], const uint8_t **body, const uint8_t **next) {
    if (end - p < 8) return 0;
    uint64_t sz = be32(p); int hl = 8;
    memcpy(type, p + 4, 4); type[4] = 0;
    if (sz == 1) { if (end - p < 16) return 0; sz = be64(p + 8); hl = 16; }
    else if (sz == 0) sz = (uint64_t)(end - p);
    if (sz < (uint64_t)hl || sz > (uint64_t)(end - p)) return 0;
    *body = p + hl; *next = p + sz;
    return 1;
}
static const uint8_t *child(const uint8_t *p, const uint8_t *end, const char *want, const uint8_t **cend) {
    char t[5]; const uint8_t *b, *n;
    while (box(p, end, t, &b, &n)) { if (!memcmp(t, want, 4)) { *cend = n; return b; } p = n; }
    return NULL;
}
typedef struct { uint32_t id, timescale, def_dur, def_size, def_flags; int kind; } Track;   /* kind 1 video (avc1), 2 sound (Opus), 0 other */
/* one playlist the reader follows: MediaMTX gives the picture and the sound one each (EXT-X-MEDIA), or one for both */
typedef struct { char media[256], map[256], have_map[256]; long long last_seq; Track tr[4]; int ntr; double target, next; int fails; } Pl;
static Track *track(Pl *pl, uint32_t id) { for (int i = 0; i < pl->ntr; i++) if (pl->tr[i].id == id) return &pl->tr[i]; return NULL; }

/* -> 1 picture, 2 sound, 3 both found in it; 0 nothing this game plays */
static int parse_init(Pl *pl, const uint8_t *p, size_t n) {
    const uint8_t *end = p + n, *me, *moov = child(p, end, "moov", &me);
    if (!moov) return 0;
    Track tr[4]; int ntr = 0; uint8_t avcc[512]; int avcc_n = 0; uint8_t opus[64]; int opus_n = 0;
    char t[5]; const uint8_t *b, *nx, *q = moov;
    while (box(q, me, t, &b, &nx)) {
        if (!memcmp(t, "trak", 4) && ntr < 4) {
            Track k; memset(&k, 0, sizeof k);
            const uint8_t *te, *tk = child(b, nx, "tkhd", &te), *mde, *mdia = child(b, nx, "mdia", &mde);
            if (tk && te - tk >= 24) k.id = tk[0] == 1 ? be32(tk + 20) : be32(tk + 12);
            if (mdia) {
                const uint8_t *he, *hd = child(mdia, mde, "mdhd", &he), *hle, *hl = child(mdia, mde, "hdlr", &hle), *mie, *mi = child(mdia, mde, "minf", &mie);
                if (hd && he - hd >= 24) k.timescale = hd[0] == 1 ? be32(hd + 20) : be32(hd + 12);
                int vide = hl && hle - hl >= 12 && !memcmp(hl + 8, "vide", 4), soun = hl && hle - hl >= 12 && !memcmp(hl + 8, "soun", 4);
                const uint8_t *sbe, *sb = mi ? child(mi, mie, "stbl", &sbe) : NULL, *sde, *sd = sb ? child(sb, sbe, "stsd", &sde) : NULL;
                const uint8_t *eb, *en; char et[5];
                if (sd && sde - sd >= 8 && box(sd + 8, sde, et, &eb, &en)) {
                    if (vide && (!memcmp(et, "avc1", 4) || !memcmp(et, "avc3", 4)) && en - eb > 78) {
                        const uint8_t *ae, *ac = child(eb + 78, en, "avcC", &ae);
                        if (ac && ae - ac <= (long)sizeof avcc) { avcc_n = (int)(ae - ac); memcpy(avcc, ac, (size_t)avcc_n); k.kind = 1; }
                    } else if (soun && !memcmp(et, "Opus", 4) && en - eb > 28) {
                        const uint8_t *oe, *op = child(eb + 28, en, "dOps", &oe);
                        if (op && oe - op >= 11 && oe - op <= 40) {      /* dOps (big-endian) -> OpusHead (little-endian), as FFmpeg wants it */
                            int ch = op[1]; uint16_t pre = be16(op + 2); uint32_t rate = be32(op + 4); uint16_t gain = be16(op + 8); int fam = op[10];
                            memcpy(opus, "OpusHead", 8); opus[8] = 1; opus[9] = (uint8_t)ch;
                            opus[10] = (uint8_t)pre; opus[11] = (uint8_t)(pre >> 8);
                            for (int i = 0; i < 4; i++) opus[12 + i] = (uint8_t)(rate >> (8 * i));
                            opus[16] = (uint8_t)gain; opus[17] = (uint8_t)(gain >> 8); opus[18] = (uint8_t)fam; opus_n = 19;
                            if (fam && oe - op >= 13 + ch) { memcpy(opus + 19, op + 11, (size_t)(2 + ch)); opus_n += 2 + ch; }
                            k.kind = 2;
                        }
                    } else tv_log("a track of kind %s that is not played (%s)", et, soun ? "sound: only Opus is (OBS's WHIP sends it)" : "not H.264");
                }
            }
            if (k.id && k.timescale) tr[ntr++] = k;
        } else if (!memcmp(t, "mvex", 4)) {
            const uint8_t *r = b, *rb, *rn; char rt[5];
            while (box(r, nx, rt, &rb, &rn)) {
                if (!memcmp(rt, "trex", 4) && rn - rb >= 24)
                    for (int i = 0; i < ntr; i++) if (tr[i].id == be32(rb + 4)) { tr[i].def_dur = be32(rb + 12); tr[i].def_size = be32(rb + 16); tr[i].def_flags = be32(rb + 20); }
                r = rn;
            }
        }
        q = nx;
    }
    if (!ntr) return 0;
    memcpy(pl->tr, tr, sizeof tr); pl->ntr = ntr;
    lock();
    if (avcc_n) { memcpy(g_avcc, avcc, (size_t)avcc_n); g_avcc_n = avcc_n; }
    if (opus_n) { memcpy(g_opus, opus, (size_t)opus_n); g_opus_n = opus_n; g_st.sound = 1; }
    unlock();
    if (avcc_n || opus_n) InterlockedIncrement(&g_init_gen);
    tv_log("%s: tracks %d (%s%s)", pl->map, ntr, avcc_n ? "H.264 picture" : "no picture", opus_n ? ", Opus sound" : ", no sound this game plays");
    return (avcc_n ? 1 : 0) | (opus_n ? 2 : 0);
}

/* a media piece: every moof's samples into the queues -> samples queued */
static int parse_piece(Pl *pl, const uint8_t *p, size_t n) {
    const uint8_t *end = p + n, *q = p, *b, *nx; char t[5]; int queued = 0;
    while (box(q, end, t, &b, &nx)) {
        if (!memcmp(t, "moof", 4)) {
            const uint8_t *moof = q, *r = b, *rb, *rn; char rt[5];
            while (box(r, nx, rt, &rb, &rn)) {
                if (!memcmp(rt, "traf", 4)) {
                    const uint8_t *he, *hd = child(rb, rn, "tfhd", &he);
                    if (!hd || he - hd < 8) { r = rn; continue; }
                    uint32_t fl = be32(hd) & 0xffffff, id = be32(hd + 4); const uint8_t *h = hd + 8;
                    Track *tk = track(pl, id); Track k = tk ? *tk : (Track){0};
                    if (!tk || !k.kind || !k.timescale) { r = rn; continue; }
                    uint64_t base = (uint64_t)(moof - p);
                    if (fl & 0x1) { base = be64(h); h += 8; }
                    if (fl & 0x2) h += 4;
                    uint32_t ddur = k.def_dur, dsize = k.def_size, dflags = k.def_flags;
                    if (fl & 0x8) { ddur = be32(h); h += 4; }
                    if (fl & 0x10) { dsize = be32(h); h += 4; }
                    if (fl & 0x20) { dflags = be32(h); h += 4; }
                    const uint8_t *de, *dt = child(rb, rn, "tfdt", &de);
                    uint64_t dts = dt ? (dt[0] == 1 ? be64(dt + 4) : be32(dt + 4)) : 0;
                    const uint8_t *u = rb, *ub, *un; char ut[5]; uint64_t pos = base;
                    while (box(u, rn, ut, &ub, &un)) {
                        if (!memcmp(ut, "trun", 4) && un - ub >= 8) {
                            int ver = ub[0]; uint32_t tf = be32(ub) & 0xffffff, cnt = be32(ub + 4); const uint8_t *s = ub + 8;
                            if (tf & 0x1) { pos = base + (int64_t)(int32_t)be32(s); s += 4; }
                            uint32_t first_flags = dflags; int has_first = 0;
                            if (tf & 0x4) { first_flags = be32(s); s += 4; has_first = 1; }
                            int per = ((tf & 0x100) ? 4 : 0) + ((tf & 0x200) ? 4 : 0) + ((tf & 0x400) ? 4 : 0) + ((tf & 0x800) ? 4 : 0);
                            if (cnt > 100000 || (uint64_t)(un - s) < (uint64_t)cnt * (uint64_t)per) break;
                            for (uint32_t i = 0; i < cnt; i++) {
                                uint32_t dur = ddur, size = dsize, sf = (i == 0 && has_first) ? first_flags : dflags; int64_t cto = 0;
                                if (tf & 0x100) { dur = be32(s); s += 4; }
                                if (tf & 0x200) { size = be32(s); s += 4; }
                                if (tf & 0x400) { sf = be32(s); s += 4; }
                                if (tf & 0x800) { cto = ver ? (int64_t)(int32_t)be32(s) : (int64_t)be32(s); s += 4; }
                                if (pos + size > n || size == 0 || size > (8u << 20)) { pos += size; dts += dur; continue; }
                                Smp *sm = (Smp *)malloc(sizeof *sm + size);
                                if (sm) {
                                    sm->t_us = (int64_t)((double)(dts + (k.kind == 1 ? cto : 0)) * 1e6 / k.timescale);
                                    sm->key = !(sf & 0x10000); sm->n = (int)size; memcpy(sm->d, p + pos, size);
                                    lock(); q_push(k.kind == 1 ? &g_vq : &g_aq, sm); unlock();
                                    queued++;
                                }
                                pos += size; dts += dur;
                            }
                        }
                        u = un;
                    }
                }
                r = rn;
            }
        }
        q = nx;
    }
    return queued;
}

/* ---- the reader */
static int fetch(const char *path, uint8_t **out, size_t *len, uint32_t most) {
    int st = net_web_fetch(path, out, len, most);
    if (st != 200) { free(*out); *out = NULL; *len = 0; }
    return st;
}
static void rel_path(char *out, size_t n, const char *dir, const char *uri) {      /* a playlist's URI -> a server path */
    if (uri[0] == '/') snprintf(out, n, "%s", uri);
    else snprintf(out, n, "%s%s", dir, uri);
}
static int uri_ok(const char *u) {
    if (!u[0] || strstr(u, "..") || strstr(u, "://")) return 0;
    for (const char *q = u; *q; q++) if (!((*q >= 'a' && *q <= 'z') || (*q >= 'A' && *q <= 'Z') || (*q >= '0' && *q <= '9') || strchr("/._-?=&", *q))) return 0;
    return 1;
}
static void set_state(int s, const char *msg) {
    lock(); if (g_st.state != s || (msg && strcmp(g_st.msg, msg))) { g_st.state = s; snprintf(g_st.msg, sizeof g_st.msg, "%s", msg ? msg : ""); } unlock();
}
/* one round of a playlist: read it again, its init piece when it changed, its new pieces */
static void pl_round(Pl *pl, const char *dir, uint64_t *bytes) {
    uint8_t *buf = NULL; size_t len = 0;
    int st = fetch(pl->media, &buf, &len, 1 << 20);
    if (st != 200) {
        pl->fails++;
        if (pl->fails == 1 || pl->fails % 20 == 0) tv_log("%s: %d", pl->media, st);
        pl->next = now_s() + (st == 404 ? 3.0 : 1.0);
        return;
    }
    pl->fails = 0;
    char *txt = (char *)realloc(buf, len + 1); if (!txt) { free(buf); return; } txt[len] = 0;
    long long seq0 = 0; int nseg = 0, gap_next = 0; static char segs[24][160]; static char gap[24];      /* (gap: an EXT-X-GAP piece, MediaMTX's gap.mp4 at a stream's start: not fetched) */
    {   char *ctx = NULL, *ln;
        for (ln = strtok_s(txt, "\r\n", &ctx); ln; ln = strtok_s(NULL, "\r\n", &ctx)) {
            if (!strncmp(ln, "#EXT-X-MEDIA-SEQUENCE:", 22)) seq0 = atoll(ln + 22);
            else if (!strncmp(ln, "#EXT-X-TARGETDURATION:", 22)) { pl->target = atof(ln + 22); if (pl->target < 0.2) pl->target = 0.2; if (pl->target > 10) pl->target = 10; }
            else if (!strncmp(ln, "#EXT-X-MAP:", 11)) {
                const char *u = strstr(ln, "URI=\""); if (u) { u += 5; const char *e = strchr(u, '"'); if (e && e - u < 200) { char m[200]; memcpy(m, u, (size_t)(e - u)); m[e - u] = 0; if (uri_ok(m)) rel_path(pl->map, sizeof pl->map, dir, m); } }
            } else if (!strncmp(ln, "#EXT-X-GAP", 10)) gap_next = 1;
            else if (ln[0] && ln[0] != '#') {
                if (nseg == 24) { memmove(segs, segs + 1, sizeof segs[0] * 23); memmove(gap, gap + 1, 23); nseg--; seq0++; }
                gap[nseg] = (char)(gap_next || strstr(ln, "gap.mp4") != NULL); gap_next = 0;
                snprintf(segs[nseg++], sizeof segs[0], "%s", ln);
            }
        }
    }
    free(txt);
    pl->next = now_s() + pl->target / 2;
    if (!nseg || !pl->map[0]) return;
    if (strcmp(pl->map, pl->have_map)) {          /* the init piece (again when it changes: a new stream) */
        st = fetch(pl->map, &buf, &len, 1 << 20);
        if (st != 200) { tv_log("%s: %d", pl->map, st); return; }
        int got = parse_init(pl, buf, len); free(buf);
        if (!got) { tv_log("%s: nothing this game plays in it", pl->map); pl->next = now_s() + 5.0; return; }
        snprintf(pl->have_map, sizeof pl->have_map, "%s", pl->map);
        lock(); if (got & 1) q_clear(&g_vq); if (got & 2) q_clear(&g_aq); unlock();
        pl->last_seq = -1;
    }
    long long newest = seq0 + nseg - 1;
    if (pl->last_seq < 0 || pl->last_seq < seq0 - 1 || pl->last_seq > newest) pl->last_seq = newest - 3 >= seq0 - 1 ? newest - 3 : seq0 - 1;      /* (start: the newest three, ~3 s held) */
    while (pl->last_seq < newest && !g_stop_flag) {
        long long q = pl->last_seq + 1; const char *u = segs[q - seq0];
        if (!uri_ok(u) || gap[q - seq0]) { pl->last_seq = q; continue; }
        char path[256]; rel_path(path, sizeof path, dir, u);
        st = fetch(path, &buf, &len, 16u << 20);
        if (st != 200) { tv_log("%s: %d", path, st); break; }
        int k = parse_piece(pl, buf, len); free(buf);
        *bytes += len; pl->last_seq = q;
        if (!k) tv_log("%s: no samples in it", path);
    }
}
static DWORD WINAPI reader(LPVOID arg) {
    (void)arg;
    char dir[64]; snprintf(dir, sizeof dir, "/hls/%s/", g_sid);
    static Pl pls[2]; int npl = 0; int fails = 0; uint64_t bytes = 0; double kb_t0 = now_s(), next_index = 0;
    while (!g_stop_flag) {
        if (GetTickCount64() - (ULONGLONG)g_want_at > 1500) { g_stop_flag = 1; tv_log("not looked at any more: stopped"); break; }
        if (!npl) {                                   /* index.m3u8: the stream's playlists (or the stream's own playlist) */
            if (now_s() < next_index) { Sleep(20); continue; }
            uint8_t *buf = NULL; size_t len = 0; char path[128]; snprintf(path, sizeof path, "%sindex.m3u8?cookieCheck=1", dir);      /* (MediaMTX 1.22 answers a bare index.m3u8 with a redirect to this, without the proxy's /hls/: asked for it at once) */
            int st = fetch(path, &buf, &len, 1 << 20);
            if (st != 200) {
                fails++;
                set_state(st == 404 ? TV_ENDED : TV_CONNECTING, st == 404 ? "The stream is not on right now" : "Connecting to the stream...");
                if (fails == 1 || fails % 20 == 0) tv_log("%s: %s (%d)", path, st == 404 ? "no stream there" : "no answer", st);
                next_index = now_s() + 3.0; continue;
            }
            fails = 0;
            char *txt = (char *)realloc(buf, len + 1); if (!txt) { free(buf); next_index = now_s() + 3.0; continue; } txt[len] = 0;
            memset(pls, 0, sizeof pls);
            if (strstr(txt, "#EXT-X-STREAM-INF")) {
                char *ctx = NULL, *ln, *vid = NULL, aud[200] = ""; int after = 0;
                for (ln = strtok_s(txt, "\r\n", &ctx); ln; ln = strtok_s(NULL, "\r\n", &ctx)) {
                    if (!strncmp(ln, "#EXT-X-MEDIA:", 13) && strstr(ln, "TYPE=AUDIO") && !aud[0]) {
                        const char *u = strstr(ln, "URI=\""); if (u) { u += 5; const char *e = strchr(u, '"'); if (e && e - u < 199) { memcpy(aud, u, (size_t)(e - u)); aud[e - u] = 0; } }
                    } else if (!strncmp(ln, "#EXT-X-STREAM-INF", 17)) after = 1;
                    else if (after && ln[0] && ln[0] != '#' && !vid) vid = ln;
                }
                if (vid && uri_ok(vid)) rel_path(pls[npl++].media, sizeof pls[0].media, dir, vid);
                if (aud[0] && uri_ok(aud)) rel_path(pls[npl++].media, sizeof pls[0].media, dir, aud);
            } else snprintf(pls[npl++].media, sizeof pls[0].media, "%s", path);
            free(txt);
            for (int i = 0; i < npl; i++) { pls[i].last_seq = -1; pls[i].target = 1.0; tv_log("following %s", pls[i].media); }
            if (!npl) { tv_log("index.m3u8 names no stream this game can read"); next_index = now_s() + 5.0; }
            continue;
        }
        double tn = now_s(); int did = 0;
        for (int i = 0; i < npl && !g_stop_flag; i++) if (tn >= pls[i].next) { pl_round(&pls[i], dir, &bytes); did = 1; }
        int gone = 0; for (int i = 0; i < npl; i++) if (pls[i].fails >= 3) gone = 1;
        if (gone) { npl = 0; next_index = now_s() + 2.0; set_state(TV_ENDED, "The stream ended"); tv_log("the stream's playlists stopped answering: reading index.m3u8 again"); continue; }
        if (!did) Sleep(10);
        tn = now_s();
        if (tn - kb_t0 >= 5.0) { lock(); g_st.kbps = (float)(bytes * 8.0 / 1000.0 / (tn - kb_t0)); unlock(); bytes = 0; kb_t0 = tn; }
    }
    return 0;
}

/* ---- the player */
static void ring_put(const int16_t *pcm, int frames, float vol) {
    LONG w = g_rw;
    if (TV_RING - (w - g_rr) < frames) return;       /* (full: the mixer is not running) */
    for (int i = 0; i < frames; i++) {
        long k = (w + i) & (TV_RING - 1);
        g_ring[k * 2] = (int16_t)(pcm[i * 2] * vol); g_ring[k * 2 + 1] = (int16_t)(pcm[i * 2 + 1] * vol);
    }
    InterlockedExchange(&g_rw, w + frames);
}
static DWORD WINAPI player(LPVOID arg) {
    (void)arg;
#ifdef TV_DECODE
    TvDec *vd = NULL, *ad = NULL; LONG gen = 0; uint8_t *rgba = NULL; int ow = 0, oh = 0;
    int playing = 0; double wall0 = 0; int64_t t0 = 0; int shown = 0, underruns = 0; double fps_t0 = now_s();
    int light = (int)g_light; double handed_at = 0;           /* (2026-12-15) light mode: a picture at most every 66 ms */
    double pf_st[2] = {0, 0}; perf_proc(pf_st, &(double){0}, &(double){0});
    double pf_t0 = now_s(), pf_dec = 0, pf_dec_max = 0, pf_full = 0; int pf_ndec = 0, pf_nfull = 0, pf_shown = 0;      /* the perfroom line */
    static int16_t pcm[2 * 8192];
    while (!g_stop_flag) {
        if (g_init_gen != gen) {                      /* new tracks: new decoders */
            gen = g_init_gen;
            tvd_close(vd); tvd_close(ad); vd = ad = NULL;
            lock(); uint8_t avcc[512], opus[64]; int an = g_avcc_n, on = g_opus_n; memcpy(avcc, g_avcc, (size_t)an); memcpy(opus, g_opus, (size_t)on); unlock();
            if (an) vd = tvd_open_video(avcc, an);
            if (on) ad = tvd_open_audio(opus, on, TV_RATE);
            tv_log("decoders: picture %s, sound %s", vd ? "ready" : an ? "FAILED" : "none", ad ? "ready" : on ? "FAILED" : "none");
            playing = 0;
        }
        if (!vd) { Sleep(20); continue; }
        lock();
        int64_t first = g_vq.head ? g_vq.head->t_us : 0, last = g_vq.last_us; int have = g_vq.count;
        unlock();
        double ahead = have ? (last - (playing ? t0 + (int64_t)((now_s() - wall0) * 1e6) : first)) / 1e6 : 0;
        lock(); g_st.buffered_s = (float)(ahead > 0 ? ahead : 0); unlock();
        if (!playing) {
            if (have && (last - first) / 1e6 >= TV_START_S) {
                lock();                               /* (start at a key picture: the ones before it cannot be shown) */
                Smp *s; while ((s = g_vq.head) != NULL && !s->key && s->next) { q_pop(&g_vq); free(s); }
                first = g_vq.head ? g_vq.head->t_us : first;
                while ((s = g_aq.head) != NULL && s->t_us < first) { q_pop(&g_aq); free(s); }
                unlock();
                playing = 1; wall0 = now_s(); t0 = first;
                set_state(TV_PLAYING, "");
                tv_log("playing (%.1f s held)", (last - first) / 1e6);
            } else { if (g_st.state == TV_PLAYING || g_st.state == TV_CONNECTING) set_state(TV_BUFFERING, "Loading the stream..."); Sleep(10); continue; }
        }
        if (ahead > TV_AHEAD_MOST_S) {                /* (a long stall here: drop to the newest key picture) */
            lock(); Smp *s, *k = NULL; for (s = g_vq.head; s; s = s->next) if (s->key) k = s;
            while ((s = g_vq.head) != NULL && s != k) { q_pop(&g_vq); free(s); }
            if (g_vq.head) { t0 = g_vq.head->t_us; wall0 = now_s(); }
            while ((s = g_aq.head) != NULL && s->t_us < t0) { q_pop(&g_aq); free(s); }
            unlock();
            tv_log("%.1f s behind: jumped to the newest picture", ahead);
        }
        int64_t clock = t0 + (int64_t)((now_s() - wall0) * 1e6);
        /* the sound due (a little ahead: the mixer's own ~60 ms) */
        for (;;) {
            lock(); Smp *s = g_aq.head && g_aq.head->t_us <= clock + 60000 ? q_pop(&g_aq) : NULL; unlock();
            if (!s) break;
            if (ad) { int k = tvd_audio(ad, s->d, s->n, pcm, 8192); if (k > 0) ring_put(pcm, k, g_vol_milli / 1000.0f); }
            free(s);
        }
        /* the pictures due: all decoded, the last one scaled */
        Smp *due[64]; int nd = 0;
        lock(); while (nd < 64 && g_vq.head && g_vq.head->t_us <= clock) due[nd++] = q_pop(&g_vq); int left = g_vq.count; unlock();
        if (!nd && !left) {                           /* (nothing more: the clock waits for the stream) */
            playing = 0; underruns++;
            if (underruns == 1 || underruns % 10 == 0) tv_log("buffering (%d times so far)", underruns);
            continue;
        }
        if (light != (int)g_light) { light = (int)g_light; ow = 0; tv_log("light mode %s", light ? "on: 640x360 at 15 fps" : "off"); }
        for (int i = 0; i < nd; i++) {
            int w = 0, h = 0; tvd_video_size(vd, &w, &h);
            if (w > 0 && h > 0 && (!rgba || ow == 0)) {
                double sc = 1.0; if (w > TV_MAX_W) sc = (double)TV_MAX_W / w; if (h * sc > TV_MAX_H) sc = (double)TV_MAX_H / h;
                ow = ((int)(w * sc)) & ~1; oh = ((int)(h * sc)) & ~1;
                free(rgba); rgba = (uint8_t *)malloc((size_t)ow * oh * 4);
                lock(); g_st.src_w = w; g_st.src_h = h; unlock();
                tv_log("picture %dx%d, shown at %dx%d", w, h, ow, oh);
            }
            int last_one = i == nd - 1;
            if (last_one && light && now_s() - handed_at < 0.066) last_one = 0;      /* (light: this one decoded, not scaled nor shown) */
            double d0 = now_s();
            int got = tvd_video(vd, due[i]->d, due[i]->n, last_one && rgba ? rgba : NULL, ow, oh);
            double dt = (now_s() - d0) * 1000.0;
            if (last_one && rgba) { pf_full += dt; pf_nfull++; } else { pf_dec += dt; pf_ndec++; }
            if (dt > pf_dec_max) pf_dec_max = dt;
            if (got > 0 && last_one && rgba) {
                int w2 = 0, h2 = 0; tvd_video_size(vd, &w2, &h2);
                if (w2 != g_st.src_w || h2 != g_st.src_h) ow = 0;          /* (the size changed: made again at the next picture) */
                lock();
                if (!g_vid || g_vw != ow || g_vh != oh) { free(g_vid); g_vid = (uint8_t *)malloc((size_t)ow * oh * 4); g_vw = ow; g_vh = oh; }
                if (g_vid) { memcpy(g_vid, rgba, (size_t)ow * oh * 4); g_vgen++; g_st.w = ow; g_st.h = oh; }
                unlock();
                shown++; pf_shown++; handed_at = now_s();
            }
            free(due[i]);
        }
        double tn = now_s();
        if (tn - fps_t0 >= 2.0) { lock(); g_st.fps = (float)(shown / (tn - fps_t0)); unlock(); shown = 0; fps_t0 = tn; }
        if (tn - pf_t0 >= 10.0) {                     /* (2026-12-15) what the giant screen costs this PC: grep ^perfroom */
            double cpu, ws; perf_proc(pf_st, &cpu, &ws);
            printf("perfroom: tv: %s %dx%d: decode only %.1f ms avg (%d), decode+scale %.1f ms avg (%d), slowest %.1f ms, %.1f pictures/s shown, %.1f s queued, game CPU %.0f%%, RAM %.0f MB\n",
                   light ? "light" : "full", ow, oh, pf_ndec ? pf_dec / pf_ndec : 0.0, pf_ndec, pf_nfull ? pf_full / pf_nfull : 0.0, pf_nfull, pf_dec_max,
                   pf_shown / (tn - pf_t0), ahead > 0 ? ahead : 0.0, cpu, ws);
            fflush(stdout);
            pf_t0 = tn; pf_dec = pf_dec_max = pf_full = 0; pf_ndec = pf_nfull = pf_shown = 0;
        }
        Sleep(nd ? 1 : 4);
    }
    tvd_close(vd); tvd_close(ad); free(rgba);
#else
    set_state(TV_NO_DECODER, "This game was built without FFmpeg: no stream");
#endif
    return 0;
}

/* ---- the menu's side */
static void stop_threads(void) {
    if (!g_running) return;
    g_stop_flag = 1;
    if (g_rd_thread) { WaitForSingleObject(g_rd_thread, 10000); CloseHandle(g_rd_thread); g_rd_thread = NULL; }
    if (g_pl_thread) { WaitForSingleObject(g_pl_thread, 10000); CloseHandle(g_pl_thread); g_pl_thread = NULL; }
    lock(); q_clear(&g_vq); q_clear(&g_aq); free(g_vid); g_vid = NULL; g_vw = g_vh = 0; g_st.state = TV_OFF; g_st.w = g_st.h = 0; unlock();
    InterlockedExchange(&g_rr, g_rw);
    InterlockedExchange(&g_running, 0);
}
void tv_stop(const char *why) {
    if (!g_running) return;
    tv_log("stopped: %s", why ? why : "");
    stop_threads();
}
static int decoder_ok(void) {
#ifndef TV_DECODE
    return 0;
#elif defined(_WIN32)
    return ffmf_available();
#else
    return 1;
#endif
}
void tv_want(const char *sid, float volume, float duck) {
    if (volume < 0) volume = 0; if (volume > 1) volume = 1; if (duck < 0) duck = 0; if (duck > 1) duck = 1;
    InterlockedExchange(&g_vol_milli, (LONG)(volume * 1000)); InterlockedExchange(&g_duck_milli, (LONG)(duck * 1000));
    if (!sid || !sid[0]) { if (g_running) tv_stop("nothing on the giant screen"); return; }
    InterlockedExchange64(&g_want_at, (LONG64)GetTickCount64());
    if (g_running && (g_stop_flag || strcmp(sid, g_sid))) stop_threads();      /* (another stream, or the threads gave up) */
    if (g_running) return;
    static ULONGLONG no_dec_said;
    if (!decoder_ok()) {
        lock(); g_st.state = TV_NO_DECODER; snprintf(g_st.msg, sizeof g_st.msg, "No FFmpeg in this game's folder: the stream cannot play"); unlock();
        if (!no_dec_said || GetTickCount64() - no_dec_said > 60000) { no_dec_said = GetTickCount64(); tv_log("no FFmpeg (the movies' DLLs): the giant screen cannot play"); }
        return;
    }
    snprintf(g_sid, sizeof g_sid, "%s", sid);
    lock(); memset(&g_st, 0, sizeof g_st); g_st.state = TV_CONNECTING; snprintf(g_st.sid, sizeof g_st.sid, "%s", sid); snprintf(g_st.msg, sizeof g_st.msg, "Connecting to the stream..."); unlock();
    InterlockedExchange(&g_init_gen, 0); lock(); g_avcc_n = g_opus_n = 0; unlock();
    g_stop_flag = 0; InterlockedExchange(&g_running, 1);
    tv_log("starting the stream %s", sid);
    g_rd_thread = CreateThread(NULL, 0, reader, NULL, 0, NULL);
    g_pl_thread = CreateThread(NULL, 0, player, NULL, 0, NULL);
    if (!g_rd_thread || !g_pl_thread) tv_stop("no thread");
}
int tv_running(void) { return g_running && !g_stop_flag; }
void tv_status(TvStatus *o) { lock(); *o = g_st; unlock(); }
int tv_frame(unsigned char **rgba, int *w, int *h, unsigned *gen) {
    int got = 0;
    if (!g_running) return 0;
    lock();
    if (g_vid && g_vgen != *gen) {
        size_t n = (size_t)g_vw * g_vh * 4;
        *rgba = (unsigned char *)malloc(n);
        if (*rgba) { memcpy(*rgba, g_vid, n); *w = g_vw; *h = g_vh; *gen = g_vgen; got = 1; }
    }
    unlock();
    return got;
}
void tv_mix(int16_t *out, int frames, int rate) {
    if (!g_running || rate <= 0) return;
    static double pos;
    LONG w = g_rw, r = g_rr;
    double have = (double)(w - r), target = TV_RATE * 0.08;
    double base = (double)TV_RATE / rate, step = base * (1.0 + (have - target) / (TV_RATE * 2.0));
    if (step < 0.9 * base) step = 0.9 * base; if (step > 1.1 * base) step = 1.1 * base;
    float duck = g_duck_milli / 1000.0f;
    for (int i = 0; i < frames; i++) {
        int32_t l = (int32_t)(out[i * 2] * duck), rr = (int32_t)(out[i * 2 + 1] * duck);
        long k = (long)pos;
        if (r + k + 1 < w) {
            double f = pos - k; long a = (r + k) & (TV_RING - 1), b = (r + k + 1) & (TV_RING - 1);
            l += (int32_t)(g_ring[a * 2] * (1 - f) + g_ring[b * 2] * f);
            rr += (int32_t)(g_ring[a * 2 + 1] * (1 - f) + g_ring[b * 2 + 1] * f);
            pos += step;
        }
        out[i * 2] = (int16_t)(l > 32767 ? 32767 : l < -32768 ? -32768 : l);
        out[i * 2 + 1] = (int16_t)(rr > 32767 ? 32767 : rr < -32768 ? -32768 : rr);
    }
    long used = (long)pos; pos -= used;
    InterlockedExchange(&g_rr, r + used);
}
