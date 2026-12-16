/* (2026-12-15, owner: "pon un emulador con varios juegos para 2 players en esos arcades"; "en el proyecto de cada quien hay
 * una carpeta que se llama arcade y ahi estarian los juegos") The arcade machines of the Ranked Room's map (arcade1..4):
 * A in front of one opens its panel: the games of this player's "arcade" folder, the machine's state (free, someone waiting
 * with a game, playing). A on a game: wait there for a rival (2 players online, the lobby pairs whoever presses A on that
 * machine with the same file); X: play alone. Playing: the game on the whole screen, every button to it; hold - (or
 * Home / Esc) to leave. Included by menu.cpp after hall_map.inc. */
static int g_ac_open, g_ac_cab, g_ac_sel, g_ac_mine;    /* the panel; its machine (1..4); the cursor; this player waits there */
static ArcGame g_ac_games[64]; static int g_ac_ng; static double g_ac_scan;
static NetArcCab g_ac_cabs[NET_ARC_CABS]; static int g_ac_ncab;
static unsigned g_ac_gen;                               /* (menu_stream_take) the last frame handed over */
static double g_ac_minus_t0, g_ac_end_t; static int g_ac_end_shown;
static char g_ac_end_msg[240];

static unsigned g_tv_gen;                               /* (2026-12-15) the giant screen's last frame handed over */
extern "C" int menu_stream_take(unsigned char **rgba, int *w, int *h) {
    if (arc_running()) return arc_frame(rgba, w, h, &g_ac_gen);
    return tv_running() ? tv_frame(rgba, w, h, &g_tv_gen) : 0;      /* (the Tournament Room's giant screen, tv_stream.c) */
}

static const NetArcCab *ac_cab(int cab) { for (int i = 0; i < g_ac_ncab; i++) if (g_ac_cabs[i].cab == cab) return &g_ac_cabs[i]; return NULL; }
static const ArcGame *ac_game_of(uint32_t hash) { for (int i = 0; i < g_ac_ng; i++) if (g_ac_games[i].hash == hash) return &g_ac_games[i]; return NULL; }
static const char *ac_name(const NetHall *h, uint32_t ip) {
    if (ip == h->me) return "You";
    for (int i = 0; i < h->nmembers; i++) if (h->members[i].ip == ip) return h->members[i].name;
    return "someone";
}
static void ac_refresh(void) {
    double now = ImGui::GetTime();
    g_ac_ncab = net_arc_cabs(g_ac_cabs, NET_ARC_CABS);
    if (g_ac_open && now - g_ac_scan > 1.0) { g_ac_scan = now; g_ac_ng = arc_games(g_ac_games, 64); if (g_ac_sel >= g_ac_ng) g_ac_sel = g_ac_ng ? g_ac_ng - 1 : 0; }
}
static const char *ac_cab_title(int cab) {             /* (hall_map.inc: the small tag over a machine in use; NULL: free) */
    const NetArcCab *c = ac_cab(cab);
    if (cab < 1 || cab > NET_ARC_CABS || !c || c->state == NET_ARC_FREE) return NULL;
    return c->state == NET_ARC_WAITING ? "1/2" : c->state == NET_ARC_PLAYING ? "VS" : "1P";
}
static void ac_open_cab(const NetHall *h, int cab) {
    if (h->state != NET_HP_FREE) { hs_toast("Leave your station or line first (B), then the arcade", IM_COL32(255, 200, 90, 255)); return; }
#ifdef __APPLE__
    hs_toast("The arcade machines work on Windows and Linux only for now", IM_COL32(255, 200, 90, 255)); return;
#endif
    g_ac_open = 1; g_ac_cab = cab; g_ac_sel = 0; g_ac_scan = 0; g_ac_mine = 0;
    ac_refresh();
    for (int k = 0; k < ARC_NCORES; k++) if (arc_core_status(k, NULL) == 0) arc_core_fetch(k);      /* (the emulators: fetched once, in the background) */
    printf("menu: arcade %d opened (folder %s)\n", cab, arc_dir()); fflush(stdout);
}
static void ac_leave(const char *why) {
    if (arc_running()) arc_stop(why);
    net_arc_op(NET_ARC_LEAVE, g_ac_cab, 0, 0, NULL, NULL);
    g_ac_mine = 0;
}
static uint32_t ac_mask(uint64_t b) {                   /* our buttons -> the RetroPad's */
    uint32_t m = 0;
    if (b & BIT(B_A)) m |= 1u << RETRO_DEVICE_ID_JOYPAD_A;
    if (b & BIT(B_B)) m |= 1u << RETRO_DEVICE_ID_JOYPAD_B;
    if (b & BIT(B_X)) m |= 1u << RETRO_DEVICE_ID_JOYPAD_X;
    if (b & BIT(B_Y)) m |= 1u << RETRO_DEVICE_ID_JOYPAD_Y;
    if (b & BIT(B_L)) m |= 1u << RETRO_DEVICE_ID_JOYPAD_L;
    if (b & BIT(B_R)) m |= 1u << RETRO_DEVICE_ID_JOYPAD_R;
    if (b & BIT(B_ZL)) m |= 1u << RETRO_DEVICE_ID_JOYPAD_L2;
    if (b & BIT(B_ZR)) m |= 1u << RETRO_DEVICE_ID_JOYPAD_R2;
    if (b & BIT(B_PLUS)) m |= 1u << RETRO_DEVICE_ID_JOYPAD_START;
    if (b & BIT(B_MINUS)) m |= 1u << RETRO_DEVICE_ID_JOYPAD_SELECT;
    if (b & BIT(B_UP)) m |= 1u << RETRO_DEVICE_ID_JOYPAD_UP;
    if (b & BIT(B_DOWN)) m |= 1u << RETRO_DEVICE_ID_JOYPAD_DOWN;
    if (b & BIT(B_LEFT)) m |= 1u << RETRO_DEVICE_ID_JOYPAD_LEFT;
    if (b & BIT(B_RIGHT)) m |= 1u << RETRO_DEVICE_ID_JOYPAD_RIGHT;
    return m;
}
/* every tick of the Ranked Room's screen (1 = the keys were the arcade's) */
static int ac_tick(const NetHall *h, uint64_t b, uint64_t down) {
    ac_refresh();
    NetArcGo go;
    if (net_arc_go_take(&go)) {                         /* (a game online starts: both players got this) */
        g_ac_ng = arc_games(g_ac_games, 64);
        const ArcGame *g = ac_game_of(go.hash);
        g_ac_cab = go.cab;
        if (!g) { net_arc_op(NET_ARC_LEAVE, go.cab, 0, 0, NULL, NULL); hs_toast("The game is not in your arcade folder any more", IM_COL32(255, 120, 100, 255)); }
        else if (arc_running()) net_arc_op(NET_ARC_LEAVE, go.cab, 0, 0, NULL, NULL);
        else { arc_start(g, go.side, go.session, go.rival_name); g_ac_open = 1; g_ac_mine = 0; g_ac_end_shown = 0; g_ac_end_t = 0; }
    }
    {   static const char *te = (const char *)1; static double in_t;      /* TEST ONLY: SSBU_ARCADE_TEST=host | join | solo at machine 1 */
        if (te == (const char *)1) te = getenv("SSBU_ARCADE_TEST");
        if (te && *te && h->known && h->status == NET_HALL_IN) {
            if (in_t == 0) in_t = ImGui::GetTime();
            static int done;
            if (!done && ImGui::GetTime() - in_t > 8.0) {
                g_ac_ng = arc_games(g_ac_games, 64);
                const NetArcCab *c1 = ac_cab(1);
                int core = g_ac_ng ? g_ac_games[0].core : 0;
                if (!strcmp(te, "panel")) { done = 1; ac_open_cab(h, 1); }
                else if (arc_core_status(core, NULL) != 2) arc_core_fetch(core);
                else if (g_ac_ng && !strcmp(te, "host")) { done = 1; ac_open_cab(h, 1); net_arc_op(NET_ARC_HOST, 1, g_ac_games[0].hash, g_ac_games[0].size, g_ac_games[0].title, g_ac_games[0].file); g_ac_mine = 1; }
                else if (g_ac_ng && !strcmp(te, "solo")) { done = 1; ac_open_cab(h, 1); net_arc_op(NET_ARC_SOLO, 1, g_ac_games[0].hash, g_ac_games[0].size, g_ac_games[0].title, g_ac_games[0].file); arc_start(&g_ac_games[0], -1, 0, NULL); }
                else if (g_ac_ng && !strcmp(te, "join") && c1 && c1->state == NET_ARC_WAITING) { done = 1; ac_open_cab(h, 1); net_arc_op(NET_ARC_JOIN, 1, c1->hash, 0, c1->title, c1->file); }
                if (done) printf("menu: arcade test: %s done\n", te);
            }
        }
    }
    ArcStatus st; arc_status(&st);
    if (arc_running() || st.on || st.ended) {
        /* playing: everything to the game; hold - (1 s), Home or Esc leaves */
        int esc = ImGui::GetCurrentContext() && !hs_covered() && ImGui::IsKeyPressed(ImGuiKey_Escape, false);      /* (2026-12-16: F1 over the rooms: Esc is F1's) */
        if (b & BIT(B_MINUS)) { if (g_ac_minus_t0 == 0) g_ac_minus_t0 = ImGui::GetTime(); } else g_ac_minus_t0 = 0;
        /* (2026-12-16, owner: "no me puedo salir del emulador") a GameCube controller has no - and no Home: Z + Start held 1 s (ZR + +) */
        static double zs_t0;
        if ((b & (BIT(B_ZR) | BIT(B_PLUS))) == (BIT(B_ZR) | BIT(B_PLUS))) { if (zs_t0 == 0) zs_t0 = ImGui::GetTime(); } else zs_t0 = 0;
        int quit = esc || (down & BIT(B_HOME)) || (g_ac_minus_t0 > 0 && ImGui::GetTime() - g_ac_minus_t0 > 1.0) || (zs_t0 > 0 && ImGui::GetTime() - zs_t0 > 1.0);
        if (quit) zs_t0 = 0;
        if (st.ended) {                                 /* (it ended by itself: its message, then any of A / B / + closes) */
            if (!g_ac_end_shown) { g_ac_end_shown = 1; g_ac_end_t = ImGui::GetTime(); snprintf(g_ac_end_msg, sizeof g_ac_end_msg, "%s", st.msg[0] ? st.msg : "The game ended"); }
            if (quit || ((down & (BIT(B_A) | BIT(B_B) | BIT(B_PLUS))) && ImGui::GetTime() - g_ac_end_t > 0.8)) { ac_leave("closed after it ended"); g_ac_open = 0; }
            return 1;
        }
        arc_pad(ac_mask(b));
        {   static double lt = -1; if (lt < 0) { const char *e = getenv("SSBU_ARCADE_TEST_LEAVE"); lt = e ? atof(e) : 0; }      /* TEST ONLY: leave after that many seconds */
            static double t0; if (lt > 0 && st.on) { if (t0 == 0) t0 = ImGui::GetTime(); else if (ImGui::GetTime() - t0 > lt) { quit = 1; lt = 0; } } }
        if (quit) { g_ac_minus_t0 = 0; ac_leave(esc ? "Esc" : "- held / Home"); g_ac_open = 0; hs_toast("You left the arcade", IM_COL32(190, 180, 255, 255)); return 1; }
        /* online: the rival's machine went (it left, or the lobby ended the game) */
        if (st.side >= 0) {
            const NetArcCab *c = ac_cab(g_ac_cab);
            static double gone_t; static uint32_t seen;      /* (the lobby listed this game's machine once: then its going is the rival leaving) */
            if (c && c->session == st.session) seen = st.session;
            if (seen == st.session && (!c || c->session != st.session)) { if (gone_t == 0) gone_t = ImGui::GetTime(); else if (ImGui::GetTime() - gone_t > 2.0) { gone_t = 0; arc_stop("the rival left"); hs_toast("Your rival left the arcade", IM_COL32(255, 200, 90, 255)); net_arc_op(NET_ARC_LEAVE, g_ac_cab, 0, 0, NULL, NULL); g_ac_open = 0; } }
            else gone_t = 0;
        }
        return 1;
    }
    if (!g_ac_open) return 0;
    /* the panel */
    const NetArcCab *c = ac_cab(g_ac_cab);
    int core_ok = 1;
    if (down & BIT(B_B)) { if (g_ac_mine) { net_arc_op(NET_ARC_LEAVE, g_ac_cab, 0, 0, NULL, NULL); g_ac_mine = 0; } g_ac_open = 0; return 1; }
    if (down & BIT(B_Y)) {                              /* (the folder, in Explorer) */
#ifdef _WIN32
        ShellExecuteA(NULL, "open", arc_dir(), NULL, NULL, SW_SHOWNORMAL);
#else
        pid_t k_ = fork();                              /* (Linux: the file manager, by xdg-open in a grandchild: no zombie left) */
        if (k_ == 0) { if (fork() == 0) { execlp("xdg-open", "xdg-open", arc_dir(), (char *)NULL); _exit(127); } _exit(0); }
        if (k_ > 0) waitpid(k_, NULL, 0);
#endif
    }
    if (c && c->state == NET_ARC_WAITING && c->p1 != h->me) {
        const ArcGame *g = ac_game_of(c->hash);
        if ((down & BIT(B_A)) && g) {
            if (arc_core_status(g->core, NULL) != 2) { arc_core_fetch(g->core); hs_toast("The emulator is still downloading: one moment", IM_COL32(255, 200, 90, 255)); }
            else net_arc_op(NET_ARC_JOIN, g_ac_cab, g->hash, g->size, g->title, g->file);
        }
        return 1;
    }
    if (c && (c->state == NET_ARC_PLAYING || c->state == NET_ARC_ALONE) && c->p1 != h->me && c->p2 != h->me) return 1;      /* (busy: B closes) */
    if (down & BIT(B_UP)) g_ac_sel = g_ac_sel > 0 ? g_ac_sel - 1 : 0;
    if (down & BIT(B_DOWN)) g_ac_sel = g_ac_sel + 1 < g_ac_ng ? g_ac_sel + 1 : g_ac_sel;
    if (g_ac_ng == 0 || g_ac_mine) {
        if (g_ac_mine && (down & BIT(B_X)) && c && c->hash) {      /* (waiting: X plays alone instead) */
            const ArcGame *g = ac_game_of(c->hash);
            if (g) { net_arc_op(NET_ARC_SOLO, g_ac_cab, g->hash, g->size, g->title, g->file); arc_start(g, -1, 0, NULL); g_ac_mine = 0; g_ac_end_shown = 0; }
        }
        return 1;
    }
    const ArcGame *g = &g_ac_games[g_ac_sel];
    core_ok = arc_core_status(g->core, NULL) == 2;
    if (down & (BIT(B_A) | BIT(B_X))) {
        if (!core_ok) { arc_core_fetch(g->core); hs_toast("The emulator is still downloading: one moment", IM_COL32(255, 200, 90, 255)); return 1; }
        if (down & BIT(B_A)) { net_arc_op(NET_ARC_HOST, g_ac_cab, g->hash, g->size, g->title, g->file); g_ac_mine = 1; }
        else { net_arc_op(NET_ARC_SOLO, g_ac_cab, g->hash, g->size, g->title, g->file); arc_start(g, -1, 0, NULL); g_ac_end_shown = 0; }
    }
    return 1;
}
static void ac_room_closed(void) {                      /* (the Ranked Room's screen closed) */
    if (arc_running() || g_ac_mine) ac_leave("the room's screen closed");
    g_ac_open = 0;
}
static void ac_draw_game(ImDrawList *dl, ImFont *f, ImFont *F, float W, float H, const NetHall &h, const ArcStatus &st) {
    const ImU32 white = IM_COL32(240, 242, 250, 255), dim = IM_COL32(150, 150, 180, 255), gold = IM_COL32(255, 196, 60, 255);
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, 255));
    float a = arc_aspect(); if (a < 0.5f || a > 3.0f) a = 4.0f / 3.0f;
    float gh = H * 0.9f, gw = gh * a; if (gw > W * 0.98f) { gw = W * 0.98f; gh = gw / a; }
    ImVec2 g0((W - gw) * 0.5f, H * 0.055f + (H * 0.9f - gh) * 0.5f), g1(g0.x + gw, g0.y + gh);
    if (st.on) dl->AddImage((ImTextureID)(intptr_t)MENU_STREAM, g0, g1);
    float ts = H * 0.026f;
    char t[200];
    if (st.side < 0) snprintf(t, sizeof t, "%s  -  alone", st.title);
    else snprintf(t, sizeof t, "%s  -  P%d you  vs  %s", st.title, st.side + 1, st.rival[0] ? st.rival : "rival");
    dl->AddText(F, ts, ImVec2(W * 0.02f, H * 0.014f), gold, t);
    if (st.side >= 0) {
        snprintf(t, sizeof t, "ping %d ms   delay %d   rollbacks %d%s%s", st.ping_ms, st.delay, st.rollbacks, st.stalled ? "   waiting for the rival..." : "", st.desyncs ? "   (OUT OF STEP)" : "");
        dl->AddText(f, ts * 0.85f, ImVec2(W * 0.98f - hs_w(f, ts * 0.85f, t), H * 0.017f), st.desyncs ? IM_COL32(255, 110, 100, 255) : dim, t);
    }
    float bx = W * 0.02f, by = H * 0.975f, bs = H * 0.022f;
    hs_button(dl, f, bs, &bx, by, "+", "Start"); hs_button(dl, f, bs, &bx, by, "-", "Coin");
    {   /* (2026-12-16, owner: how to leave must be clear) a red pill, always there */
        const char *lt = cl_es() ? "SALIR: manten - 1 s, Home o Esc   (GameCube: Z + Start 1 s)" : "LEAVE: hold - 1 s, Home or Esc   (GameCube: Z + Start 1 s)";
        float lw = hs_w(f, bs, lt) + bs * 1.6f;
        ImVec2 p0(W * 0.98f - lw, by - bs * 0.9f), p1(W * 0.98f, by + bs * 0.9f);
        dl->AddRectFilled(p0, p1, IM_COL32(64, 14, 24, 228), bs * 0.8f); dl->AddRect(p0, p1, IM_COL32(255, 125, 125, 225), bs * 0.8f, 0, H * 0.002f);
        dl->AddText(f, bs, ImVec2(p0.x + bs * 0.8f, by - bs * 0.5f), IM_COL32(255, 236, 236, 255), lt);
    }
    if ((!st.on || st.ended) && (st.msg[0] || g_ac_end_shown)) {
        const char *m = g_ac_end_shown ? g_ac_end_msg : st.msg; float ms = H * 0.032f;
        char ln[4][120]; int nl = 0;                    /* (2026-12-15: a message of up to 4 lines, split at '\n') */
        for (const char *q = m; *q && nl < 4; nl++) { const char *e = strchr(q, '\n'); size_t k = e ? (size_t)(e - q) : strlen(q); if (k > 119) k = 119; memcpy(ln[nl], q, k); ln[nl][k] = 0; q = e ? e + 1 : q + strlen(q); }
        float mw = 0; for (int i = 0; i < nl; i++) { float w_ = hs_w(f, i ? ms * 0.75f : ms, ln[i]); if (w_ > mw) mw = w_; }
        float y0 = H * 0.45f - ms * 0.3f, y1 = y0 + ms * 1.2f + (nl - 1) * ms * 0.95f;
        dl->AddRectFilled(ImVec2(W * 0.5f - mw * 0.5f - ms, y0 - ms * 0.7f), ImVec2(W * 0.5f + mw * 0.5f + ms, y1 + ms * (g_ac_end_shown ? 1.3f : 0.5f)), IM_COL32(20, 16, 40, 240), ms * 0.4f);
        for (int i = 0; i < nl; i++) { float s_ = i ? ms * 0.75f : ms; dl->AddText(f, s_, ImVec2(W * 0.5f - hs_w(f, s_, ln[i]) * 0.5f, y0 + (i ? ms * 0.3f + i * ms * 0.95f : 0)), i ? IM_COL32(255, 210, 120, 255) : white, ln[i]); }
        if (g_ac_end_shown) { const char *k = "A: back to the room"; dl->AddText(f, ms * 0.7f, ImVec2(W * 0.5f - hs_w(f, ms * 0.7f, k) * 0.5f, y1 + ms * 0.2f), dim, k); }
    }
    (void)h;
}
static void ac_draw(ImDrawList *dl, ImFont *f, ImFont *F, float W, float H, const NetHall &h) {
    ArcStatus st; arc_status(&st);
    if (arc_running() || st.on || st.ended) { ac_draw_game(dl, f, F, W, H, h, st); return; }
    if (!g_ac_open) return;
    const ImU32 white = IM_COL32(240, 242, 250, 255), dim = IM_COL32(160, 160, 190, 255), gold = IM_COL32(255, 196, 60, 255), sel = IM_COL32(120, 70, 215, 170);
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(6, 5, 16, 200));
    ImVec2 p0(W * 0.2f, H * 0.1f), p1(W * 0.8f, H * 0.9f);
    dl->AddRectFilled(p0, p1, IM_COL32(22, 18, 44, 250), H * 0.02f);
    dl->AddRect(p0, p1, IM_COL32(255, 80, 200, 200), H * 0.02f, 0, H * 0.003f);
    char t[300];
    snprintf(t, sizeof t, "ARCADE %d", g_ac_cab);
    hs_text(dl, F, H * 0.045f, ImVec2(p0.x + W * 0.025f, p0.y + H * 0.022f), gold, t);
    float x = p0.x + W * 0.025f, y = p0.y + H * 0.1f, fs = H * 0.026f, lh = H * 0.045f;
    const NetArcCab *c = ac_cab(g_ac_cab);
    float mb = 0; int any_dl = 0;
    for (int k = 0; k < ARC_NCORES; k++) if (arc_core_status(k, &mb) == 1) { any_dl = 1; snprintf(t, sizeof t, "Downloading the emulator (once): %.1f MB...", mb); dl->AddText(f, fs * 0.85f, ImVec2(x, p1.y - H * 0.1f), IM_COL32(140, 210, 255, 255), t); }
    if (!any_dl && arc_core_status(ARC_FBNEO, NULL) == -1) dl->AddText(f, fs * 0.85f, ImVec2(x, p1.y - H * 0.1f), IM_COL32(255, 120, 100, 255), "The emulator could not be downloaded: close this and open it again to retry.");
    if (c && c->state == NET_ARC_WAITING && c->p1 != h.me) {
        const ArcGame *g = ac_game_of(c->hash);
        snprintf(t, sizeof t, "%s is waiting here with %s.", ac_name(&h, c->p1), c->title);
        dl->AddText(f, fs, ImVec2(x, y), white, t); y += lh;
        if (g) dl->AddText(F, fs, ImVec2(x, y), IM_COL32(120, 230, 140, 255), "A: play with them (2 players online)");
        else {
            snprintf(t, sizeof t, "You need the same game in your arcade folder: %s", c->file); dl->AddText(f, fs, ImVec2(x, y), IM_COL32(255, 200, 90, 255), t); y += lh;
            snprintf(t, sizeof t, "(the very same copy: if yours is different, ask %s for the one they use)", ac_name(&h, c->p1)); dl->AddText(f, fs * 0.85f, ImVec2(x, y), dim, t);
        }
    } else if (c && (c->state == NET_ARC_PLAYING || c->state == NET_ARC_ALONE) && c->p1 != h.me && c->p2 != h.me) {
        if (c->state == NET_ARC_PLAYING) snprintf(t, sizeof t, "%s vs %s are playing %s.", ac_name(&h, c->p1), ac_name(&h, c->p2), c->title);
        else snprintf(t, sizeof t, "%s is playing %s.", ac_name(&h, c->p1), c->title);
        dl->AddText(f, fs, ImVec2(x, y), white, t); y += lh;
        dl->AddText(f, fs * 0.9f, ImVec2(x, y), dim, "This machine is busy: try another one.");
    } else if (g_ac_mine) {
        snprintf(t, sizeof t, "Waiting for a rival with %s...", c && c->title[0] ? c->title : "your game");
        dl->AddText(F, fs * 1.1f, ImVec2(x, y), white, t); y += lh * 1.2f;
        dl->AddText(f, fs * 0.9f, ImVec2(x, y), dim, "Anyone who walks to this machine and presses A plays with you (they need the same game)."); y += lh;
        dl->AddText(f, fs * 0.9f, ImVec2(x, y), dim, "X: play alone instead.   B: stop waiting.");
    } else if (g_ac_ng == 0) {
        dl->AddText(F, fs, ImVec2(x, y), white, "You have no games in your arcade folder yet."); y += lh * 1.2f;
        const char *lines[] = {"1. Put your games in this folder (Y opens it):", "", "2. Arcade games: the set's .zip (for example ssf2t.zip). A set that is a clone also needs", "    its parent set's .zip beside it (ssf2t needs ssf2.zip).",
                               "3. Super Nintendo: the .sfc or .smc file.", "4. Come back here and press A."};
        for (int i = 0; i < 6; i++) {
            if (i == 1) { char d[MAX_PATH + 16]; snprintf(d, sizeof d, "    %s", arc_dir()); dl->AddText(f, fs * 0.9f, ImVec2(x, y), gold, d); }
            else dl->AddText(f, fs * 0.9f, ImVec2(x, y), white, lines[i]);
            y += lh * 0.8f;
        }
    } else {
        dl->AddText(f, fs * 0.9f, ImVec2(x, y - lh * 0.6f), dim, "Your games:");
        int vis = (int)((p1.y - H * 0.16f - y) / lh), top = g_ac_sel - vis + 1 > 0 ? g_ac_sel - vis + 1 : 0;
        for (int i = top; i < g_ac_ng && i < top + vis; i++) {
            float yy = y + (i - top) * lh;
            if (i == g_ac_sel) dl->AddRectFilled(ImVec2(x - W * 0.008f, yy - lh * 0.15f), ImVec2(p1.x - W * 0.025f, yy + lh * 0.8f), sel, lh * 0.2f);
            dl->AddText(F, fs, ImVec2(x, yy), white, g_ac_games[i].title);
            const char *kind = g_ac_games[i].core == ARC_SNES ? "Super Nintendo" : "Arcade";
            dl->AddText(f, fs * 0.8f, ImVec2(p1.x - W * 0.03f - hs_w(f, fs * 0.8f, kind), yy + fs * 0.1f), dim, kind);
        }
    }
    float bx = p0.x + W * 0.025f, by = p1.y - H * 0.04f, bs = H * 0.024f;
    if (!g_ac_mine && g_ac_ng > 0 && !(c && c->state != NET_ARC_FREE && c->p1 != h.me)) { hs_button(dl, f, bs, &bx, by, "A", "Wait for a rival (2P online)"); hs_button(dl, f, bs, &bx, by, "X", "Play alone"); }
    hs_button(dl, f, bs, &bx, by, "Y", "Open the folder"); hs_button(dl, f, bs, &bx, by, "B", "Close");
}
