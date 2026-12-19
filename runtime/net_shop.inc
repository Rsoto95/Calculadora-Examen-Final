/* ---------------------------------------------------------------- (2026-12-10, lobby 3.5) SotoCoins: the shop, the locker, the skins
 * Included by net_relay.c (its socket, sha256, say, menu_popup). Plan: ~/.claude/plans/estaba-pensando-en-que-vast-flute.md.
 * SHOP 52 = cookie u64 + seq u16 + op u8 + argument u32 + text (NUL-ended): op 0 look, 1 buy <item>, 2 equip <item> on
 * <fighter> (0: normal colours), 3 report <item> (did not load), 4 want <item> (the server lacks its file). A request (a new
 * seq) goes every 400 ms until a SHOP_STATE 53 acknowledges its seq. SHOP_STATE = seq u16, part u8, parts u8, version u32,
 * text lines (tools/net/shop.py lines / rival_lines): bal, wk, it, inv, eq, msg, rv (the rival's skins on), up (the server
 * lacks a skin of mine: this game sends it), off.
 * Skin files (tools/net/shop.py pack_files) come over https from the lobby's web port (/shop/item/<id>.skn, the picture
 * /shop/thumb/<id>.jpg) into <exe folder>\skins\<id>\ (its .sha: the package's sha256, checked against the catalog's), and
 * never go away. A skin only changes what is drawn (loose_files.c refuses one that is not whole): each game shows the skins
 * it has (its own, the rival's once here), the fight is the same either way. */
#define T_SHOP 52
#define T_SHOP_STATE 53
#define SH_PART_MOST 160                                /* (2026-12-15: 3 skins of every fighter = ~273 lines, ~48 parts: 32 parts
                                                         * was too few and the whole state was thrown away, "no carga la tienda") */
static SRWLOCK g_sh_lock = SRWLOCK_INIT;
static NetShop g_sh;                                    /* (g_sh_lock) */
static NetShopNote g_sh_notes[8]; static int g_sh_nnotes;     /* (g_sh_lock) the lobby's "ivt" news not shown yet */
/* (2026-12-10, owner: "Kaine me ayuda a stremear ... deberia de tener acceso a stremear") the lobby's "cap 1" line: this
 * account may stream (shop.py streamers.txt, kept by the owner on the server); display.c's capture guard lets capture through */
static NetDaily g_dly; static uint64_t g_dly_at;        /* (g_sh_lock) (2026-12-14) the daily, and when the lobby said it */
int net_daily_get(NetDaily *o) {
    AcquireSRWLockShared(&g_sh_lock);
    *o = g_dly; uint64_t at = g_dly_at; o->balance = g_sh.balance;
    ReleaseSRWLockShared(&g_sh_lock);
    if (!o->known || !g_joined) { o->known = 0; return 0; }
    uint64_t t = ms_now();
    if (t - at > 180000) { o->known = 0; return 0; }    /* (three minutes without the lobby's word: not shown) */
    o->left_s -= (int)((t - at) / 1000); if (o->left_s < 0) o->left_s = 0;
    return 1;
}
static volatile LONG g_capture_ok;
int net_capture_ok(void) { return (int)g_capture_ok; }
int net_shop_notes(NetShopNote *out, int max) {
    AcquireSRWLockExclusive(&g_sh_lock);
    int n = g_sh_nnotes < max ? g_sh_nnotes : max;
    memcpy(out, g_sh_notes, sizeof *out * (size_t)n);
    memmove(g_sh_notes, g_sh_notes + n, sizeof *out * (size_t)(g_sh_nnotes - n)); g_sh_nnotes -= n;
    ReleaseSRWLockExclusive(&g_sh_lock);
    return n;
}
static volatile LONG64 g_sh_watch;                      /* when the Shop / Locker screen last asked */
static uint16_t g_sh_seq; static int g_sh_req_op, g_sh_pending; static uint32_t g_sh_req_arg; static char g_sh_req_txt[40];      /* (g_sh_lock) */
static uint64_t g_sh_tx;
static uint32_t g_sh_asm_ver; static int g_sh_asm_n; static uint8_t g_sh_asm_got[SH_PART_MOST]; static int g_sh_asm_have; static uint16_t g_sh_asm_seq;
static uint8_t g_sh_asm[SH_PART_MOST][1200]; static int g_sh_asm_len[SH_PART_MOST];

/* ---- the web base of the lobby: SSBU_SHOP_URL (a test's lobby), the project's server over https, another one's :8080 */
static void sk_web(char *scheme_host, int n, int *port, int *secure) {
    const char *e = getenv("SSBU_SHOP_URL");
    char h[256]; *secure = 0; *port = 8080;
    if (e && *e) {
        const char *p = e; if (!strncmp(p, "https://", 8)) { *secure = 1; *port = 443; p += 8; } else if (!strncmp(p, "http://", 7)) { *port = 80; p += 7; }
        snprintf(h, sizeof h, "%s", p); char *sl = strchr(h, '/'); if (sl) *sl = 0;
        char *c = strrchr(h, ':'); if (c) { *port = atoi(c + 1); *c = 0; }
        snprintf(scheme_host, (size_t)n, "%s", h); return;
    }
    snprintf(h, sizeof h, "%s", g_server); char *c = strrchr(h, ':'); if (c) *c = 0;
    if (!strcmp(h, "160.34.219.118") || !strcmp(h, "160-34-219-118.sslip.io")) { snprintf(scheme_host, (size_t)n, "160-34-219-118.sslip.io"); *port = 8443; *secure = 1; }
    else snprintf(scheme_host, (size_t)n, "%s", h);
}
static void sk_root(char *out, int n) {                 /* <exe folder>\skins */
    char p[MAX_PATH + 16]; DWORD k = GetModuleFileNameA(NULL, p, MAX_PATH);
    while (k && p[k - 1] != '\\' && p[k - 1] != '/') k--;
    p[k] = 0; snprintf(out, (size_t)n, "%sskins", p);
#ifndef _WIN32
    /* (2026-12-10, Kainé's Linux log: every skin "download failed") the shim's GetModuleFileNameA gives '\\' separators, which
     * plat_fopen turns back but mkdir() and curl's -o do not: the file landed in a folder literally named "\\home\\...\\skins" */
    for (char *q = out; *q; q++) if (*q == '\\') *q = '/';
#endif
}
#ifdef _WIN32
#include <direct.h>
#define sk_mkdir(p) _mkdir(p)
#else
#include <sys/stat.h>
#define sk_mkdir(p) mkdir(p, 0755)
#endif
static int sk_have(uint32_t id, const char *sha) {      /* the skin's folder is complete (and of that package, when sha is given) */
    char r[MAX_PATH], p[MAX_PATH + 64], got[80] = ""; sk_root(r, sizeof r);
    snprintf(p, sizeof p, "%s/%u/.sha", r, id);
    FILE *f = fopen(p, "rb"); if (!f) return 0;
    size_t n = fread(got, 1, 64, f); fclose(f); got[n] = 0;
    return n == 64 && (!sha || !sha[0] || !strcmp(got, sha));
}

/* ---- http: a GET into a file (with its bytes counted as they come), a POST of a file. Windows: WinHTTP; else curl */
#ifdef _WIN32
typedef void *(WINAPI *ShOpen)(const wchar_t *, DWORD, const wchar_t *, const wchar_t *, DWORD);
typedef void *(WINAPI *ShConnect)(void *, const wchar_t *, WORD, DWORD);
typedef void *(WINAPI *ShOpenRequest)(void *, const wchar_t *, const wchar_t *, const wchar_t *, const wchar_t *, const wchar_t **, DWORD);
typedef BOOL (WINAPI *ShSend)(void *, const wchar_t *, DWORD, void *, DWORD, DWORD, DWORD_PTR);
typedef BOOL (WINAPI *ShReceive)(void *, void *);
typedef BOOL (WINAPI *ShRead)(void *, void *, DWORD, DWORD *);
typedef BOOL (WINAPI *ShQuery)(void *, DWORD, const wchar_t *, void *, DWORD *, DWORD *);
typedef BOOL (WINAPI *ShClose)(void *);
typedef BOOL (WINAPI *ShTimeouts)(void *, int, int, int, int);
static int sk_http(const char *method, const char *path, const char *in_file, const char *out_file, volatile LONG *count, uint32_t most) {
    static HMODULE w; if (!w) w = LoadLibraryA("winhttp.dll");
    if (!w) return -1;
    ShOpen o_ = (ShOpen)GetProcAddress(w, "WinHttpOpen"); ShConnect c_ = (ShConnect)GetProcAddress(w, "WinHttpConnect");
    ShOpenRequest q_ = (ShOpenRequest)GetProcAddress(w, "WinHttpOpenRequest"); ShSend s_ = (ShSend)GetProcAddress(w, "WinHttpSendRequest");
    ShReceive r_ = (ShReceive)GetProcAddress(w, "WinHttpReceiveResponse"); ShRead d_ = (ShRead)GetProcAddress(w, "WinHttpReadData");
    ShQuery h_ = (ShQuery)GetProcAddress(w, "WinHttpQueryHeaders"); ShClose x_ = (ShClose)GetProcAddress(w, "WinHttpCloseHandle");
    ShTimeouts t_ = (ShTimeouts)GetProcAddress(w, "WinHttpSetTimeouts");
    if (!(o_ && c_ && q_ && s_ && r_ && d_ && h_ && x_)) return -1;
    char host[256]; int port, secure; sk_web(host, sizeof host, &port, &secure);
    wchar_t wh[256], wp[512], wm[8]; mbstowcs(wh, host, 255); wh[255] = 0; mbstowcs(wp, path, 511); wp[511] = 0; mbstowcs(wm, method, 7); wm[7] = 0;
    uint8_t *body = NULL; DWORD blen = 0;
    if (in_file) {
        FILE *f = fopen(in_file, "rb"); if (!f) return -1;
        fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET);
        if (l <= 0 || l > (80l << 20) || !(body = (uint8_t *)malloc((size_t)l))) { fclose(f); return -1; }
        blen = (DWORD)fread(body, 1, (size_t)l, f); fclose(f);
    }
    int status = -1;
    void *s = o_(L"ssbu-shop", 0, NULL, NULL, 0);
    if (s && t_) t_(s, 15000, 15000, 30000, 60000);
    void *c = s ? c_(s, wh, (WORD)port, 0) : NULL;
    void *r = c ? q_(c, wm, wp, NULL, NULL, NULL, secure ? 0x00800000 : 0) : NULL;
    if (r && s_(r, in_file ? L"Content-Type: application/octet-stream\r\n" : NULL, in_file ? (DWORD)-1 : 0, body, blen, blen, 0) && r_(r, NULL)) {
        DWORD code = 0, sz = sizeof code;
        if (h_(r, 19 /* WINHTTP_QUERY_STATUS_CODE */ | 0x20000000 /* WINHTTP_QUERY_FLAG_NUMBER */, NULL, &code, &sz, NULL)) status = (int)code;
        if (status == 200 && out_file) {
            FILE *f = fopen(out_file, "wb"); uint8_t buf[65536]; DWORD got = 0; uint64_t all = 0;
            if (!f) status = -1;
            while (f && d_(r, buf, sizeof buf, &got) && got) {
                all += got; if (most && all > most) { status = -2; break; }
                fwrite(buf, 1, got, f); if (count) InterlockedExchange(count, (LONG)all);
            }
            if (f) fclose(f);
        }
    }
    if (r) x_(r);
    if (c) x_(c);
    if (s) x_(s);
    free(body);
    return status;
}
#else
static int sk_http(const char *method, const char *path, const char *in_file, const char *out_file, volatile LONG *count, uint32_t most) {
    (void)count;
    char host[256], cmd[2048]; int port, secure; sk_web(host, sizeof host, &port, &secure);
    for (const char *q = host; *q; q++) if (!isalnum((unsigned char)*q) && !strchr(".-", *q)) return -1;      /* (a shell line: only a plain host name) */
    for (const char *q = path; *q; q++) if (!isalnum((unsigned char)*q) && !strchr("/._-", *q)) return -1;
    if ((in_file && strchr(in_file, '\'')) || (out_file && strchr(out_file, '\''))) return -1;
    /* (2026-12-10) the real HTTP status (curl -w), not only "worked or not": a 404 asks the server for the skin, as on Windows */
    snprintf(cmd, sizeof cmd, "curl -s --max-time 300 --max-filesize %u -X %s %s%s%s%s -o '%s' -w '%%{http_code}' '%s://%s:%d%s' 2>/dev/null", most ? most : 100000000u, method,
             in_file ? "--data-binary @'" : "", in_file ? in_file : "", in_file ? "'" : "", in_file ? " -H 'Content-Type: application/octet-stream'" : "",
             out_file ? out_file : "/dev/null", secure ? "https" : "http", host, port, path);
    FILE *pp = popen(cmd, "r");
    if (!pp) return -1;
    char got[16] = ""; size_t k = fread(got, 1, sizeof got - 1, pp); got[k] = 0;
    int rc = pclose(pp), status = atoi(got);
    if (rc != 0 && status == 200) status = -1;          /* (cut short: too big, or the time ran out) */
    if (status <= 0) status = -1;
    if (status != 200 && out_file) remove(out_file);    /* (never keep an error page as a skin) */
    return status;
}
#endif
static int sk_sha_file(const char *path, char hex[65]) {
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    Sha256 s; sha256_init(&s); uint8_t buf[65536], d[32]; size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) sha256_add(&s, buf, n);
    fclose(f); sha256_end(&s, d);
    for (int i = 0; i < 32; i++) snprintf(hex + 2 * i, 3, "%02x", d[i]);
    return 1;
}
static int sk_path_ok(const char *p) {                  /* a package's path: plain, relative, nothing above its folder */
    if (!p[0] || p[0] == '/' || strstr(p, "..") || strchr(p, ':') || strchr(p, '\\')) return 0;
    for (const char *q = p; *q; q++) if (!isalnum((unsigned char)*q) && !strchr("/._-", *q)) return 0;
    return 1;
}
static int sk_unpack(const char *skn, const char *dir) {      /* LSKN package -> the folder's files; 0 = not a whole package */
    FILE *f = fopen(skn, "rb"); if (!f) return 0;
    uint8_t h[12]; int ok = fread(h, 1, 12, f) == 12 && !memcmp(h, "LSKN", 4);
    uint32_t n = ok ? (uint32_t)h[8] | (uint32_t)h[9] << 8 | (uint32_t)h[10] << 16 | (uint32_t)h[11] << 24 : 0;
    if (n > 4096) ok = 0;
    sk_mkdir(dir);
    for (uint32_t i = 0; ok && i < n; i++) {
        uint8_t l2[2], l4[4]; char rel[512], out[MAX_PATH * 2];
        if (fread(l2, 1, 2, f) != 2) { ok = 0; break; }
        int pl = l2[0] | l2[1] << 8; if (pl <= 0 || pl >= (int)sizeof rel || fread(rel, 1, (size_t)pl, f) != (size_t)pl) { ok = 0; break; }
        rel[pl] = 0;
        if (fread(l4, 1, 4, f) != 4) { ok = 0; break; }
        uint32_t sz = (uint32_t)l4[0] | (uint32_t)l4[1] << 8 | (uint32_t)l4[2] << 16 | (uint32_t)l4[3] << 24;
        if (!sk_path_ok(rel) || sz > (64u << 20)) { ok = 0; break; }
        snprintf(out, sizeof out, "%s/%s", dir, rel);
        for (char *q = out + strlen(dir) + 1; *q; q++) if (*q == '/') { *q = 0; sk_mkdir(out); *q = '/'; }      /* (its folders) */
        FILE *g = fopen(out, "wb"); if (!g) { ok = 0; break; }
        uint8_t buf[65536];
        while (sz && ok) { size_t k = sz > sizeof buf ? sizeof buf : sz; if (fread(buf, 1, k, f) != k || fwrite(buf, 1, k, g) != k) ok = 0; sz -= (uint32_t)k; }
        fclose(g);
    }
    fclose(f);
    return ok;
}
static void sk_rmtree(const char *dir) {                /* (a half-unpacked folder of ours) */
    char pat[MAX_PATH * 2]; WIN32_FIND_DATAA fd; snprintf(pat, sizeof pat, "%s/*", dir);
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do { if (!strcmp(fd.cFileName, ".") || !strcmp(fd.cFileName, "..")) continue;
             char p[MAX_PATH * 2]; snprintf(p, sizeof p, "%s/%s", dir, fd.cFileName);
             if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) sk_rmtree(p); else remove(p);
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
#ifdef _WIN32
    _rmdir(dir);
#else
    rmdir(dir);
#endif
}

/* ---- the jobs: one worker thread; a skin's state for the screens */
#define SK_JOBS 48
enum { SK_GET = 1, SK_UP, SK_THUMB };
typedef struct { int kind; uint32_t id, size; char sha[65]; } SkJob;
typedef struct { uint32_t id; volatile LONG state, bytes; uint32_t size; } SkState;      /* state: 1 coming, 2 here, -1 failed */
static SkJob g_sk_q[SK_JOBS]; static int g_sk_qn;     /* (g_sk_lock) */
static SkState g_sk_st[SK_JOBS * 2]; static int g_sk_stn;
static SRWLOCK g_sk_lock = SRWLOCK_INIT;
static HANDLE g_sk_wake; static volatile LONG g_sk_started;
static uint32_t g_sk_up_done[32]; static int g_sk_up_n;      /* (worker) items sent this session */
static uint32_t g_sk_thumb_asked[256]; static int g_sk_thumb_n;
static SkState *sk_state(uint32_t id, int make) {      /* (g_sk_lock held) */
    for (int i = 0; i < g_sk_stn; i++) if (g_sk_st[i].id == id) return &g_sk_st[i];
    if (!make) return NULL;
    if (g_sk_stn >= (int)(sizeof g_sk_st / sizeof g_sk_st[0])) g_sk_stn = 0;      /* (a long session: the oldest entries reused) */
    SkState *s = &g_sk_st[g_sk_stn++]; memset((void *)s, 0, sizeof *s); s->id = id; return s;
}
static void sk_get(const SkJob *j) {
    char r[MAX_PATH], part[MAX_PATH + 64], dir[MAX_PATH + 64], tmp[MAX_PATH + 64], path[64], got[65];
    sk_root(r, sizeof r); sk_mkdir(r);
    AcquireSRWLockExclusive(&g_sk_lock); SkState *st = sk_state(j->id, 1); st->state = 1; st->bytes = 0; st->size = j->size; ReleaseSRWLockExclusive(&g_sk_lock);
    snprintf(part, sizeof part, "%s/%u.skn.part", r, j->id); snprintf(dir, sizeof dir, "%s/%u", r, j->id); snprintf(tmp, sizeof tmp, "%s/%u.tmp", r, j->id);
    snprintf(path, sizeof path, "/shop/item/%u.skn", j->id);
    int code = -1, ok = 0;
    for (int tries = 0; tries < 3 && !ok; tries++) {
        code = sk_http("GET", path, NULL, part, &st->bytes, j->size + 1024);
        ok = code == 200 && sk_sha_file(part, got) && !strcmp(got, j->sha);
        if (code == 404) break;                         /* (the server does not have it yet: asked for below) */
        if (!ok) Sleep(2000);
    }
    if (ok) {
        sk_rmtree(tmp); sk_rmtree(dir);
        ok = sk_unpack(part, tmp) && rename(tmp, dir) == 0;
        if (ok) { char sp[MAX_PATH + 80]; snprintf(sp, sizeof sp, "%s/.sha", dir); FILE *f = fopen(sp, "wb"); if (f) { fwrite(j->sha, 1, 64, f); fclose(f); } else ok = 0; }
        if (!ok) sk_rmtree(tmp);
        else { char kp[MAX_PATH + 80]; snprintf(kp, sizeof kp, "%s/.skn", dir); if (rename(part, kp) != 0) remove(part); }      /* (kept: sent to the server for a rival when it lacks it) */
    }
    remove(part);
    say("shop: skin %u: %s", j->id, ok ? "downloaded" : code == 404 ? "the server does not have it yet (asked for)" : "download failed (normal colours; tried again later)");
    if (code == 404) { AcquireSRWLockExclusive(&g_sh_lock); g_sh_req_op = NET_SH_WANT; g_sh_req_arg = j->id; g_sh_req_txt[0] = 0; g_sh_seq = (uint16_t)(g_sh_seq + 1 ? g_sh_seq + 1 : 1); g_sh_pending = 1; ReleaseSRWLockExclusive(&g_sh_lock); }
    AcquireSRWLockExclusive(&g_sk_lock); st->state = ok ? 2 : -1; ReleaseSRWLockExclusive(&g_sk_lock);
}
static void sk_up(const SkJob *j) {                     /* the server lacks a skin of mine: its package made again from the folder */
    for (int i = 0; i < g_sk_up_n; i++) if (g_sk_up_done[i] == j->id) return;
    if (g_sk_up_n < 32) g_sk_up_done[g_sk_up_n++] = j->id;
    char r[MAX_PATH], path[64], keep[MAX_PATH + 64];
    sk_root(r, sizeof r);
    if (!sk_have(j->id, NULL)) return;
    snprintf(keep, sizeof keep, "%s/%u/.skn", r, j->id);      /* (the package, kept at download: sk_get) */
    snprintf(path, sizeof path, "/api/shop/up/%u", j->id);
    int code = sk_http("POST", path, keep, NULL, NULL, 0);
    say("shop: skin %u sent to the server for the rival: %s", j->id, code == 200 ? "kept" : "refused or not reached");
}
static void sk_thumb(const SkJob *j) {
    char r[MAX_PATH], d[MAX_PATH + 16], p[MAX_PATH + 64], tp[MAX_PATH + 64], path[64];
    sk_root(r, sizeof r); sk_mkdir(r); snprintf(d, sizeof d, "%s/thumbs", r); sk_mkdir(d);
    snprintf(p, sizeof p, "%s/%u.jpg", d, j->id); snprintf(tp, sizeof tp, "%s/%u.jpg.part", d, j->id);
    snprintf(path, sizeof path, "/shop/thumb/%u.jpg", j->id);
    if (sk_http("GET", path, NULL, tp, NULL, 1u << 20) == 200) { remove(p); rename(tp, p); } else remove(tp);
}
static DWORD WINAPI sk_thread(void *arg) {
    (void)arg;
    for (;;) {
        WaitForSingleObject(g_sk_wake, 5000);
        for (;;) {
            SkJob j; int have = 0;
            AcquireSRWLockExclusive(&g_sk_lock);
            if (g_sk_qn) { j = g_sk_q[0]; memmove(g_sk_q, g_sk_q + 1, sizeof g_sk_q[0] * (size_t)(--g_sk_qn)); have = 1; }
            ReleaseSRWLockExclusive(&g_sk_lock);
            if (!have) break;
            if (j.kind == SK_GET) sk_get(&j); else if (j.kind == SK_UP) sk_up(&j); else sk_thumb(&j);
        }
    }
    return 0;
}
static void sk_job(int kind, uint32_t id, uint32_t size, const char *sha, int front) {
    if (!id) return;
    if (!InterlockedExchange(&g_sk_started, 1)) { g_sk_wake = CreateEventA(NULL, FALSE, FALSE, NULL); CreateThread(NULL, 0, sk_thread, NULL, 0, NULL); }
    AcquireSRWLockExclusive(&g_sk_lock);
    int dup = 0; for (int i = 0; i < g_sk_qn; i++) if (g_sk_q[i].kind == kind && g_sk_q[i].id == id) dup = 1;
    if (kind == SK_GET) { SkState *s = sk_state(id, 0); if (s && s->state == 1) dup = 1; }
    if (!dup && g_sk_qn < SK_JOBS) {
        SkJob j; memset(&j, 0, sizeof j); j.kind = kind; j.id = id; j.size = size; if (sha) snprintf(j.sha, sizeof j.sha, "%s", sha);
        if (front) { memmove(g_sk_q + 1, g_sk_q, sizeof g_sk_q[0] * (size_t)g_sk_qn); g_sk_q[0] = j; } else g_sk_q[g_sk_qn] = j;
        g_sk_qn++;
        if (kind == SK_GET) { SkState *s = sk_state(id, 1); s->state = 1; s->bytes = 0; s->size = size; }
    }
    ReleaseSRWLockExclusive(&g_sk_lock);
    SetEvent(g_sk_wake);
}
/* ---- (2026-12-15) the ranking for the game's own Ranking screen: /ladder.tsv into <exe folder>\ladder.tsv, then read */
static SRWLOCK g_lt_lock = SRWLOCK_INIT;
static NetLadderRow *g_lt_rows; static int g_lt_n, g_lt_state;      /* (g_lt_lock) */
static volatile LONG g_lt_busy; static ULONGLONG g_lt_at;
static void lt_field(char *dst, size_t n, const char *a, const char *b) { size_t k = (size_t)(b - a); if (k >= n) k = n - 1; memcpy(dst, a, k); dst[k] = 0; }
static DWORD WINAPI lt_thread(void *arg) {
    (void)arg;
    char path[MAX_PATH + 32]; sk_root(path, sizeof path);
    size_t L = strlen(path); if (L >= 5) path[L - 5] = 0;      /* (<exe folder>\skins -> <exe folder>\) */
    strcat(path, "ladder.tsv");
    int st = sk_http("GET", "/ladder.tsv", NULL, path, NULL, 4u << 20);
    NetLadderRow *rows = (NetLadderRow *)calloc(NET_LADDER_MAX, sizeof *rows); int n = 0;
    FILE *f = st == 200 && rows ? fopen(path, "rb") : NULL;
    if (f) {
        char line[512];
        while (n < NET_LADDER_MAX && fgets(line, sizeof line, f)) {
            char *c[9]; int k = 0; char *p = line; c[k++] = p;
            for (; *p && *p != '\n' && *p != '\r'; p++) if (*p == '\t' && k < 9) { *p = 0; c[k++] = p + 1; }
            *p = 0;
            if (k < 8 || !c[0][0]) continue;
            NetLadderRow *r = &rows[n++];
            snprintf(r->name, sizeof r->name, "%s", c[0]); r->rating = atoi(c[1]); r->rank = atoi(c[2]);
            snprintf(r->rank_name, sizeof r->rank_name, "%s", c[3]); r->wins = atoi(c[4]); r->losses = atoi(c[5]);
            r->placed = atoi(c[6]); r->placement = atoi(c[7]);
            if (k >= 9) { const char *q = c[8]; for (int j = 0; j < 3 && *q; j++) { const char *e = strchr(q, ','); if (!e) e = q + strlen(q); lt_field(r->f[j], sizeof r->f[j], q, e); q = *e ? e + 1 : e; } }
        }
        fclose(f);
    }
    say("ranking: the table from the server: %s (%d players)", st == 200 ? "here" : "not reached", n);
    AcquireSRWLockExclusive(&g_lt_lock);
    if (st == 200 && rows) { free(g_lt_rows); g_lt_rows = rows; g_lt_n = n; g_lt_state = 2; rows = NULL; }
    else if (g_lt_state != 2) g_lt_state = -1;
    ReleaseSRWLockExclusive(&g_lt_lock);
    free(rows);
    g_lt_at = GetTickCount64();
    InterlockedExchange(&g_lt_busy, 0);
    return 0;
}
/* (2026-12-15) the arcade's emulators: <server>/media/<name> into a file (arcade.c), and a file's SHA-256 */
int net_media_get(const char *name, const char *out_path, volatile LONG *count, uint32_t most) {
    for (const char *q = name; *q; q++) if (!((*q >= 'a' && *q <= 'z') || (*q >= '0' && *q <= '9') || *q == '_' || *q == '.' || *q == '-')) return -1;
    char path[128]; snprintf(path, sizeof path, "/media/%s", name);
    return sk_http("GET", path, NULL, out_path, count, most);
}
/* (2026-12-15, lobby 3.9) the jukebox's club songs (juke.c, juke_screen.inc): the list, one song, a player's upload */
int net_juke_list(const char *out_path) { return sk_http("GET", "/juke.tsv", NULL, out_path, NULL, 4u << 20); }
int net_juke_get(uint32_t n, const char *out_path, volatile long *count) {
    char path[64]; snprintf(path, sizeof path, "/juke/%u.mp3", n);
    return sk_http("GET", path, NULL, out_path, (volatile LONG *)count, 16u << 20);
}
int net_juke_up(const char *mp3_path, const char *title_utf8, uint32_t *id) {
    char path[300], tmp[MAX_PATH + 32]; size_t k = snprintf(path, sizeof path, "/api/juke/up/");
    for (const unsigned char *q = (const unsigned char *)title_utf8; *q && k + 3 < sizeof path; q++) k += (size_t)snprintf(path + k, sizeof path - k, "%02x", *q);
    snprintf(tmp, sizeof tmp, "%s.answer", mp3_path);
    int st = sk_http("POST", path, mp3_path, tmp, NULL, 4096);
    *id = 0;
    FILE *f = fopen(tmp, "rb");
    if (f) { char b[256] = ""; size_t n = fread(b, 1, sizeof b - 1, f); b[n] = 0; fclose(f); const char *q = strstr(b, "\"id\""); if (q) { q = strchr(q, ':'); if (q) *id = (uint32_t)strtoul(q + 1, NULL, 10); } }
    remove(tmp);
    say("jukebox: a song of mine sent to the server: HTTP %d, club song %u", st, *id);
    return st == 200 && *id ? 200 : st == 200 ? -1 : st;
}
/* (2026-12-15, lobby 3.8) the giant screen's stream: one GET of the club's web server into memory (the HLS playlist, its
 * fMP4 pieces: tv_stream.c). path: "/hls/..." only. -> the HTTP status (200: *out malloc'd, *len bytes; the caller frees it),
 * -1 failed, -2 more than `most`. Windows: one WinHTTP session kept open (keep-alive: a piece every second); else curl. */
#ifdef _WIN32
int net_web_fetch(const char *path, uint8_t **out, size_t *len, uint32_t most) {
    *out = NULL; *len = 0;
    if (strncmp(path, "/hls/", 5)) return -1;
    static HMODULE w; static void *sess, *conn; static SRWLOCK lk = SRWLOCK_INIT;
    if (!w) w = LoadLibraryA("winhttp.dll");
    if (!w) return -1;
    ShOpen o_ = (ShOpen)GetProcAddress(w, "WinHttpOpen"); ShConnect c_ = (ShConnect)GetProcAddress(w, "WinHttpConnect");
    ShOpenRequest q_ = (ShOpenRequest)GetProcAddress(w, "WinHttpOpenRequest"); ShSend s_ = (ShSend)GetProcAddress(w, "WinHttpSendRequest");
    ShReceive r_ = (ShReceive)GetProcAddress(w, "WinHttpReceiveResponse"); ShRead d_ = (ShRead)GetProcAddress(w, "WinHttpReadData");
    ShQuery h_ = (ShQuery)GetProcAddress(w, "WinHttpQueryHeaders"); ShClose x_ = (ShClose)GetProcAddress(w, "WinHttpCloseHandle");
    ShTimeouts t_ = (ShTimeouts)GetProcAddress(w, "WinHttpSetTimeouts");
    if (!(o_ && c_ && q_ && s_ && r_ && d_ && h_ && x_)) return -1;
    char host[256]; int port, secure; sk_web(host, sizeof host, &port, &secure);
    AcquireSRWLockExclusive(&lk);
    if (!sess) { sess = o_(L"ssbu-tv", 0, NULL, NULL, 0); if (sess && t_) t_(sess, 5000, 5000, 8000, 8000); }
    if (sess && !conn) { wchar_t wh[256]; mbstowcs(wh, host, 255); wh[255] = 0; conn = c_(sess, wh, (WORD)port, 0); }
    void *c = conn;
    ReleaseSRWLockExclusive(&lk);
    if (!c) return -1;
    wchar_t wp[512]; mbstowcs(wp, path, 511); wp[511] = 0;
    int status = -1;
    void *r = q_(c, L"GET", wp, NULL, NULL, NULL, secure ? 0x00800000 : 0);
    if (r && s_(r, NULL, 0, NULL, 0, 0, 0) && r_(r, NULL)) {
        DWORD code = 0, sz = sizeof code;
        if (h_(r, 19 | 0x20000000, NULL, &code, &sz, NULL)) status = (int)code;
        if (status == 200) {
            size_t cap = 1 << 16, n = 0; uint8_t *b = (uint8_t *)malloc(cap); DWORD got = 0;
            while (b && d_(r, b + n, (DWORD)(cap - n > 65536 ? 65536 : cap - n), &got) && got) {
                n += got;
                if (most && n > most) { status = -2; break; }
                if (cap - n < 65536) { uint8_t *nb = (uint8_t *)realloc(b, cap * 2); if (!nb) { status = -1; break; } b = nb; cap *= 2; }
            }
            if (status == 200 && b) { *out = b; *len = n; } else free(b);
            if (!b) status = -1;
        }
    }
    if (r) x_(r);
    return status;
}
#else
int net_web_fetch(const char *path, uint8_t **out, size_t *len, uint32_t most) {
    *out = NULL; *len = 0;
    if (strncmp(path, "/hls/", 5)) return -1;
    char host[256], cmd[1024]; int port, secure; sk_web(host, sizeof host, &port, &secure);
    for (const char *q = host; *q; q++) if (!isalnum((unsigned char)*q) && !strchr(".-", *q)) return -1;
    for (const char *q = path; *q; q++) if (!isalnum((unsigned char)*q) && !strchr("/._-?=&", *q)) return -1;
    snprintf(cmd, sizeof cmd, "curl -s --max-time 8 --max-filesize %u -w '\\n%%{http_code}' '%s://%s:%d%s' 2>/dev/null", most ? most : 50000000u,
             secure ? "https" : "http", host, port, path);
    FILE *pp = popen(cmd, "r");
    if (!pp) return -1;
    size_t cap = 1 << 16, n = 0; uint8_t *b = (uint8_t *)malloc(cap); size_t k;
    while (b && (k = fread(b + n, 1, cap - n, pp)) > 0) { n += k; if (n == cap) { uint8_t *nb = (uint8_t *)realloc(b, cap * 2); if (!nb) break; b = nb; cap *= 2; } }
    pclose(pp);
    if (!b) return -1;
    size_t e = n; while (e && b[e - 1] != '\n') e--;      /* the last line: curl's status */
    int status = e ? atoi((const char *)b + e) : -1;
    if (status == 200 && e) { *out = b; *len = e - 1; return 200; }
    free(b);
    return status > 0 ? status : -1;
}
#endif
int net_sha256_file(const char *path, char hex[65]) { return sk_sha_file(path, hex); }
void net_ladder_table_fetch(int force) {
    if (!force && g_lt_at && GetTickCount64() - g_lt_at < 20000) return;
    if (InterlockedExchange(&g_lt_busy, 1)) return;
    AcquireSRWLockExclusive(&g_lt_lock); if (g_lt_state != 2) g_lt_state = 1; ReleaseSRWLockExclusive(&g_lt_lock);
    HANDLE t = CreateThread(NULL, 0, lt_thread, NULL, 0, NULL);
    if (t) CloseHandle(t); else InterlockedExchange(&g_lt_busy, 0);
}
int net_ladder_table(NetLadderRow *out, int max, int *state) {
    AcquireSRWLockShared(&g_lt_lock);
    int n = g_lt_n < max ? g_lt_n : max;
    if (out && n > 0) memcpy(out, g_lt_rows, sizeof *out * (size_t)n);
    if (state) *state = g_lt_state;
    ReleaseSRWLockShared(&g_lt_lock);
    return n;
}
/* ---- (2026-12-17) the day's leaders for the Ranking screen: /ladder_day.tsv (lobby 3.15), the table's way */
static NetDayRow *g_ld_rows; static int g_ld_n, g_ld_state; static char g_ld_day[16];      /* (g_lt_lock) */
static volatile LONG g_ld_busy; static ULONGLONG g_ld_at;
static DWORD WINAPI ld_thread(void *arg) {
    (void)arg;
    char path[MAX_PATH + 32]; sk_root(path, sizeof path);
    size_t L = strlen(path); if (L >= 5) path[L - 5] = 0;      /* (<exe folder>\skins -> <exe folder>\) */
    strcat(path, "ladder_day.tsv");
    int st = sk_http("GET", "/ladder_day.tsv", NULL, path, NULL, 1u << 20);
    NetDayRow *rows = (NetDayRow *)calloc(NET_DAY_MAX, sizeof *rows); int n = 0; char day[16] = "";
    FILE *f = st == 200 && rows ? fopen(path, "rb") : NULL;
    if (f) {
        static char line[2048];                                 /* (one fetch at a time: g_ld_busy) */
        while (n < NET_DAY_MAX && fgets(line, sizeof line, f)) {
            char *c[5]; int k = 0; char *p = line; c[k++] = p;
            for (; *p && *p != '\n' && *p != '\r'; p++) if (*p == '\t' && k < 5) { *p = 0; c[k++] = p + 1; }
            *p = 0;
            if (!strcmp(c[0], "#day")) { if (k >= 2) snprintf(day, sizeof day, "%s", c[1]); continue; }
            if (k < 4 || !c[0][0] || c[0][0] == '#') continue;
            NetDayRow *r = &rows[n++];
            snprintf(r->name, sizeof r->name, "%s", c[0]); r->w = atoi(c[1]); r->l = atoi(c[2]); r->rank = atoi(c[3]);
            for (char *q = k >= 5 ? c[4] : NULL; q && *q && r->nvs < 16; ) {      /* "name:w:l,name:w:l" */
                char *e = strchr(q, ','); if (e) *e = 0;
                char *a = strchr(q, ':'), *b = a ? strchr(a + 1, ':') : NULL;
                if (a && b && a > q) { *a = 0; snprintf(r->vs[r->nvs].name, sizeof r->vs[0].name, "%s", q); r->vs[r->nvs].w = atoi(a + 1); r->vs[r->nvs].l = atoi(b + 1); r->nvs++; }
                q = e ? e + 1 : NULL;
            }
        }
        fclose(f);
    }
    say("ranking: the day's leaders from the server: %s (%d players, day %s)", st == 200 ? "here" : "not reached", n, day[0] ? day : "?");
    AcquireSRWLockExclusive(&g_lt_lock);
    if (st == 200 && rows) { free(g_ld_rows); g_ld_rows = rows; g_ld_n = n; g_ld_state = 2; memcpy(g_ld_day, day, sizeof g_ld_day); rows = NULL; }
    else if (g_ld_state != 2) g_ld_state = -1;
    ReleaseSRWLockExclusive(&g_lt_lock);
    free(rows);
    g_ld_at = GetTickCount64();
    InterlockedExchange(&g_ld_busy, 0);
    return 0;
}
void net_ladder_day_fetch(int force) {
    if (!force && g_ld_at && GetTickCount64() - g_ld_at < 20000) return;
    if (InterlockedExchange(&g_ld_busy, 1)) return;
    AcquireSRWLockExclusive(&g_lt_lock); if (g_ld_state != 2) g_ld_state = 1; ReleaseSRWLockExclusive(&g_lt_lock);
    HANDLE t = CreateThread(NULL, 0, ld_thread, NULL, 0, NULL);
    if (t) CloseHandle(t); else InterlockedExchange(&g_ld_busy, 0);
}
int net_ladder_day(NetDayRow *out, int max, int *state, char *day, size_t day_len) {
    AcquireSRWLockShared(&g_lt_lock);
    int n = g_ld_n < max ? g_ld_n : max;
    if (out && n > 0) memcpy(out, g_ld_rows, sizeof *out * (size_t)n);
    if (state) *state = g_ld_state;
    if (day && day_len) snprintf(day, day_len, "%s", g_ld_day);
    ReleaseSRWLockShared(&g_lt_lock);
    return n;
}
int net_skin_status(uint32_t id, float *done) {
    if (done) *done = 0;
    AcquireSRWLockShared(&g_sk_lock);
    SkState *s = sk_state(id, 0); int st = s ? (int)s->state : 0;
    if (s && done && s->size) *done = (float)s->bytes / (float)s->size;
    ReleaseSRWLockShared(&g_sk_lock);
    if (st == 1 || st == -1) return st;
    return sk_have(id, NULL) ? 2 : 0;
}
void net_skin_fetch(uint32_t id, uint32_t size, const char *sha) { if (!sk_have(id, sha)) sk_job(SK_GET, id, size, sha, 1); }
int net_skin_thumb(uint32_t id, char *path, int n) {
    char r[MAX_PATH]; sk_root(r, sizeof r);
    snprintf(path, (size_t)n, "%s/thumbs/%u.jpg", r, id);
    FILE *f = fopen(path, "rb"); if (f) { fclose(f); return 1; }
    for (int i = 0; i < g_sk_thumb_n; i++) if (g_sk_thumb_asked[i] == id) return 0;
    if (g_sk_thumb_n < 256) g_sk_thumb_asked[g_sk_thumb_n++] = id;
    sk_job(SK_THUMB, id, 0, NULL, 0);
    return 0;
}

/* ---- which skin a fighter wears: the record's ui_chara (0xc1 << 56 | hash40("ui_chara_<name>")) against the shop's fighter
 * names (the archive's fighter folders: mario, popo, eflame, ...) */
static uint32_t sk_crc(const char *s) {
    uint32_t c = 0xffffffffu;
    for (; *s; s++) { c ^= (uint8_t)*s; for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xedb88320u & (0u - (c & 1))); }
    return ~c;
}
static uint64_t sk_h40(const char *s) { return (uint64_t)strlen(s) << 32 | sk_crc(s); }
static int sk_fighter_is(const char *fighter, uint64_t ui_chara) {
    uint64_t want = ui_chara & 0xffffffffffull; char n[64];
    snprintf(n, sizeof n, "ui_chara_%s", fighter); if (sk_h40(n) == want) return 1;
    snprintf(n, sizeof n, "ui_chara_%s_first", fighter); if (sk_h40(n) == want) return 1;      /* (eflame / elight) */
    if ((!strcmp(fighter, "popo") || !strcmp(fighter, "nana")) && sk_h40("ui_chara_ice_climber") == want) return 1;
    if (!strcmp(fighter, "ptrainer") && sk_h40("ui_chara_ptrainer") == want) return 1;
    return 0;
}
static NetSkinRef g_sk_mine[96]; static int g_sk_nmine = -1;      /* (g_sh_lock) my skins on, kept on disk (skins\equipado.txt) for playing offline */
static void sk_mine_save(void) {
    char r[MAX_PATH], p[MAX_PATH + 32]; sk_root(r, sizeof r); sk_mkdir(r); snprintf(p, sizeof p, "%s/equipado.txt", r);
    FILE *f = fopen(p, "wb"); if (!f) return;
    for (int i = 0; i < g_sk_nmine; i++) fprintf(f, "%s %u %u %s\n", g_sk_mine[i].fighter, g_sk_mine[i].id, g_sk_mine[i].size, g_sk_mine[i].sha);
    fclose(f);
}
static void sk_mine_load(void) {
    if (g_sk_nmine >= 0) return;
    g_sk_nmine = 0;
    char r[MAX_PATH], p[MAX_PATH + 32], line[256]; sk_root(r, sizeof r); snprintf(p, sizeof p, "%s/equipado.txt", r);
    FILE *f = fopen(p, "rb"); if (!f) return;
    while (g_sk_nmine < 96 && fgets(line, sizeof line, f)) {
        NetSkinRef *m = &g_sk_mine[g_sk_nmine]; memset(m, 0, sizeof *m);
        if (sscanf(line, "%23s %u %u %64s", m->fighter, &m->id, &m->size, m->sha) == 4) g_sk_nmine++;
    }
    fclose(f);
}
/* (2026-12-10, owner: "al espectador no le salen las skins?") a spectator: the skin player `seat` (0/1) of the watched fight has on
 * for ui_chara; that seat's first, else the other's (a set's seats may come in the other order: a fighter only one of
 * them plays is still right) */
int net_skin_for_seat(uint64_t ui_chara, int seat, char *out, int n) {
    uint32_t id = 0; char sha[65] = "";
    AcquireSRWLockShared(&g_sh_lock);
    for (int pass = 0; pass < 2 && !id; pass++)
        for (int i = 0; i < g_sh.nrv && !id; i++)
            if (g_sh.rv[i].seat >= 0 && (pass ? g_sh.rv[i].seat != seat : g_sh.rv[i].seat == seat) && sk_fighter_is(g_sh.rv[i].fighter, ui_chara)) { id = g_sh.rv[i].id; memcpy(sha, g_sh.rv[i].sha, 65); }
    ReleaseSRWLockShared(&g_sh_lock);
    if (!id || !sk_have(id, sha)) return 0;
    char r[MAX_PATH]; sk_root(r, sizeof r); snprintf(out, (size_t)n, "%s/%u", r, id);
    return (int)id;
}
int net_skin_for(uint64_t ui_chara, int mine, char *out, int n) {
    uint32_t id = 0; char sha[65] = "";
    AcquireSRWLockExclusive(&g_sh_lock);
    sk_mine_load();
    if (mine) { for (int i = 0; i < g_sk_nmine; i++) if (sk_fighter_is(g_sk_mine[i].fighter, ui_chara)) { id = g_sk_mine[i].id; memcpy(sha, g_sk_mine[i].sha, 65); } }
    else for (int i = 0; i < g_sh.nrv; i++) if (sk_fighter_is(g_sh.rv[i].fighter, ui_chara)) { id = g_sh.rv[i].id; memcpy(sha, g_sh.rv[i].sha, 65); }
    ReleaseSRWLockExclusive(&g_sh_lock);
    if (!id || !sk_have(id, sha)) return 0;
    char r[MAX_PATH]; sk_root(r, sizeof r); snprintf(out, (size_t)n, "%s/%u", r, id);
    return (int)id;
}

/* ---- the protocol */
void net_shop_get(NetShop *o) { AcquireSRWLockShared(&g_sh_lock); *o = g_sh; o->pending = g_sh_pending; ReleaseSRWLockShared(&g_sh_lock); }
void net_shop_watch(void) { InterlockedExchange64(&g_sh_watch, (LONG64)ms_now()); }
void net_shop_op(int op, uint32_t arg, const char *text) {
    if (!net_online()) return;
    AcquireSRWLockExclusive(&g_sh_lock);
    g_sh_req_op = op; g_sh_req_arg = arg; snprintf(g_sh_req_txt, sizeof g_sh_req_txt, "%s", text ? text : "");
    g_sh_seq = (uint16_t)(g_sh_seq + 1 ? g_sh_seq + 1 : 1); g_sh_pending = 1; g_sh.msg[0] = 0;
    ReleaseSRWLockExclusive(&g_sh_lock);
    g_sh_tx = 0;
    say("shop: op %d (%u %s)", op, arg, text ? text : "");
}
static void lw_test_once(uint64_t t);
static void shop_send(uint64_t t) {                     /* (client thread) */
    uint8_t p[4 + 8 + 2 + 1 + 4 + 40];
    AcquireSRWLockShared(&g_sh_lock);
    int req = g_sh_pending, n = 19;
    hdr(p, T_SHOP); s64(p + 4, g_cookie); s16(p + 12, g_sh_seq);
    p[14] = (uint8_t)(req ? g_sh_req_op : NET_SH_LOOK); s32(p + 15, req ? g_sh_req_arg : 0);
    if (req) { size_t l = strlen(g_sh_req_txt); memcpy(p + 19, g_sh_req_txt, l); p[19 + l] = 0; n += (int)l + 1; }
    ReleaseSRWLockShared(&g_sh_lock);
    tx(p, n, &g_lobby);
    g_sh_tx = t;
}
static void shop_tick(uint64_t t) {                     /* (client thread, joined) */
    lw_test_once(t);
    AcquireSRWLockShared(&g_sh_lock); int req = g_sh_pending, off = g_sh.known && g_sh.off[0]; ReleaseSRWLockShared(&g_sh_lock);
    if (req) { if (t - g_sh_tx >= 400) shop_send(t); return; }
    int watching = t - (uint64_t)g_sh_watch < 3000;
    AcquireSRWLockShared(&g_hall_lock); int matched = g_hall.known && g_hall.status == NET_HALL_IN && (g_hall.state == NET_HP_MATCHED || g_hall.state == NET_HP_PLAYING || g_hall.state == NET_HP_QUEUED); ReleaseSRWLockShared(&g_hall_lock);
    AcquireSRWLockShared(&g_t_lock); int in_set = g_t.set >= 0 || g_t.w_tid; ReleaseSRWLockShared(&g_t_lock);      /* (a line / a set watched: the players' skins) */
    uint64_t every = watching ? 2000 : (matched || in_set) ? 4000 : off ? 300000 : 60000;
    if (!g_sh_tx || t - g_sh_tx >= every) shop_send(t);
}
static void sh_item(NetShopItem *it, char *line, int in_week) {
    char *bar = strchr(line, '|'); char head[400];
    snprintf(head, sizeof head, "%.*s", bar ? (int)(bar - line) : (int)strlen(line), line);
    if (in_week) sscanf(head, "%u %d %11s %d %u %64s %23s %d %d", &it->id, &it->price, it->rarity, &it->owned, &it->size, it->sha, it->fighter, &it->slot, &it->on_server);
    else { sscanf(head, "%u %u %64s %23s %d %d", &it->id, &it->size, it->sha, it->fighter, &it->slot, &it->on_server); it->owned = 1; }
    it->in_week = in_week;
    if (bar) {
        char *a = bar + 1, *b = strchr(a, '|'), *c = b ? strchr(b + 1, '|') : NULL;
        if (b) *b = 0; if (c) *c = 0;
        snprintf(it->name, sizeof it->name, "%s", a);
        if (b) snprintf(it->author, sizeof it->author, "%s", b + 1);
        if (c) snprintf(it->link, sizeof it->link, "%s", c + 1);
    }
}
static void shop_parse(uint16_t seq, char *text) {      /* (client thread) a whole SHOP_STATE */
    static NetShop s;
    memset(&s, 0, sizeof s); s.known = 1;
    uint32_t ups[16]; int nup = 0;
    NetShopNote notes[8]; int nnote = 0, cap = 0;
    NetDaily dly; memset(&dly, 0, sizeof dly); int dly_news = 0;      /* (2026-12-14) the daily */
    char *ctx = NULL;
    for (char *ln = strtok_s(text, "\n", &ctx); ln; ln = strtok_s(NULL, "\n", &ctx)) {
        if (!strncmp(ln, "off ", 4)) snprintf(s.off, sizeof s.off, "%s", ln + 4);
        else if (!strncmp(ln, "bal ", 4)) sscanf(ln + 4, "%d %d", &s.balance, &s.held);
        else if (!strncmp(ln, "wk ", 3)) sscanf(ln + 3, "%15s %d", s.week, &s.week_left);
        else if (!strncmp(ln, "gf ", 3)) s.gift_left = atoi(ln + 3);
        else if (!strncmp(ln, "dly ", 4)) dly.known = sscanf(ln + 4, "%11s %d %d %d %d %d", dly.day, &dly.games, &dly.need, &dly.coins, &dly.paid, &dly.left_s) == 6;      /* (2026-12-14) */
        else if ((!strncmp(ln, "it ", 3) || !strncmp(ln, "inv ", 4)) && s.n < NET_SHOP_ITEMS) sh_item(&s.items[s.n++], ln + (ln[1] == 't' ? 3 : 4), ln[1] == 't');
        else if (!strncmp(ln, "eq ", 3) && s.neq < 96) { NetSkinRef *e = &s.eq[s.neq]; if (sscanf(ln + 3, "%23s %u", e->fighter, &e->id) == 2) s.neq++; }
        else if (!strncmp(ln, "rv ", 3) && s.nrv < 96) { NetSkinRef *e = &s.rv[s.nrv]; e->seat = -1; if (sscanf(ln + 3, "%23s %u %u %64s %d", e->fighter, &e->id, &e->size, e->sha, &e->on_server) == 5) s.nrv++; }
        else if (!strncmp(ln, "sw ", 3) && s.nrv < 96) { NetSkinRef *e = &s.rv[s.nrv]; if (sscanf(ln + 3, "%d %23s %u %u %64s %d", &e->seat, e->fighter, &e->id, &e->size, e->sha, &e->on_server) == 6) s.nrv++; }      /* (2026-12-10) a spectator: the watched fight's players' */
        else if (!strncmp(ln, "up ", 3) && nup < 16) ups[nup++] = (uint32_t)strtoul(ln + 3, NULL, 10);
        else if (!strncmp(ln, "msg ", 4)) snprintf(s.msg, sizeof s.msg, "%s", ln + 4);
        else if (!strncmp(ln, "ivp ", 4)) {             /* (2026-12-10) invitations: may I, and how far */
            char *bar = strchr(ln, '|'); if (bar) snprintf(s.inv_why, sizeof s.inv_why, "%s", bar + 1);
            s.inv_known = sscanf(ln + 4, "%d %d %d %d %d %d %d", &s.inv_can, &s.inv_games, &s.inv_games_need, &s.inv_age, &s.inv_age_need, &s.inv_days, &s.inv_days_need) == 7;
        } else if (!strncmp(ln, "ivl ", 4) && s.ninv < 12) {
            char *bar = strchr(ln, '|'); if (bar) *bar = 0;
            if (sscanf(ln + 4, "%d %lld %199s", &s.inv[s.ninv].state, &s.inv[s.ninv].expires, s.inv[s.ninv].link) == 3) {
                if (bar) snprintf(s.inv[s.ninv].guest, sizeof s.inv[s.ninv].guest, "%s", bar + 1);
                s.ninv++;
            }
        } else if (!strncmp(ln, "ivt ", 4) && nnote < 8) {
            char *bar = strchr(ln, '|'); NetShopNote *o = &notes[nnote];
            if (sscanf(ln + 4, "%d %d", &o->kind, &o->coins) == 2) { snprintf(o->name, sizeof o->name, "%s", bar ? bar + 1 : ""); nnote++; }
        } else if (!strncmp(ln, "cap ", 4)) {             /* (2026-12-10) the owner let this player stream (display.c capture guard) */
            cap = atoi(ln + 4) == 1;
        } else if (!strncmp(ln, "ivw ", 4)) {
            char *bar = strchr(ln, '|'); s.welcome = atoi(ln + 4);
            if (bar) snprintf(s.welcome_from, sizeof s.welcome_from, "%s", bar + 1);
        }
    }
    if (cap != (int)g_capture_ok) { InterlockedExchange(&g_capture_ok, cap); say("shop: streaming %s for this player (the owner's list)", cap ? "allowed" : "not allowed"); }
    for (int i = 0; i < s.neq; i++) for (int k = 0; k < s.n; k++) if (s.items[k].id == s.eq[i].id) { s.eq[i].size = s.items[k].size; memcpy(s.eq[i].sha, s.items[k].sha, 65); s.eq[i].on_server = s.items[k].on_server; }
    AcquireSRWLockExclusive(&g_sh_lock);
    int was_off = g_sh.known && g_sh.off[0];
    for (int i = 0; i < nnote && g_sh_nnotes < 8; i++) g_sh_notes[g_sh_nnotes++] = notes[i];
    if (dly.known) {
        if (!g_dly.known || g_dly.games != dly.games || g_dly.paid != dly.paid || strcmp(g_dly.day, dly.day)) dly_news = 1;
        g_dly = dly; g_dly_at = ms_now();
    } else if (!s.off[0]) g_dly.known = 0;
    if (g_sh_pending && seq == g_sh_seq) g_sh_pending = 0;
    else if (!s.msg[0]) snprintf(s.msg, sizeof s.msg, "%s", g_sh.msg);      /* (a look: the last answer stays on the screen) */
    s.ver = g_sh.ver + 1;
    g_sh = s;
    if (!s.off[0]) {                                    /* my skins on, for the matches (and offline next time) */
        int changed = g_sk_nmine != s.neq;
        for (int i = 0; i < s.neq && !changed; i++) changed = g_sk_mine[i].id != s.eq[i].id || strcmp(g_sk_mine[i].sha, s.eq[i].sha);
        if (changed) { g_sk_nmine = s.neq; memcpy(g_sk_mine, s.eq, sizeof s.eq[0] * (size_t)s.neq); sk_mine_save(); }
    }
    ReleaseSRWLockExclusive(&g_sh_lock);
    if (dly_news) say("shop: daily %s: %d of %d games, %s (+%d coins)", dly.day, dly.games, dly.need, dly.paid ? "paid" : "not paid yet", dly.coins);
    if (s.off[0] && !was_off) say("shop: off on this server: %s", s.off);
    for (int k = 0; k < s.n; k++) if (s.items[k].owned && s.items[k].on_server && s.items[k].sha[0]) net_skin_fetch(s.items[k].id, s.items[k].size, s.items[k].sha);   /* (what I own comes once) */
    {   int menu_skins_on(void); if (menu_skins_on())       /* (F1 skins off: the rivals' never downloaded) */
    for (int i = 0; i < s.nrv; i++) if (s.rv[i].on_server && i < 24) net_skin_fetch(s.rv[i].id, s.rv[i].size, s.rv[i].sha);       /* (the rival's) */ }
    for (int i = 0; i < nup; i++) if (sk_have(ups[i], NULL)) sk_job(SK_UP, ups[i], 0, NULL, 0);
}
static void shop_state(const uint8_t *p, int n) {       /* (client thread) a SHOP_STATE body: its parts put together */
    if (n < 8) return;
    uint16_t seq = g16(p); int part = p[2], parts = p[3]; uint32_t ver = g32(p + 4);
    if (parts < 1 || parts > SH_PART_MOST || part >= parts || n - 8 > (int)sizeof g_sh_asm[0]) return;
    if (ver != g_sh_asm_ver || parts != g_sh_asm_n) { g_sh_asm_ver = ver; g_sh_asm_n = parts; g_sh_asm_have = 0; memset(g_sh_asm_got, 0, sizeof g_sh_asm_got); g_sh_asm_seq = seq; }
    memcpy(g_sh_asm[part], p + 8, (size_t)(n - 8)); g_sh_asm_len[part] = n - 8;
    if (!g_sh_asm_got[part]) { g_sh_asm_got[part] = 1; g_sh_asm_have++; }      /* (the parts counted: any number of them, not a 32-bit mask) */
    if (g_sh_asm_have != parts) return;
    static char all[SH_PART_MOST * 1200 + 1]; int len = 0;
    for (int i = 0; i < parts; i++) { memcpy(all + len, g_sh_asm[i], (size_t)g_sh_asm_len[i]); len += g_sh_asm_len[i]; }
    all[len] = 0;
    g_sh_asm_have = 0; memset(g_sh_asm_got, 0, sizeof g_sh_asm_got); g_sh_asm_ver = 0;
    shop_parse(g_sh_asm_seq, all);
}
/* (a skin that did not load: its folder is redone next time, and the server counts it: 3 players -> out of the shop) */
void net_skin_failed(uint32_t id) {
    char r[MAX_PATH], d[MAX_PATH + 32]; sk_root(r, sizeof r); snprintf(d, sizeof d, "%s/%u", r, id);
    sk_rmtree(d);
    net_shop_op(NET_SH_REPORT, id, "no cargo");
}
/* (2026-12-16, lobby 3.12) the page of the room's YouTube TV (tools/net/tv.py /tv/p/<key>), on the same web base */
int net_tv_url(const char *key, const char *mine, char *out, int n) {
    char host[256]; int port, secure;
    if (!key || !key[0] || !net_online()) return 0;
    for (const char *k = key; *k; k++) if (!((*k >= '0' && *k <= '9') || (*k >= 'a' && *k <= 'f'))) return 0;
    sk_web(host, sizeof host, &port, &secure);
    if (!host[0]) return 0;
    if (mine) for (const char *k = mine; *k; k++) if (!((*k >= '0' && *k <= '9') || (*k >= 'a' && *k <= 'f'))) { mine = NULL; break; }
    snprintf(out, (size_t)n, "%s://%s:%d/tv/p/%s%s%s", secure ? "https" : "http", host, port, key, mine && mine[0] ? "/" : "", mine && mine[0] ? mine : "");
    return 1;
}

/* ---- (2026-12-18) F1 > Online > Link account (owner: "un boton dentro del juego que sea de Link account y que para linkear
 * pongan su usuario y contrasena que hicieron desde fgc-hn-ranks"). A web account (tools/net/partner.py: a user name and a
 * password made on the rankings page) becomes part of this game account: one wallet. The game proves its account as the web
 * pages' login does (POST /api/nonce, then its id and HMAC(key, nonce)) and sends the user name and the password to the
 * lobby's own /api/link_web over https, from a thread of its own. The password is never written to a file or to the log,
 * and its copies are wiped when the answer is here. */
#ifdef _WIN32
static int sk_post_json(const char *path, const char *body, char *out, int outn) {
    static HMODULE w; if (!w) w = LoadLibraryA("winhttp.dll");
    if (outn > 0) out[0] = 0;
    if (!w) return -1;
    ShOpen o_ = (ShOpen)GetProcAddress(w, "WinHttpOpen"); ShConnect c_ = (ShConnect)GetProcAddress(w, "WinHttpConnect");
    ShOpenRequest q_ = (ShOpenRequest)GetProcAddress(w, "WinHttpOpenRequest"); ShSend s_ = (ShSend)GetProcAddress(w, "WinHttpSendRequest");
    ShReceive r_ = (ShReceive)GetProcAddress(w, "WinHttpReceiveResponse"); ShRead d_ = (ShRead)GetProcAddress(w, "WinHttpReadData");
    ShQuery h_ = (ShQuery)GetProcAddress(w, "WinHttpQueryHeaders"); ShClose x_ = (ShClose)GetProcAddress(w, "WinHttpCloseHandle");
    ShTimeouts t_ = (ShTimeouts)GetProcAddress(w, "WinHttpSetTimeouts");
    if (!(o_ && c_ && q_ && s_ && r_ && d_ && h_ && x_)) return -1;
    char host[256]; int port, secure; sk_web(host, sizeof host, &port, &secure);
    wchar_t wh[256], wp[128]; mbstowcs(wh, host, 255); wh[255] = 0; mbstowcs(wp, path, 127); wp[127] = 0;
    int status = -1; DWORD blen = (DWORD)strlen(body);
    void *s = o_(L"ssbu-shop", 0, NULL, NULL, 0);
    if (s && t_) t_(s, 10000, 10000, 15000, 20000);
    void *c = s ? c_(s, wh, (WORD)port, 0) : NULL;
    void *r = c ? q_(c, L"POST", wp, NULL, NULL, NULL, secure ? 0x00800000 : 0) : NULL;
    if (r && s_(r, L"Content-Type: application/json\r\n", (DWORD)-1, (void *)body, blen, blen, 0) && r_(r, NULL)) {
        DWORD code = 0, sz = sizeof code, got = 0; int all = 0;
        if (h_(r, 19 | 0x20000000, NULL, &code, &sz, NULL)) status = (int)code;
        while (all < outn - 1 && d_(r, out + all, (DWORD)(outn - 1 - all), &got) && got) all += (int)got;
        if (outn > 0) out[all] = 0;
    }
    if (r) x_(r);
    if (c) x_(c);
    if (s) x_(s);
    return status;
}
#else
static int sk_post_json(const char *path, const char *body, char *out, int outn) {      /* (the body through curl's stdin: never on its command line) */
    char host[256], cmd[1024], tmp[96]; int port, secure; sk_web(host, sizeof host, &port, &secure);
    if (outn > 0) out[0] = 0;
    for (const char *q = host; *q; q++) if (!isalnum((unsigned char)*q) && !strchr(".-", *q)) return -1;
    for (const char *q = path; *q; q++) if (!isalnum((unsigned char)*q) && !strchr("/._-", *q)) return -1;
    snprintf(tmp, sizeof tmp, "/tmp/ssbu_link_%d.json", (int)getpid());
    snprintf(cmd, sizeof cmd, "curl -s --max-time 20 --max-filesize 65536 -X POST -H 'Content-Type: application/json' --data-binary @- -o '%s' '%s://%s:%d%s' >/dev/null 2>&1",
             tmp, secure ? "https" : "http", host, port, path);
    FILE *pp = popen(cmd, "w");
    if (!pp) return -1;
    fwrite(body, 1, strlen(body), pp);
    int rc = pclose(pp), all = 0;
    FILE *f = rc == 0 ? fopen(tmp, "rb") : NULL;
    if (f) { all = (int)fread(out, 1, (size_t)(outn - 1), f); fclose(f); out[all] = 0; }
    remove(tmp);
    return all > 0 ? 200 : -1;                           /* (the answer holds no secret; an error answer has no known field: "unavailable") */
}
#endif
static SRWLOCK g_lw_lock = SRWLOCK_INIT;
static int g_lw_state; static char g_lw_user[24], g_lw_err[24];      /* (g_lw_lock) */
static volatile LONG g_lw_busy;
typedef struct { int ask; char user[24]; char pass[136]; } LwJob;
static void lw_wipe(void *p, size_t n) { volatile unsigned char *v = (volatile unsigned char *)p; while (n--) *v++ = 0; }
static int lw_str(const char *js, const char *key, char *out, int n) {      /* "key": "value" of the lobby's JSON (plain values only) */
    char pat[40]; snprintf(pat, sizeof pat, "\"%s\": \"", key);
    const char *p = strstr(js, pat); int k = 0;
    if (n > 0) out[0] = 0;
    if (!p) return 0;
    for (p += strlen(pat); *p && *p != '"' && k < n - 1; p++) out[k++] = *p;
    out[k] = 0;
    return 1;
}
static DWORD WINAPI lw_thread(void *arg) {
    LwJob *j = (LwJob *)arg;
    char resp[1024], nonce[64], body[1024], err[24] = "unavailable", user[24] = "", st[16] = "";
    int ok = 0;
    if (sk_post_json("/api/nonce", "{}", resp, sizeof resp) == 200 && lw_str(resp, "nonce", nonce, sizeof nonce) && nonce[0]) {
        uint8_t pr[32]; char id[2 * LD_ID + 1], proof[65], esc[2 * sizeof j->pass + 1]; int e = 0;
        hmac_sha256(g_ld_key, LD_KEY, (const uint8_t *)nonce, strlen(nonce), pr);
        for (int i = 0; i < LD_ID; i++) snprintf(id + 2 * i, 3, "%02x", g_ld_id[i]);
        for (int i = 0; i < 32; i++) snprintf(proof + 2 * i, 3, "%02x", pr[i]);
        for (const unsigned char *q = (const unsigned char *)j->pass; *q; q++) {
            if (*q < 0x20) continue;
            if (*q == '"' || *q == '\\') esc[e++] = '\\';
            esc[e++] = (char)*q;
        }
        esc[e] = 0;
        if (j->ask) snprintf(body, sizeof body, "{\"id\": \"%s\", \"nonce\": \"%s\", \"proof\": \"%s\", \"ask\": \"state\"}", id, nonce, proof);
        else snprintf(body, sizeof body, "{\"id\": \"%s\", \"nonce\": \"%s\", \"proof\": \"%s\", \"username\": \"%s\", \"password\": \"%s\"}", id, nonce, proof, j->user, esc);
        if (sk_post_json("/api/link_web", body, resp, sizeof resp) == 200) {
            if (lw_str(resp, "error", err, sizeof err)) ok = 0;
            else if (lw_str(resp, "state", st, sizeof st)) { ok = 1; lw_str(resp, "username", user, sizeof user); err[0] = 0; }
        }
        lw_wipe(body, sizeof body); lw_wipe(esc, sizeof esc);
    }
    int ask = j->ask;
    lw_wipe(j, sizeof *j); free(j);
    AcquireSRWLockExclusive(&g_lw_lock);
    if (ask) { if (ok) { g_lw_state = user[0] ? NET_LINK_LINKED : NET_LINK_NONE; snprintf(g_lw_user, sizeof g_lw_user, "%s", user); } else g_lw_state = NET_LINK_UNKNOWN; }
    else if (ok) { g_lw_state = NET_LINK_LINKED; snprintf(g_lw_user, sizeof g_lw_user, "%s", user); g_lw_err[0] = 0; }
    else { g_lw_state = NET_LINK_FAILED; snprintf(g_lw_err, sizeof g_lw_err, "%s", err); }
    ReleaseSRWLockExclusive(&g_lw_lock);
    if (!ask) say("link account: %s%s", ok ? "linked with the web account " : "not linked: ", ok ? user : err);
    InterlockedExchange(&g_lw_busy, 0);
    return 0;
}
static void lw_start(int ask, const char *user, const char *pass) {
    if (!g_ld_on || InterlockedCompareExchange(&g_lw_busy, 1, 0)) return;
    LwJob *j = (LwJob *)calloc(1, sizeof *j);
    if (!j) { InterlockedExchange(&g_lw_busy, 0); return; }
    j->ask = ask;
    if (user) { int k = 0; for (const char *q = user; *q && k < (int)sizeof j->user - 1; q++) if (isalnum((unsigned char)*q) || *q == '_') j->user[k++] = *q; }
    if (pass) snprintf(j->pass, sizeof j->pass, "%s", pass);
    if (!ask) { AcquireSRWLockExclusive(&g_lw_lock); g_lw_state = NET_LINK_BUSY; ReleaseSRWLockExclusive(&g_lw_lock); }
    HANDLE h = CreateThread(NULL, 0, lw_thread, j, 0, NULL);
    if (h) CloseHandle(h); else { lw_wipe(j, sizeof *j); free(j); InterlockedExchange(&g_lw_busy, 0); }
}
/* (TEST ONLY, a local lobby: SSBU_ONLINE_DEV=1) SSBU_LINK_TEST="<user> <password>": the link asked by itself 15 s after
 * the game is online, then the state asked again; the log's "link account:" lines tell */
static void lw_test_once(uint64_t t) {
    static int step; static uint64_t t0;
    if (step > 2) return;
    const char *e = getenv("SSBU_LINK_TEST"), *dev = getenv("SSBU_ONLINE_DEV");
    if (!e || !*e || !dev || strcmp(dev, "1") || !g_ld_on) { step = 3; return; }
    if (!t0) t0 = t;
    if (step == 0 && t - t0 > 15000) {
        char u[24] = "", pw[136] = ""; const char *sp = strchr(e, ' ');
        if (sp) { snprintf(u, sizeof u, "%.*s", (int)(sp - e), e); snprintf(pw, sizeof pw, "%s", sp + 1); }
        lw_start(0, u, pw); step = 1;
    } else if (step == 1 && t - t0 > 25000) { lw_start(1, NULL, NULL); step = 2; }
    else if (step == 2 && t - t0 > 32000) {
        char u[24], er[24]; int st = net_link_get(u, sizeof u, er, sizeof er);
        say("link account: test: state %d user '%s' err '%s'", st, u, er); step = 3;
    }
}
void net_link_ask(void) { lw_start(1, NULL, NULL); }
void net_link_web(const char *user, const char *pass) { lw_start(0, user, pass); }
int net_link_get(char *user, int un, char *err, int en) {
    AcquireSRWLockShared(&g_lw_lock);
    int st = g_lw_state;
    if (user && un > 0) snprintf(user, (size_t)un, "%s", g_lw_user);
    if (err && en > 0) snprintf(err, (size_t)en, "%s", g_lw_err);
    ReleaseSRWLockShared(&g_lw_lock);
    return st;
}
