/* yt_screen.inc - (2026-12-16, owner: "el tele que dice replays ... un tele para ver youtube ... que todo mundo pueda unirse y
 * que cuando te sentes se mira youtube algo que alguien haya puesto y que se puedan buscar videos y ponerlos y que si se pausa
 * se pause para todos") the Ranked Room's YouTube TV, included by menu.cpp after juke_screen.inc.
 *
 * A at the big screens of the Ranked Room: this player sits down and the TV's screen opens. The video is YouTube's own
 * player: a page of the club's server (tools/net/tv.py, /tv/p/<key>/<mine>) in a browser window. On Windows it is Edge (or
 * Chrome) in its "app" form with a profile of its own (<exe folder>\tv_browser), its frame taken off, owned by the game's
 * window and laid over the picture's place on this screen; elsewhere (and with neither browser) the player's own browser
 * opens the page. The page follows the room's clock from the lobby by itself: this file never talks to it.
 * The lobby keeps what plays, the clock and the queue (lobby 3.12: TV / TV_STATE, net_tv_*). One video of each player in the
 * queue; whoever put the video on, or an admin, pauses / moves / skips it; the others vote (half of the seated). */

static NetTv g_yt; static int g_yt_known;
static NetTvFound g_yt_found; static int g_yt_found_seen;
static int g_yt_view, g_yt_sel;                         /* view 0: the queue; 1: the search's results */
static int g_yt_typing, g_yt_wait;                      /* the typing is this screen's search; a search was sent, its results are awaited */
static double g_yt_clear_until, g_yt_wait_t, g_yt_open_t, g_yt_sit_t;
static char g_yt_q[64];
static int g_yt_msg_n = -1;
static ULONGLONG g_yt_draw_t;                           /* (GetTickCount64) the screen was last drawn */
static float g_yt_rect[4];                              /* the picture's place on the screen, in the menu's pixels */

/* ---------------------------------------------------------------- the browser window */
static int g_yw_mode;                                   /* 0 none; 1 a window of ours over the picture; 2 the player's own browser */
static char g_yw_url[320];
static int g_yw_styled;                                 /* (mode 1) the window was found and laid over the picture's place */
#ifdef _WIN32
static HWND g_yw_hwnd, g_yw_game; static HANDLE g_yw_proc; static RECT g_yw_at; static double g_yw_t0;
static int g_yw_m[4], g_yw_m_ok;                        /* the browser's own frame around the page (left, top, right, bottom), once measured */
static BOOL CALLBACK yw_enum_page(HWND h, LPARAM out) {      /* the page itself inside the browser's window */
    wchar_t cls[64];
    if (GetClassNameW(h, cls, 64) && !wcscmp(cls, L"Chrome_RenderWidgetHostHWND")) { *(HWND *)out = h; return FALSE; }
    return TRUE;
}
static BOOL CALLBACK yw_enum_game(HWND h, LPARAM out) {      /* the game's own window: the biggest visible one of this process */
    DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
    if (pid != GetCurrentProcessId() || !IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
    RECT r; GetClientRect(h, &r);
    HWND *best = (HWND *)out; RECT b = {0, 0, 0, 0}; if (*best) GetClientRect(*best, &b);
    if ((r.right - r.left) * (r.bottom - r.top) > (b.right - b.left) * (b.bottom - b.top)) *best = h;
    return TRUE;
}
static BOOL CALLBACK yw_enum_tv(HWND h, LPARAM out) {        /* the page's window: a Chromium one titled "ClubTV <key>" (tv.py sets it) */
    wchar_t cls[64], title[96];
    if (!IsWindowVisible(h) || !GetClassNameW(h, cls, 64) || wcsncmp(cls, L"Chrome_WidgetWin", 16)) return TRUE;
    if (!GetWindowTextW(h, title, 96) || wcsncmp(title, L"ClubTV ", 7)) return TRUE;
    *(HWND *)out = h;
    return FALSE;
}
static int yw_browser(wchar_t *out, size_t n) {         /* Edge, else Chrome: 1 = found */
    static const wchar_t *const keys[2] = {L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\msedge.exe", L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\chrome.exe"};
    static const HKEY roots[2] = {HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER};
    for (int k = 0; k < 2; k++) for (int r = 0; r < 2; r++) {
        DWORD sz = (DWORD)(n * sizeof(wchar_t));
        if (RegGetValueW(roots[r], keys[k], NULL, RRF_RT_REG_SZ, NULL, out, &sz) == ERROR_SUCCESS && GetFileAttributesW(out) != INVALID_FILE_ATTRIBUTES) return 1;
    }
    static const wchar_t *const paths[4] = {L"C:\\Program Files (x86)\\Microsoft\\Edge\\Application\\msedge.exe", L"C:\\Program Files\\Microsoft\\Edge\\Application\\msedge.exe",
                                             L"C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe", L"C:\\Program Files (x86)\\Google\\Chrome\\Application\\chrome.exe"};
    for (int i = 0; i < 4; i++) if (GetFileAttributesW(paths[i]) != INVALID_FILE_ATTRIBUTES) { _snwprintf(out, n, L"%s", paths[i]); out[n - 1] = 0; return 1; }
    return 0;
}
static void yw_screen_rect(RECT *out) {                 /* the picture's place, in the screen's pixels */
    RECT c = {0, 0, 0, 0}; POINT o = {0, 0};
    GetClientRect(g_yw_game, &c); ClientToScreen(g_yw_game, &o);
    ImVec2 ds = ImGui::GetIO().DisplaySize;
    float kx = ds.x > 1 ? (float)(c.right - c.left) / ds.x : 1.0f, ky = ds.y > 1 ? (float)(c.bottom - c.top) / ds.y : 1.0f;
    out->left = o.x + (LONG)(g_yt_rect[0] * kx + 0.5f); out->top = o.y + (LONG)(g_yt_rect[1] * ky + 0.5f);
    out->right = o.x + (LONG)(g_yt_rect[2] * kx + 0.5f); out->bottom = o.y + (LONG)(g_yt_rect[3] * ky + 0.5f);
}
#endif
static void yw_close(const char *why) {
    if (!g_yw_mode) return;
    printf("menu: tv: the browser window closes (%s)\n", why); fflush(stdout);
#ifdef _WIN32
    if (g_yw_mode == 1) {
        if (!g_yw_hwnd) EnumWindows(yw_enum_tv, (LPARAM)&g_yw_hwnd);
        if (g_yw_hwnd && IsWindow(g_yw_hwnd)) PostMessageW(g_yw_hwnd, WM_CLOSE, 0, 0);
        if (g_yw_proc) CloseHandle(g_yw_proc);
        g_yw_proc = NULL; g_yw_hwnd = NULL; g_yw_styled = 0; g_yw_m_ok = 0;
    }
#endif
    g_yw_mode = 0; g_yw_url[0] = 0;
}
static void yw_open(const char *url) {
    if (g_yw_mode && !strcmp(url, g_yw_url)) return;
    yw_close("another page");
    snprintf(g_yw_url, sizeof g_yw_url, "%s", url);
#ifdef _WIN32
    wchar_t exe[MAX_PATH];
    g_yw_game = NULL; EnumWindows(yw_enum_game, (LPARAM)&g_yw_game);
    if (g_yw_game && yw_browser(exe, MAX_PATH)) {
        wchar_t dir[MAX_PATH], cmd[1400], wurl[320];
        DWORD k = GetModuleFileNameW(NULL, dir, MAX_PATH - 16); while (k && dir[k - 1] != L'\\' && dir[k - 1] != L'/') k--; dir[k] = 0; wcscat(dir, L"tv_browser");
        MultiByteToWideChar(CP_UTF8, 0, url, -1, wurl, 320);
        RECT r; yw_screen_rect(&r);
        _snwprintf(cmd, 1400, L"\"%s\" --app=%s --user-data-dir=\"%s\" --no-first-run --no-default-browser-check --autoplay-policy=no-user-gesture-required"
                              L" --disable-features=Translate,msEdgeSidebarV2 --window-position=%ld,%ld --window-size=%ld,%ld",
                   exe, wurl, dir, (long)r.left, (long)r.top, (long)(r.right - r.left), (long)(r.bottom - r.top));
        cmd[1399] = 0;
        STARTUPINFOW si; PROCESS_INFORMATION pi; memset(&si, 0, sizeof si); memset(&pi, 0, sizeof pi);
        si.cb = sizeof si; si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_SHOWNOACTIVATE;
        if (CreateProcessW(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
            CloseHandle(pi.hThread); g_yw_proc = pi.hProcess; g_yw_hwnd = NULL; g_yw_styled = 0; g_yw_m_ok = 0; g_yw_t0 = ImGui::GetTime(); memset(&g_yw_at, 0, sizeof g_yw_at);
            g_yw_mode = 1;
            printf("menu: tv: the browser window opens (%ls) on %s\n", wcsrchr(exe, L'\\') ? wcsrchr(exe, L'\\') + 1 : exe, url); fflush(stdout);
            return;
        }
        printf("menu: tv: the browser did not start (error %lu): the player's own browser instead\n", GetLastError()); fflush(stdout);
    }
    ShellExecuteA(NULL, "open", url, NULL, NULL, SW_SHOWNOACTIVATE);
#else
    {   pid_t k_ = fork();                              /* (the player's browser, by xdg-open / open in a grandchild: no zombie) */
        if (k_ == 0) { if (fork() == 0) {
#ifdef __APPLE__
            execlp("open", "open", url, (char *)NULL);
#else
            execlp("xdg-open", "xdg-open", url, (char *)NULL);
#endif
            _exit(127); } _exit(0); }
        if (k_ > 0) { int st_; waitpid(k_, &st_, 0); } }
#endif
    g_yw_mode = 2;
    printf("menu: tv: the page opens in the player's own browser: %s\n", url); fflush(stdout);
}
#ifdef _WIN32
/* (2026-12-16, the owner's first run: only "Opening the video..." showed) two things kept the window from showing:
 * - graphics.ini "window = fullscreen" makes the game's window TOPMOST (display.c): the browser's window, put at HWND_TOP,
 *   stayed behind it. It is topmost exactly while the game's window is, and over it;
 * - the game's process is not DPI aware and the browser is: on a screen scaled by Windows (125 %...) the two count pixels
 *   differently. The placing runs as a per-monitor DPI aware thread: real pixels on both sides. */
static void *yw_dpi(void *to) {
    typedef void *(WINAPI *fn_t)(void *);
    static fn_t fn; static int looked;
    if (!looked) { looked = 1; HMODULE u = GetModuleHandleA("user32.dll"); if (u) fn = (fn_t)(void *)GetProcAddress(u, "SetThreadDpiAwarenessContext"); }
    return fn && to ? fn(to) : NULL;
}
static void yw_zorder(void) {
    static int said = -1;
    const int top = (GetWindowLongPtrW(g_yw_game, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0, is_top = (GetWindowLongPtrW(g_yw_hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
    int above = 0, k = 0;
    for (HWND w = GetWindow(g_yw_game, GW_HWNDPREV); w && !above && k < 4000; w = GetWindow(w, GW_HWNDPREV), k++) above = w == g_yw_hwnd;
    if (top == is_top && above) return;
    if (top) SetWindowPos(g_yw_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    else {                                              /* (another app in front of the game: not over that app, just over the game's window) */
        if (is_top) SetWindowPos(g_yw_hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        HWND prev = GetWindow(g_yw_game, GW_HWNDPREV);
        if (prev != g_yw_hwnd) SetWindowPos(g_yw_hwnd, prev ? prev : HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    if (said != top) { said = top; printf("menu: tv: the browser window goes over the game's window (%s)%c", top ? "topmost, as the game's" : "not topmost", 10); fflush(stdout); }
}
static void yw_place_(void);
#endif
static void yw_place(void) {                            /* every frame the screen is drawn: the window over the picture's place */
#ifdef _WIN32
    if (g_yw_mode != 1) return;
    void *was = yw_dpi((void *)(LONG_PTR)-4 /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 */);
    yw_place_();
    yw_dpi(was);
#endif
}
#ifdef _WIN32
static void yw_place_(void) {
    if (!g_yw_hwnd || !IsWindow(g_yw_hwnd)) {
        g_yw_hwnd = NULL; g_yw_styled = 0; g_yw_m_ok = 0;
        EnumWindows(yw_enum_tv, (LPARAM)&g_yw_hwnd);
        if (!g_yw_hwnd) {
            if (ImGui::GetTime() - g_yw_t0 > 25.0) { printf("menu: tv: no browser window after 25 s: the player's own browser instead%c", 10); fflush(stdout); char u[sizeof g_yw_url]; snprintf(u, sizeof u, "%s", g_yw_url); yw_close("no window"); ShellExecuteA(NULL, "open", u, NULL, NULL, SW_SHOWNOACTIVATE); snprintf(g_yw_url, sizeof g_yw_url, "%s", u); g_yw_mode = 2; }
            return;
        }
    }
    {   /* (2026-12-16) F1 over the rooms: the video's window would cover F1 (it is over the game's window): hidden until
         * F1 closes; the player stays seated and the video goes on */
        static int hid;
        if (hs_covered()) { if (!hid) { hid = 1; ShowWindow(g_yw_hwnd, SW_HIDE); printf("menu: tv: the browser window hidden (F1 is open)%c", 10); fflush(stdout); } return; }
        if (hid) { hid = 0; ShowWindow(g_yw_hwnd, SW_SHOWNOACTIVATE); printf("menu: tv: the browser window shown again (F1 closed)%c", 10); fflush(stdout); }
    }
    if (!g_yw_styled) {                                 /* its frame off, no taskbar button, never the active window; the game's window owns it */
        LONG_PTR st = GetWindowLongPtrW(g_yw_hwnd, GWL_STYLE), ex = GetWindowLongPtrW(g_yw_hwnd, GWL_EXSTYLE);
        SetWindowLongPtrW(g_yw_hwnd, GWL_STYLE, (st & ~(LONG_PTR)(WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX)) | WS_POPUP);
        SetWindowLongPtrW(g_yw_hwnd, GWL_EXSTYLE, ex | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE);
        SetWindowLongPtrW(g_yw_hwnd, GWLP_HWNDPARENT, (LONG_PTR)g_yw_game);
        SetWindowRgn(g_yw_hwnd, CreateRectRgn(0, 0, 0, 0), TRUE);      /* (nothing of it shows until its frame is measured) */
        g_yw_styled = 1; g_yw_m_ok = 0; memset(&g_yw_at, 0, sizeof g_yw_at);
        printf("menu: tv: the browser window is found%c", 10); fflush(stdout);
    }
    if (GetForegroundWindow() == g_yw_hwnd && ImGui::GetTime() - g_yw_t0 < 6.0) SetForegroundWindow(g_yw_game);      /* (it came up in front: the keys stay with the game) */
    RECT r; yw_screen_rect(&r);
    if (!g_yw_m_ok) {
        /* Edge / Chrome draw a title bar of their own inside the window whatever its style: the page's place inside the
           window is measured, the window is made that much bigger around the picture's place, and only the page is left
           showing (a window region) */
        HWND page = NULL; RECT wr, pr;
        EnumChildWindows(g_yw_hwnd, yw_enum_page, (LPARAM)&page);
        if (!memcmp(&r, &g_yw_at, sizeof r) && page && GetWindowRect(g_yw_hwnd, &wr) && GetWindowRect(page, &pr) && pr.right - pr.left > 80 && pr.bottom - pr.top > 40) {
            int m[4] = {(int)(pr.left - wr.left), (int)(pr.top - wr.top), (int)(wr.right - pr.right), (int)(wr.bottom - pr.bottom)};
            for (int i = 0; i < 4; i++) g_yw_m[i] = m[i] < 0 ? 0 : m[i] > 300 ? 300 : m[i];
            g_yw_m_ok = 1; memset(&g_yw_at, 0, sizeof g_yw_at);
            printf("menu: tv: the browser's frame: %d %d %d %d px: only the page shows%c", g_yw_m[0], g_yw_m[1], g_yw_m[2], g_yw_m[3], 10); fflush(stdout);
        }
    }
    if (memcmp(&r, &g_yw_at, sizeof r)) {
        int w = (int)(r.right - r.left), hh = (int)(r.bottom - r.top);
        const int *m = g_yw_m; static const int none[4] = {0, 0, 0, 0}; if (!g_yw_m_ok) m = none;
        SetWindowPos(g_yw_hwnd, HWND_TOP, r.left - m[0], r.top - m[1], w + m[0] + m[2], hh + m[1] + m[3], SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        if (g_yw_m_ok) SetWindowRgn(g_yw_hwnd, CreateRectRgn(m[0], m[1], m[0] + w, m[1] + hh), TRUE);
        g_yw_at = r;
        printf("menu: tv: the browser window at %ld,%ld %dx%d (screen pixels)%c", (long)r.left, (long)r.top, w, hh, 10); fflush(stdout);
    }
    yw_zorder();
}
#endif

/* ---------------------------------------------------------------- the screen */
static int yt_seat_ip(uint32_t ip) {                    /* (the map) that player is seated at the TV */
    if (!g_yt_known) return 0;
    for (int i = 0; i < g_yt.nseats; i++) if (g_yt.seats[i] == ip) return 1;
    return 0;
}
static float yt_pos_s(void) {                           /* how far into the video the room is now */
    if (!g_yt_known || !g_yt.playing) return 0;
    double el = g_yt.elapsed_ms / 1000.0;
    if (!g_yt.paused && g_yt.seated > 0) el += juke_now_s() - g_yt.rx_s;
    if (g_yt.len_ms && el > g_yt.len_ms / 1000.0) el = g_yt.len_ms / 1000.0;
    return (float)el;
}
static void yt_close(const char *why) {
    if (!g_yt_open) { yw_close(why); return; }
    g_yt_open = 0;
    if (g_yt_typing && g_ct_on && g_ct_mode) ct_stop("the TV's screen closed");
    g_yt_typing = 0; g_yt_view = 0;
    net_tv_op(NET_TV_STAND, 0, "", 0, "");
    yw_close(why);
    printf("menu: tv: stood up (%s)\n", why); fflush(stdout);
}
static void yt_open(const NetHall *h, const char *why) {
    if (g_hm_view == 1 && g_hm_room != 0) return;
    if (h->state != NET_HP_FREE) { hs_toast("Leave your station or line first (B), then the TV", IM_COL32(255, 200, 90, 255)); return; }
    g_yt_open = 1; g_yt_view = 0; g_yt_sel = 0; g_yt_typing = 0; g_yt_wait = 0; g_yt_q[0] = 0;
    g_yt_open_t = ImGui::GetTime(); g_yt_sit_t = g_yt_open_t; g_yt_draw_t = GetTickCount64();
    net_tv_found(&g_yt_found); g_yt_found_seen = g_yt_found.n;
    net_tv_op(NET_TV_SIT, 0, "", 0, "");
    net_tv_op(NET_TV_VOLUME, g_yt_vol, "", 0, "");
    printf("menu: tv: sat down (%s)\n", why); fflush(stdout);
}
/* every frame of the room's screen */
static void yt_frame(const NetHall *h) {
    g_yt_known = net_tv_state(&g_yt);
    if (g_yt_known && g_yt.playing) { char ti[44]; snprintf(ti, sizeof ti, "%.40s", g_yt.now.title); snprintf(g_yt_on_now, sizeof g_yt_on_now, "%s%s  -  %d watching", ti, strlen(g_yt.now.title) > 40 ? ".." : "", g_yt.seated); }
    else g_yt_on_now[0] = 0;
    double now = ImGui::GetTime();
    static double asked;
    if (!g_yt_open) {
        if (!g_yt_known && g_hm_room == 0 && now - asked > 6.0) { asked = now; net_tv_op(NET_TV_LOOK, 0, "", 0, ""); }      /* (the map shows what is on) */
        return;
    }
    if ((g_hm_view == 1 && g_hm_room != 0) || h->state != NET_HP_FREE) { yt_close("left the Ranked Room's floor"); return; }
    if (now - g_yt_sit_t > 5.0) { g_yt_sit_t = now; if (!g_yt_known || !g_yt.seated_me) { net_tv_op(NET_TV_SIT, 0, "", 0, ""); net_tv_op(NET_TV_VOLUME, g_yt_vol, "", 0, ""); } }
    if (g_yt_known && g_yt.msg_n != g_yt_msg_n) { if (g_yt_msg_n >= 0 && g_yt.msg[0]) hs_toast(g_yt.msg, IM_COL32(255, 200, 90, 255)); g_yt_msg_n = g_yt.msg_n; }
    if (g_yt_known && g_yt.key[0] && g_yt_rect[2] > g_yt_rect[0]) { char url[320]; if (net_tv_url(g_yt.key, g_yt.mine, url, sizeof url)) yw_open(url); }
    if (net_tv_found(&g_yt_found) != g_yt_found_seen) { g_yt_found_seen = g_yt_found.n; g_yt_wait = 0; g_yt_view = 1; g_yt_sel = 0; }
    if (g_yt_wait && now - g_yt_wait_t > 15.0) { g_yt_wait = 0; hs_toast("The search did not answer: try again", IM_COL32(255, 120, 90, 255)); }
}
/* every frame of the menu, in a fight too: the browser window never stays up without its screen */
static void yt_guard(void) {
    if ((g_yt_open || g_yw_mode == 1) && GetTickCount64() - g_yt_draw_t > 1500) yt_close("the TV's screen is not shown any more");
}
static void yt_search_start(void) {
    AcquireSRWLockExclusive(&g_ct_lock); g_ct_len = 0; g_ct_buf[0] = 0; ReleaseSRWLockExclusive(&g_ct_lock);
    InterlockedExchange(&g_ct_mode, 1); InterlockedExchange(&g_ct_send, 0); InterlockedExchange(&g_ct_on, 1);
    g_yt_typing = 1; g_yt_q[0] = 0; g_yt_clear_until = ImGui::GetTime() + 0.3;
    printf("menu: tv: searching%c", 10); fflush(stdout);
}
static void yt_queue_row(const NetTvRow *r) {
    net_tv_op(NET_TV_QUEUE, 0, r->vid, r->s, r->title);
    char m[200]; snprintf(m, sizeof m, g_yt.my_place ? "Your video in the queue is now: %s" : "In the queue: %s", r->title); hs_toast(m, IM_COL32(120, 230, 140, 255));
    g_yt_view = 0;
}
static void yt_set_vol(int v) {
    if (v < 0) v = 0; if (v > 100) v = 100;
    if (v == g_yt_vol) return;
    g_yt_vol = v; hm_config_save();
    net_tv_op(NET_TV_VOLUME, g_yt_vol, "", 0, "");
}
static int yt_keys(uint64_t down) {                     /* its keys while open (1 = taken) */
    if (!g_yt_open) return 0;
    if (g_yt_typing && g_ct_on && g_ct_mode && ImGui::GetTime() < g_yt_clear_until) { AcquireSRWLockExclusive(&g_ct_lock); if (g_ct_len == 1 && (g_ct_buf[0] == L'x' || g_ct_buf[0] == L'X')) { g_ct_len = 0; g_ct_buf[0] = 0; } ReleaseSRWLockExclusive(&g_ct_lock); }
    if (g_yt_typing && g_ct_on && g_ct_mode) { char q[sizeof g_yt_q * 2]; ct_text(q, sizeof q); snprintf(g_yt_q, sizeof g_yt_q, "%s", q); if (down & BIT(B_B)) { ct_stop("B (the TV's search)"); g_yt_typing = 0; g_yt_q[0] = 0; } return 1; }
    if (g_yt_typing && !g_ct_on) {                      /* Enter: the search goes to the lobby (Esc cleared the text: nothing) */
        char q[sizeof g_yt_q * 2]; ct_text(q, sizeof q); snprintf(g_yt_q, sizeof g_yt_q, "%s", q); g_yt_typing = 0;
        if (g_yt_q[0]) { net_tv_op(NET_TV_SEARCH, 0, "", 0, g_yt_q); g_yt_wait = 1; g_yt_wait_t = ImGui::GetTime(); }
        return 1;
    }
    if (down & BIT(B_B)) { if (g_yt_view == 1) g_yt_view = 0; else yt_close("B"); return 1; }
    if (down & BIT(B_X)) { yt_search_start(); return 1; }
    if (down & BIT(B_L)) yt_set_vol(g_yt_vol - 10);
    if (down & BIT(B_R)) yt_set_vol(g_yt_vol + 10);
    const int can = g_yt_known && g_yt.playing && (g_yt.admin || g_yt.mine_now);
    if (down & BIT(B_Y)) {
        if (!g_yt_known || !g_yt.playing) hs_toast("Nothing plays right now", IM_COL32(255, 200, 90, 255));
        else { net_tv_op(NET_TV_SKIP, 0, "", 0, ""); hs_toast(can ? "Video skipped" : "You voted to skip this video", IM_COL32(200, 200, 255, 255)); }
        return 1;
    }
    if (down & BIT(B_PLUS)) {
        if (!g_yt_known || !g_yt.playing) hs_toast("Nothing plays right now", IM_COL32(255, 200, 90, 255));
        else if (!can) { char m[160]; snprintf(m, sizeof m, "Only %s or an admin pauses this video (Y: vote to skip it)", g_yt.now.who[0] ? g_yt.now.who : "whoever put it on"); hs_toast(m, IM_COL32(255, 200, 90, 255)); }
        else { net_tv_op(NET_TV_PAUSE, g_yt.paused ? 0 : 1, "", 0, ""); hs_toast(g_yt.paused ? "The video goes on, for everyone" : "Video paused, for everyone", IM_COL32(200, 200, 255, 255)); }
        return 1;
    }
    if ((down & BIT(B_ZR)) && g_yt_known && g_yt.my_place) { net_tv_op(NET_TV_UNQUEUE, 0, "", 0, ""); hs_toast("Your video left the queue", IM_COL32(200, 200, 255, 255)); return 1; }
    if (g_yt_view == 1) {
        int n = g_yt_found.nrows, s = g_yt_sel;
        if (down & BIT(B_UP)) s--;
        if (down & BIT(B_DOWN)) s++;
        if (s >= n) s = n - 1; if (s < 0) s = 0;
        g_yt_sel = s;
        if ((down & BIT(B_A)) && n > 0) yt_queue_row(&g_yt_found.rows[s]);
        return 1;
    }
    if (down & (BIT(B_LEFT) | BIT(B_RIGHT))) {
        if (!can) hs_toast(g_yt_known && g_yt.playing ? "Only whoever put the video on, or an admin, moves it" : "Nothing plays right now", IM_COL32(255, 200, 90, 255));
        else net_tv_op(NET_TV_MOVE, (down & BIT(B_RIGHT)) ? 10 : -10, "", 0, "");
        return 1;
    }
    if (down & BIT(B_A)) { if (g_yt_found.nrows > 0) g_yt_view = 1; else yt_search_start(); }
    return 1;
}
static void yt_time(char *out, size_t n, float s) { int t = (int)(s < 0 ? 0 : s); if (t >= 3600) snprintf(out, n, "%d:%02d:%02d", t / 3600, t / 60 % 60, t % 60); else snprintf(out, n, "%d:%02d", t / 60, t % 60); }

/* the TV on the whole screen */
static void yt_draw(ImDrawList *dl, ImFont *f, ImFont *F, float W, float H) {
    if (!g_yt_open) return;
    g_yt_draw_t = GetTickCount64();
    const ImU32 white = IM_COL32(245, 245, 250, 255), dim = IM_COL32(160, 165, 185, 255), gold = IM_COL32(255, 191, 64, 255), red = IM_COL32(255, 70, 70, 255);
    dl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(W, H), IM_COL32(10, 10, 22, 252), IM_COL32(10, 10, 22, 252), IM_COL32(4, 4, 10, 253), IM_COL32(4, 4, 10, 253));
    float s = H * 0.026f;
    char t[320], cut[240], a[16], b[16];
    hs_text_outline(dl, F, H * 0.05f, ImVec2(W * 0.03f, H * 0.022f), white, IM_COL32(170, 0, 0, 255), "TV");
    dl->AddText(f, s * 0.85f, ImVec2(W * 0.03f + H * 0.085f, H * 0.043f), dim, "YouTube, the same video for everyone seated here");
    snprintf(t, sizeof t, "%d watching     Volume %d%%", g_yt_known ? g_yt.seated : 0, g_yt_vol);
    dl->AddText(f, s * 0.85f, ImVec2(W * 0.97f - hs_w(f, s * 0.85f, t), H * 0.043f), dim, t);
    ImVec2 mp = ImGui::GetIO().MousePos; int click = ImGui::IsMouseClicked(0);

    /* the picture's place (16:9), the browser window lies over it */
    float vx0 = W * 0.03f, vy0 = H * 0.095f, vw = W * 0.62f, vh = vw * 9.0f / 16.0f;
    if (vy0 + vh > H * 0.74f) { vh = H * 0.74f - vy0; vw = vh * 16.0f / 9.0f; }
    ImVec2 v0(vx0, vy0), v1(vx0 + vw, vy0 + vh);
    g_yt_rect[0] = v0.x; g_yt_rect[1] = v0.y; g_yt_rect[2] = v1.x; g_yt_rect[3] = v1.y;
    dl->AddRectFilled(ImVec2(v0.x - 3, v0.y - 3), ImVec2(v1.x + 3, v1.y + 3), IM_COL32(40, 40, 60, 255), 4.0f);
    dl->AddRectFilled(v0, v1, IM_COL32(0, 0, 0, 255));
    {   const char *l1 = "", *l2 = "";
        if (!g_yt_known) { l1 = ImGui::GetTime() - g_yt_open_t > 6.0 ? "The club's server does not answer for the TV" : "Turning the TV on..."; l2 = ImGui::GetTime() - g_yt_open_t > 6.0 ? "Try again in a moment (B: back)" : ""; }
        else if (g_yw_mode == 2) { l1 = "The video plays in your browser's window"; l2 = "Keep that window open beside the game: it follows this room by itself"; }
        else if (!g_yw_mode) l1 = "Opening the video...";
        else { l1 = "Opening the video..."; l2 = "(the first time takes a few seconds)"; }
        if (l1[0]) dl->AddText(F, s * 1.1f, ImVec2((v0.x + v1.x) * 0.5f - hs_w(F, s * 1.1f, l1) * 0.5f, (v0.y + v1.y) * 0.5f - s * 1.2f), dim, l1);
        if (l2[0]) dl->AddText(f, s * 0.85f, ImVec2((v0.x + v1.x) * 0.5f - hs_w(f, s * 0.85f, l2) * 0.5f, (v0.y + v1.y) * 0.5f + s * 0.4f), dim, l2);
        if (!g_yw_mode || (!l1[0] && !l2[0])) {} else if (g_yw_mode == 1 && !g_yw_styled) hs_spinner(dl, ImVec2((v0.x + v1.x) * 0.5f, (v0.y + v1.y) * 0.5f - s * 3.0f), s * 0.8f, white);
    }
    yw_place();

    /* under the picture: what plays, who put it on, how far in */
    float ny = v1.y + s * 0.6f;
    if (g_yt_known && g_yt.playing) {
        hs_fit(cut, sizeof cut, F, s * 1.15f, vw, g_yt.now.title);
        dl->AddText(F, s * 1.15f, ImVec2(v0.x, ny), white, cut);
        snprintf(t, sizeof t, g_yt.mine_now ? "put on by you" : "put on by %s", g_yt.now.who);
        dl->AddText(f, s * 0.85f, ImVec2(v0.x, ny + s * 1.55f), gold, t);
        float pos = yt_pos_s();
        yt_time(a, sizeof a, pos); if (g_yt.len_ms) yt_time(b, sizeof b, g_yt.len_ms / 1000.0f); else snprintf(b, sizeof b, "--:--");
        snprintf(t, sizeof t, "%s / %s", a, b);
        float tw = hs_w(f, s * 0.8f, t), bx0 = v0.x, bx1 = v1.x - tw - s * 0.8f, byy = ny + s * 3.2f, fr = g_yt.len_ms ? pos / (g_yt.len_ms / 1000.0f) : 0; if (fr > 1) fr = 1;
        dl->AddLine(ImVec2(bx0, byy), ImVec2(bx1, byy), IM_COL32(255, 255, 255, 50), s * 0.22f);
        dl->AddLine(ImVec2(bx0, byy), ImVec2(bx0 + (bx1 - bx0) * fr, byy), red, s * 0.22f);
        dl->AddText(f, s * 0.8f, ImVec2(bx1 + s * 0.8f, byy - s * 0.45f), dim, t);
        if (g_yt.paused) { const char *p = "PAUSED FOR EVERYONE"; float pw = hs_w(F, s * 0.9f, p) + s; dl->AddRectFilled(ImVec2(v1.x - pw, ny + s * 1.35f), ImVec2(v1.x, ny + s * 2.75f), IM_COL32(200, 140, 20, 240), s * 0.4f); dl->AddText(F, s * 0.9f, ImVec2(v1.x - pw + s * 0.5f, ny + s * 1.55f), white, p); }
        else { snprintf(t, sizeof t, g_yt.voted ? "Skip: %d of %d votes (you voted)" : "Skip: %d of %d votes", g_yt.votes, g_yt.need); dl->AddText(f, s * 0.8f, ImVec2(v1.x - hs_w(f, s * 0.8f, t), ny + s * 1.6f), dim, t); }
    } else if (g_yt_known) {
        dl->AddText(F, s * 1.1f, ImVec2(v0.x, ny), dim, "Nothing plays right now");
        dl->AddText(f, s * 0.85f, ImVec2(v0.x, ny + s * 1.55f), dim, "X: search a video on YouTube and put it on. Everyone seated here watches it with you.");
    }

    /* the right column: the search box, then the queue or the search's results */
    float cx0 = v1.x + W * 0.02f, cx1 = W * 0.97f, cy = vy0;
    {   ImVec2 q0(cx0, cy), q1(cx1, cy + s * 1.75f);
        int typing = g_yt_typing && g_ct_on, over = mp.x >= q0.x && mp.x <= q1.x && mp.y >= q0.y && mp.y <= q1.y;
        dl->AddRectFilled(q0, q1, typing ? IM_COL32(50, 22, 26, 255) : over ? IM_COL32(38, 24, 30, 255) : IM_COL32(24, 18, 26, 255), s * 0.4f);
        dl->AddRect(q0, q1, typing ? red : IM_COL32(150, 100, 110, 200), s * 0.4f, 0, typing ? H * 0.0022f : H * 0.0012f);
        ImVec2 lc(q0.x + s * 0.85f, (q0.y + q1.y) * 0.5f - s * 0.08f);
        dl->AddCircle(lc, s * 0.32f, typing ? red : dim, 16, s * 0.1f);
        dl->AddLine(ImVec2(lc.x + s * 0.23f, lc.y + s * 0.23f), ImVec2(lc.x + s * 0.5f, lc.y + s * 0.5f), typing ? red : dim, s * 0.12f);
        if (g_yt_q[0] || typing) snprintf(t, sizeof t, "%s%s", g_yt_q, typing && fmodf((float)ImGui::GetTime(), 1.0f) < 0.5f ? "_" : "");
        else snprintf(t, sizeof t, "Search YouTube, or paste a link (X)");
        hs_fit(cut, sizeof cut, f, s * 0.9f, q1.x - q0.x - s * 2.2f, t);
        dl->AddText(f, s * 0.9f, ImVec2(q0.x + s * 1.6f, q0.y + s * 0.38f), g_yt_q[0] || typing ? white : dim, cut);
        if (over && click && !typing) yt_search_start();
        cy = q1.y + s * 0.7f;
    }
    float rh = s * 2.5f, cw = cx1 - cx0;
    if (g_yt_wait) { hs_spinner(dl, ImVec2(cx0 + s * 0.6f, cy + s * 0.6f), s * 0.4f, white); dl->AddText(f, s * 0.9f, ImVec2(cx0 + s * 1.5f, cy + s * 0.15f), dim, "Searching YouTube..."); }
    else if (g_yt_view == 1) {
        snprintf(t, sizeof t, g_yt_found.nrows ? "RESULTS: %s" : "NOTHING FOUND: %s", g_yt_found.text);
        hs_fit(cut, sizeof cut, f, s * 0.8f, cw, t);
        dl->AddText(f, s * 0.8f, ImVec2(cx0, cy), gold, cut);
        for (int i = 0; i < g_yt_found.nrows; i++) {
            const NetTvRow *r = &g_yt_found.rows[i];
            float y = cy + s * 1.3f + rh * i;
            if (y + rh > H * 0.92f) break;
            ImVec2 r0(cx0 - s * 0.3f, y - s * 0.15f), r1(cx1, y + rh - s * 0.25f);
            int on = i == g_yt_sel, over = mp.x >= r0.x && mp.x <= r1.x && mp.y >= r0.y && mp.y <= r1.y;
            if (on || over) dl->AddRectFilled(r0, r1, on ? IM_COL32(170, 30, 40, 235) : IM_COL32(80, 40, 50, 170), s * 0.3f);
            if (over && click) { if (on) yt_queue_row(r); else g_yt_sel = i; }
            hs_fit(cut, sizeof cut, f, s * 0.88f, cw - s * 0.4f, r->title);
            dl->AddText(f, s * 0.88f, ImVec2(cx0, y), white, cut);
            if (r->s) yt_time(a, sizeof a, (float)r->s); else snprintf(a, sizeof a, "live / ?");
            snprintf(t, sizeof t, "%s  -  %s", a, r->who);
            hs_fit(cut, sizeof cut, f, s * 0.72f, cw - s * 0.4f, t);
            dl->AddText(f, s * 0.72f, ImVec2(cx0, y + s * 1.05f), on ? gold : dim, cut);
        }
    } else {
        snprintf(t, sizeof t, g_yt_known && g_yt.qlen ? "NEXT IN THE QUEUE (%d)" : "THE QUEUE IS EMPTY", g_yt_known ? g_yt.qlen : 0);
        dl->AddText(f, s * 0.8f, ImVec2(cx0, cy), gold, t);
        if (!g_yt_known || !g_yt.qlen) {
            dl->AddText(f, s * 0.8f, ImVec2(cx0, cy + s * 1.5f), dim, "Each player has one video in");
            dl->AddText(f, s * 0.8f, ImVec2(cx0, cy + s * 2.6f), dim, "the queue at a time.");
        }
        for (int i = 0; g_yt_known && i < g_yt.nrows; i++) {
            const NetTvRow *r = &g_yt.rows[i];
            float y = cy + s * 1.3f + rh * i;
            if (y + rh > H * 0.92f) break;
            int mine = g_yt.my_place == i + 1;
            if (mine) dl->AddRectFilled(ImVec2(cx0 - s * 0.3f, y - s * 0.15f), ImVec2(cx1, y + rh - s * 0.25f), IM_COL32(90, 50, 30, 200), s * 0.3f);
            snprintf(t, sizeof t, "%d. %s", i + 1, r->title);
            hs_fit(cut, sizeof cut, f, s * 0.88f, cw - s * 0.4f, t);
            dl->AddText(f, s * 0.88f, ImVec2(cx0, y), white, cut);
            if (r->s) yt_time(a, sizeof a, (float)r->s); else snprintf(a, sizeof a, "?");
            snprintf(t, sizeof t, "%s  -  %s", a, mine ? "you" : r->who);
            dl->AddText(f, s * 0.72f, ImVec2(cx0, y + s * 1.05f), mine ? gold : dim, t);
        }
        if (g_yt_known && g_yt.my_place > g_yt.nrows) { snprintf(t, sizeof t, "Your video is number %d in the queue", g_yt.my_place); dl->AddText(f, s * 0.8f, ImVec2(cx0, H * 0.9f), gold, t); }
    }

    /* the buttons: always shown */
    float by = H * 0.95f, bs = H * 0.022f, bx = W * 0.03f;
    if (g_yt_typing && g_ct_on) { hs_button(dl, f, bs, &bx, by, "Enter", "Search"); hs_button(dl, f, bs, &bx, by, "Esc", "Clear"); hs_button(dl, f, bs, &bx, by, "B", "Cancel"); return; }
    const int can = g_yt_known && g_yt.playing && (g_yt.admin || g_yt.mine_now);
    if (g_yt_view == 1) hs_button(dl, f, bs, &bx, by, "A", g_yt_known && g_yt.my_place ? "Change my video" : "Put it in the queue");
    else if (g_yt_found.nrows > 0) hs_button(dl, f, bs, &bx, by, "A", "Results");
    hs_button(dl, f, bs, &bx, by, "X", "Search");
    if (g_yt_known && g_yt.playing) {
        hs_button(dl, f, bs, &bx, by, "Y", can ? "Skip the video" : "Vote to skip");
        if (can) { hs_button(dl, f, bs, &bx, by, "+", g_yt.paused ? "Play (for everyone)" : "Pause (for everyone)"); if (g_yt_view == 0) hs_button(dl, f, bs, &bx, by, "Left/Right", "10 s back / forward"); }
    }
    if (g_yt_known && g_yt.my_place) hs_button(dl, f, bs, &bx, by, "ZR", "Take my video out");
    hs_button(dl, f, bs, &bx, by, "L/R", "Volume");
    hs_button(dl, f, bs, &bx, by, "B", g_yt_view == 1 ? "Back to the queue" : "Stand up");
}
