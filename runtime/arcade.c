/* The Ranked Room's arcade machines (arcade.h): a small libretro frontend with rollback netplay.
 *
 * One thread runs the core (load, frames, unload: libretro cores are single-threaded). Alone, it paces itself at the
 * core's own rate. Online (two games, inputs relayed by the lobby: net_arc_send_in), each frame:
 *   - this player's buttons go in for frame cur + delay and are sent with the 15 before them (lost datagrams cost nothing);
 *   - the rival's inputs that came in are checked against the ones guessed for them (the last known): a wrong guess loads
 *     the state saved before that frame and plays the frames again, quietly (no picture, no sound), up to now;
 *   - the frame is played with the rival's real input or the guess; the state before it is kept (16 of them);
 *   - more than ARC_ROLL frames ahead of the rival's last input: wait (no frame); ahead of the rival's clock on average:
 *     one frame is held now and then so both games run at the same point (GGPO's way);
 *   - every 120 frames, once all inputs before it are known, a checksum of that frame's state is sent and compared.
 * The picture: the newest frame converted to RGBA (arc_frame: the menu uploads it). The sound: a ring of the core's
 * samples, resampled into the game's own output (arc_mix, from nnaudio), its fill kept near 60 ms. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "arcade.h"
#include "libretro.h"
#include "inflate_mini.h"
#ifndef _WIN32
#include <dirent.h>
#include <sys/stat.h>
#else
#include <direct.h>
#endif

void net_arc_send_in(const uint8_t *body, int n);                      /* net_relay.c: an ARC_IN to the lobby */
int net_media_get(const char *name, const char *out_path, volatile LONG *count, uint32_t most);      /* net_shop.inc: <server>/media/<name> */
int net_sha256_file(const char *path, char hex[65]);

#define ARC_ROLL 8          /* frames played ahead of the rival's last input at most */
#define ARC_STATES 16
#define ARC_HIST 128        /* inputs kept (a power of two) */
#define ARC_DELAY_DEF 2     /* frames of input delay online (SSBU_ARCADE_DELAY, tests only: 0..4) */
static int ARC_DELAY = ARC_DELAY_DEF;

/* ---- paths */
static char g_exe[MAX_PATH + 8], g_dir[MAX_PATH + 32];
static void arc_paths(void) {
    if (g_exe[0]) return;
    DWORD k = GetModuleFileNameA(NULL, g_exe, MAX_PATH);
    while (k && g_exe[k - 1] != '\\' && g_exe[k - 1] != '/') k--;
    g_exe[k] = 0;
#ifndef _WIN32
    for (char *q = g_exe; *q; q++) if (*q == '\\') *q = '/';
#endif
    {   const char *e = getenv("SSBU_ARCADE_DIR");      /* (tests: another folder) */
        if (e && *e) { snprintf(g_dir, sizeof g_dir, "%s", e); CreateDirectoryA(g_dir, NULL); return; } }
    /* the project's folder: the exe is in <project>\build\work (or a build_* folder); its "arcade" folder, else the exe's */
    char up[MAX_PATH + 32]; snprintf(up, sizeof up, "%s", g_exe);
    for (int lv = 0; lv < 3; lv++) {
        char t[MAX_PATH + 48]; snprintf(t, sizeof t, "%sarcade", up);
        DWORD a = GetFileAttributesA(t);
        if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) { snprintf(g_dir, sizeof g_dir, "%s", t); return; }
        size_t L = strlen(up); if (L < 2) break;
        L--; while (L && up[L - 1] != '\\' && up[L - 1] != '/') L--;
        up[L] = 0;
    }
    /* none yet: made in the project's folder (the one with scripts\ in it), else beside the exe */
    snprintf(up, sizeof up, "%s", g_exe);
    for (int lv = 0; lv < 3; lv++) {
        char t[MAX_PATH + 48]; snprintf(t, sizeof t, "%sscripts", up);
        DWORD a = GetFileAttributesA(t);
        if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) break;
        size_t L = strlen(up); if (L < 2) { snprintf(up, sizeof up, "%s", g_exe); break; }
        L--; while (L && up[L - 1] != '\\' && up[L - 1] != '/') L--;
        up[L] = 0;
        if (lv == 2) snprintf(up, sizeof up, "%s", g_exe);
    }
    snprintf(g_dir, sizeof g_dir, "%sarcade", up);
    CreateDirectoryA(g_dir, NULL);
}
const char *arc_dir(void) { arc_paths(); return g_dir; }
static void arc_core_path(int core, char *out, size_t n) {
    arc_paths();
#ifdef _WIN32
    snprintf(out, n, "%sarcade_cores\\%s", g_exe, core == ARC_FBNEO ? "fbneo_libretro.dll" : "snes9x_libretro.dll");
#else
    snprintf(out, n, "%sarcade_cores/%s", g_exe, core == ARC_FBNEO ? "fbneo_libretro.so" : "snes9x_libretro.so");
#endif
}

/* ---- the games in the folder */
static const struct { const char *set, *title; } k_titles[] = {
    {"ssf2t", "Super Street Fighter II Turbo"}, {"ssf2tu", "Super Street Fighter II Turbo"}, {"ssf2xj", "Super Street Fighter II X"},
    {"ssf2", "Super Street Fighter II"}, {"sf2", "Street Fighter II"}, {"sf2ce", "Street Fighter II Champion Edition"},
    {"sf2hf", "Street Fighter II Turbo"}, {"sfa", "Street Fighter Alpha"}, {"sfa2", "Street Fighter Alpha 2"},
    {"sfa3", "Street Fighter Alpha 3"}, {"sfiii3", "Street Fighter III 3rd Strike"}, {"mvsc", "Marvel vs. Capcom"},
    {"msh", "Marvel Super Heroes"}, {"xmvsf", "X-Men vs. Street Fighter"}, {"mshvsf", "Marvel Super Heroes vs. Street Fighter"},
    {"vsav", "Vampire Savior"}, {"dstlk", "Darkstalkers"}, {"kof98", "The King of Fighters '98"}, {"kof2002", "The King of Fighters 2002"},
    {"garou", "Garou: Mark of the Wolves"}, {"samsho2", "Samurai Shodown II"}, {"mslug", "Metal Slug"}, {"mslug2", "Metal Slug 2"},
    {"mslugx", "Metal Slug X"}, {"mslug3", "Metal Slug 3"}, {"tmnt", "Teenage Mutant Ninja Turtles"}, {"simpsons", "The Simpsons"},
    {"ddsom", "Dungeons & Dragons: Shadow over Mystara"}, {"punisher", "The Punisher"}, {"ffight", "Final Fight"}, {"1944", "1944: The Loop Master"},
};
static uint32_t fnv(uint32_t h, const void *p, size_t n) { const uint8_t *b = (const uint8_t *)p; for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 16777619u; } return h; }
static uint32_t file_hash(const char *path, uint32_t h, uint32_t *size) {
    FILE *f = fopen(path, "rb"); if (!f) return h;
    static uint8_t buf[1 << 16]; size_t k;
    while ((k = fread(buf, 1, sizeof buf, f)) > 0) { h = fnv(h, buf, k); if (size) *size += (uint32_t)k; }
    fclose(f);
    return h;
}
static int name_cmp(const void *a, const void *b) { return _stricmp(*(const char *const *)a, *(const char *const *)b); }
static uint32_t dir_hash(const char *dir, uint32_t *size) {      /* a set unpacked in a folder: its files by name */
    char *names[256]; int n = 0;
#ifdef _WIN32
    char pat[MAX_PATH + 64]; snprintf(pat, sizeof pat, "%s\\*", dir);
    WIN32_FIND_DATAA fd; HANDLE fh = FindFirstFileA(pat, &fd);
    if (fh != INVALID_HANDLE_VALUE) { do { if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && n < 256) names[n++] = _strdup(fd.cFileName); } while (FindNextFileA(fh, &fd)); FindClose(fh); }
#else
    DIR *d = opendir(dir); struct dirent *e;
    while (d && (e = readdir(d))) { if (e->d_name[0] != '.' && n < 256) names[n++] = strdup(e->d_name); }
    if (d) closedir(d);
#endif
    qsort(names, (size_t)n, sizeof names[0], name_cmp);
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) {
        char p[MAX_PATH + 128]; snprintf(p, sizeof p, "%s/%s", dir, names[i]);
        char low[96]; snprintf(low, sizeof low, "%s", names[i]); for (char *q = low; *q; q++) if (*q >= 'A' && *q <= 'Z') *q += 32;
        h = fnv(h, low, strlen(low)); h = file_hash(p, h, size);
        free(names[i]);
    }
    return h;
}
static ArcGame g_games[64]; static int g_ngames; static ULONGLONG g_games_at;
static CRITICAL_SECTION g_glock; static volatile LONG g_glock_init;
static void glock(void) { if (!InterlockedCompareExchange(&g_glock_init, 1, 0)) { InitializeCriticalSection(&g_glock); InterlockedExchange(&g_glock_init, 2); } while (g_glock_init != 2) Sleep(0); EnterCriticalSection(&g_glock); }
static void arc_title(ArcGame *g, const char *base) {
    for (size_t i = 0; i < sizeof k_titles / sizeof k_titles[0]; i++) if (!_stricmp(k_titles[i].set, base)) { snprintf(g->title, sizeof g->title, "%s", k_titles[i].title); return; }
    snprintf(g->title, sizeof g->title, "%s", base);
}
static void arc_add(const char *name, int is_dir) {
    if (g_ngames >= 64 || name[0] == '.') return;
    char base[80]; snprintf(base, sizeof base, "%s", name);
    char *dot = is_dir ? NULL : strrchr(base, '.');
    const char *ext = dot ? dot + 1 : "";
    int core;
    if (is_dir) { if (!_stricmp(base, "system") || !_stricmp(base, "saves")) return; core = ARC_FBNEO; }
    else if (!_stricmp(ext, "zip") || !_stricmp(ext, "7z")) core = ARC_FBNEO;
    else if (!_stricmp(ext, "sfc") || !_stricmp(ext, "smc")) core = ARC_SNES;
    else return;
    if (dot) *dot = 0;
    for (int i = 0; i < g_ngames; i++) {                 /* (a set both zipped and unpacked: the zip) */
        char b2[80]; snprintf(b2, sizeof b2, "%s", g_games[i].file); char *d2 = strrchr(b2, '.'); if (d2) *d2 = 0;
        if (!_stricmp(b2, base) && g_games[i].core == core) return;
    }
    ArcGame *g = &g_games[g_ngames];
    memset(g, 0, sizeof *g);
    snprintf(g->file, sizeof g->file, "%s", name); g->core = core;
    char p[MAX_PATH + 128]; snprintf(p, sizeof p, "%s/%s", g_dir, name);
    g->hash = is_dir ? dir_hash(p, &g->size) : file_hash(p, 2166136261u, &g->size);
    if (core == ARC_SNES) { snprintf(g->title, sizeof g->title, "%s", base); for (char *q = g->title; *q; q++) if (*q == '_') *q = ' '; }
    else arc_title(g, base);
    g_ngames++;
}
/* (2026-12-15: the owner's ssf2t was a loose folder: FBNeo only reads zips) a set unpacked in a folder gets its <name>.zip
 * beside it, made here: stored (no compression), the files by name, fixed dates, so the same files always make the very
 * same zip (two players' hashes agree). Remade when the folder changes (system\<name>.made keeps its folder hash); a zip
 * of the player's own (no .made) is never touched. */
static uint32_t crc32_upd(uint32_t c, const uint8_t *p, size_t n) {
    static uint32_t t[256]; static int init;
    if (!init) { for (uint32_t i = 0; i < 256; i++) { uint32_t k = i; for (int j = 0; j < 8; j++) k = k & 1 ? 0xEDB88320u ^ (k >> 1) : k >> 1; t[i] = k; } init = 1; }
    c = ~c; for (size_t i = 0; i < n; i++) c = t[(c ^ p[i]) & 255] ^ (c >> 8); return ~c;
}
static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v & 0xFFFF); put16(p + 2, v >> 16); }
static int zip_folder(const char *dir, const char *zip) {
    char *names[256]; int n = 0;
#ifdef _WIN32
    char pat[MAX_PATH + 64]; snprintf(pat, sizeof pat, "%s\\*", dir);
    WIN32_FIND_DATAA fd; HANDLE fh = FindFirstFileA(pat, &fd);
    if (fh != INVALID_HANDLE_VALUE) { do { if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && n < 256) names[n++] = _strdup(fd.cFileName); } while (FindNextFileA(fh, &fd)); FindClose(fh); }
#else
    DIR *d = opendir(dir); struct dirent *e;
    while (d && (e = readdir(d))) { char q[MAX_PATH + 128]; struct stat st; snprintf(q, sizeof q, "%s/%s", dir, e->d_name); if (e->d_name[0] != '.' && n < 256 && !stat(q, &st) && S_ISREG(st.st_mode)) names[n++] = strdup(e->d_name); }
    if (d) closedir(d);
#endif
    if (!n) return 0;
    qsort(names, (size_t)n, sizeof *names, name_cmp);
    char tmp[MAX_PATH + 96]; snprintf(tmp, sizeof tmp, "%s.part", zip);
    FILE *o = fopen(tmp, "wb");
    uint8_t *cd = (uint8_t *)malloc((size_t)n * (46 + 256)); size_t cdn = 0; uint32_t off = 0; int ok = o && cd;
    for (int i = 0; i < n && ok; i++) {
        char p[MAX_PATH + 128]; snprintf(p, sizeof p, "%s/%s", dir, names[i]);
        FILE *f = fopen(p, "rb"); uint8_t *buf = NULL; long sz = 0;
        if (f && !fseek(f, 0, SEEK_END) && (sz = ftell(f)) >= 0 && sz < (256L << 20) && !fseek(f, 0, SEEK_SET) && (buf = (uint8_t *)malloc((size_t)sz + 1)) && fread(buf, 1, (size_t)sz, f) == (size_t)sz) {
            uint32_t crc = crc32_upd(0, buf, (size_t)sz); size_t nl = strlen(names[i]); if (nl > 255) nl = 255;
            uint8_t h[30]; memset(h, 0, sizeof h);
            put32(h, 0x04034b50); put16(h + 4, 10); put16(h + 10, 0); put16(h + 12, 0x21);      /* (stored, 1980-01-01) */
            put32(h + 14, crc); put32(h + 18, (uint32_t)sz); put32(h + 22, (uint32_t)sz); put16(h + 26, (unsigned)nl);
            ok = fwrite(h, 1, 30, o) == 30 && fwrite(names[i], 1, nl, o) == nl && fwrite(buf, 1, (size_t)sz, o) == (size_t)sz;
            uint8_t *c = cd + cdn; memset(c, 0, 46);
            put32(c, 0x02014b50); put16(c + 4, 20); put16(c + 6, 10); put16(c + 14, 0x21);
            put32(c + 16, crc); put32(c + 20, (uint32_t)sz); put32(c + 24, (uint32_t)sz); put16(c + 28, (unsigned)nl); put32(c + 42, off);
            memcpy(c + 46, names[i], nl); cdn += 46 + nl;
            off += 30 + (uint32_t)nl + (uint32_t)sz;
        } else ok = 0;
        free(buf); if (f) fclose(f);
    }
    if (ok) {
        uint8_t eo[22]; memset(eo, 0, sizeof eo);
        put32(eo, 0x06054b50); put16(eo + 8, (unsigned)n); put16(eo + 10, (unsigned)n); put32(eo + 12, (uint32_t)cdn); put32(eo + 16, off);
        ok = fwrite(cd, 1, cdn, o) == cdn && fwrite(eo, 1, 22, o) == 22;
    }
    if (o && fclose(o)) ok = 0;
    if (ok) { DeleteFileA(zip); ok = MoveFileA(tmp, zip) != 0; }
    if (!ok) DeleteFileA(tmp);
    for (int i = 0; i < n; i++) free(names[i]);
    free(cd);
    printf("arcade: %s made from its folder (%d files): %s\n", zip, n, ok ? "ok" : "FAILED"); fflush(stdout);
    return ok;
}
static void zip_sets(void) {                            /* every set folder (not system / saves): its zip, made or remade */
    char *dirs[64]; int n = 0;
#ifdef _WIN32
    char pat[MAX_PATH + 64]; snprintf(pat, sizeof pat, "%s\\*", g_dir);
    WIN32_FIND_DATAA fd; HANDLE fh = FindFirstFileA(pat, &fd);
    if (fh != INVALID_HANDLE_VALUE) { do { if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] != '.' && n < 64) dirs[n++] = _strdup(fd.cFileName); } while (FindNextFileA(fh, &fd)); FindClose(fh); }
#else
    DIR *dd = opendir(g_dir); struct dirent *e;
    while (dd && (e = readdir(dd))) { char q[MAX_PATH + 128]; struct stat st; snprintf(q, sizeof q, "%s/%s", g_dir, e->d_name); if (e->d_name[0] != '.' && n < 64 && !stat(q, &st) && S_ISDIR(st.st_mode)) dirs[n++] = strdup(e->d_name); }
    if (dd) closedir(dd);
#endif
    char sys[MAX_PATH + 32]; snprintf(sys, sizeof sys, "%s/system", g_dir); CreateDirectoryA(sys, NULL);
    for (int i = 0; i < n; i++) {
        if (_stricmp(dirs[i], "system") && _stricmp(dirs[i], "saves") && strlen(dirs[i]) < 60) {
            char dir[MAX_PATH + 96], zip[MAX_PATH + 96], made[MAX_PATH + 96];
            snprintf(dir, sizeof dir, "%s/%s", g_dir, dirs[i]); snprintf(zip, sizeof zip, "%s/%s.zip", g_dir, dirs[i]); snprintf(made, sizeof made, "%s/%s.made", sys, dirs[i]);
            uint32_t sz = 0, h = dir_hash(dir, &sz), was = 0;
            int have_zip = GetFileAttributesA(zip) != INVALID_FILE_ATTRIBUTES;
            FILE *m = fopen(made, "rb"); int mine = m != NULL; if (m) { if (fscanf(m, "%x", &was) != 1) was = 0; fclose(m); }
            if (sz && (!have_zip || (mine && was != h)) && zip_folder(dir, zip)) { m = fopen(made, "wb"); if (m) { fprintf(m, "%08x\n", h); fclose(m); } }
        }
        free(dirs[i]);
    }
}
int arc_games(ArcGame *out, int max) {
    arc_paths();
    glock();
    ULONGLONG now = GetTickCount64();
    if (!g_games_at || now - g_games_at > 2000) {
        g_games_at = now; g_ngames = 0;
        zip_sets();
        /* zips and ROM files first, then unpacked sets */
        for (int pass = 0; pass < 2; pass++) {
#ifdef _WIN32
            char pat[MAX_PATH + 64]; snprintf(pat, sizeof pat, "%s\\*", g_dir);
            WIN32_FIND_DATAA fd; HANDLE fh = FindFirstFileA(pat, &fd);
            if (fh != INVALID_HANDLE_VALUE) { do { int d = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0; if (d == pass) arc_add(fd.cFileName, d); } while (FindNextFileA(fh, &fd)); FindClose(fh); }
#else
            DIR *dd = opendir(g_dir); struct dirent *e;
            while (dd && (e = readdir(dd))) { char p[MAX_PATH + 128]; snprintf(p, sizeof p, "%s/%s", g_dir, e->d_name); struct stat st; int d = !stat(p, &st) && S_ISDIR(st.st_mode); if (d == pass) arc_add(e->d_name, d); }
            if (dd) closedir(dd);
#endif
        }
    }
    int n = g_ngames < max ? g_ngames : max;
    memcpy(out, g_games, sizeof *out * (size_t)n);
    LeaveCriticalSection(&g_glock);
    return n;
}

/* ---- the cores: from the club's server (media/arc_<core>.zip: one file in it), checked against the pinned SHA-256 */
static const char *const k_core_zip[ARC_NCORES] = {
#ifdef _WIN32
    "arc_fbneo_win.zip", "arc_snes9x_win.zip"
#else
    "arc_fbneo_linux.zip", "arc_snes9x_linux.zip"
#endif
};
static const char *const k_core_sha[ARC_NCORES] = {
#ifdef _WIN32
    "4b1b903f2f6da31a8d958abe3bb619bd22b9a921384095c5378d978980d47e25", "86d5a6c2aaef4635cbadbd1a672632af17171df09f3b3a4d2a55c4a0536ef040"
#else                                                   /* (2026-12-15) the buildbot's Linux x86_64 builds (glibc 2.17 and newer) */
    "8af94b606e4e56ba8ce8d4bc305f0effffd3c275a6aabb61d712f003b919d654", "ad83043f394df66d635b5e44c8038b2906ffbe737c8d0cef19fdf5d8c8edfcae"
#endif
};
static volatile LONG g_core_st[ARC_NCORES], g_core_bytes[ARC_NCORES];
static int core_ok(int core) {
    char p[MAX_PATH + 64]; arc_core_path(core, p, sizeof p);
    if (GetFileAttributesA(p) == INVALID_FILE_ATTRIBUTES) return 0;
    if (!k_core_sha[core][0]) return 1;
    static int checked[ARC_NCORES];
    if (checked[core]) return checked[core] > 0;
    char hex[65] = ""; net_sha256_file(p, hex);
    checked[core] = !_stricmp(hex, k_core_sha[core]) ? 1 : -1;
    if (checked[core] < 0) printf("arcade: %s is not the expected file (sha256 %s): fetched again\n", p, hex);
    return checked[core] > 0;
}
static int unzip_one(const char *zip, const char *out) {      /* a zip of one file (stored or deflated, sizes in its header) */
    FILE *f = fopen(zip, "rb"); if (!f) return 0;
    fseek(f, 0, SEEK_END); long L = ftell(f); fseek(f, 0, SEEK_SET);
    if (L < 30 || L > (200l << 20)) { fclose(f); return 0; }
    uint8_t *z = (uint8_t *)malloc((size_t)L); if (!z) { fclose(f); return 0; }
    size_t got = fread(z, 1, (size_t)L, f); fclose(f);
    int ok = 0;
    if (got == (size_t)L && z[0] == 'P' && z[1] == 'K' && z[2] == 3 && z[3] == 4) {
        int method = z[8] | z[9] << 8;
        uint32_t csz = z[18] | z[19] << 8 | z[20] << 16 | (uint32_t)z[21] << 24, usz = z[22] | z[23] << 8 | z[24] << 16 | (uint32_t)z[25] << 24;
        int nl = z[26] | z[27] << 8, el = z[28] | z[29] << 8;
        size_t at = 30 + (size_t)nl + (size_t)el;
        if (at + csz <= (size_t)L && usz > 0 && usz < (300u << 20)) {
            uint8_t *o = (uint8_t *)malloc(usz);
            long n = !o ? -1 : method == 0 ? (memcpy(o, z + at, usz < csz ? usz : csz), (long)(usz < csz ? usz : csz)) : method == 8 ? inflate_mini(z + at, csz, o, usz) : -1;
            if (n == (long)usz) {
                char tmp[MAX_PATH + 80]; snprintf(tmp, sizeof tmp, "%s.part", out);
                FILE *w = fopen(tmp, "wb");
                if (w) { ok = fwrite(o, 1, usz, w) == usz; fclose(w); }
                if (ok) { DeleteFileA(out); ok = MoveFileA(tmp, out) != 0; }
                if (!ok) DeleteFileA(tmp);
            }
            free(o);
        }
    }
    free(z);
    return ok;
}
static DWORD WINAPI core_thread(void *arg) {
    int core = (int)(intptr_t)arg;
    char dll[MAX_PATH + 64], zip[MAX_PATH + 80], dir[MAX_PATH + 32];
    arc_core_path(core, dll, sizeof dll);
    snprintf(dir, sizeof dir, "%sarcade_cores", g_exe); CreateDirectoryA(dir, NULL);
    snprintf(zip, sizeof zip, "%s.zip.part", dll);
    int st = net_media_get(k_core_zip[core], zip, &g_core_bytes[core], 120u << 20);
    int ok = st == 200 && unzip_one(zip, dll);
    DeleteFileA(zip);
    if (ok && k_core_sha[core][0]) {
        char hex[65] = ""; net_sha256_file(dll, hex);
        if (_stricmp(hex, k_core_sha[core])) { printf("arcade: the downloaded %s is not the expected file (%s): removed\n", dll, hex); DeleteFileA(dll); ok = 0; }
    }
    printf("arcade: the emulator %s: %s (HTTP %d, %ld bytes)\n", k_core_zip[core], ok ? "here" : "not fetched", st, (long)g_core_bytes[core]); fflush(stdout);
    InterlockedExchange(&g_core_st[core], ok ? 2 : -1);
    return 0;
}
int arc_core_status(int core, float *mb) {
    if (core < 0 || core >= ARC_NCORES) return -1;
    if (mb) *mb = g_core_bytes[core] / 1048576.0f;
    if (g_core_st[core] == 1) return 1;
    if (g_core_st[core] == 2) return 2;
    if (core_ok(core)) { InterlockedExchange(&g_core_st[core], 2); return 2; }
    return g_core_st[core] == -1 ? -1 : 0;
}
void arc_core_fetch(int core) {
    if (core < 0 || core >= ARC_NCORES) return;
    if (InterlockedCompareExchange(&g_core_st[core], 1, 0) != 0 && InterlockedCompareExchange(&g_core_st[core], 1, -1) != -1) return;
    arc_paths();
    g_core_bytes[core] = 0;
    HANDLE t = CreateThread(NULL, 0, core_thread, (void *)(intptr_t)core, 0, NULL);
    if (t) CloseHandle(t); else InterlockedExchange(&g_core_st[core], -1);
}

/* ---- the core's functions */
typedef struct {
    HMODULE lib;
    void (*init)(void); void (*deinit)(void); unsigned (*api)(void);
    void (*get_info)(struct retro_system_info *); void (*get_av)(struct retro_system_av_info *);
    void (*set_env)(retro_environment_t); void (*set_video)(retro_video_refresh_t); void (*set_audio)(retro_audio_sample_t);
    void (*set_audio_batch)(retro_audio_sample_batch_t); void (*set_poll)(retro_input_poll_t); void (*set_state)(retro_input_state_t);
    void (*set_port)(unsigned, unsigned); void (*run)(void); size_t (*ser_size)(void); bool (*ser)(void *, size_t); bool (*unser)(const void *, size_t);
    bool (*load)(const struct retro_game_info *); void (*unload)(void);
} Core;
static Core C;

/* ---- the session (the core's thread owns everything here but the parts under g_lock) */
static CRITICAL_SECTION g_lock; static volatile LONG g_lock_init;
static void lock(void) { if (!InterlockedCompareExchange(&g_lock_init, 1, 0)) { InitializeCriticalSection(&g_lock); InterlockedExchange(&g_lock_init, 2); } while (g_lock_init != 2) Sleep(0); EnterCriticalSection(&g_lock); }
static void unlock(void) { LeaveCriticalSection(&g_lock); }
static volatile LONG g_on, g_stop;
static HANDLE g_thread;
static ArcStatus g_st;                                  /* (g_lock) */
static ArcGame g_game; static int g_side; static uint32_t g_session;
static enum retro_pixel_format g_fmt = RETRO_PIXEL_FORMAT_0RGB1555;
static double g_fps = 60.0, g_rate = 48000.0; static float g_aspect = 4.0f / 3.0f;
static int g_quiet;                                     /* resimulating: no picture, no sound */
static uint16_t g_in[2];                                /* the inputs of the frame being played */
static volatile LONG g_pad;                             /* this player's buttons (arc_pad) */
static char g_sysdir[MAX_PATH + 48], g_savedir[MAX_PATH + 48];
/* the picture */
static uint8_t *g_vid; static int g_vw, g_vh; static unsigned g_vgen;      /* (g_lock) */
/* the sound: stereo int16 at the core's rate */
#define ARC_RING (1 << 16)
static int16_t g_ring[ARC_RING * 2]; static volatile LONG g_rw, g_rr;      /* frames written / read (wrapping) */
/* the net */
typedef struct { uint8_t p[96]; int n; } Pkt;
static Pkt g_rx[64]; static int g_rxn;                  /* (g_lock) received ARC_IN bodies */
static uint16_t g_lin[ARC_HIST], g_rin[ARC_HIST], g_used[ARC_HIST];
static int g_cur, g_rlast, g_rcur;                      /* next frame to play; the rival's last input (contiguous); the rival's frame */
static ULONGLONG g_sent_at[ARC_HIST], g_last_rx;
static uint8_t *g_states[ARC_STATES]; static size_t g_ssize;
static uint32_t g_crc_mine[8], g_crc_f[8];

static char g_missing[160]; static int g_nmissing;      /* (FBNeo: "ROM at index 7 with name sfx.13m and CRC 0x.. is required") */
static void core_log(enum retro_log_level level, const char *fmt, ...) {
    if (level < RETRO_LOG_WARN) return;
    char b[400]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    {   const char *w = strstr(b, " with name "); char nm[64];
        if (w && strstr(b, "is required") && sscanf(w + 11, "%63s", nm) == 1) {
            size_t L0 = strlen(g_missing);
            if (L0 + strlen(nm) + 3 < sizeof g_missing) snprintf(g_missing + L0, sizeof g_missing - L0, "%s%s", g_nmissing ? ", " : "", nm);
            g_nmissing++;
        } }
    size_t L = strlen(b); while (L && (b[L - 1] == '\n' || b[L - 1] == '\r')) b[--L] = 0;
    printf("arcade: core: %s\n", b); fflush(stdout);
}
static bool core_env(unsigned cmd, void *data) {
    switch (cmd) {
    case RETRO_ENVIRONMENT_GET_CAN_DUPE: if (data) *(bool *)data = true; return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: {
        enum retro_pixel_format f = *(const enum retro_pixel_format *)data;
        if (f != RETRO_PIXEL_FORMAT_XRGB8888 && f != RETRO_PIXEL_FORMAT_RGB565 && f != RETRO_PIXEL_FORMAT_0RGB1555) return false;
        g_fmt = f; return true; }
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: *(const char **)data = g_sysdir; return true;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char **)data = g_savedir; return true;
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: ((struct retro_log_callback *)data)->log = core_log; return true;
    case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS: return true;
    case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION: if (data) *(unsigned *)data = 0; return true;
    case RETRO_ENVIRONMENT_SET_VARIABLES: case RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME: case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
    case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO: case RETRO_ENVIRONMENT_SET_PERFORMANCE_LEVEL: case RETRO_ENVIRONMENT_SET_SUBSYSTEM_INFO:
    case RETRO_ENVIRONMENT_SET_MEMORY_MAPS: case RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS: case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY:
        return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: return false;
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: if (data) *(bool *)data = false; return true;
    case RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE: if (data) *(int *)data = 3; return true;      /* (always both: told to skip them while playing frames again, Snes9x's state came out 1 byte different; the frontend drops them itself) */
    case RETRO_ENVIRONMENT_GET_SAVESTATE_CONTEXT: if (data) *(int *)data = g_side >= 0 ? RETRO_SAVESTATE_CONTEXT_ROLLBACK_NETPLAY : RETRO_SAVESTATE_CONTEXT_NORMAL; return true;
    case RETRO_ENVIRONMENT_SET_GEOMETRY: {
        const struct retro_game_geometry *g = (const struct retro_game_geometry *)data;
        if (g && g->base_height) g_aspect = g->aspect_ratio > 0 ? g->aspect_ratio : (float)g->base_width / g->base_height;
        return true; }
    case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO: {
        const struct retro_system_av_info *a = (const struct retro_system_av_info *)data;
        if (a) { if (a->timing.fps > 1) g_fps = a->timing.fps; if (a->timing.sample_rate > 1000) g_rate = a->timing.sample_rate;
                 if (a->geometry.base_height) g_aspect = a->geometry.aspect_ratio > 0 ? a->geometry.aspect_ratio : (float)a->geometry.base_width / a->geometry.base_height; }
        return true; }
    case RETRO_ENVIRONMENT_SET_MESSAGE: { const struct retro_message *m = (const struct retro_message *)data; if (m && m->msg) printf("arcade: core says: %s\n", m->msg); return true; }
    default: return false;
    }
}
static void core_video(const void *data, unsigned w, unsigned h, size_t pitch) {
    if (g_quiet || !data || !w || !h || w > 2048 || h > 2048) return;
    lock();
    if (!g_vid || (int)w != g_vw || (int)h != g_vh) { free(g_vid); g_vid = (uint8_t *)malloc((size_t)w * h * 4); g_vw = (int)w; g_vh = (int)h; }
    if (g_vid) {
        for (unsigned y = 0; y < h; y++) {
            const uint8_t *s = (const uint8_t *)data + y * pitch; uint8_t *d = g_vid + (size_t)y * w * 4;
            if (g_fmt == RETRO_PIXEL_FORMAT_XRGB8888) for (unsigned x = 0; x < w; x++) { uint32_t v = ((const uint32_t *)s)[x]; d[0] = (uint8_t)(v >> 16); d[1] = (uint8_t)(v >> 8); d[2] = (uint8_t)v; d[3] = 255; d += 4; }
            else if (g_fmt == RETRO_PIXEL_FORMAT_RGB565) for (unsigned x = 0; x < w; x++) { uint16_t v = ((const uint16_t *)s)[x]; uint8_t r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31; d[0] = (uint8_t)(r << 3 | r >> 2); d[1] = (uint8_t)(g << 2 | g >> 4); d[2] = (uint8_t)(b << 3 | b >> 2); d[3] = 255; d += 4; }
            else for (unsigned x = 0; x < w; x++) { uint16_t v = ((const uint16_t *)s)[x]; uint8_t r = (v >> 10) & 31, g = (v >> 5) & 31, b = v & 31; d[0] = (uint8_t)(r << 3 | r >> 2); d[1] = (uint8_t)(g << 3 | g >> 2); d[2] = (uint8_t)(b << 3 | b >> 2); d[3] = 255; d += 4; }
        }
        g_vgen++;
    }
    unlock();
}
static size_t core_audio_batch(const int16_t *data, size_t frames) {
    if (g_quiet) return frames;
    LONG w = g_rw, r = g_rr;
    for (size_t i = 0; i < frames; i++) {
        if ((LONG)(w - r) >= ARC_RING - 1) break;           /* (full: the newest are dropped) */
        g_ring[(w & (ARC_RING - 1)) * 2] = data[i * 2]; g_ring[(w & (ARC_RING - 1)) * 2 + 1] = data[i * 2 + 1]; w++;
    }
    InterlockedExchange(&g_rw, w);
    return frames;
}
static void core_audio(int16_t l, int16_t r) { int16_t s[2] = {l, r}; core_audio_batch(s, 1); }
static void core_poll(void) {}
static int16_t core_input(unsigned port, unsigned device, unsigned index, unsigned id) {
    (void)index;
    if (port > 1 || (device & RETRO_DEVICE_MASK) != RETRO_DEVICE_JOYPAD) return 0;
    if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return (int16_t)g_in[port];
    return id < 16 ? (int16_t)((g_in[port] >> id) & 1) : 0;
}
#define SYM(f, n) (*(void **)&C.f = (void *)GetProcAddress(C.lib, n))
static int core_open(int core) {
    char p[MAX_PATH + 64]; arc_core_path(core, p, sizeof p);
    memset(&C, 0, sizeof C);
    C.lib = LoadLibraryA(p);
    if (!C.lib) { printf("arcade: %s could not be loaded\n", p); return 0; }
    SYM(init, "retro_init"); SYM(deinit, "retro_deinit"); SYM(api, "retro_api_version"); SYM(get_info, "retro_get_system_info");
    SYM(get_av, "retro_get_system_av_info"); SYM(set_env, "retro_set_environment"); SYM(set_video, "retro_set_video_refresh");
    SYM(set_audio, "retro_set_audio_sample"); SYM(set_audio_batch, "retro_set_audio_sample_batch"); SYM(set_poll, "retro_set_input_poll");
    SYM(set_state, "retro_set_input_state"); SYM(set_port, "retro_set_controller_port_device"); SYM(run, "retro_run");
    SYM(ser_size, "retro_serialize_size"); SYM(ser, "retro_serialize"); SYM(unser, "retro_unserialize"); SYM(load, "retro_load_game");
    SYM(unload, "retro_unload_game");
    if (!(C.init && C.deinit && C.get_av && C.set_env && C.set_video && C.set_audio_batch && C.set_poll && C.set_state && C.run && C.load && C.unload && C.ser && C.unser && C.ser_size)) {
        printf("arcade: %s is no libretro core\n", p); FreeLibrary(C.lib); C.lib = NULL; return 0;
    }
    C.set_env(core_env); C.init();
    C.set_video(core_video); if (C.set_audio) C.set_audio(core_audio); C.set_audio_batch(core_audio_batch); C.set_poll(core_poll); C.set_state(core_input);
    return 1;
}
static void core_close(void) {
    if (!C.lib) return;
    C.deinit(); FreeLibrary(C.lib); C.lib = NULL;
}

static void st_msg(const char *fmt, ...) {
    char b[240]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    lock(); snprintf(g_st.msg, sizeof g_st.msg, "%s", b); unlock();
    printf("arcade: %s\n", b); fflush(stdout);
}
static double now_s(void) { LARGE_INTEGER f, t; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t); return (double)t.QuadPart / (double)f.QuadPart; }
static void wait_until(double t) {
    for (;;) { double d = t - now_s(); if (d <= 0) return; if (d > 0.002) Sleep((DWORD)((d - 0.0015) * 1000)); else Sleep(0); }
}
static void s32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static uint32_t g32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

/* ARC_IN body: session u32, side u8, frame u32 (this game's newest input), n u8, n x u16 (frames frame-n+1 .. frame),
 * ack u32 (the rival's newest input this game has, +1; 0 none), cur u32 (this game's frame now), crc frame u32, crc u32 */
static void net_send(void) {
    uint8_t p[96]; int newest = g_cur + ARC_DELAY - 1, n = newest + 1 < 16 ? newest + 1 : 16;
    s32(p, g_session); p[4] = (uint8_t)g_side; s32(p + 5, (uint32_t)newest); p[9] = (uint8_t)n;
    for (int k = 0; k < n; k++) { int f = newest - n + 1 + k; p[10 + 2 * k] = (uint8_t)(g_lin[f & (ARC_HIST - 1)] >> 8); p[11 + 2 * k] = (uint8_t)g_lin[f & (ARC_HIST - 1)]; }
    int o = 10 + 2 * n;
    s32(p + o, (uint32_t)(g_rlast + 1)); s32(p + o + 4, (uint32_t)g_cur);
    int c = 0; for (int k = 1; k < 8; k++) if (g_crc_f[k] > g_crc_f[c]) c = k;      /* (the newest checksum) */
    s32(p + o + 8, g_crc_f[c]); s32(p + o + 12, g_crc_mine[c]);
    net_arc_send_in(p, o + 16);
}
static int net_take(int *rb) {          /* the inputs that came: -> 1 when any did; *rb = the first frame guessed wrong (or -1) */
    Pkt in[64]; int n;
    lock(); n = g_rxn; memcpy(in, g_rx, sizeof in[0] * (size_t)n); g_rxn = 0; unlock();
    *rb = -1;
    for (int i = 0; i < n; i++) {
        const uint8_t *p = in[i].p; int len = in[i].n;
        if (len < 10 || g32(p) != g_session || p[4] == g_side) continue;
        int newest = (int)g32(p + 5), k = p[9], o = 10 + 2 * k;
        if (k > 16 || len < o + 16) continue;
        g_last_rx = GetTickCount64();
        for (int j = 0; j < k; j++) {
            int f = newest - k + 1 + j;
            if (f != g_rlast + 1) continue;             /* (only the next one: the rival's inputs come in order) */
            uint16_t v = (uint16_t)(p[10 + 2 * j] << 8 | p[11 + 2 * j]);
            g_rin[f & (ARC_HIST - 1)] = v; g_rlast = f;
            if (f < g_cur && g_used[f & (ARC_HIST - 1)] != v && (*rb < 0 || f < *rb)) *rb = f;
        }
        int ack = (int)g32(p + o) - 1, rc = (int)g32(p + o + 4);
        if (rc > g_rcur) g_rcur = rc;
        if (ack >= 0 && g_sent_at[ack & (ARC_HIST - 1)]) {
            int ms = (int)(GetTickCount64() - g_sent_at[ack & (ARC_HIST - 1)]); g_sent_at[ack & (ARC_HIST - 1)] = 0;
            lock(); g_st.ping_ms = g_st.ping_ms ? (g_st.ping_ms * 7 + ms) / 8 : ms; unlock();
        }
        uint32_t cf = g32(p + o + 8), cr = g32(p + o + 12);
        if (cf) for (int c = 0; c < 8; c++) if (g_crc_f[c] == cf && g_crc_mine[c] != cr) {
            g_crc_f[c] = 0; lock(); g_st.desyncs++; unlock();
            printf("arcade: the two games differ at frame %u (checksums %08x / %08x)\n", cf, g_crc_mine[c], cr); fflush(stdout);
        }
    }
    return n > 0;
}
static void play(int f, int save) {                     /* frame f: the state before it kept, then played */
    if (save && g_ssize) C.ser(g_states[f % ARC_STATES], g_ssize);
    uint16_t mine = g_lin[f & (ARC_HIST - 1)], theirs;
    if (g_side < 0) theirs = 0;
    else { theirs = f <= g_rlast ? g_rin[f & (ARC_HIST - 1)] : g_rlast >= 0 ? g_rin[g_rlast & (ARC_HIST - 1)] : 0; g_used[f & (ARC_HIST - 1)] = theirs; }
    int me = g_side < 0 ? 0 : g_side;
    g_in[me] = mine; g_in[1 - me] = theirs;
    C.run();
}
static DWORD WINAPI arc_thread(void *arg) {
    (void)arg;
    char path[MAX_PATH + 160];
    snprintf(g_sysdir, sizeof g_sysdir, "%s/system", g_dir); CreateDirectoryA(g_sysdir, NULL);
    snprintf(g_savedir, sizeof g_savedir, "%s/saves", g_dir); CreateDirectoryA(g_savedir, NULL);
    snprintf(path, sizeof path, "%s/%s", g_dir, g_game.file);
    {   DWORD a = GetFileAttributesA(path);                  /* (a set unpacked in a folder: FBNeo finds it by the zip's name) */
        if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) snprintf(path, sizeof path, "%s/%s.zip", g_dir, g_game.file); }
#ifdef _WIN32
    for (char *q = path; *q; q++) if (*q == '/') *q = '\\';
    for (char *q = g_sysdir; *q; q++) if (*q == '/') *q = '\\';
    for (char *q = g_savedir; *q; q++) if (*q == '/') *q = '\\';
#endif
    g_fps = 60.0; g_rate = 48000.0; g_aspect = 4.0f / 3.0f; g_fmt = RETRO_PIXEL_FORMAT_0RGB1555;
    if (!core_open(g_game.core)) { st_msg("The emulator could not be started"); goto out; }
    struct retro_game_info gi; memset(&gi, 0, sizeof gi); gi.path = path;
    g_missing[0] = 0; g_nmissing = 0;
    int loaded = C.load(&gi);
    if (g_nmissing) {                                   /* (the set lacks files: say which, not FBNeo's white page) */
        st_msg("%s lacks %d file%s:\n%s\nPut them in its folder or its .zip in your arcade folder (a clone also needs its parent's .zip beside it).", g_game.file, g_nmissing, g_nmissing > 1 ? "s" : "", g_missing);
        if (loaded) C.unload();
        core_close(); goto out;
    }
    if (!loaded) { st_msg("%s did not load: is it the right file? (%s)", g_game.title, g_game.file); core_close(); goto out; }
    {   struct retro_system_av_info av; memset(&av, 0, sizeof av); C.get_av(&av);
        if (av.timing.fps > 1) g_fps = av.timing.fps; if (av.timing.sample_rate > 1000) g_rate = av.timing.sample_rate;
        if (av.geometry.base_height) g_aspect = av.geometry.aspect_ratio > 0 ? av.geometry.aspect_ratio : (float)av.geometry.base_width / av.geometry.base_height; }
    if (C.set_port) { C.set_port(0, RETRO_DEVICE_JOYPAD); C.set_port(1, RETRO_DEVICE_JOYPAD); }
    g_ssize = 0;
    if (g_side >= 0) {
        C.run();                                          /* (some cores know their state's size only after a frame; both games do this one) */
        g_ssize = C.ser_size();
        for (int i = 0; i < ARC_STATES; i++) g_states[i] = g_ssize ? (uint8_t *)malloc(g_ssize) : NULL;
        if (!g_ssize || !g_states[ARC_STATES - 1]) { st_msg("This game cannot be played online (no save states)"); C.unload(); core_close(); goto out; }
    }
    printf("arcade: %s (%s) running: %.2f fps, %.0f Hz sound, state %u KB, %s\n", g_game.title, g_game.file, g_fps, g_rate, (unsigned)(g_ssize / 1024),
           g_side < 0 ? "alone" : g_side == 0 ? "online, player 1" : "online, player 2"); fflush(stdout);
    lock(); g_st.on = 1; g_st.delay = g_side >= 0 ? ARC_DELAY : 0; snprintf(g_st.msg, sizeof g_st.msg, "%s", ""); unlock();
    memset(g_lin, 0, sizeof g_lin); memset(g_rin, 0, sizeof g_rin); memset(g_used, 0, sizeof g_used); memset(g_sent_at, 0, sizeof g_sent_at);
    memset(g_crc_f, 0, sizeof g_crc_f); memset(g_crc_mine, 0, sizeof g_crc_mine);
    {   const char *e = getenv("SSBU_ARCADE_DELAY"); ARC_DELAY = e && *e >= '0' && *e <= '4' ? *e - '0' : ARC_DELAY_DEF; }
    g_cur = 0; g_rlast = ARC_DELAY - 1; g_rcur = 0; g_last_rx = GetTickCount64();      /* (the first frames of both: no input) */
    {   double t = now_s(), per = 1.0 / g_fps; int held = 0, adv_n = 0; double adv_sum = 0; int next_crc = 120, rbs = 0, stall_since = 0;
        while (!g_stop) {
            t += per; wait_until(t);
            if (now_s() - t > 0.25) t = now_s();         /* (a long hitch: no catching up) */
            uint16_t pad = (uint16_t)g_pad;
            {   static int tp = -1; if (tp < 0) { const char *e = getenv("SSBU_ARCADE_TEST_PAD"); tp = e && *e == '1'; }      /* (tests: buttons that change often, both sides differently) */
                if (tp) { uint32_t x = (uint32_t)(g_cur / 7) * 2654435761u ^ (uint32_t)(g_side + 2) * 40503u; x ^= x >> 13; pad = (uint16_t)(x & 0x0ff3); } }
            if (g_cur > 0 && g_cur % 600 == 0) { ArcStatus s_; lock(); s_ = g_st; unlock();
                printf("arcade: frame %d: %d rollbacks, ping %d ms, %d checksum differences%s\n", g_cur, s_.rollbacks, s_.ping_ms, s_.desyncs, g_side < 0 ? " (alone)" : ""); fflush(stdout); }
            if (g_side < 0) { g_lin[g_cur & (ARC_HIST - 1)] = pad; play(g_cur, 0); g_cur++; lock(); g_st.frame = g_cur; unlock(); continue; }
            /* online */
            int rb; net_take(&rb);
            if (rb >= 0 && rb >= g_cur - ARC_STATES + 1) {
                C.unser(g_states[rb % ARC_STATES], g_ssize);
                g_quiet = 1;
                for (int f = rb; f < g_cur; f++) play(f, f != rb);
                g_quiet = 0;
                rbs++;
            }
            /* the checksum once every input before frame next_crc is known (its state was played again if needed) */
            if (g_rlast >= next_crc - 1 && g_cur > next_crc && next_crc > g_cur - ARC_STATES) {
                int c = (next_crc / 120) & 7; g_crc_f[c] = (uint32_t)next_crc; g_crc_mine[c] = fnv(2166136261u, g_states[next_crc % ARC_STATES], g_ssize);
                next_crc += 120;
            } else if (next_crc <= g_cur - ARC_STATES) next_crc += 120;
            int newest = g_cur + ARC_DELAY;
            int can = g_cur - g_rlast <= ARC_ROLL;
            /* (GGPO's time sync) ahead of the rival's clock on average: hold one frame now and then */
            double est = g_rcur + (g_st.ping_ms / 2.0) / (1000.0 / g_fps);
            adv_sum += g_cur - est; adv_n++;
            if (adv_n >= 30) { if (adv_sum / adv_n > 1.5 && !held) { held = 1; can = 0; } else held = 0; adv_sum = 0; adv_n = 0; }
            if (can) {
                g_lin[newest & (ARC_HIST - 1)] = pad;
                if (!g_sent_at[newest & (ARC_HIST - 1)]) g_sent_at[newest & (ARC_HIST - 1)] = GetTickCount64();
                play(g_cur, 1); g_cur++;
                stall_since = 0;
            } else if (!stall_since) stall_since = (int)(GetTickCount64() & 0x7fffffff);
            net_send();
            lock(); g_st.frame = g_cur; g_st.rollbacks = rbs; g_st.stalled = !can; unlock();
            if (GetTickCount64() - g_last_rx > 6000) { st_msg("The rival's connection was lost"); lock(); g_st.ended = 1; unlock(); break; }
        }
    }
    C.unload();
    core_close();
    for (int i = 0; i < ARC_STATES; i++) { free(g_states[i]); g_states[i] = NULL; }
    g_ssize = 0;
out:
    lock(); g_st.on = 0; if (!g_stop) g_st.ended = 1; unlock();
    InterlockedExchange(&g_on, 0);
    return 0;
}
int arc_start(const ArcGame *g, int side, uint32_t session, const char *rival) {
    if (!g || InterlockedCompareExchange(&g_on, 1, 0) != 0) return 0;
    if (g_thread) { WaitForSingleObject(g_thread, 5000); CloseHandle(g_thread); g_thread = NULL; }
    arc_paths();
    g_game = *g; g_side = side; g_session = session; g_stop = 0; g_pad = 0;
    InterlockedExchange(&g_rw, 0); InterlockedExchange(&g_rr, 0);
    lock(); memset(&g_st, 0, sizeof g_st); g_st.side = side; g_st.session = session; snprintf(g_st.title, sizeof g_st.title, "%s", g->title);
    snprintf(g_st.rival, sizeof g_st.rival, "%s", rival ? rival : ""); snprintf(g_st.msg, sizeof g_st.msg, "Starting %s...", g->title); g_rxn = 0; g_vgen++; free(g_vid); g_vid = NULL; g_vw = g_vh = 0; unlock();
    printf("arcade: start %s (%s, core %d) %s%s\n", g->title, g->file, g->core, side < 0 ? "alone" : "online with ", side < 0 ? "" : rival ? rival : "?"); fflush(stdout);
    g_thread = CreateThread(NULL, 0, arc_thread, NULL, 0, NULL);
    if (!g_thread) { InterlockedExchange(&g_on, 0); return 0; }
    return 1;
}
void arc_stop(const char *why) {
    if (g_thread) {
        InterlockedExchange(&g_stop, 1);
        WaitForSingleObject(g_thread, 8000); CloseHandle(g_thread); g_thread = NULL;
        printf("arcade: stopped (%s)\n", why ? why : "?"); fflush(stdout);
    }
    lock(); g_st.on = 0; g_st.ended = 0; unlock();
    InterlockedExchange(&g_on, 0);
}
int arc_running(void) { return g_on != 0; }
void arc_status(ArcStatus *o) { lock(); *o = g_st; unlock(); }
void arc_pad(uint32_t mask) { InterlockedExchange(&g_pad, (LONG)(mask & 0xffff)); }
float arc_aspect(void) { return g_aspect; }
int arc_frame(unsigned char **rgba, int *w, int *h, unsigned *gen) {
    int got = 0;
    lock();
    if (g_vid && g_vgen != *gen) {
        size_t n = (size_t)g_vw * g_vh * 4;
        *rgba = (unsigned char *)malloc(n);
        if (*rgba) { memcpy(*rgba, g_vid, n); *w = g_vw; *h = g_vh; *gen = g_vgen; got = 1; }
    }
    unlock();
    return got;
}
void arc_mix(int16_t *out, int frames, int rate) {
    if (!g_on || rate <= 0) return;
    static double pos;                                  /* (fractional read position past g_rr) */
    LONG w = g_rw, r = g_rr;
    double have = (double)(w - r), target = g_rate * 0.06;
    double step = g_rate / rate * (1.0 + (have - target) / (g_rate * 2.0));      /* (the fill drifts back to ~60 ms) */
    if (step < 0.9 * g_rate / rate) step = 0.9 * g_rate / rate; if (step > 1.1 * g_rate / rate) step = 1.1 * g_rate / rate;
    for (int i = 0; i < frames; i++) {
        out[i * 2] = (int16_t)(out[i * 2] / 5); out[i * 2 + 1] = (int16_t)(out[i * 2 + 1] / 5);      /* (the room's music, low) */
        long k = (long)pos;
        if (have < 2 || k + 1 >= (long)have) continue;
        double fr = pos - k;
        const int16_t *a = &g_ring[((r + k) & (ARC_RING - 1)) * 2], *b = &g_ring[((r + k + 1) & (ARC_RING - 1)) * 2];
        for (int c = 0; c < 2; c++) {
            int v = out[i * 2 + c] + (int)(a[c] + (b[c] - a[c]) * fr);
            out[i * 2 + c] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
        pos += step;
    }
    long used = (long)pos; if (used > (long)have) used = (long)have;
    pos -= used;
    InterlockedExchange(&g_rr, r + used);
    if ((LONG)(w - g_rr) > (LONG)(g_rate * 0.3)) InterlockedExchange(&g_rr, w - (LONG)(g_rate * 0.06));      /* (far behind: skip ahead) */
}
void arc_net_rx(const uint8_t *p, int n) {
    if (!g_on || n <= 0 || n > 96) return;
    lock();
    if (g_rxn < 64) { memcpy(g_rx[g_rxn].p, p, (size_t)n); g_rx[g_rxn].n = n; g_rxn++; }
    unlock();
}

#ifdef ARC_TEST
/* (a test build: cl /DARC_TEST arcade.c) the game alone for N frames: speed, the state's size, a rollback's sameness */
void net_arc_send_in(const uint8_t *b, int n) { (void)b; (void)n; }
int net_media_get(const char *a, const char *b, volatile LONG *c, uint32_t d) { (void)a; (void)b; (void)c; (void)d; return -1; }
int net_sha256_file(const char *p, char hex[65]) { (void)p; hex[0] = 0; return 0; }
int main(int argc, char **argv) {
    if (argc < 4) { printf("arcade_test <core dll> <game path> <frames>\n"); return 1; }
    memset(&C, 0, sizeof C);
    C.lib = LoadLibraryA(argv[1]); if (!C.lib) { printf("no core\n"); return 1; }
    SYM(init, "retro_init"); SYM(deinit, "retro_deinit"); SYM(get_av, "retro_get_system_av_info"); SYM(set_env, "retro_set_environment");
    SYM(set_video, "retro_set_video_refresh"); SYM(set_audio, "retro_set_audio_sample"); SYM(set_audio_batch, "retro_set_audio_sample_batch");
    SYM(set_poll, "retro_set_input_poll"); SYM(set_state, "retro_set_input_state"); SYM(set_port, "retro_set_controller_port_device"); SYM(run, "retro_run");
    SYM(ser_size, "retro_serialize_size"); SYM(ser, "retro_serialize"); SYM(unser, "retro_unserialize"); SYM(load, "retro_load_game"); SYM(unload, "retro_unload_game");
    snprintf(g_sysdir, sizeof g_sysdir, "."); snprintf(g_savedir, sizeof g_savedir, ".");
    C.set_env(core_env); C.init(); C.set_video(core_video); C.set_audio(core_audio); C.set_audio_batch(core_audio_batch); C.set_poll(core_poll); C.set_state(core_input);
    struct retro_game_info gi; memset(&gi, 0, sizeof gi); gi.path = argv[2];
    if (!C.load(&gi)) { printf("load failed\n"); return 1; }
    struct retro_system_av_info av; C.get_av(&av);
    printf("loaded: %ux%u %.3f fps %.0f Hz\n", av.geometry.base_width, av.geometry.base_height, av.timing.fps, av.timing.sample_rate);
    g_on = 1; g_side = 0;
    int N = atoi(argv[3]);
    double t0 = now_s();
    for (int f = 0; f < N; f++) { g_in[0] = (uint16_t)((f / 30) % 4 == 0 && f > 600 ? (1 << RETRO_DEVICE_ID_JOYPAD_START) : 0); g_in[1] = 0; C.run(); InterlockedExchange(&g_rr, g_rw); }
    double t1 = now_s();
    size_t ss = C.ser_size(); uint8_t *a = (uint8_t *)malloc(ss), *b = (uint8_t *)malloc(ss), *c = (uint8_t *)malloc(ss);
    double s0 = now_s(); C.ser(a, ss); double s1 = now_s();
    for (int f = 0; f < 60; f++) { g_in[0] = (uint16_t)(f * 37); g_in[1] = (uint16_t)(f * 11); C.run(); }
    C.ser(b, ss);
    double u0 = now_s(); C.unser(a, ss); double u1 = now_s();
    g_quiet = 1;
    for (int f = 0; f < 60; f++) { g_in[0] = (uint16_t)(f * 37); g_in[1] = (uint16_t)(f * 11); C.run(); }
    g_quiet = 0;
    C.ser(c, ss);
    {   int nd = 0, first = -1; for (size_t i = 0; i < ss; i++) if (b[i] != c[i]) { if (first < 0) first = (int)i; nd++; }
        printf("quiet replay: %d bytes differ (first at %d)\n", nd, first);
        C.unser(a, ss); for (int f = 0; f < 60; f++) { g_in[0] = (uint16_t)(f * 37); g_in[1] = (uint16_t)(f * 11); C.run(); }
        uint8_t *d = (uint8_t *)malloc(ss); C.ser(d, ss);
        nd = 0; first = -1; for (size_t i = 0; i < ss; i++) if (b[i] != d[i]) { if (first < 0) first = (int)i; nd++; }
        printf("loud replay: %d bytes differ (first at %d)\n", nd, first);
        C.unser(a, ss); for (int f = 0; f < 60; f++) { g_in[0] = (uint16_t)(f * 37); g_in[1] = (uint16_t)(f * 11); C.run(); }
        uint8_t *e = (uint8_t *)malloc(ss); C.ser(e, ss);
        nd = 0; first = -1; for (size_t i = 0; i < ss; i++) if (d[i] != e[i]) { if (first < 0) first = (int)i; nd++; }
        printf("loud replay twice: %d bytes differ (first at %d)\n", nd, first);
        if (first >= 0) { printf("around:"); for (int i = first - 16 < 0 ? 0 : first - 16; i < first + 16; i++) printf(" %02x", d[i]); printf("\n"); for (int i = first - 16 < 0 ? 0 : first - 16; i < first + 16 && i >= 0; i++) printf("%c", d[i] >= 32 && d[i] < 127 ? d[i] : '.'); printf("\n"); } }
    printf("%d frames: %.3f ms a frame; state %u bytes, save %.3f ms, load %.3f ms; replay the same: %s\n", N, (t1 - t0) * 1000 / N, (unsigned)ss,
           (s1 - s0) * 1000, (u1 - u0) * 1000, memcmp(b, c, ss) ? "NO" : "yes");
    if (g_vid) {                                          /* the last picture, as a PPM */
        FILE *f = fopen("arcade_test.ppm", "wb");
        if (f) { fprintf(f, "P6\n%d %d\n255\n", g_vw, g_vh); for (int i = 0; i < g_vw * g_vh; i++) fwrite(g_vid + i * 4, 1, 3, f); fclose(f); printf("picture %dx%d: arcade_test.ppm\n", g_vw, g_vh); }
    }
    C.unload(); C.deinit();
    return 0;
}
#endif
