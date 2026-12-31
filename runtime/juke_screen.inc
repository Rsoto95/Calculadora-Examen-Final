/* juke_screen.inc - (2026-12-15, owner: "una rockola que podas elegir la cancion de los ranked rooms y tenes que poder poner
 * rolas en cola y saber quien puso la rola etc... ahorita solo se escucha la rola de la pantalla principal"; "each one of the
 * persons can upload their songs") the Ranked Room's jukebox screen, included by menu.cpp after tv_screen.inc.
 *   - jk_frame (every frame of the room's screen): the song the lobby says plays now goes to juke.c (juke_frame), which
 *     plays it at the same moment as everyone in the room and keeps the game's own music quiet in both rooms;
 *   - jk_bar: "now playing" at the top of the Ranked Room (a click opens the jukebox);
 *   - the jukebox itself (walk to it on the map and press A, or J on the keyboard): NOW PLAYING (the song, who asked for it,
 *     the queue, the votes to skip), SMASH SONGS (every song of the game, by series), CLUB SONGS (the MP3s players sent),
 *     MY SONGS (the MP3s in the game's "songs" folder: A sends one to the club and queues it).
 * One song of each player waits in the queue (a new one takes its place). Y skips: at once for whoever asked for the song
 * playing and for the admins, else a vote (half of the room).
 * (2026-12-15, owner: "si queres poner rola cuesta 1 soto coin"; "deberia una manera mas seamless de anadir tus propias
 * rolas ... deberias solamente poder elegirla"; "tiene que tener un searchbox para buscar las canciones de smash") a song in
 * the queue costs 1 SotoCoin (the lobby takes it; changing the song is free, taking it out gives it back); ADD SONGS opens
 * the system's file picker: the MP3s chosen are copied to the songs folder, sent to the club, the first one queued; the
 * SMASH / CLUB lists have a search box (a click, or X). */
#include "juke.h"
#ifdef _WIN32
#include <commdlg.h>
#endif

static int g_jk_tab, g_jk_sel[4], g_jk_top[4];
enum { JK_NOW = 0, JK_SMASH, JK_CLUB, JK_MINE };
static const char *const k_jk_tabs[4] = {"NOW PLAYING", "SMASH SONGS", "CLUB SONGS", "MY SONGS"};
static char g_jk_q[64];                                 /* the search typed (SMASH / CLUB) */
static double g_jk_clear_until;                         /* the X that started the search is not typed in it: an "x" alone until then goes */
static int g_jk_searching;                              /* the typing (g_ct_on, g_ct_mode 1) is the jukebox's search */
static NetJuke g_jk; static int g_jk_known;

/* ---- the club's songs (/juke.tsv) */
typedef struct { uint32_t n, ms, bytes; char by[24], title[64]; } JkClub;
static JkClub *g_jk_club; static int g_jk_nclub; static SRWLOCK g_jk_club_lock = SRWLOCK_INIT;
static volatile LONG g_jk_club_busy, g_jk_club_state;   /* state: 0 never, 2 here, -1 failed */
static double g_jk_club_at = -100;
static DWORD WINAPI jk_club_thread(LPVOID a) {
    (void)a;
    char d[MAX_PATH], p[MAX_PATH + 32]; juke_dir(d, sizeof d, "jukebox_cache"); CreateDirectoryA(d, NULL);
    snprintf(p, sizeof p, "%s/list.tsv", d);
    int st = net_juke_list(p);
    JkClub *rows = (JkClub *)calloc(2000, sizeof *rows); int n = 0;
    FILE *f = st == 200 && rows ? fopen(p, "rb") : NULL;
    int loaded = 0;
    if (f) {
        char line[512];
        while (n < 2000 && fgets(line, sizeof line, f)) {
            char *c[5]; int k = 0; char *q = line; c[k++] = q;
            for (; *q && *q != '\n' && *q != '\r'; q++) if (*q == '\t' && k < 5) { *q = 0; c[k++] = q + 1; }
            *q = 0;
            if (k < 5) continue;
            JkClub *r = &rows[n++]; r->n = (uint32_t)strtoul(c[0], NULL, 10); r->ms = (uint32_t)strtoul(c[1], NULL, 10); r->bytes = (uint32_t)strtoul(c[2], NULL, 10);
            snprintf(r->by, sizeof r->by, "%s", c[3]); snprintf(r->title, sizeof r->title, "%s", c[4]);
        }
        loaded = !ferror(f);
        fclose(f);
    }
    AcquireSRWLockExclusive(&g_jk_club_lock);
    if (loaded) { free(g_jk_club); g_jk_club = rows; g_jk_nclub = n; rows = NULL; InterlockedExchange(&g_jk_club_state, 2); }
    else if (g_jk_club_state != 2) InterlockedExchange(&g_jk_club_state, -1);
    ReleaseSRWLockExclusive(&g_jk_club_lock);
    free(rows);
    printf("menu: jukebox: the club's songs: %s (%d)\n", loaded ? "here" : "not reached", n); fflush(stdout);
    InterlockedExchange(&g_jk_club_busy, 0);
    return 0;
}
static void jk_club_fetch(int force) {
    double now = ImGui::GetTime();
    if (!force && now - g_jk_club_at < 30) return;
    if (InterlockedCompareExchange(&g_jk_club_busy, 1, 0)) return;
    g_jk_club_at = now;
    HANDLE t = CreateThread(NULL, 0, jk_club_thread, NULL, 0, NULL);
    if (t) CloseHandle(t); else InterlockedExchange(&g_jk_club_busy, 0);
}
static const JkClub *jk_club_find(uint32_t n) {        /* (lock held) */
    for (int i = 0; i < g_jk_nclub; i++) if (g_jk_club[i].n == n) return &g_jk_club[i];
    return NULL;
}

/* ---- my songs: <exe folder>\songs\*.mp3; what was sent already: jukebox_cache\mine.txt (size, club number, file name) */
typedef struct { char file[MAX_PATH], shown[160], title[64]; long size; uint32_t club; } JkMine;
static JkMine g_jk_mine[300]; static int g_jk_nmine; static double g_jk_mine_at = -100;
static volatile LONG g_jk_up_busy; static char g_jk_up_msg[120]; static double g_jk_up_t = -100;
static void jk_to_utf8(const char *in, char *out, size_t n) {      /* a file name of the system's code page -> UTF-8 */
#ifdef _WIN32
    wchar_t w[MAX_PATH]; if (MultiByteToWideChar(CP_ACP, 0, in, -1, w, MAX_PATH) && WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)n, NULL, NULL)) return;
#endif
    snprintf(out, n, "%s", in);
}
static void jk_id3_text(const uint8_t *p, int n, char *out, size_t cap) {      /* an ID3v2 text frame's body -> UTF-8 */
    out[0] = 0;
    if (n < 2) return;
    int enc = p[0]; p++; n--;
    size_t k = 0;
    if (enc == 0 || enc == 3) {                         /* Latin-1 / UTF-8 */
        for (int i = 0; i < n && p[i] && k + 3 < cap; i++) {
            unsigned c = p[i];
            if (enc == 0 && c >= 0x80) { out[k++] = (char)(0xC0 | c >> 6); out[k++] = (char)(0x80 | (c & 63)); }
            else out[k++] = (char)c;
        }
    } else {                                            /* UTF-16 (with a BOM, or big-endian) */
        int be = enc == 2, i = 0;
        if (n >= 2 && p[0] == 0xFE && p[1] == 0xFF) { be = 1; i = 2; } else if (n >= 2 && p[0] == 0xFF && p[1] == 0xFE) { be = 0; i = 2; }
        for (; i + 1 < n && k + 4 < cap; i += 2) {
            unsigned c = be ? (p[i] << 8 | p[i + 1]) : (p[i] | p[i + 1] << 8);
            if (!c) break;
            if (c < 0x80) out[k++] = (char)c;
            else if (c < 0x800) { out[k++] = (char)(0xC0 | c >> 6); out[k++] = (char)(0x80 | (c & 63)); }
            else if (c < 0xD800 || c >= 0xE000) { out[k++] = (char)(0xE0 | c >> 12); out[k++] = (char)(0x80 | ((c >> 6) & 63)); out[k++] = (char)(0x80 | (c & 63)); }
        }
    }
    out[k] = 0;
}
static void jk_mp3_title(const char *path, const char *fallback, char *out, size_t n) {      /* "Artist - Title" from its ID3v2 tag, else the file's name */
    char title[96] = "", artist[96] = "";
    FILE *f = fopen(path, "rb");
    if (f) {
        uint8_t h[10];
        if (fread(h, 1, 10, f) == 10 && !memcmp(h, "ID3", 3) && h[3] >= 3 && h[3] <= 4) {
            long size = (h[6] & 0x7f) << 21 | (h[7] & 0x7f) << 14 | (h[8] & 0x7f) << 7 | (h[9] & 0x7f);
            if (size > 0 && size < (1 << 20)) {
                uint8_t *t = (uint8_t *)malloc((size_t)size);
                if (t && fread(t, 1, (size_t)size, f) == (size_t)size) {
                    for (long p = 0; p + 10 <= size && t[p]; ) {
                        long fs = h[3] == 4 ? ((t[p + 4] & 0x7f) << 21 | (t[p + 5] & 0x7f) << 14 | (t[p + 6] & 0x7f) << 7 | (t[p + 7] & 0x7f))
                                            : (t[p + 4] << 24 | t[p + 5] << 16 | t[p + 6] << 8 | t[p + 7]);
                        if (fs <= 0 || p + 10 + fs > size) break;
                        if (!memcmp(t + p, "TIT2", 4)) jk_id3_text(t + p + 10, (int)fs, title, sizeof title);
                        if (!memcmp(t + p, "TPE1", 4)) jk_id3_text(t + p + 10, (int)fs, artist, sizeof artist);
                        p += 10 + fs;
                    }
                }
                free(t);
            }
        }
        fclose(f);
    }
    if (title[0] && artist[0]) snprintf(out, n, "%s - %s", artist, title);
    else if (title[0]) snprintf(out, n, "%s", title);
    else { snprintf(out, n, "%s", fallback); char *dot = strrchr(out, '.'); if (dot) *dot = 0; }
}
static uint32_t jk_mine_known(const char *file, long size) {      /* its club number when it was sent already */
    char p[MAX_PATH + 32], d[MAX_PATH]; juke_dir(d, sizeof d, "jukebox_cache"); snprintf(p, sizeof p, "%s/mine.txt", d);
    FILE *f = fopen(p, "rb"); if (!f) return 0;
    char line[MAX_PATH + 64]; uint32_t got = 0;
    while (fgets(line, sizeof line, f)) {
        char *a = strchr(line, '\t'); if (!a) continue; char *b = strchr(a + 1, '\t'); if (!b) continue;
        char *e = b + 1 + strcspn(b + 1, "\r\n"); *e = 0;
        if (atol(line) == size && !strcmp(b + 1, file)) got = (uint32_t)strtoul(a + 1, NULL, 10);
    }
    fclose(f);
    return got;
}
static void jk_mine_scan(void) {
    char d[MAX_PATH], pat[MAX_PATH + 8]; juke_dir(d, sizeof d, "songs"); CreateDirectoryA(d, NULL);
    snprintf(pat, sizeof pat, "%s/*.mp3", d);
    g_jk_nmine = 0;
    WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            JkMine *m = &g_jk_mine[g_jk_nmine];
            snprintf(m->file, sizeof m->file, "%s/%s", d, fd.cFileName);
            jk_to_utf8(fd.cFileName, m->shown, sizeof m->shown);
            m->size = (long)fd.nFileSizeLow;
            jk_mp3_title(m->file, m->shown, m->title, sizeof m->title);
            m->club = jk_mine_known(fd.cFileName, m->size);
            if (++g_jk_nmine >= (int)(sizeof g_jk_mine / sizeof g_jk_mine[0])) break;
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    g_jk_mine_at = ImGui::GetTime();
}
static JkMine g_jk_up_job;
/* (2026-12-31, Pirri: no song could be sent any more) a song marked read-only in Windows made sending.mp3 read-only too: it was
 * not deleted, and every song after it failed (access denied), with nothing on screen or in the log */
static void jk_tmp_gone(const char *tmp) {
#ifdef _WIN32
    SetFileAttributesA(tmp, FILE_ATTRIBUTE_NORMAL);
#endif
    remove(tmp);
}
static void jk_unread(const char *name, DWORD err) {     /* a song that could not be copied: said on screen and in the log */
    snprintf(g_jk_up_msg, sizeof g_jk_up_msg, "That file could not be read (error %lu): copy it to the desktop and try again", (unsigned long)err);
    printf("menu: rocola: \"%s\" could not be copied (error %lu)\n", name, (unsigned long)err); fflush(stdout);
}
static int g_jk_coins = -1;                             /* SotoCoins free to spend (-1: not known) */
static int jk_can_pay(void) { return g_jk.my_place || g_jk_coins < 0 || g_jk_coins >= 1; }
/* one song to the club: `tmp` (a copy with a plain name: the file's own may have any letters) -> its club number, 0 when
 * refused (g_jk_up_msg says why); remembered in mine.txt by its size and its name in the songs folder (base) */
static uint32_t jk_send(const char *tmp, const char *title, long size, const char *base) {
    uint32_t id = 0;
    int st = net_juke_up(tmp, title, &id);
    if (st == 200 && id) {
        char d[MAX_PATH], p[MAX_PATH + 32]; juke_dir(d, sizeof d, "jukebox_cache"); snprintf(p, sizeof p, "%s/mine.txt", d);
        FILE *f = fopen(p, "ab");
        if (f) { fprintf(f, "%ld\t%u\t%s\n", size, id, base); fclose(f); }
        printf("menu: rocola: sent \"%s\" (club song %u)\n", title, id); fflush(stdout);
        return id;
    }
    if (st == 400) snprintf(g_jk_up_msg, sizeof g_jk_up_msg, "Refused: it must be an MP3 of 15 s to 12 minutes, at most 15 MB");
    else if (st == 403) snprintf(g_jk_up_msg, sizeof g_jk_up_msg, "Refused: be in the Ranked Room (online) to send songs");
    else if (st == 429) snprintf(g_jk_up_msg, sizeof g_jk_up_msg, "Refused: you sent many songs already (or too fast): try later");
    else snprintf(g_jk_up_msg, sizeof g_jk_up_msg, "The song could not be sent (the server was not reached): try again");
    printf("menu: rocola: \"%s\" not sent (HTTP %d)\n", title, st); fflush(stdout);
    return 0;
}
static void jk_sent_queue(uint32_t id, const char *title, int sent) {      /* after a song was sent: queue it (1 SotoCoin) */
    if (jk_can_pay()) {
        net_juke_op(NET_JUKE_QUEUE, 1, id, title);
        if (sent > 1) snprintf(g_jk_up_msg, sizeof g_jk_up_msg, "%d songs sent to the club; in the queue: %s", sent, title);
        else snprintf(g_jk_up_msg, sizeof g_jk_up_msg, "Sent and in the queue: %s", title);
    } else if (sent > 1) snprintf(g_jk_up_msg, sizeof g_jk_up_msg, "%d songs sent to the club (1 SotoCoin queues one)", sent);
    else snprintf(g_jk_up_msg, sizeof g_jk_up_msg, "Sent to the club: %s (1 SotoCoin queues it)", title);
}
static DWORD WINAPI jk_up_thread(LPVOID a) {
    (void)a;
    JkMine m = g_jk_up_job;
    char d[MAX_PATH], tmp[MAX_PATH + 32]; juke_dir(d, sizeof d, "jukebox_cache"); CreateDirectoryA(d, NULL);
    snprintf(tmp, sizeof tmp, "%s/sending.mp3", d);
    const char *base = strrchr(m.file, '/'); base = base ? base + 1 : m.file;
    uint32_t id = 0;
    jk_tmp_gone(tmp);
    if (CopyFileA(m.file, tmp, FALSE)) { id = jk_send(tmp, m.title, m.size, base); jk_tmp_gone(tmp); }
    else jk_unread(m.shown, GetLastError());
    if (id) jk_sent_queue(id, m.title, 1);
    g_jk_up_t = ImGui::GetTime();
    g_jk_mine_at = -100;                                 /* (scanned again: its club number) */
    g_jk_club_at = -100;
    InterlockedExchange(&g_jk_up_busy, 0);
    return 0;
}

/* ---- ADD SONGS: the system's file picker (Windows: its Open dialog; Linux: zenity or kdialog) */
static HWND g_jk_owner;
static int g_jk_no_picker;                              /* (Linux) neither zenity nor kdialog answered */
static int jk_pick(char out[][MAX_PATH], wchar_t wout[][MAX_PATH], int most) {      /* the MP3s chosen (paths), 0: none */
    int n = 0;
#ifdef _WIN32
    typedef BOOL (WINAPI *Gofn)(LPOPENFILENAMEW);
    static HMODULE dll; if (!dll) dll = LoadLibraryA("comdlg32.dll");
    Gofn gofn = dll ? (Gofn)GetProcAddress(dll, "GetOpenFileNameW") : NULL;
    if (!gofn) return 0;
    static wchar_t buf[32768]; buf[0] = 0;
    OPENFILENAMEW o; memset(&o, 0, sizeof o);
    o.lStructSize = sizeof o; o.hwndOwner = g_jk_owner;
    o.lpstrFilter = L"MP3 songs (*.mp3)\0*.mp3\0"; o.lpstrFile = buf; o.nMaxFile = 32768;
    o.lpstrTitle = L"Choose your songs for the Rocola (MP3)";
    o.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    if (!gofn(&o)) return 0;
    const wchar_t *dir = buf, *f = buf + wcslen(buf) + 1;
    if (!*f) { snprintf(out[0], MAX_PATH, "-"); wcsncpy(wout[0], buf, MAX_PATH - 1); wout[0][MAX_PATH - 1] = 0; return 1; }      /* (one: the whole path) */
    for (; *f && n < most; f += wcslen(f) + 1) {
        if (wcslen(dir) + wcslen(f) + 2 >= MAX_PATH) continue;
        swprintf(wout[n], MAX_PATH, L"%ls\\%ls", dir, f); snprintf(out[n], MAX_PATH, "-"); n++;
    }
#else
    FILE *pp = popen("zenity --file-selection --multiple --separator='\n' --title='Choose your songs for the Rocola (MP3)' --file-filter='MP3 | *.mp3 *.MP3' 2>/dev/null"
                     " || kdialog --getopenfilename ~ 'MP3 (*.mp3)' --multiple --separate-output 2>/dev/null", "r");
    if (!pp) return 0;
    char line[MAX_PATH];
    while (n < most && fgets(line, sizeof line, pp)) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0]) { snprintf(out[n], MAX_PATH, "%s", line); wout[n][0] = 0; n++; }
    }
    int rc = pclose(pp);
    g_jk_no_picker = n == 0 && rc != -1 && (rc >> 8) == 127;      /* (the shell's "command not found") */
#endif
    return n;
}
static volatile LONG g_jk_pick_busy;
static DWORD WINAPI jk_pick_thread(LPVOID a) {
    (void)a;
    static char paths[20][MAX_PATH]; static wchar_t wpaths[20][MAX_PATH];
    int n = jk_pick(paths, wpaths, 20);
    printf("menu: rocola: %d song(s) chosen in the picker\n", n); fflush(stdout);
    if (n <= 0) {                                       /* (cancelled: the message goes; Linux without a picker: say so) */
        if (g_jk_no_picker) { snprintf(g_jk_up_msg, sizeof g_jk_up_msg, "No file picker on this PC: install zenity (or kdialog), or put MP3s in the songs folder (-)"); g_jk_up_t = ImGui::GetTime(); }
        else g_jk_up_t = -100;
        InterlockedExchange(&g_jk_pick_busy, 0); InterlockedExchange(&g_jk_up_busy, 0); return 0;
    }
    char songs[MAX_PATH], cache[MAX_PATH], tmp[MAX_PATH + 32];
    juke_dir(songs, sizeof songs, "songs"); CreateDirectoryA(songs, NULL);
    juke_dir(cache, sizeof cache, "jukebox_cache"); CreateDirectoryA(cache, NULL);
    snprintf(tmp, sizeof tmp, "%s/sending.mp3", cache);
    int sent = 0, big = 0; uint32_t first = 0; char first_title[64] = "";
    for (int i = 0; i < n; i++) {
        char base[MAX_PATH], shown[MAX_PATH * 2], title[64];
        int ok = 0;
        jk_tmp_gone(tmp);
#ifdef _WIN32
        const wchar_t *wb = wcsrchr(wpaths[i], L'\\'); wb = wb ? wb + 1 : wpaths[i];
        WideCharToMultiByte(CP_ACP, 0, wb, -1, base, sizeof base, NULL, NULL);
        WideCharToMultiByte(CP_UTF8, 0, wb, -1, shown, sizeof shown, NULL, NULL);
        wchar_t wsongs[MAX_PATH], wdest[MAX_PATH * 2];
        MultiByteToWideChar(CP_ACP, 0, songs, -1, wsongs, MAX_PATH);
        swprintf(wdest, MAX_PATH * 2, L"%ls\\%ls", wsongs, wb);
        if (_wcsicmp(wdest, wpaths[i])) CopyFileW(wpaths[i], wdest, FALSE);      /* (kept in the songs folder: MY SONGS lists it) */
        wchar_t wtmp[MAX_PATH + 32]; MultiByteToWideChar(CP_ACP, 0, tmp, -1, wtmp, MAX_PATH + 32);
        ok = CopyFileW(wpaths[i], wtmp, FALSE);
#else
        const char *b = strrchr(paths[i], '/'); b = b ? b + 1 : paths[i];
        snprintf(base, sizeof base, "%s", b); snprintf(shown, sizeof shown, "%s", b);
        char dest[MAX_PATH * 2]; snprintf(dest, sizeof dest, "%s/%s", songs, b);
        if (strcmp(dest, paths[i])) CopyFileA(paths[i], dest, FALSE);
        ok = CopyFileA(paths[i], tmp, FALSE);
#endif
        if (!ok) { jk_unread(shown, GetLastError()); continue; }
        FILE *f = fopen(tmp, "rb"); long size = 0;
        if (f) { fseek(f, 0, SEEK_END); size = ftell(f); fclose(f); }
        if (size > (15l << 20)) { big++; jk_tmp_gone(tmp); printf("menu: rocola: \"%s\" is too big (%ld bytes)\n", shown, size); fflush(stdout); continue; }
        jk_mp3_title(tmp, shown, title, sizeof title);
        if (n > 1) snprintf(g_jk_up_msg, sizeof g_jk_up_msg, "Sending %d of %d: %s...", i + 1, n, title);
        else snprintf(g_jk_up_msg, sizeof g_jk_up_msg, "Sending %s to the club...", title);
        uint32_t id = jk_send(tmp, title, size, base);
        jk_tmp_gone(tmp);
        if (id) { sent++; if (!first) { first = id; snprintf(first_title, sizeof first_title, "%s", title); } }
    }
    if (first) jk_sent_queue(first, first_title, sent);
    else if (big) snprintf(g_jk_up_msg, sizeof g_jk_up_msg, "Too big: the Rocola takes songs up to 15 MB");
    g_jk_up_t = ImGui::GetTime();
    g_jk_mine_at = -100; g_jk_club_at = -100;
    InterlockedExchange(&g_jk_pick_busy, 0);
    InterlockedExchange(&g_jk_up_busy, 0);
    return 0;
}
static void jk_add_songs(void) {
    if (InterlockedCompareExchange(&g_jk_up_busy, 1, 0)) { hs_toast("Songs are being sent already: a moment", IM_COL32(255, 200, 90, 255)); return; }
    InterlockedExchange(&g_jk_pick_busy, 1);
#ifdef _WIN32
    g_jk_owner = GetForegroundWindow();
#endif
    snprintf(g_jk_up_msg, sizeof g_jk_up_msg, "Choose your MP3s in the window that opened...");
    g_jk_up_t = ImGui::GetTime() + 1e6;
    HANDLE t = CreateThread(NULL, 0, jk_pick_thread, NULL, 0, NULL);
    if (t) CloseHandle(t); else { InterlockedExchange(&g_jk_pick_busy, 0); InterlockedExchange(&g_jk_up_busy, 0); }
    printf("menu: rocola: the file picker opened\n"); fflush(stdout);
}

/* ---- the Smash songs, by series (sorted once the titles are here), with the search */
typedef struct { int song; int series; } JkRow;          /* song -1: a series' heading */
static JkRow *g_jk_rows; static int g_jk_nrows, g_jk_rows_for = -2; static char g_jk_rows_q[64];
static int jk_has(const char *hay, const char *q) {     /* case-blind (ASCII) substring */
    if (!q[0]) return 1;
    for (const char *h = hay; *h; h++) {
        const char *a = h, *b = q;
        while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) a++, b++;
        if (!*b) return 1;
    }
    return 0;
}
static int jk_cmp_song(const void *a, const void *b) {
    int x = *(const int *)a, y = *(const int *)b, sx, sy; const char *tx, *ty;
    juke_song(x, NULL, &tx, &sx, NULL); juke_song(y, NULL, &ty, &sy, NULL);
    int c = strcmp(juke_series_name(sx), juke_series_name(sy));
    return c ? c : strcmp(tx, ty);
}
static void jk_smash_rows(void) {
    int ready = juke_catalog_ready();
    if (ready == g_jk_rows_for && !strcmp(g_jk_rows_q, g_jk_q) && g_jk_rows) return;
    g_jk_rows_for = ready; snprintf(g_jk_rows_q, sizeof g_jk_rows_q, "%s", g_jk_q);
    int n = juke_songs_count();
    int *order = (int *)malloc(sizeof(int) * (size_t)n);
    free(g_jk_rows); g_jk_rows = (JkRow *)malloc(sizeof(JkRow) * (size_t)(n * 2 + 1)); g_jk_nrows = 0;
    if (!order || !g_jk_rows) { free(order); return; }
    for (int i = 0; i < n; i++) order[i] = i;
    qsort(order, (size_t)n, sizeof(int), jk_cmp_song);
    int last = -1;
    for (int k = 0; k < n; k++) {
        int i = order[k], s; const char *t; juke_song(i, NULL, &t, &s, NULL);
        if (!jk_has(t, g_jk_q) && !jk_has(juke_series_name(s), g_jk_q)) continue;
        if (s != last) { g_jk_rows[g_jk_nrows].song = -1; g_jk_rows[g_jk_nrows].series = s; g_jk_nrows++; last = s; }
        g_jk_rows[g_jk_nrows].song = i; g_jk_rows[g_jk_nrows].series = s; g_jk_nrows++;
    }
    free(order);
}

/* ---- the song playing: its name */
static void jk_name(int kind, uint64_t id, const char *sent_title, char *out, size_t n) {
    if (kind == 0) { int i = juke_song_find(id); const char *t = NULL; if (i >= 0) juke_song(i, NULL, &t, NULL, NULL); snprintf(out, n, "%s", t ? t : sent_title); return; }
    snprintf(out, n, "%s", sent_title[0] ? sent_title : "A club song");
}
static void jk_time(char *out, size_t n, float s) { int t = (int)(s < 0 ? 0 : s); snprintf(out, n, "%d:%02d", t / 60, t % 60); }

/* (2026-12-15, owner: "smash town tiene que tener las canciones de los pueblos de pokemon y el coliseo tambien tiene que
 * tener canciones adentro") the music of Smash Town and of the Coliseo: a fixed list of the game's own songs each (stream
 * ids as in juke_songs.inc; the sound is the player's own data.arc), played one after another. Which song and where in it
 * come from the calendar clock, so everyone there hears about the same. -> 1 with the song and when it began. */
static int jk_ambient(int hm_room, uint64_t *id, double *start) {
    static const uint64_t town[] = {0x34ac463be1ull /* Pokemon Center */, 0x3ff31338aaull /* Road to Viridian City */, 0x3004807723ull /* Lumiose City */,
                                    0x334a36fed0ull /* Saffron City */, 0x3243f7f563ull /* Route 209 */};
    /* (2026-12-21, owner: the Coliseo is EL PALENQUE now: "cambiarla a ambiente de cantina") guitars and a party band */
    static const uint64_t coli[] = {0x34788e563eull /* Zelda: Gerudo Valley */, 0x34b5b3e8e9ull /* Street Fighter II: Vega's stage */, 0x3249b92219ull /* Mario Sunshine: Delfino Plaza */,
                                    0x39ec9f0f8full /* Mario Odyssey: the Mario theme by the town's band */, 0x373719cc51ull /* Mario Odyssey: Jump Up, Super Star! */};
    const uint64_t *L = hm_room == HM_COLI ? coli : town;      /* (2026-12-22: the team houses: the town's music) */ const int n = 5;
    static int was_room = -1, was_i = -1; static double began;
    uint32_t ms[5]; uint64_t total = 0;
    for (int i = 0; i < n; i++) { int k = juke_song_find(L[i]); ms[i] = 0; if (k >= 0) juke_song(k, NULL, NULL, NULL, &ms[i]); total += ms[i]; }
    if (!total) return 0;
    uint64_t at = ((uint64_t)time(NULL) * 1000ull) % total; int i = 0;
    while (i < n - 1 && (ms[i] == 0 || at >= ms[i])) { at -= ms[i]; i++; }
    if (hm_room != was_room || i != was_i) {
        was_room = hm_room; was_i = i; began = juke_now_s() - at / 1000.0;
        printf("menu: %s music: song %d of %d, %.0f s in\n", hm_room == HM_TOWN ? "Smash Town" : "Coliseo", i + 1, n, at / 1000.0); fflush(stdout);
    }
    *id = L[i]; *start = began;
    return 1;
}
/* ---- every frame of the room's screen */
static void jk_search_start(void);
static ULONGLONG g_jk_frame_t;                           /* (GetTickCount64) the room's screen last called jk_frame */
extern "C" int rbn_spectating(void);                    /* (net_session.c) this game watches a fight */
/* (2026-12-15, owner: "los espectadores si deberian de poder escuchar las rolas") every frame: a fight this game watches
   (a spectator, not a player) keeps the Rocola's song of now playing (in place of the stage's music, as in the room),
   unless the player turned the Rocola off for itself */
static void jk_spec_frame(void) {
    if (GetTickCount64() - g_jk_frame_t < 200) return;      /* (the room's screen is up: jk_frame does it) */
    /* (2026-12-16, owner: "un boton que este apagado por default ... si la gente lo enciende las canciones de la rocola se
       escuchan dentro de la pelea no solo el espectador") with "Rocola in my fights" on, this player's own fights too. Only
       the sound already mixed: nothing of the fight itself */
    if (g_jk_off || !dm_fight_on() || !(rbn_spectating() || g_jk_fight) || !net_hall_member()) return;
    static int said;
    if (g_jk_fight) { static ULONGLONG told; if (GetTickCount64() - told > 15000) { told = GetTickCount64(); net_juke_op(NET_JUKE_FIGHT_ON, 0, 0, ""); } }      /* (the lobby keeps the song going for it) */
    if (!net_juke_state(&g_jk) || !g_jk.playing) return;
    g_jk_known = 1;
    if (!said) { said = 1; printf("menu: jukebox: plays while this game %s a fight%c", rbn_spectating() ? "watches" : "plays", 10); fflush(stdout); }
    juke_frame(1, g_jk.now.kind, g_jk.now.id, g_jk.rx_s - g_jk.elapsed_ms / 1000.0, g_jk_vol);
}
static void jk_frame(const NetHall *h) {
    g_jk_frame_t = GetTickCount64();
    {   static int st = -1; static double t0;          /* (test only) SSBU_JUKE_SEARCH_TEST=<text>: 20 s in the room, the Rocola opens on
                                                           SMASH SONGS, its search starts and <text> is typed into it, one key at a time */
        static const char *txt;
        if (st < 0) { txt = getenv("SSBU_JUKE_SEARCH_TEST"); st = txt && txt[0] ? 0 : 99; t0 = ImGui::GetTime(); }
        double t = ImGui::GetTime() - t0;
        if (st == 0 && t > 20) { jk_open("test"); g_jk_tab = JK_SMASH; jk_search_start(); st = 1; }
        else if (st >= 1 && st < 99 && t > 20 + st * 0.3) { if (txt[st - 1]) { ct_char((unsigned char)txt[st - 1]); st++; } else st = 99; }
    }
    g_jk_coins = h->mm_known ? h->mm_balance - h->mm_held : -1;
    tv_set_light(rooms_light()); juke_set_light(rooms_light());      /* (2026-12-15) the rooms' light mode, F1 > Graphics */
    const int room = (g_hm_view == 1 && g_hm_room != 0) ? 2 : 1;
    g_jk_known = net_juke_state(&g_jk);
    static double asked;
    double now = ImGui::GetTime();
    if (room == 1 && !g_jk_known && now - asked > 4.0) { asked = now; net_juke_op(NET_JUKE_LOOK, 0, 0, ""); }
    int kind = -1; uint64_t id = 0; double start = 0;
    if (g_jk_known && g_jk.playing) { kind = g_jk.now.kind; id = g_jk.now.id; start = g_jk.rx_s - g_jk.elapsed_ms / 1000.0; }
    if (room == 2 && g_hm_room >= HM_TOWN && jk_ambient(g_hm_room, &id, &start)) juke_frame(1, 0, id, start, g_jk_vol);      /* (Smash Town, the Coliseo: their own music) */
    else juke_frame(room, room == 1 && !g_jk_off && !g_yt_open ? kind : -1, id, start, g_jk_vol);      /* (the Rocola off for this player, or seated at the YouTube TV: nothing plays here) */
    if (g_jk_fight && room == 1) { static double told = -100; if (now - told > 15.0) { told = now; net_juke_op(NET_JUKE_FIGHT_ON, 0, 0, ""); } }      /* (2026-12-16, lobby 3.12) said again now and then: a lobby restarted, a room entered again */
    static int broke_was;
    if (g_jk_known && g_jk.broke && !broke_was) hs_toast("You need 1 SotoCoin to put a song in the queue", IM_COL32(255, 120, 90, 255));
    broke_was = g_jk_known && g_jk.broke;
    if (room == 1 && g_jk_known && g_jk.nrows > 0 && g_jk.rows[0].kind == 1) juke_prefetch((uint32_t)g_jk.rows[0].id);      /* (the next one, ahead) */
    if (room == 1 && kind == 0) juke_catalog_ready();
    if (room != 1 && g_jk_open) g_jk_open = 0;
}

static void jk_open(const char *why) {
    if ((g_hm_view == 1 && g_hm_room != 0)) return;
    g_jk_open = 1;
    if (!g_jk_known || !g_jk.playing) g_jk_tab = g_jk_tab ? g_jk_tab : JK_SMASH;
    juke_catalog_ready();
    jk_club_fetch(0);
    printf("menu: jukebox opened (%s)\n", why); fflush(stdout);
}
static int jk_list_len(int tab) {
    if (tab == JK_SMASH) { jk_smash_rows(); return g_jk_nrows; }
    if (tab == JK_CLUB) { int n = 0; AcquireSRWLockShared(&g_jk_club_lock); for (int i = 0; i < g_jk_nclub; i++) n += jk_has(g_jk_club[i].title, g_jk_q) || jk_has(g_jk_club[i].by, g_jk_q); ReleaseSRWLockShared(&g_jk_club_lock); return n; }
    if (tab == JK_MINE) return g_jk_nmine;
    return 0;
}
static int jk_club_at(int k, JkClub *out) {             /* the k-th club song the search shows */
    int got = 0;
    AcquireSRWLockShared(&g_jk_club_lock);
    for (int i = 0; i < g_jk_nclub; i++) if (jk_has(g_jk_club[i].title, g_jk_q) || jk_has(g_jk_club[i].by, g_jk_q)) { if (k-- == 0) { *out = g_jk_club[i]; got = 1; break; } }
    ReleaseSRWLockShared(&g_jk_club_lock);
    return got;
}
static void jk_search_start(void) {
    AcquireSRWLockExclusive(&g_ct_lock); g_ct_len = 0; g_ct_buf[0] = 0; ReleaseSRWLockExclusive(&g_ct_lock);
    InterlockedExchange(&g_ct_mode, 1); InterlockedExchange(&g_ct_send, 0); InterlockedExchange(&g_ct_on, 1);
    g_jk_searching = 1; g_jk_q[0] = 0; g_jk_clear_until = ImGui::GetTime() + 0.3;
    printf("menu: jukebox: searching%c", 10); fflush(stdout);
}
static void jk_act(int tab, int sel) {                  /* A on a row */
    if (tab == JK_SMASH) {
        jk_smash_rows();
        if (sel < 0 || sel >= g_jk_nrows || g_jk_rows[sel].song < 0) return;
        uint64_t id; const char *t; juke_song(g_jk_rows[sel].song, &id, &t, NULL, NULL);
        if (!jk_can_pay()) { hs_toast("You need 1 SotoCoin to put a song in the queue", IM_COL32(255, 120, 90, 255)); return; }
        net_juke_op(NET_JUKE_QUEUE, 0, id, t);
        char m[160]; snprintf(m, sizeof m, g_jk.my_place ? "Your song in the queue is now: %s (a change: free)" : "In the queue: %s (1 SotoCoin)", t); hs_toast(m, IM_COL32(120, 230, 140, 255));
    } else if (tab == JK_CLUB) {
        JkClub c; if (!jk_club_at(sel, &c)) return;
        if (!jk_can_pay()) { hs_toast("You need 1 SotoCoin to put a song in the queue", IM_COL32(255, 120, 90, 255)); return; }
        net_juke_op(NET_JUKE_QUEUE, 1, c.n, c.title);
        juke_prefetch(c.n);
        char m[160]; snprintf(m, sizeof m, g_jk.my_place ? "Your song in the queue is now: %s (a change: free)" : "In the queue: %s (1 SotoCoin)", c.title); hs_toast(m, IM_COL32(120, 230, 140, 255));
    } else if (tab == JK_MINE) {
        if (sel < 0 || sel >= g_jk_nmine) return;
        JkMine *m = &g_jk_mine[sel];
        if (m->club) {
            if (!jk_can_pay()) { hs_toast("You need 1 SotoCoin to put a song in the queue", IM_COL32(255, 120, 90, 255)); return; }
            net_juke_op(NET_JUKE_QUEUE, 1, m->club, m->title);
            char t[160]; snprintf(t, sizeof t, g_jk.my_place ? "Your song in the queue is now: %s (a change: free)" : "In the queue: %s (1 SotoCoin)", m->title); hs_toast(t, IM_COL32(120, 230, 140, 255)); return;
        }
        if (m->size > (15l << 20)) { hs_toast("That file is bigger than 15 MB: the Rocola takes songs up to 15 MB", IM_COL32(255, 120, 90, 255)); return; }
        if (InterlockedCompareExchange(&g_jk_up_busy, 1, 0)) { hs_toast("A song is being sent already: a moment", IM_COL32(255, 200, 90, 255)); return; }
        g_jk_up_job = *m;
        snprintf(g_jk_up_msg, sizeof g_jk_up_msg, "Sending %s to the club...", m->title); g_jk_up_t = ImGui::GetTime() + 1e6;
        HANDLE t = CreateThread(NULL, 0, jk_up_thread, NULL, 0, NULL);
        if (t) CloseHandle(t); else InterlockedExchange(&g_jk_up_busy, 0);
    }
}
static void jk_fight_toggle(void) {                     /* (2026-12-16) "Rocola in my fights": off by default */
    g_jk_fight = !g_jk_fight; hm_config_save();
    net_juke_op(g_jk_fight ? NET_JUKE_FIGHT_ON : NET_JUKE_FIGHT_OFF, 0, 0, "");
    printf("menu: jukebox: in this player's fights: %s\n", g_jk_fight ? "on" : "off"); fflush(stdout);
    hs_toast(g_jk_fight ? "Rocola in your fights: ON. You will hear the Rocola's songs while you fight" : "Rocola in your fights: OFF. Your fights have the stage's music", IM_COL32(200, 200, 255, 255));
}
static int jk_keys(uint64_t down) {                     /* its keys while open (1 = taken) */
    if (!g_jk_open) {
        int jb = 0; for (int i = 0; i < 20; i++) if (nnpad_kb_vk(i) == 'J') jb = 1;
        if (!jb && !hs_covered() && !g_menu_kb_typing() && ImGui::IsKeyPressed(ImGuiKey_J, false) && !(g_hm_view == 1 && g_hm_room != 0)) { jk_open("J"); return 1; }
        return 0;
    }
    if (g_jk_searching && g_ct_on && g_ct_mode && ImGui::GetTime() < g_jk_clear_until) { AcquireSRWLockExclusive(&g_ct_lock); if (g_ct_len == 1 && (g_ct_buf[0] == L'x' || g_ct_buf[0] == L'X')) { g_ct_len = 0; g_ct_buf[0] = 0; } ReleaseSRWLockExclusive(&g_ct_lock); }
    if (g_jk_searching && g_ct_on && g_ct_mode) { char q[sizeof g_jk_q * 2]; ct_text(q, sizeof q); snprintf(g_jk_q, sizeof g_jk_q, "%s", q); g_jk_sel[g_jk_tab] = 0; g_jk_top[g_jk_tab] = 0; if (down & BIT(B_B)) ct_stop("B (jukebox search)"); return 1; }
    if (g_jk_searching && !g_ct_on) { char q[sizeof g_jk_q * 2]; ct_text(q, sizeof q); snprintf(g_jk_q, sizeof g_jk_q, "%s", q); g_jk_searching = 0; }
    int tab = g_jk_tab;
    if (down & BIT(B_B)) { if (g_jk_q[0]) { g_jk_q[0] = 0; g_jk_sel[tab] = 0; } else { g_jk_open = 0; printf("menu: jukebox closed\n"); fflush(stdout); } return 1; }
    if (down & (BIT(B_L) | BIT(B_R))) { g_jk_tab = (tab + ((down & BIT(B_R)) ? 1 : 3)) % 4; g_jk_q[0] = 0; if (g_jk_tab == JK_CLUB) jk_club_fetch(0); if (g_jk_tab == JK_MINE) jk_mine_scan(); return 1; }
    float v = g_jk_vol;
    if (down & BIT(B_ZL)) v -= 0.1f;
    if (down & BIT(B_ZR)) v += 0.1f;
    if (v < 0) v = 0; if (v > 1) v = 1;
    if (v != g_jk_vol) { g_jk_vol = v; hm_config_save(); }
    if (down & BIT(B_PLUS)) {                           /* (2026-12-15, owner) the Rocola off / on for this player only */
        g_jk_off = !g_jk_off; hm_config_save();
        printf("menu: jukebox: %s for this player\n", g_jk_off ? "off" : "on"); fflush(stdout);
        hs_toast(g_jk_off ? "Rocola OFF for you: the others still hear it" : "Rocola ON", IM_COL32(200, 200, 255, 255));
        return 1;
    }
    if (down & BIT(B_Y)) {
        if (!g_jk_known || !g_jk.playing) hs_toast("Nothing plays right now", IM_COL32(255, 200, 90, 255));
        else { net_juke_op(NET_JUKE_SKIP, 0, 0, ""); hs_toast(g_jk.admin || g_jk.mine_now ? "Song skipped" : "You voted to skip this song", IM_COL32(200, 200, 255, 255)); }
        return 1;
    }
    if (tab == JK_NOW && (down & (BIT(B_LEFT) | BIT(B_RIGHT)))) { jk_fight_toggle(); return 1; }      /* (2026-12-16) the Rocola in my fights */
    if (tab == JK_NOW) {
        if ((down & BIT(B_X)) && g_jk.my_place) { net_juke_op(NET_JUKE_UNQUEUE, 0, 0, ""); hs_toast("Your song left the queue: your SotoCoin is back", IM_COL32(200, 200, 255, 255)); }
        if ((down & BIT(B_MINUS)) && g_jk.admin && g_jk.playing && g_jk.now.kind == 1) { net_juke_op(NET_JUKE_REMOVE, 0, 0, ""); hs_toast("That club song was taken out of the club's songs", IM_COL32(255, 160, 120, 255)); g_jk_club_at = -100; }
        if (down & BIT(B_A)) { g_jk_tab = JK_SMASH; }
        return 1;
    }
    if (tab == JK_MINE && (down & BIT(B_X))) { jk_add_songs(); return 1; }      /* (2026-12-15) ADD SONGS: the file picker */
    if (tab == JK_MINE && (down & BIT(B_MINUS))) {      /* the folder, opened in the system's file manager */
        char d[MAX_PATH]; juke_dir(d, sizeof d, "songs"); CreateDirectoryA(d, NULL);
#ifdef _WIN32
        ShellExecuteA(NULL, "open", d, NULL, NULL, SW_SHOWNORMAL);
#else
        if (!strchr(d, '\'') && !strchr(d, '"')) { char cmd[MAX_PATH + 64]; snprintf(cmd, sizeof cmd, "xdg-open '%s' >/dev/null 2>&1 &", d); if (system(cmd)) {} }
#endif
        hs_toast("The songs folder opened: put your MP3s there, then come back here", IM_COL32(200, 200, 255, 255));
        return 1;
    }
    if ((tab == JK_SMASH || tab == JK_CLUB) && (down & BIT(B_X))) { jk_search_start(); return 1; }
    int n = jk_list_len(tab), s = g_jk_sel[tab];
    if (n <= 0) return 1;
    if (down & BIT(B_UP)) s--;
    if (down & BIT(B_DOWN)) s++;
    if (tab == JK_SMASH && (down & (BIT(B_LEFT) | BIT(B_RIGHT)))) {      /* (left / right: the series before / after) */
        int d = (down & BIT(B_RIGHT)) ? 1 : -1, k = s + d;
        while (k >= 0 && k < n && g_jk_rows[k].song >= 0) k += d;
        if (k >= 0 && k < n) s = k + 1;
        else s = d > 0 ? n - 1 : 1;
    } else if (down & BIT(B_LEFT)) s -= 8;
    else if (down & BIT(B_RIGHT)) s += 8;
    if (s < 0) s = 0; if (s >= n) s = n - 1;
    if (tab == JK_SMASH) { int d = (down & BIT(B_UP)) ? -1 : 1; while (s >= 0 && s < n && g_jk_rows[s].song < 0) s += d; if (s < 0 || s >= n) { s = g_jk_sel[tab]; } }
    g_jk_sel[tab] = s;
    if (down & BIT(B_A)) jk_act(tab, s);
    return 1;
}

/* ---- the bar at the top of the Ranked Room */
/* (2026-12-15, owner: "y tambien quien puso la cancion") "put on by <name>" */
static void jk_bar_at(ImDrawList *dl, ImFont *f, float W, float H, float cx, float y) {
    if (g_jk_open) return;
    char t[200], name[128];
    float s = H * 0.02f;
    if (!g_jk_known) return;
    if (g_jk.playing) {
        jk_name(g_jk.now.kind, g_jk.now.id, g_jk.now.title, name, sizeof name);
        if (g_jk.now.who[0]) snprintf(t, sizeof t, "%s   -   put on by %s", name, g_jk.now.who);
        else snprintf(t, sizeof t, "%s   -   chosen by the Rocola", name);
    } else snprintf(t, sizeof t, "Rocola: nothing plays. Choose a song!");
    char cut[200]; hs_fit(cut, sizeof cut, f, s, W * 0.34f, t);
    const char *k = "J: Rocola";
    float w = s * 2.2f + hs_w(f, s, cut) + s * 2.6f + hs_w(f, s * 0.8f, k) + s;      /* (a wider gap: "J: Rocola" touched the title) */
    ImVec2 p0(cx - w * 0.5f, y), p1(cx + w * 0.5f, y + s * 1.7f);
    ImVec2 mp = ImGui::GetIO().MousePos;
    int over = mp.x >= p0.x && mp.x <= p1.x && mp.y >= p0.y && mp.y <= p1.y;
    dl->AddRectFilled(p0, p1, over ? IM_COL32(60, 30, 110, 235) : IM_COL32(14, 10, 30, 215), s * 0.85f);
    dl->AddRect(p0, p1, IM_COL32(255, 80, 200, (int)(120 + 100 * hs_pulse(3.0f))), s * 0.85f, 0, H * 0.0018f);
    /* a note: two heads and a beam */
    float nx = p0.x + s * 0.8f, ny = p0.y + s * 1.15f, bounce = g_jk.playing ? sinf((float)ImGui::GetTime() * 6.0f) * s * 0.08f : 0;
    ImU32 pink = IM_COL32(255, 110, 210, 255);
    dl->AddCircleFilled(ImVec2(nx, ny + bounce), s * 0.2f, pink); dl->AddCircleFilled(ImVec2(nx + s * 0.6f, ny - s * 0.12f + bounce), s * 0.2f, pink);
    dl->AddLine(ImVec2(nx + s * 0.18f, ny + bounce), ImVec2(nx + s * 0.18f, ny - s * 0.75f + bounce), pink, s * 0.1f);
    dl->AddLine(ImVec2(nx + s * 0.78f, ny - s * 0.12f + bounce), ImVec2(nx + s * 0.78f, ny - s * 0.87f + bounce), pink, s * 0.1f);
    dl->AddLine(ImVec2(nx + s * 0.18f, ny - s * 0.75f + bounce), ImVec2(nx + s * 0.78f, ny - s * 0.87f + bounce), pink, s * 0.16f);
    dl->AddText(f, s, ImVec2(p0.x + s * 2.2f, p0.y + s * 0.33f), IM_COL32(240, 240, 250, 255), cut);
    dl->AddText(f, s * 0.8f, ImVec2(p1.x - s - hs_w(f, s * 0.8f, k), p0.y + s * 0.45f), IM_COL32(255, 200, 90, 255), k);
    if (g_jk.playing && g_jk.now.ms) {                  /* how far in */
        JukeStatus st; juke_status(&st);
        float fr = st.pos_s / (g_jk.now.ms / 1000.0f); if (fr > 1) fr = 1; if (fr < 0) fr = 0;
        dl->AddLine(ImVec2(p0.x + s * 0.8f, p1.y - s * 0.12f), ImVec2(p0.x + s * 0.8f + (p1.x - p0.x - s * 1.6f) * fr, p1.y - s * 0.12f), pink, s * 0.1f);
    }
    if (over && ImGui::IsMouseClicked(0) && !g_lr_open && !g_tv_open) jk_open("a click on the bar");
}

static void jk_bar(ImDrawList *dl, ImFont *f, float W, float H, float y) {
    if (g_hm_view == 1 && g_hm_room != 0) return;       /* (the Tournament Room, Smash Town, the Coliseo: not there) */
    jk_bar_at(dl, f, W, H, W * 0.5f, y);
}

/* ---- the jukebox on the whole screen */
static void jk_draw(ImDrawList *dl, ImFont *f, ImFont *F, float W, float H) {
    if (!g_jk_open) return;
    if (g_jk_tab == JK_MINE && ImGui::GetTime() - g_jk_mine_at > 5.0) jk_mine_scan();      /* (new files in the folder show up) */
    const ImU32 white = IM_COL32(245, 245, 250, 255), dim = IM_COL32(160, 165, 185, 255), gold = IM_COL32(255, 191, 64, 255), pink = IM_COL32(255, 110, 210, 255);
    dl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(W, H), IM_COL32(18, 8, 34, 250), IM_COL32(18, 8, 34, 250), IM_COL32(6, 4, 14, 252), IM_COL32(6, 4, 14, 252));
    float s = H * 0.026f;
    char t[256], name[160], cut[200];
    /* the title, the volume */
    hs_text_outline(dl, F, H * 0.055f, ImVec2(W * 0.035f, H * 0.03f), white, IM_COL32(120, 0, 90, 255), "ROCOLA");
    if (g_jk_off && g_jk_coins >= 0) snprintf(t, sizeof t, "SotoCoins: %d     MUSIC OFF (only for you)", g_jk_coins);
    else if (g_jk_off) snprintf(t, sizeof t, "MUSIC OFF (only for you)");
    else if (g_jk_coins >= 0) snprintf(t, sizeof t, "SotoCoins: %d     Volume %d%%", g_jk_coins, (int)(g_jk_vol * 100 + 0.5f));
    else snprintf(t, sizeof t, "Volume %d%%", (int)(g_jk_vol * 100 + 0.5f));
    dl->AddText(f, s * 0.85f, ImVec2(W * 0.965f - hs_w(f, s * 0.85f, t), H * 0.045f), dim, t);
    /* the song playing, always on top */
    ImVec2 n0(W * 0.035f, H * 0.105f), n1(W * 0.965f, H * 0.215f);
    dl->AddRectFilled(n0, n1, IM_COL32(40, 18, 70, 230), s * 0.5f);
    dl->AddRect(n0, n1, IM_COL32(255, 80, 200, (int)(110 + 110 * hs_pulse(2.5f))), s * 0.5f, 0, H * 0.002f);
    JukeStatus st; juke_status(&st);
    if (g_jk_known && g_jk.playing) {
        jk_name(g_jk.now.kind, g_jk.now.id, g_jk.now.title, name, sizeof name);
        hs_fit(cut, sizeof cut, F, s * 1.25f, (n1.x - n0.x) * 0.62f, name);
        dl->AddText(F, s * 1.25f, ImVec2(n0.x + s, n0.y + s * 0.45f), white, cut);
        if (g_jk.now.kind == 0) { int i = juke_song_find(g_jk.now.id), se = 0; if (i >= 0) juke_song(i, NULL, NULL, &se, NULL); snprintf(t, sizeof t, "%s  -  ", i >= 0 ? juke_series_name(se) : "Smash"); }
        else snprintf(t, sizeof t, "Club song  -  ");
        size_t L = strlen(t);
        snprintf(t + L, sizeof t - L, g_jk.now.who[0] ? "asked for by %s" : "chosen by the Rocola (nobody asked for a song)", g_jk.now.who);
        dl->AddText(f, s * 0.85f, ImVec2(n0.x + s, n0.y + s * 2.0f), g_jk.now.who[0] ? gold : dim, t);
        char a[16], b[16]; jk_time(a, sizeof a, st.pos_s); jk_time(b, sizeof b, g_jk.now.ms / 1000.0f);
        snprintf(t, sizeof t, "%s / %s", a, b);
        float bx0 = n0.x + s, bx1 = n1.x - s * 9.5f, byy = n1.y - s * 0.75f, fr = g_jk.now.ms ? st.pos_s / (g_jk.now.ms / 1000.0f) : 0; if (fr > 1) fr = 1;
        dl->AddLine(ImVec2(bx0, byy), ImVec2(bx1, byy), IM_COL32(255, 255, 255, 50), s * 0.22f);
        dl->AddLine(ImVec2(bx0, byy), ImVec2(bx0 + (bx1 - bx0) * fr, byy), pink, s * 0.22f);
        dl->AddText(f, s * 0.8f, ImVec2(bx1 + s * 0.6f, byy - s * 0.45f), dim, t);
        const char *msg = st.state == JUKE_DOWNLOADING ? "Downloading the song..." : st.state == JUKE_LOADING ? "Loading the song..." : st.state == JUKE_FAILED ? st.msg : "";
        if (msg[0]) dl->AddText(f, s * 0.8f, ImVec2(n1.x - s - hs_w(f, s * 0.8f, msg), n0.y + s * 0.6f), st.state == JUKE_FAILED ? IM_COL32(255, 120, 90, 255) : dim, msg);
        else {
            snprintf(t, sizeof t, g_jk.voted ? "Skip: %d of %d votes (you voted)" : "Skip: %d of %d votes", g_jk.votes, g_jk.need);
            dl->AddText(f, s * 0.8f, ImVec2(n1.x - s - hs_w(f, s * 0.8f, t), n0.y + s * 0.6f), dim, t);
        }
    } else {
        dl->AddText(F, s * 1.1f, ImVec2(n0.x + s, n0.y + s * 0.7f), dim, g_jk_known ? "Nothing plays right now" : "Waiting for the club's server...");
        dl->AddText(f, s * 0.85f, ImVec2(n0.x + s, n0.y + s * 2.3f), dim, "Choose a song: everyone in the Ranked Room hears it.");
    }
    /* the tabs */
    float tx = W * 0.035f, ty = H * 0.235f;
    ImVec2 mp = ImGui::GetIO().MousePos; int click = ImGui::IsMouseClicked(0);
    {   /* (2026-12-16, owner) "Rocola in my fights", off by default: a switch beside the title, clicked (or Left / Right on NOW PLAYING) */
        const char *lab = g_jk_fight ? "IN MY FIGHTS: ON" : "IN MY FIGHTS: OFF";
        float lw = hs_w(f, s * 0.85f, lab) + s * 3.4f, lx = W * 0.035f + H * 0.26f;
        ImVec2 a(lx, H * 0.036f), b(lx + lw, H * 0.036f + s * 1.5f);
        int over = mp.x >= a.x && mp.x <= b.x && mp.y >= a.y && mp.y <= b.y;
        dl->AddRectFilled(a, b, g_jk_fight ? IM_COL32(40, 130, 70, 245) : over ? IM_COL32(70, 50, 100, 245) : IM_COL32(44, 34, 70, 245), s * 0.75f);
        float kx = g_jk_fight ? a.x + s * 1.75f : a.x + s * 0.75f;      /* the knob */
        dl->AddRectFilled(ImVec2(a.x + s * 0.3f, a.y + s * 0.3f), ImVec2(a.x + s * 2.2f, b.y - s * 0.3f), IM_COL32(0, 0, 0, 110), s * 0.45f);
        dl->AddCircleFilled(ImVec2(kx, (a.y + b.y) * 0.5f), s * 0.38f, g_jk_fight ? IM_COL32(150, 255, 170, 255) : dim, 16);
        dl->AddText(f, s * 0.85f, ImVec2(a.x + s * 2.7f, a.y + s * 0.3f), g_jk_fight ? white : dim, lab);
        if (over && click) jk_fight_toggle();
    }
    for (int i = 0; i < 4; i++) {
        float tw = hs_w(f, s, k_jk_tabs[i]) + s * 1.6f;
        ImVec2 a(tx, ty), b(tx + tw, ty + s * 1.7f);
        int on = i == g_jk_tab, over = mp.x >= a.x && mp.x <= b.x && mp.y >= a.y && mp.y <= b.y;
        dl->AddRectFilled(a, b, on ? IM_COL32(200, 60, 170, 255) : over ? IM_COL32(70, 40, 110, 255) : IM_COL32(40, 30, 70, 255), s * 0.4f);
        dl->AddText(f, s, ImVec2(a.x + s * 0.8f, a.y + s * 0.33f), on ? white : dim, k_jk_tabs[i]);
        if (over && click) { g_jk_tab = i; g_jk_q[0] = 0; if (i == JK_CLUB) jk_club_fetch(0); if (i == JK_MINE) jk_mine_scan(); }
        tx = b.x + s * 0.5f;
    }
    dl->AddText(f, s * 0.75f, ImVec2(tx + s * 0.4f, ty + s * 0.45f), dim, "L / R: tabs");
    /* (2026-12-15, owner: "en la pantalla de la rocola tambien deberia salir como va la queue") the queue on every tab: the
       next songs and my place, right of the tabs; a click goes to NOW PLAYING, where the whole queue is */
    if (g_jk_tab != JK_NOW && g_jk_known) {
        float qx0 = tx + s * 0.4f + hs_w(f, s * 0.75f, "L / R: tabs") + s * 1.5f, qx1 = W * 0.965f;
        size_t L = 0;
        if (g_jk.qlen == 0) L = (size_t)snprintf(t, sizeof t, "Queue: empty");
        else {
            L = (size_t)snprintf(t, sizeof t, "Next:");
            for (int i = 0; i < g_jk.nrows && i < 3 && L < sizeof t; i++) {
                const NetJukeRow *r = &g_jk.rows[i];
                jk_name(r->kind, r->id, r->title, name, sizeof name);
                L += (size_t)snprintf(t + L, sizeof t - L, "%s %d. %s (%s)", i ? "  " : "", i + 1, name, g_jk.my_place == i + 1 ? "you" : r->who);
            }
            if (g_jk.qlen > 3 && L < sizeof t) L += (size_t)snprintf(t + L, sizeof t - L, "  +%d more", g_jk.qlen - 3);
        }
        if (g_jk.my_place > 3 && L < sizeof t) snprintf(t + L, sizeof t - L, "  |  Your song: number %d", g_jk.my_place);
        if (qx1 - qx0 > s * 4) {
            hs_fit(cut, sizeof cut, f, s * 0.8f, qx1 - qx0, t);
            float qw = hs_w(f, s * 0.8f, cut);
            ImVec2 a(qx1 - qw, ty + s * 0.4f), b(qx1, ty + s * 1.4f);
            int over = mp.x >= a.x && mp.x <= b.x && mp.y >= a.y && mp.y <= b.y;
            dl->AddText(f, s * 0.8f, a, over ? white : g_jk.my_place ? gold : IM_COL32(200, 190, 230, 255), cut);
            if (over && click) g_jk_tab = JK_NOW;
        }
    }
    /* (2026-12-15, owner: "tiene que tener un searchbox") SMASH / CLUB: the search box; MY SONGS: ADD SONGS */
    float sy0 = H * 0.292f, sy1 = sy0 + s * 1.75f;
    if (g_jk_tab == JK_SMASH || g_jk_tab == JK_CLUB) {
        ImVec2 a(W * 0.035f, sy0), b(W * 0.6f, sy1);
        int typing = g_jk_searching && g_ct_on, over = mp.x >= a.x && mp.x <= b.x && mp.y >= a.y && mp.y <= b.y;
        dl->AddRectFilled(a, b, typing ? IM_COL32(40, 26, 70, 255) : over ? IM_COL32(34, 24, 58, 255) : IM_COL32(22, 16, 40, 255), s * 0.4f);
        dl->AddRect(a, b, typing ? pink : IM_COL32(120, 100, 170, 200), s * 0.4f, 0, typing ? H * 0.0022f : H * 0.0012f);
        ImVec2 lc(a.x + s * 0.85f, (a.y + b.y) * 0.5f - s * 0.08f);      /* the magnifying glass */
        dl->AddCircle(lc, s * 0.32f, typing ? pink : dim, 16, s * 0.1f);
        dl->AddLine(ImVec2(lc.x + s * 0.23f, lc.y + s * 0.23f), ImVec2(lc.x + s * 0.5f, lc.y + s * 0.5f), typing ? pink : dim, s * 0.12f);
        if (g_jk_q[0] || typing) snprintf(t, sizeof t, "%s%s", g_jk_q, typing && fmodf((float)ImGui::GetTime(), 1.0f) < 0.5f ? "_" : "");
        else snprintf(t, sizeof t, g_jk_tab == JK_SMASH ? "Search a song or a game (X or click here)" : "Search a song or who sent it (X or click here)");
        hs_fit(cut, sizeof cut, f, s * 0.9f, b.x - a.x - s * 2.2f, t);
        dl->AddText(f, s * 0.9f, ImVec2(a.x + s * 1.6f, a.y + s * 0.38f), g_jk_q[0] || typing ? white : dim, cut);
        if (over && click && !typing) jk_search_start();
        if (g_jk_q[0]) {
            snprintf(t, sizeof t, "%d found", g_jk_tab == JK_SMASH ? (jk_smash_rows(), g_jk_nrows) : jk_list_len(JK_CLUB));
            if (g_jk_tab == JK_SMASH) { int k = 0; for (int i = 0; i < g_jk_nrows; i++) k += g_jk_rows[i].song >= 0; snprintf(t, sizeof t, "%d found", k); }
            dl->AddText(f, s * 0.8f, ImVec2(b.x + s * 0.6f, a.y + s * 0.45f), gold, t);
        }
    } else if (g_jk_tab == JK_MINE) {
        const char *lab = g_jk_pick_busy ? "Choosing..." : g_jk_up_busy ? "Sending..." : "+  ADD SONGS";
        float bw = hs_w(F, s, lab) + s * 2.0f;
        ImVec2 a(W * 0.035f, sy0), b(W * 0.035f + bw, sy1);
        int over = mp.x >= a.x && mp.x <= b.x && mp.y >= a.y && mp.y <= b.y;
        dl->AddRectFilled(a, b, over ? IM_COL32(230, 90, 190, 255) : IM_COL32(200, 60, 170, 255), s * 0.4f);
        dl->AddText(F, s, ImVec2(a.x + s, a.y + s * 0.35f), white, lab);
        if (over && click && !g_jk_up_busy) jk_add_songs();
        dl->AddText(f, s * 0.8f, ImVec2(b.x + s * 0.8f, a.y + s * 0.45f), dim, "X: choose MP3s on your PC: they go to the club with your name");
    }
    /* the list */
    float ly0 = H * 0.345f, ly1 = H * 0.90f, rh = s * 1.55f;
    int vis = (int)((ly1 - ly0) / rh), tab = g_jk_tab;
    if (tab == JK_NOW) {
        if (!g_jk_known || g_jk.qlen == 0) {
            dl->AddText(f, s, ImVec2(W * 0.05f, ly0 + s), dim, "The queue is empty. A: choose a song (each player has one song in the queue at a time).");
        } else {
            snprintf(t, sizeof t, "NEXT IN THE QUEUE (%d)", g_jk.qlen);
            dl->AddText(f, s * 0.85f, ImVec2(W * 0.05f, ly0), gold, t);
            for (int i = 0; i < g_jk.nrows && i < vis - 1; i++) {
                const NetJukeRow *r = &g_jk.rows[i];
                float y = ly0 + rh * (i + 1);
                int mine = g_jk.my_place == i + 1;
                if (mine) dl->AddRectFilled(ImVec2(W * 0.04f, y - s * 0.15f), ImVec2(W * 0.96f, y + rh - s * 0.2f), IM_COL32(90, 50, 30, 200), s * 0.3f);
                jk_name(r->kind, r->id, r->title, name, sizeof name);
                snprintf(t, sizeof t, "%d.", i + 1);
                dl->AddText(f, s, ImVec2(W * 0.05f, y), dim, t);
                hs_fit(cut, sizeof cut, f, s, W * 0.55f, name);
                dl->AddText(f, s, ImVec2(W * 0.085f, y), white, cut);
                dl->AddText(f, s * 0.85f, ImVec2(W * 0.68f, y + s * 0.1f), mine ? gold : dim, mine ? "you" : r->who);
                char a[16]; jk_time(a, sizeof a, r->ms / 1000.0f);
                dl->AddText(f, s * 0.85f, ImVec2(W * 0.9f, y + s * 0.1f), dim, a);
            }
            if (g_jk.my_place > g_jk.nrows) { snprintf(t, sizeof t, "Your song is number %d in the queue", g_jk.my_place); dl->AddText(f, s * 0.9f, ImVec2(W * 0.05f, ly1 - s), gold, t); }
        }
    } else {
        int n = jk_list_len(tab), sel = g_jk_sel[tab], top = g_jk_top[tab];
        if (sel >= n) sel = g_jk_sel[tab] = n ? n - 1 : 0;
        if (tab == JK_SMASH && n > 0 && g_jk_rows[sel].song < 0 && sel + 1 < n) sel = g_jk_sel[tab] = sel + 1;
        if (sel < top) top = sel; if (sel >= top + vis) top = sel - vis + 1; if (top < 0) top = 0;
        float wheel = ImGui::GetIO().MouseWheel;
        if (wheel != 0 && mp.y >= ly0 && mp.y <= ly1) { top -= (int)(wheel * 3); if (top > n - vis) top = n - vis; if (top < 0) top = 0; if (sel < top) g_jk_sel[tab] = sel = top; if (sel >= top + vis) g_jk_sel[tab] = sel = top + vis - 1; }
        g_jk_top[tab] = top;
        if (tab == JK_SMASH && juke_catalog_ready() == 0) dl->AddText(f, s, ImVec2(W * 0.05f, ly0 + s), dim, "Reading the song titles from your game...");
        if (tab == JK_CLUB && n == 0) dl->AddText(f, s, ImVec2(W * 0.05f, ly0 + s), dim, g_jk_club_busy ? "Getting the club's songs..." : g_jk_q[0] ? "No club song has that." :
                                                  "No club songs yet. Send yours from MY SONGS!");
        if (tab == JK_MINE) {
            if (n == 0) {
                dl->AddText(f, s, ImVec2(W * 0.05f, ly0 + s), dim, "No songs of yours yet: press X (or ADD SONGS) and choose MP3s on your PC.");
                dl->AddText(f, s * 0.85f, ImVec2(W * 0.05f, ly0 + s * 2.6f), dim, "15 s to 12 minutes, up to 15 MB each. They are sent to the club and the first one goes in the queue:");
                dl->AddText(f, s * 0.85f, ImVec2(W * 0.05f, ly0 + s * 3.9f), dim, "then everyone can choose them in CLUB SONGS, with your name on them.");
            }
        }
        for (int i = top; i < n && i < top + vis; i++) {
            float y = ly0 + rh * (i - top);
            ImVec2 r0(W * 0.04f, y - s * 0.15f), r1(W * 0.96f, y + rh - s * 0.2f);
            int over = mp.x >= r0.x && mp.x <= r1.x && mp.y >= r0.y && mp.y <= r1.y;
            if (tab == JK_SMASH && g_jk_rows[i].song < 0) {      /* a series' heading */
                dl->AddText(f, s * 0.9f, ImVec2(W * 0.045f, y + s * 0.15f), gold, juke_series_name(g_jk_rows[i].series));
                dl->AddLine(ImVec2(W * 0.045f, y + rh - s * 0.3f), ImVec2(W * 0.96f, y + rh - s * 0.3f), IM_COL32(255, 191, 64, 70), 1.0f);
                continue;
            }
            int on = i == sel;
            if (on || over) dl->AddRectFilled(r0, r1, on ? IM_COL32(120, 70, 215, 230) : IM_COL32(60, 40, 100, 160), s * 0.3f);
            if (over && click) { if (on) jk_act(tab, i); else g_jk_sel[tab] = i; }
            char a[16] = "", who[64] = "";
            if (tab == JK_SMASH) {
                const char *ti; uint32_t ms; juke_song(g_jk_rows[i].song, NULL, &ti, NULL, &ms);
                snprintf(name, sizeof name, "%s", ti); jk_time(a, sizeof a, ms / 1000.0f);
            } else if (tab == JK_CLUB) {
                JkClub c; if (!jk_club_at(i, &c)) continue;
                snprintf(name, sizeof name, "%s", c.title); jk_time(a, sizeof a, c.ms / 1000.0f); snprintf(who, sizeof who, "sent by %s", c.by);
            } else {
                JkMine *m = &g_jk_mine[i];
                snprintf(name, sizeof name, "%s", m->title);
                snprintf(who, sizeof who, m->club ? "sent: in CLUB SONGS" : "not sent yet (A sends it)");
                snprintf(a, sizeof a, "%.1f MB", m->size / 1048576.0);
            }
            hs_fit(cut, sizeof cut, f, s, W * (who[0] ? 0.55f : 0.78f), name);
            dl->AddText(f, s, ImVec2(W * 0.06f, y), on ? white : IM_COL32(220, 222, 235, 255), cut);
            if (who[0]) dl->AddText(f, s * 0.8f, ImVec2(W * 0.66f, y + s * 0.15f), on ? gold : dim, who);
            dl->AddText(f, s * 0.8f, ImVec2(W * 0.9f, y + s * 0.15f), dim, a);
        }
        if (n > vis) {                                  /* the scrollbar */
            float h_ = (ly1 - ly0) * vis / n, y_ = ly0 + (ly1 - ly0 - h_) * top / (float)(n - vis);
            dl->AddRectFilled(ImVec2(W * 0.97f, ly0), ImVec2(W * 0.975f, ly1), IM_COL32(255, 255, 255, 30), 3.0f);
            dl->AddRectFilled(ImVec2(W * 0.97f, y_), ImVec2(W * 0.975f, y_ + h_), IM_COL32(255, 110, 210, 200), 3.0f);
        }
    }
    if (ImGui::GetTime() - g_jk_up_t < 6.0 || g_jk_up_busy) {      /* a song being sent, or just sent */
        float w = hs_w(f, s * 0.9f, g_jk_up_msg) + s * 1.5f;
        ImVec2 a(W * 0.5f - w * 0.5f, H * 0.865f), b(W * 0.5f + w * 0.5f, H * 0.865f + s * 1.6f);
        dl->AddRectFilled(a, b, IM_COL32(20, 14, 40, 240), s * 0.5f);
        if (g_jk_up_busy) hs_spinner(dl, ImVec2(a.x + s * 0.7f, (a.y + b.y) * 0.5f), s * 0.35f, white);
        dl->AddText(f, s * 0.9f, ImVec2(a.x + s * 1.2f, a.y + s * 0.3f), white, g_jk_up_msg);
    }
    /* the buttons */
    float by = H * 0.95f, bs = H * 0.022f, bx = W * 0.03f;
    if (g_jk_searching && g_ct_on) { hs_button(dl, f, bs, &bx, by, "Enter", "Done"); hs_button(dl, f, bs, &bx, by, "Esc", "Clear"); return; }
    const char *qa = g_jk.my_place ? "Change my song (free)" : "Queue it (1 SotoCoin)";
    if (tab == JK_NOW) { hs_button(dl, f, bs, &bx, by, "A", "Choose a song"); if (g_jk.my_place) hs_button(dl, f, bs, &bx, by, "X", "Take my song out"); hs_button(dl, f, bs, &bx, by, "Left/Right", g_jk_fight ? "Rocola in my fights: ON" : "Rocola in my fights: OFF"); }
    else if (tab == JK_MINE) { hs_button(dl, f, bs, &bx, by, "A", qa); hs_button(dl, f, bs, &bx, by, "X", "Add songs"); hs_button(dl, f, bs, &bx, by, "-", "Open the folder"); }
    else { hs_button(dl, f, bs, &bx, by, "A", qa); hs_button(dl, f, bs, &bx, by, "X", "Search"); }
    hs_button(dl, f, bs, &bx, by, "Y", g_jk.admin || g_jk.mine_now ? "Skip the song" : "Vote to skip");
    hs_button(dl, f, bs, &bx, by, "ZL/ZR", "Volume");
    hs_button(dl, f, bs, &bx, by, "+", g_jk_off ? "Music on" : "Music off (only for me)");
    if (tab == JK_NOW && g_jk.admin && g_jk.playing && g_jk.now.kind == 1) hs_button(dl, f, bs, &bx, by, "-", "Remove this club song");
    hs_button(dl, f, bs, &bx, by, "B", g_jk_q[0] ? "Clear the search" : "Back");
}
