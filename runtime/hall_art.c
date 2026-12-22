/* hall_art.c - see hall_art.h. One loader thread; a small table of pictures keyed by (kind, id); each gets its texture id
 * when asked, is read + decoded + shrunk on the thread, waits for the renderer (hall_art_take), then is ready.
 * Contains no game content. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "arc_read.h"
#include "bntx.h"
#include "hall_art.h"

#define ART_MAX 400
enum { A_NONE, A_QUEUED, A_DECODED, A_TAKEN, A_MISSING };
typedef struct {
    char id[24]; int kind, tex, w, h;
    volatile LONG state;
    unsigned char *rgba;
} Art;
static Art g_art[ART_MAX];
static int g_nart, g_next_tex = 2, g_off = -1;
static CRITICAL_SECTION g_lock;
static HANDLE g_wake;
static volatile LONG g_init, g_init_first, g_loaded, g_missing;
static ULONGLONG g_t0;

static const char *fighter_file(const char *id) {      /* the hall's id -> the name of its pictures */
    if (!strcmp(id, "element")) return "flame_first";   /* Pyra / Mythra: Pyra's pictures */
    return id;
}
static const char *stage_file(const char *id) {
    if (!strcmp(id, "battle_field")) return "battlefield";
    if (!strcmp(id, "battle_field_s")) return "battlefields";
    return id;
}
#ifdef _WIN32
#include <wincodec.h>
static const GUID k_art_clsid_wic = {0xcacaf262, 0x9370, 0x4615, {0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a}};      /* CLSID_WICImagingFactory */
static const GUID k_art_iid_wic = {0xec5ec8a9, 0xc395, 0x4314, {0x9c, 0x77, 0x54, 0xd7, 0xa9, 0x35, 0xff, 0x70}};        /* IID_IWICImagingFactory */
static const GUID k_art_rgba = {0xf5c7ad2d, 0x6a8d, 0x43dd, {0xa7, 0xa8, 0xa2, 0x99, 0x35, 0x26, 0x1a, 0xe9}};          /* GUID_WICPixelFormat32bppRGBA */
static unsigned char *art_wic(const char *path, int *w, int *h) {      /* (shop) a jpg / png file -> RGBA, by Windows' own decoder */
    wchar_t wp[MAX_PATH]; if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, wp, MAX_PATH)) return NULL;
    IWICImagingFactory *fac = NULL; IWICBitmapDecoder *dec = NULL; IWICBitmapFrameDecode *fr = NULL; IWICFormatConverter *cv = NULL;
    unsigned char *px = NULL; UINT W = 0, H = 0;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (SUCCEEDED(CoCreateInstance(&k_art_clsid_wic, NULL, CLSCTX_INPROC_SERVER, &k_art_iid_wic, (void **)&fac))
        && SUCCEEDED(fac->lpVtbl->CreateDecoderFromFilename(fac, wp, NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec))
        && SUCCEEDED(dec->lpVtbl->GetFrame(dec, 0, &fr)) && SUCCEEDED(fac->lpVtbl->CreateFormatConverter(fac, &cv))
        && SUCCEEDED(cv->lpVtbl->Initialize(cv, (IWICBitmapSource *)fr, &k_art_rgba, WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom))
        && SUCCEEDED(cv->lpVtbl->GetSize(cv, &W, &H)) && W && H && W <= 4096 && H <= 4096 && (px = (unsigned char *)malloc((size_t)W * H * 4))) {
        if (FAILED(cv->lpVtbl->CopyPixels(cv, NULL, W * 4, W * H * 4, px))) { free(px); px = NULL; }
    }
    if (cv) cv->lpVtbl->Release(cv);
    if (fr) fr->lpVtbl->Release(fr);
    if (dec) dec->lpVtbl->Release(dec);
    if (fac) fac->lpVtbl->Release(fac);
    *w = (int)W; *h = (int)H;
    return px;
}
#else
#include <SDL3/SDL.h>
#endif
/* (2026-12-22, a team house's logo) a picture file of the player's -> RGBA (free() it); NULL: not read. Windows: whatever
 * its own decoder reads (png, jpg, bmp, gif ...); elsewhere: a .bmp (SDL's loader). */
unsigned char *hall_art_decode_file(const char *path, int *w, int *h) {
#ifdef _WIN32
    return art_wic(path, w, h);
#else
    SDL_Surface *s0 = SDL_LoadBMP(path), *s1 = s0 ? SDL_ConvertSurface(s0, SDL_PIXELFORMAT_RGBA32) : NULL;
    unsigned char *px = NULL;
    if (s1 && s1->w > 0 && s1->h > 0 && s1->w <= 4096 && s1->h <= 4096 && (px = (unsigned char *)malloc((size_t)s1->w * s1->h * 4))) {
        for (int y = 0; y < s1->h; y++) memcpy(px + (size_t)y * s1->w * 4, (const unsigned char *)s1->pixels + (size_t)y * s1->pitch, (size_t)s1->w * 4);
        *w = s1->w; *h = s1->h;
    }
    if (s1) SDL_DestroySurface(s1);
    if (s0) SDL_DestroySurface(s0);
    return px;
#endif
}
static int art_load(Art *a) {
    char p[160];
    if (a->kind == ART_SKIN) {                          /* (2026-12-10) <exe folder>/skins/thumbs/<id>.jpg */
#ifdef _WIN32
        char path[MAX_PATH + 64]; DWORD n = GetModuleFileNameA(NULL, path, MAX_PATH);
        while (n && path[n - 1] != '\\' && path[n - 1] != '/') n--;
        if (!n) return 0;
        snprintf(path + n, sizeof path - n, "skins\\thumbs\\%s.jpg", a->id);
        int w = 0, h = 0; unsigned char *px = art_wic(path, &w, &h);
        if (!px) return 0;
        px = rgba_shrink(px, &w, &h, 384, 216);
        a->rgba = px; a->w = w; a->h = h;
        return 1;
#else
        return 0;
#endif
    }
    if (a->kind == ART_OURS) {                          /* (2026-12-08) <exe folder>/<id>.rgba */
        char path[MAX_PATH + 64]; DWORD n = GetModuleFileNameA(NULL, path, MAX_PATH);
        while (n && path[n - 1] != '\\' && path[n - 1] != '/') n--;
        if (!n) return 0;
        snprintf(path + n, sizeof path - n, "%s.rgba", a->id);
        FILE *f = fopen(path, "rb");
        if (!f) return 0;
        unsigned char hd[12]; uint32_t w = 0, h = 0; unsigned char *px = NULL;
        if (fread(hd, 1, 12, f) == 12 && !memcmp(hd, "RGBA", 4)) {
            memcpy(&w, hd + 4, 4); memcpy(&h, hd + 8, 4);
            if (w && h && w <= 4096 && h <= 4096 && (px = (unsigned char *)malloc((size_t)w * h * 4)) && fread(px, 1, (size_t)w * h * 4, f) != (size_t)w * h * 4) { free(px); px = NULL; }
        } else if (!memcmp(hd, "RLE1", 4)) {        /* (2026-12-14) packed (tools/hall_map/bake.py rle_file): u16 n, bit 15 = n copies of the next pixel, else n pixels */
            memcpy(&w, hd + 4, 4); memcpy(&h, hd + 8, 4);
            if (w && h && w <= 4096 && h <= 4096 && (px = (unsigned char *)malloc((size_t)w * h * 4))) {
                size_t at = 0, all = (size_t)w * h; unsigned char rn[2], one[4];
                while (at < all && fread(rn, 1, 2, f) == 2) {
                    size_t k = (size_t)(rn[0] | rn[1] << 8);
                    if (k & 0x8000) { k &= 0x7FFF; if (k > all - at || fread(one, 1, 4, f) != 4) break; for (size_t i = 0; i < k; i++) memcpy(px + (at + i) * 4, one, 4); }
                    else if (k > all - at || fread(px + at * 4, 1, k * 4, f) != k * 4) break;
                    at += k;
                }
                if (at != all) { free(px); px = NULL; }
            }
        }
        fclose(f);
        if (!px) return 0;
        a->rgba = px; a->w = (int)w; a->h = (int)h;
        return 1;
    }
    static const char *const dirs[2] = {"replace", "replace_patch"};
    uint8_t *d = NULL; size_t n = 0;
    /* (2026-12-10, owner: "choosing the colour shows only a number") a fighter's id may name its colour or a skin:
     * "mario#03" = colour slot 3's picture (chara_N_mario_03), "mario#s7" = the picture skin 7 brings (skins/7/ui/...) */
    char base[24]; int col = 0; long skin = 0;
    snprintf(base, sizeof base, "%s", a->id);
    if (a->kind != ART_STAGE) { char *hs = strchr(base, '#'); if (hs) { *hs = 0; if (hs[1] == 's') skin = atol(hs + 2); else col = atoi(hs + 1); if (col < 0 || col > 99) col = 0; } }
    if (skin > 0) {
#ifdef _WIN32
        char exe[MAX_PATH + 160]; DWORD m = GetModuleFileNameA(NULL, exe, MAX_PATH);
        while (m && exe[m - 1] != '\\' && exe[m - 1] != '/') m--;
        for (int k = 0; k < 4 && !d && m; k++) {      /* (wide: chara_7, head and body; else chara_6, the face) */
            int c = a->kind == ART_WIDE ? (k < 2 ? 7 : 6) : a->kind == ART_STOCK ? 2 : 4;
            if (a->kind != ART_WIDE && k >= 2) break;
            char pat[MAX_PATH + 160]; snprintf(pat, sizeof pat, "%.*sskins\\%ld\\ui\\%s\\chara\\chara_%d\\chara_%d_*.bntx", (int)m, exe, skin, dirs[k & 1], c, c);
            WIN32_FIND_DATAA fd; HANDLE fh = FindFirstFileA(pat, &fd);
            if (fh == INVALID_HANDLE_VALUE) continue;
            char *sl = strrchr(pat, '\\'); if (sl) snprintf(sl + 1, sizeof pat - (size_t)(sl + 1 - pat), "%s", fd.cFileName);
            FindClose(fh);
            FILE *f = fopen(pat, "rb");
            if (f) { fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
                if (sz > 0 && sz < (32l << 20) && (d = (uint8_t *)malloc((size_t)sz)) && fread(d, 1, (size_t)sz, f) != (size_t)sz) { free(d); d = NULL; }
                n = d ? (size_t)sz : 0; fclose(f); }
        }
#endif
        if (!d) return 0;                               /* (the skin brings no such picture: the caller shows the shop's) */
    }
    char alt[32] = "";                                  /* (2026-12-09) Pyra / Mythra: the pictures may carry the "e" the ui_chara names do not */
    if (a->kind != ART_STAGE && (!strcmp(fighter_file(base), "flame_first") || !strcmp(fighter_file(base), "light_first"))) snprintf(alt, sizeof alt, "e%s", fighter_file(base));
    /* (2026-12-10, owner: "zoom out a little so we see the colour or skin") the wide picture is chara_7 (head and body,
     * 454x300) when the game has it, else chara_6 (the face, 512x256) as before */
    for (int pass = 0; pass < (a->kind == ART_WIDE ? 2 : 1) && !d; pass++)
    for (int k = 0; k < 4 && !d; k++) {
        const char *fid = k < 2 ? fighter_file(base) : alt;
        if (k >= 2 && !alt[0]) break;
        if (a->kind == ART_STAGE) snprintf(p, sizeof p, "ui/%s/stage/stage_2/stage_2_%s.bntx", dirs[k & 1], stage_file(a->id));
        else { int c = a->kind == ART_WIDE ? (pass ? 6 : 7) : a->kind == ART_STOCK ? 2 : 4; snprintf(p, sizeof p, "ui/%s/chara/chara_%d/chara_%d_%s_%02d.bntx", dirs[k & 1], c, c, fid, col); }
        if (!arc_read(p, &d, &n)) d = NULL;
    }
    if (!d) return 0;
    uint8_t *px = NULL; int w = 0, h = 0;
    int ok = bntx_decode(d, n, &px, &w, &h);
    free(d);
    if (!ok) return 0;
    if (a->kind == ART_WIDE) px = rgba_shrink(px, &w, &h, 456, 304);      /* (2026-12-10: chara_7 kept whole, 454x300) */
    else if (a->kind == ART_STAGE) px = rgba_shrink(px, &w, &h, 384, 192);
    else if (a->kind == ART_STOCK) px = rgba_shrink(px, &w, &h, 64, 64);
    else px = rgba_shrink(px, &w, &h, 162, 162);
    a->rgba = px; a->w = w; a->h = h;
    return 1;
}
static DWORD WINAPI art_thread(void *arg) {
    (void)arg;
    for (;;) {
        Art *job = NULL;
        EnterCriticalSection(&g_lock);
        for (int i = 0; i < g_nart && !job; i++) if (g_art[i].state == A_QUEUED) job = &g_art[i];
        LeaveCriticalSection(&g_lock);
        if (!job) { WaitForSingleObject(g_wake, 2000); continue; }
        if (art_load(job)) { InterlockedExchange(&job->state, A_DECODED); InterlockedIncrement(&g_loaded); }
        else { InterlockedExchange(&job->state, A_MISSING); InterlockedIncrement(&g_missing); printf("hall art: no picture for %s (%s)\n", job->id, job->kind == ART_STAGE ? "stage" : job->kind == ART_SKIN ? "skin" : "fighter"); }
        int queued = 0;
        EnterCriticalSection(&g_lock);
        for (int i = 0; i < g_nart; i++) if (g_art[i].state == A_QUEUED) queued++;
        LeaveCriticalSection(&g_lock);
        if (!queued) { printf("hall art: %ld pictures loaded, %ld missing (%llu ms)\n", (long)g_loaded, (long)g_missing, (unsigned long long)(GetTickCount64() - g_t0)); fflush(stdout); }
    }
    return 0;
}
static int art_on(void) {
    if (g_off < 0) { const char *e = getenv("SSBU_HALL_ART"); g_off = e && e[0] == '0'; }
    if (g_off) return 0;
    if (InterlockedIncrement(&g_init_first) == 1) {
        InitializeCriticalSection(&g_lock);
        g_wake = CreateEventA(NULL, FALSE, FALSE, NULL);
        g_t0 = GetTickCount64();
        HANDLE t = CreateThread(NULL, 1u << 20, art_thread, NULL, 0, NULL);
        if (t) { SetThreadPriority(t, THREAD_PRIORITY_BELOW_NORMAL); CloseHandle(t); }
        InterlockedExchange(&g_init, 2);
    }
    while (g_init != 2) Sleep(0);
    return 1;
}
static Art *art_find(int kind, const char *id, int add) {   /* (lock held) */
    for (int i = 0; i < g_nart; i++) if (g_art[i].kind == kind && !strcmp(g_art[i].id, id)) return &g_art[i];
    if (!add || g_nart >= ART_MAX || g_next_tex >= 511 /* (511: MENU_STREAM) */ || strlen(id) >= sizeof g_art[0].id) return NULL;
    Art *a = &g_art[g_nart++];
    memset(a, 0, sizeof *a);
    snprintf(a->id, sizeof a->id, "%s", id); a->kind = kind; a->tex = g_next_tex++;
    a->state = A_QUEUED;
    SetEvent(g_wake);
    return a;
}
int hall_art(int kind, const char *id, int *w, int *h) {
    if (!id || !id[0] || !strcmp(id, "random") || !art_on()) return 0;
    EnterCriticalSection(&g_lock);
    Art *a = art_find(kind, id, 1);
    int tex = a && a->state == A_TAKEN ? a->tex : 0;
    if (tex) { if (w) *w = a->w; if (h) *h = a->h; }
    LeaveCriticalSection(&g_lock);
    return tex;
}
void hall_art_prefetch(int kind, const char *const *ids, int n) {
    if (!art_on()) return;
    EnterCriticalSection(&g_lock);
    for (int i = 0; i < n; i++) if (ids[i] && ids[i][0] && strcmp(ids[i], "random")) art_find(kind, ids[i], 1);
    LeaveCriticalSection(&g_lock);
}
int hall_art_nearest(int tex) {
    if (g_init != 2) return 0;
    int on = 0;
    EnterCriticalSection(&g_lock);
    for (int i = 0; i < g_nart; i++) if (g_art[i].tex == tex) on = g_art[i].kind == ART_OURS && !strncmp(g_art[i].id, "hall_", 5);
    LeaveCriticalSection(&g_lock);
    return on;
}
int hall_art_take(int *tex, unsigned char **rgba, int *w, int *h) {
    if (g_init != 2) return 0;
    int got = 0;
    EnterCriticalSection(&g_lock);
    for (int i = 0; i < g_nart && !got; i++) if (g_art[i].state == A_DECODED) {
        Art *a = &g_art[i];
        *tex = a->tex; *rgba = a->rgba; *w = a->w; *h = a->h;
        a->rgba = NULL; a->state = A_TAKEN; got = 1;
    }
    LeaveCriticalSection(&g_lock);
    return got;
}
