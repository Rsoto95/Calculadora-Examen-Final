/* mii_pick.c - the Mii Fighters of the save, for the Ranked Room and the tournaments (2026-12-27, owner: "los mii no funcionan
 * en las partidas ranked"). Those matches have no character select of the game, so the port picks the Mii itself.
 *
 * The game keeps each Mii Fighter in save_data/mii/mii_<n>.bin (410432 bytes, most of it its picture). Read in the owner's
 * nine: + 0x118 .. + 0x19f is the panel state's Mii block byte for byte (mii_pick.h), + 0x1a0 the ui_chara (bits 40..47: a
 * database row). mii_64 / 65 / 66 are the three basic ones every save has. The files are only read, never written.
 *
 * The choice (which Mii, which specials) is remembered per fighter in mii_choice.txt of the saves folder:
 * "miigunner=10583 1113". No game content in this file. SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "mii_pick.h"

const char *fs_user_root(void);                         /* nnfs.c */

#define MII_FILE_SIZE 410432
#define MII_FILE_BLOCK 0x118
#define MII_FILE_CHARA 0x1a0
#define MASK40 0xffffffffffULL
static const char *const k_id[MII_KINDS] = {"miifighter", "miiswordsman", "miigunner"};
static const uint64_t k_chara[MII_KINDS] = {0x13fdfdfb2bULL, 0x15d7061f77ULL, 0x1257ab1d87ULL};      /* hash40("ui_chara_<id>") */
static const int k_basic[MII_KINDS] = {64, 65, 66};
static SRWLOCK g_lock = SRWLOCK_INIT;
static struct { int file; uint8_t sp[4], block[MII_BLOCK]; } g_choice[MII_KINDS];
static int g_loaded;

int mii_kind_of_id(const char *s) { for (int i = 0; s && i < MII_KINDS; i++) if (!strcmp(s, k_id[i])) return i; return -1; }
int mii_kind_of_chara(uint64_t v) {
    if (v >> 56 != 0xc1) return -1;
    for (int i = 0; i < MII_KINDS; i++) if ((v & MASK40) == k_chara[i]) return i;
    return -1;
}
static uint64_t get64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }
static void put64(uint8_t *p, uint64_t v) { memcpy(p, &v, 8); }
void mii_block_clean(uint8_t b[MII_BLOCK]) {
    int end = 0;
    for (int i = 0; i < 12; i++) {                      /* the name: at most 10 characters, zeros after it */
        uint16_t c; memcpy(&c, b + 2 * i, 2);
        if (i >= 10 || !c) end = 1;
        if (end) b[2 * i] = b[2 * i + 1] = 0;
    }
    /* an outfit / headgear the game's database does not have becomes its default there; another kind of id is none at all */
    if (get64(b + MII_BLOCK_OUTFIT) >> 56 != 0x13) put64(b + MII_BLOCK_OUTFIT, 0x13ffff0000000000ULL);
    if (get64(b + MII_BLOCK_HEADGEAR) >> 56 != 0x5a) put64(b + MII_BLOCK_HEADGEAR, 0x5affff0000000000ULL);
    if (b[0x28] > 0x1f) b[0x28] = 0;
    if (b[0x29] > 0x3f) b[0x29] = 0;
    for (int i = 0; i < 4; i++) if (b[MII_BLOCK_SPECIALS + i] > 2) b[MII_BLOCK_SPECIALS + i] = 0;
    b[0x2e] = b[0x2f] = 0;
}
static void block_empty(uint8_t b[MII_BLOCK]) { memset(b, 0, MII_BLOCK); mii_block_clean(b); }      /* (its face is no valid one: the match gives it the SDK's default, nnmii.c) */
static void mii_dir(char *out, size_t n) { snprintf(out, n, "%s/save/save_data/mii", fs_user_root()); }
static int file_read(int file, int *kind, uint8_t b[MII_BLOCK]) {       /* 1 = a Mii Fighter */
    char p[700]; uint8_t h[MII_FILE_CHARA + 8];
    mii_dir(p, sizeof p); { size_t l = strlen(p); snprintf(p + l, sizeof p - l, "/mii_%d.bin", file); }
    FILE *f = fopen(p, "rb"); if (!f) return 0;
    int ok = fread(h, sizeof h, 1, f) == 1 && fseek(f, 0, SEEK_END) == 0 && ftell(f) == MII_FILE_SIZE;
    fclose(f);
    int k = ok ? mii_kind_of_chara(get64(h + MII_FILE_CHARA)) : -1;
    const uint8_t *m = h + MII_FILE_BLOCK;
    if (k >= 0) for (int i = 0; i < 4; i++) if (m[MII_BLOCK_SPECIALS + i] > 2) k = -1;
    if (k >= 0 && (get64(m + MII_BLOCK_OUTFIT) >> 56 != 0x13 || get64(m + MII_BLOCK_HEADGEAR) >> 56 != 0x5a)) k = -1;
    if (k < 0) { printf("[mii] %s: not a Mii Fighter this port can read: not listed\n", p); fflush(stdout); return 0; }
    memcpy(b, m, MII_BLOCK); mii_block_clean(b); *kind = k;
    return 1;
}
static void name_utf8(const uint8_t *b, char *out, int n) {
    WCHAR w[12]; for (int i = 0; i < 11; i++) { uint16_t c; memcpy(&c, b + 2 * i, 2); w[i] = (WCHAR)c; } w[11] = 0;
    if (WideCharToMultiByte(CP_UTF8, 0, w, -1, out, n, NULL, NULL) <= 0) out[0] = 0;
}
int mii_list(int kind, MiiSaved *out, int max) {
    if (kind < 0 || kind >= MII_KINDS || max < 1) return 0;
    int n = 0, k; uint8_t b[MII_BLOCK];
    memset(&out[0], 0, sizeof out[0]);                  /* the basic one, always there */
    out[0].file = k_basic[kind]; snprintf(out[0].name, sizeof out[0].name, "Basic Mii");
    n = 1;
    char pat[720]; mii_dir(pat, sizeof pat); { size_t l = strlen(pat); snprintf(pat + l, sizeof pat - l, "/mii_*.bin"); }
    WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return n;
    do {
        int file; char c;
        if (sscanf(fd.cFileName, "mii_%d.bi%c", &file, &c) != 2 || file == k_basic[kind] || n >= max) continue;
        if (!file_read(file, &k, b) || k != kind) continue;
        out[n].file = file; memcpy(out[n].sp, b + MII_BLOCK_SPECIALS, 4); name_utf8(b, out[n].name, sizeof out[n].name);
        if (!out[n].name[0]) snprintf(out[n].name, sizeof out[n].name, "Mii");
        n++;
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    for (int i = 2; i < n; i++) for (int j = i; j > 1 && out[j].file < out[j - 1].file; j--) { MiiSaved t = out[j]; out[j] = out[j - 1]; out[j - 1] = t; }
    return n;
}
static void choice_path(char *p, size_t n) { snprintf(p, n, "%s/mii_choice.txt", fs_user_root()); }
static void choice_take(int kind, int file, const uint8_t sp[4]) {      /* (g_lock) */
    int k = -1; uint8_t b[MII_BLOCK];
    if (!file_read(file, &k, b) || k != kind) {         /* (deleted in the game since: the basic one) */
        file = k_basic[kind];
        if (!file_read(file, &k, b) || k != kind) block_empty(b);
    }
    g_choice[kind].file = file;
    memcpy(g_choice[kind].sp, sp, 4); memcpy(b + MII_BLOCK_SPECIALS, sp, 4); mii_block_clean(b);
    memcpy(g_choice[kind].block, b, MII_BLOCK);
}
static void choices_load(void) {                        /* (g_lock) once */
    if (g_loaded) return;
    g_loaded = 1;
    int file[MII_KINDS]; uint8_t sp[MII_KINDS][4]; memset(sp, 0, sizeof sp);
    for (int i = 0; i < MII_KINDS; i++) file[i] = k_basic[i];
    char p[700], line[160], id[32], s[8]; int f_; choice_path(p, sizeof p);
    FILE *f = fopen(p, "r");
    if (f) {
        while (fgets(line, sizeof line, f)) {
            if (sscanf(line, "%31[^=]=%d %7s", id, &f_, s) != 3) continue;
            int k = mii_kind_of_id(id), ok = k >= 0 && strlen(s) == 4;
            for (int i = 0; ok && i < 4; i++) if (s[i] < '1' || s[i] > '3') ok = 0;
            if (ok) { file[k] = f_; for (int i = 0; i < 4; i++) sp[k][i] = (uint8_t)(s[i] - '1'); }
        }
        fclose(f);
    }
    for (int i = 0; i < MII_KINDS; i++) choice_take(i, file[i], sp[i]);
}
void mii_choice_get(int kind, int *file, uint8_t sp[4]) {
    if (kind < 0 || kind >= MII_KINDS) return;
    AcquireSRWLockExclusive(&g_lock); choices_load(); *file = g_choice[kind].file; memcpy(sp, g_choice[kind].sp, 4); ReleaseSRWLockExclusive(&g_lock);
}
void mii_choice_set(int kind, int file, const uint8_t sp[4]) {
    if (kind < 0 || kind >= MII_KINDS) return;
    char p[700]; choice_path(p, sizeof p);
    AcquireSRWLockExclusive(&g_lock);
    choices_load(); choice_take(kind, file, sp);
    FILE *f = fopen(p, "w");
    if (f) {
        for (int i = 0; i < MII_KINDS; i++) fprintf(f, "%s=%d %d%d%d%d\n", k_id[i], g_choice[i].file, g_choice[i].sp[0] + 1, g_choice[i].sp[1] + 1, g_choice[i].sp[2] + 1, g_choice[i].sp[3] + 1);
        fclose(f);
    }
    printf("[mii] %s: mii_%d.bin, specials %d%d%d%d%s\n", k_id[kind], g_choice[kind].file, g_choice[kind].sp[0] + 1, g_choice[kind].sp[1] + 1, g_choice[kind].sp[2] + 1, g_choice[kind].sp[3] + 1, f ? "" : " (NOT remembered: mii_choice.txt could not be written)");
    fflush(stdout);
    ReleaseSRWLockExclusive(&g_lock);
}
int mii_choice_block(int kind, uint8_t out[MII_BLOCK]) {
    if (kind < 0 || kind >= MII_KINDS) return 0;
    {   /* (TEST ONLY) SSBU_MII_TEST=<file>:<specials>, e.g. 10583:1113: the Mii this game plays with, nothing remembered */
        const char *e = getenv("SSBU_MII_TEST"); int file, s;
        if (e && sscanf(e, "%d:%d", &file, &s) == 2) {
            uint8_t sp[4] = {(uint8_t)(s / 1000 - 1), (uint8_t)(s / 100 % 10 - 1), (uint8_t)(s / 10 % 10 - 1), (uint8_t)(s % 10 - 1)};
            AcquireSRWLockExclusive(&g_lock); choices_load(); choice_take(kind, file, sp); ReleaseSRWLockExclusive(&g_lock);
        } }
    AcquireSRWLockExclusive(&g_lock); choices_load(); memcpy(out, g_choice[kind].block, MII_BLOCK); ReleaseSRWLockExclusive(&g_lock);
    return 1;
}
