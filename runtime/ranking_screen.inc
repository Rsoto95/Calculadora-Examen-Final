/* (2026-12-15, owner: "el ranking tiene que salir dentro del juego cuando vas a ranking, no tiene que llevarte afuera")
 * The game's own Ranking screen, over the Ranked Room (its map's RANKING place, the gold RANKING pill): the server's table
 * (lobby 3.7 /ladder.tsv, net_ladder_*), read again every 20 s while it is open. Up / down (or the wheel) move, L / R a
 * page, Y jumps to this player, B closes. Included by menu.cpp before hall_map.inc.
 * (2026-12-17, owner: "a la par un day leaders ... cuando le des tap se despliegue contra quienes ha jugado y su marcador")
 * the DAY LEADERS panel on the right (lobby 3.15 /ladder_day.tsv, net_ladder_day_*): left / right change the panel, A (or a
 * click) on a leader opens its rivals of the day with the score against each. */
static int g_lr_sel, g_lr_top, g_lr_jumped;      /* (g_lr_open: menu.cpp, beside the map's) */
static NetLadderRow *g_lr_rows; static int g_lr_n, g_lr_state;
static double g_lr_read;
static int g_lr_side;                            /* 0 the table, 1 the day's leaders */
static NetDayRow *g_ldy_rows; static int g_ldy_n, g_ldy_state, g_ldy_sel, g_ldy_top, g_ldy_open = -1; static char g_ldy_day[16];
static char g_ldy_open_name[33];                 /* (the open leader, by name: the list moves between two reads) */

static void lr_open(const char *why) {
    g_lr_open = 1; g_lr_sel = 0; g_lr_top = 0; g_lr_jumped = 0; g_lr_read = 0;
    g_lr_side = 0; g_ldy_sel = 0; g_ldy_top = 0; g_ldy_open = -1; g_ldy_open_name[0] = 0;
    net_ladder_table_fetch(1); net_ladder_day_fetch(1);
    printf("menu: ranking screen opened (%s)\n", why); fflush(stdout);
}
static int lr_me(const NetHall *h) {                    /* this player's row (by its name in the room), -1 not in the table */
    const char *me = NULL;
    for (int i = 0; i < h->nmembers; i++) if (h->members[i].ip == h->me) me = h->members[i].name;
    if (!me || !me[0]) return -1;
    for (int i = 0; i < g_lr_n; i++) if (!strcmp(g_lr_rows[i].name, me)) return i;
    return -1;
}
static void lr_refresh(const NetHall *h) {
    double now = ImGui::GetTime();
    if (now - g_lr_read < 0.5) return;
    g_lr_read = now;
    net_ladder_table_fetch(0);
    if (!g_lr_rows) g_lr_rows = (NetLadderRow *)calloc(NET_LADDER_MAX, sizeof *g_lr_rows);
    if (!g_lr_rows) return;
    g_lr_n = net_ladder_table(g_lr_rows, NET_LADDER_MAX, &g_lr_state);
    if (!g_lr_jumped && g_lr_n > 0) { int m = lr_me(h); if (m >= 0) g_lr_sel = m; g_lr_jumped = 1; }      /* (opened at this player's row) */
    if (g_lr_sel >= g_lr_n) g_lr_sel = g_lr_n > 0 ? g_lr_n - 1 : 0;
    net_ladder_day_fetch(0);
    if (!g_ldy_rows) g_ldy_rows = (NetDayRow *)calloc(NET_DAY_MAX, sizeof *g_ldy_rows);
    if (g_ldy_rows) {
        g_ldy_n = net_ladder_day(g_ldy_rows, NET_DAY_MAX, &g_ldy_state, g_ldy_day, sizeof g_ldy_day);
        g_ldy_open = -1;
        for (int i = 0; i < g_ldy_n && g_ldy_open_name[0]; i++) if (!strcmp(g_ldy_rows[i].name, g_ldy_open_name)) g_ldy_open = i;
        if (g_ldy_sel >= g_ldy_n) g_ldy_sel = g_ldy_n > 0 ? g_ldy_n - 1 : 0;
    }
}
static int lr_keys(const NetHall *h, uint64_t down) {   /* its keys while open (1 = taken) */
    if (!g_lr_open) return 0;
    const int page = 10;
    if (down & BIT(B_LEFT)) g_lr_side = 0;
    if (down & BIT(B_RIGHT)) { if (g_ldy_n > 0) g_lr_side = 1; else hs_toast("Nobody has played a ranked game today yet", IM_COL32(255, 200, 90, 255)); }
    if (g_lr_side == 1) {                                /* the day's leaders: move, A opens / closes the rivals */
        if (down & BIT(B_UP)) g_ldy_sel--;
        if (down & BIT(B_DOWN)) g_ldy_sel++;
        if (down & BIT(B_L)) g_ldy_sel -= page;
        if (down & BIT(B_R)) g_ldy_sel += page;
        if (g_ldy_sel > g_ldy_n - 1) g_ldy_sel = g_ldy_n - 1;
        if (g_ldy_sel < 0) g_ldy_sel = 0;
        if ((down & BIT(B_A)) && g_ldy_sel < g_ldy_n) {
            if (g_ldy_open == g_ldy_sel) { g_ldy_open = -1; g_ldy_open_name[0] = 0; }
            else { g_ldy_open = g_ldy_sel; snprintf(g_ldy_open_name, sizeof g_ldy_open_name, "%s", g_ldy_rows[g_ldy_sel].name); }
        }
        if (down & (BIT(B_B) | BIT(B_PLUS))) { g_lr_open = 0; printf("menu: ranking screen closed\n"); fflush(stdout); }
        return 1;
    }
    if (down & BIT(B_UP)) g_lr_sel--;
    if (down & BIT(B_DOWN)) g_lr_sel++;
    if (down & BIT(B_L)) g_lr_sel -= page;
    if (down & BIT(B_R)) g_lr_sel += page;
    if (down & BIT(B_Y)) { int m = lr_me(h); if (m >= 0) g_lr_sel = m; else hs_toast("You are not in the ranking yet: play a ranked game", IM_COL32(255, 200, 90, 255)); }
    if (g_lr_sel > g_lr_n - 1) g_lr_sel = g_lr_n - 1;
    if (g_lr_sel < 0) g_lr_sel = 0;
    if (down & (BIT(B_B) | BIT(B_PLUS))) { g_lr_open = 0; printf("menu: ranking screen closed\n"); fflush(stdout); }
    return 1;
}
static void lr_draw(ImDrawList *dl, ImFont *f, ImFont *F, float W, float H, const NetHall &h) {
    {   static int tested; if (!tested && h.status == NET_HALL_IN && getenv("SSBU_HALL_TEST_RANKING")) { tested = 1; lr_open("SSBU_HALL_TEST_RANKING"); } }      /* (a test: open by itself) */
    if (!g_lr_open) return;
    lr_refresh(&h);
    const ImU32 white = IM_COL32(240, 242, 250, 255), dim = IM_COL32(160, 160, 190, 255), gold = IM_COL32(255, 196, 60, 255);
    ImGuiIO &io = ImGui::GetIO();
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(6, 5, 16, 200));
    ImVec2 p0(W * 0.025f, H * 0.06f), p1(W * 0.975f, H * 0.94f);        /* (2026-12-17: wider, the day's leaders on the right) */
    dl->AddRectFilled(p0, p1, IM_COL32(22, 18, 44, 250), H * 0.02f);
    dl->AddRect(p0, p1, IM_COL32(255, 191, 64, 200), H * 0.02f, 0, H * 0.003f);
    float ts = H * 0.045f;
    hs_text(dl, F, ts, ImVec2(p0.x + W * 0.025f, p0.y + H * 0.022f), gold, "RANKING");
    {   char sub[96]; int ranked = 0; for (int i = 0; i < g_lr_n; i++) if (g_lr_rows[i].rank >= 2) ranked++;
        if (g_lr_state == 2) snprintf(sub, sizeof sub, "%d players, %d ranked  -  live", g_lr_n, ranked);
        else snprintf(sub, sizeof sub, "%s", g_lr_state == -1 ? "the server did not answer (an older server?)" : "loading...");
        dl->AddText(f, H * 0.024f, ImVec2(p0.x + W * 0.025f + hs_w(F, ts, "RANKING") + W * 0.015f, p0.y + H * 0.04f), dim, sub); }
    /* the columns */
    const float rh = H * 0.05f, fs = H * 0.026f, x0 = p0.x + W * 0.015f, x1 = x0 + W * 0.645f;
    const float dx0 = x1 + W * 0.03f, dx1 = p1.x - W * 0.015f;           /* (the day's leaders) */
    const float cPos = x0 + W * 0.005f, cEmb = x0 + W * 0.05f, cName = x0 + W * 0.075f, cFig = x0 + W * 0.27f, cRank = x0 + W * 0.355f,
                cRat = x0 + W * 0.47f, cWL = x0 + W * 0.53f, cPct = x0 + W * 0.6f;
    float hy = p0.y + H * 0.095f;
    const char *heads[] = {"#", "PLAYER", "MAINS", "RANK", "POINTS", "W - L", "WINS"};
    const float hx[] = {cPos, cName, cFig, cRank, cRat, cWL, cPct};
    for (int i = 0; i < 7; i++) dl->AddText(f, H * 0.02f, ImVec2(hx[i], hy), dim, heads[i]);
    dl->AddLine(ImVec2(x0, hy + H * 0.03f), ImVec2(x1, hy + H * 0.03f), IM_COL32(255, 191, 64, 90), H * 0.002f);
    const float ly0 = hy + H * 0.04f, ly1 = p1.y - H * 0.075f;
    const int vis = (int)((ly1 - ly0) / rh);
    if (g_lr_sel < g_lr_top) g_lr_top = g_lr_sel;
    if (g_lr_sel >= g_lr_top + vis) g_lr_top = g_lr_sel - vis + 1;
    if (io.MouseWheel != 0.0f) { g_lr_top -= (int)(io.MouseWheel * 3.0f); g_lr_sel = g_lr_top < g_lr_sel ? g_lr_sel : g_lr_top; }
    if (g_lr_top > g_lr_n - vis) g_lr_top = g_lr_n - vis;
    if (g_lr_top < 0) g_lr_top = 0;
    if (g_lr_sel < g_lr_top) g_lr_sel = g_lr_top;
    if (g_lr_sel >= g_lr_top + vis) g_lr_sel = g_lr_top + vis - 1;
    if (g_lr_sel >= g_lr_n) g_lr_sel = g_lr_n - 1;
    const int me = lr_me(&h);
    int pos = 0;                                        /* (the ranked ones get a number; placement shows "-") */
    for (int i = 0; i < g_lr_top && i < g_lr_n; i++) if (g_lr_rows[i].rank >= 2) pos++;
    for (int i = g_lr_top; i < g_lr_n && i < g_lr_top + vis; i++) {
        const NetLadderRow &r = g_lr_rows[i];
        float y = ly0 + (i - g_lr_top) * rh, cy = y + rh * 0.5f;
        ImVec2 mp = io.MousePos;
        if (mp.x >= x0 && mp.x <= x1 && mp.y >= y && mp.y < y + rh && (io.MouseDelta.x != 0 || io.MouseDelta.y != 0)) { g_lr_sel = i; g_lr_side = 0; }
        if (i == g_lr_sel) dl->AddRectFilled(ImVec2(x0, y + 1), ImVec2(x1, y + rh - 1), g_lr_side == 0 ? IM_COL32(120, 70, 215, 150) : IM_COL32(120, 70, 215, 55), rh * 0.25f);
        else if (i & 1) dl->AddRectFilled(ImVec2(x0, y + 1), ImVec2(x1, y + rh - 1), IM_COL32(255, 255, 255, 10), rh * 0.25f);
        if (i == me) dl->AddRect(ImVec2(x0, y + 1), ImVec2(x1, y + rh - 1), gold, rh * 0.25f, 0, H * 0.0025f);
        const int ranked = r.rank >= 2;
        char t[64];
        if (ranked) pos++;
        snprintf(t, sizeof t, ranked ? "%d" : "-", pos);
        ImU32 pc = !ranked ? dim : pos == 1 ? IM_COL32(255, 210, 80, 255) : pos == 2 ? IM_COL32(210, 215, 230, 255) : pos == 3 ? IM_COL32(230, 150, 90, 255) : white;
        dl->AddText(F, fs, ImVec2(cPos, cy - fs * 0.5f), pc, t);
        draw_emblem(dl, ImVec2(cEmb, cy), rh * 0.62f, r.rank);
        char nm[48]; hs_fit(nm, sizeof nm, f, fs, cFig - cName - W * 0.01f, r.name);
        dl->AddText(f, fs, ImVec2(cName, cy - fs * 0.5f), i == me ? gold : white, nm);
        for (int k = 0; k < 3; k++) {
            if (!r.f[k][0]) continue;
            int iw = 0, ih = 0, tex = hall_art(ART_STOCK, r.f[k], &iw, &ih);
            float is = rh * 0.7f, ix = cFig + k * is * 1.05f;
            if (tex) dl->AddImage((ImTextureID)(intptr_t)tex, ImVec2(ix, cy - is * 0.5f), ImVec2(ix + is, cy + is * 0.5f));
        }
        if (ranked) snprintf(t, sizeof t, "%s", r.rank_name);
        else snprintf(t, sizeof t, "Placement %d/%d", r.placed < r.placement ? r.placed : r.placement, r.placement);
        { char rn[40]; hs_fit(rn, sizeof rn, f, fs * 0.9f, cRat - cRank - W * 0.008f, t); dl->AddText(f, fs * 0.9f, ImVec2(cRank, cy - fs * 0.45f), ranked ? white : dim, rn); }
        snprintf(t, sizeof t, "%d", r.rating);
        dl->AddText(F, fs, ImVec2(cRat, cy - fs * 0.5f), ranked ? IM_COL32(140, 210, 255, 255) : dim, ranked ? t : "-");
        snprintf(t, sizeof t, "%d - %d", r.wins, r.losses);
        dl->AddText(f, fs, ImVec2(cWL, cy - fs * 0.5f), white, t);
        int g = r.wins + r.losses;
        if (g > 0) snprintf(t, sizeof t, "%d%%", (int)(100.0 * r.wins / g + 0.5)); else snprintf(t, sizeof t, "-");
        dl->AddText(f, fs, ImVec2(cPct, cy - fs * 0.5f), white, t);
    }
    if (g_lr_n == 0) dl->AddText(f, fs, ImVec2(x0 + W * 0.01f, ly0 + rh * 0.5f), dim, g_lr_state == -1 ? "No ranking to show right now." : "Loading the ranking...");
    if (g_lr_n > vis) {                                 /* (a scrollbar on the right) */
        float tx = x1 + W * 0.006f, tw = W * 0.004f, th = ly1 - ly0, kh = th * vis / g_lr_n, ky = ly0 + (th - kh) * g_lr_top / (float)(g_lr_n - vis);
        dl->AddRectFilled(ImVec2(tx, ly0), ImVec2(tx + tw, ly1), IM_COL32(255, 255, 255, 25), tw);
        dl->AddRectFilled(ImVec2(tx, ky), ImVec2(tx + tw, ky + kh), IM_COL32(190, 180, 255, 220), tw);
    }
    /* ---- the day's leaders: most wins of the day first; the open one shows its rivals and the score against each */
    {
        const ImU32 win = IM_COL32(110, 220, 130, 255), loss = IM_COL32(255, 120, 120, 255);
        dl->AddLine(ImVec2(x1 + W * 0.015f, hy - H * 0.01f), ImVec2(x1 + W * 0.015f, ly1), IM_COL32(255, 191, 64, 60), H * 0.002f);
        dl->AddText(F, H * 0.026f, ImVec2(dx0, hy - H * 0.045f), gold, "DAY LEADERS");
        {   char sub[64];
            if (g_ldy_state == 2) snprintf(sub, sizeof sub, "%s  -  resets at midnight (UTC-6)", g_ldy_day);
            else snprintf(sub, sizeof sub, "%s", g_ldy_state == -1 ? "not available right now" : "loading...");
            float ss = H * 0.017f; char sf[64]; hs_fit(sf, sizeof sf, f, ss, dx1 - dx0 - hs_w(F, H * 0.026f, "DAY LEADERS") - W * 0.012f, sub);
            dl->AddText(f, ss, ImVec2(dx0 + hs_w(F, H * 0.026f, "DAY LEADERS") + W * 0.01f, hy - H * 0.038f), dim, sf); }
        dl->AddText(f, H * 0.02f, ImVec2(dx0 + W * 0.004f, hy), dim, "#"); dl->AddText(f, H * 0.02f, ImVec2(dx0 + W * 0.055f, hy), dim, "PLAYER");
        dl->AddText(f, H * 0.02f, ImVec2(dx1 - W * 0.006f - hs_w(f, H * 0.02f, "W - L TODAY"), hy), dim, "W - L TODAY");
        dl->AddLine(ImVec2(dx0, hy + H * 0.03f), ImVec2(dx1, hy + H * 0.03f), IM_COL32(255, 191, 64, 90), H * 0.002f);
        const float sh = rh * 0.78f, sfs = fs * 0.88f;      /* (a rival's line) */
        if (g_ldy_sel < g_ldy_top) g_ldy_top = g_ldy_sel;
        for (;;) {                                          /* (the selected one, with its rivals when open, stays in view) */
            float yy = ly0;
            for (int i = g_ldy_top; i <= g_ldy_sel && i < g_ldy_n; i++) yy += rh + (i == g_ldy_open ? g_ldy_rows[i].nvs * sh + rh * 0.15f : 0);
            if (yy <= ly1 || g_ldy_top >= g_ldy_sel) break;
            g_ldy_top++;
        }
        if (g_ldy_top < 0) g_ldy_top = 0;
        float y = ly0; ImVec2 mp = io.MousePos; const int moved = io.MouseDelta.x != 0 || io.MouseDelta.y != 0;
        for (int i = g_ldy_top; i < g_ldy_n && y + rh <= ly1 + 1; i++) {
            const NetDayRow &r = g_ldy_rows[i];
            float cy = y + rh * 0.5f; char t[64];
            int over = mp.x >= dx0 && mp.x <= dx1 && mp.y >= y && mp.y < y + rh;
            if (over && moved) { g_ldy_sel = i; g_lr_side = 1; }
            if (over && io.MouseClicked[0]) {
                g_ldy_sel = i; g_lr_side = 1;
                if (g_ldy_open == i) { g_ldy_open = -1; g_ldy_open_name[0] = 0; }
                else { g_ldy_open = i; snprintf(g_ldy_open_name, sizeof g_ldy_open_name, "%s", r.name); }
            }
            if (i == g_ldy_sel) dl->AddRectFilled(ImVec2(dx0, y + 1), ImVec2(dx1, y + rh - 1), g_lr_side == 1 ? IM_COL32(120, 70, 215, 150) : IM_COL32(120, 70, 215, 55), rh * 0.25f);
            else if (i & 1) dl->AddRectFilled(ImVec2(dx0, y + 1), ImVec2(dx1, y + rh - 1), IM_COL32(255, 255, 255, 10), rh * 0.25f);
            if (me >= 0 && !strcmp(r.name, g_lr_rows[me].name)) dl->AddRect(ImVec2(dx0, y + 1), ImVec2(dx1, y + rh - 1), gold, rh * 0.25f, 0, H * 0.0025f);
            snprintf(t, sizeof t, "%d", i + 1);
            dl->AddText(F, fs, ImVec2(dx0 + W * 0.004f, cy - fs * 0.5f), i == 0 ? IM_COL32(255, 210, 80, 255) : i == 1 ? IM_COL32(210, 215, 230, 255) : i == 2 ? IM_COL32(230, 150, 90, 255) : white, t);
            draw_emblem(dl, ImVec2(dx0 + W * 0.036f, cy), rh * 0.62f, r.rank >= 2 ? r.rank : 1);
            char wl[32]; snprintf(wl, sizeof wl, "%d - %d", r.w, r.l);
            float wlw = hs_w(F, fs, wl), wx = dx1 - W * 0.022f - wlw;
            char nm[48]; hs_fit(nm, sizeof nm, f, fs, wx - (dx0 + W * 0.055f) - W * 0.008f, r.name);
            dl->AddText(f, fs, ImVec2(dx0 + W * 0.055f, cy - fs * 0.5f), white, nm);
            snprintf(t, sizeof t, "%d", r.w); dl->AddText(F, fs, ImVec2(wx, cy - fs * 0.5f), win, t);
            float tx = wx + hs_w(F, fs, t); dl->AddText(F, fs, ImVec2(tx, cy - fs * 0.5f), dim, " - "); tx += hs_w(F, fs, " - ");
            snprintf(t, sizeof t, "%d", r.l); dl->AddText(F, fs, ImVec2(tx, cy - fs * 0.5f), loss, t);
            dl->AddText(f, fs * 0.8f, ImVec2(dx1 - W * 0.014f, cy - fs * 0.4f), dim, i == g_ldy_open ? "v" : ">");
            y += rh;
            if (i == g_ldy_open) {
                for (int k = 0; k < r.nvs && y + sh <= ly1 + 1; k++, y += sh) {
                    float sy = y + sh * 0.5f;
                    snprintf(wl, sizeof wl, "%d - %d", r.vs[k].w, r.vs[k].l);
                    float sw = hs_w(F, sfs, wl), sx = dx1 - W * 0.022f - sw;
                    char on[48], vn[40]; hs_fit(vn, sizeof vn, f, sfs, sx - (dx0 + W * 0.055f) - hs_w(f, sfs, "vs ") - W * 0.008f, r.vs[k].name);
                    snprintf(on, sizeof on, "vs %s", vn);
                    dl->AddText(f, sfs, ImVec2(dx0 + W * 0.055f, sy - sfs * 0.5f), IM_COL32(205, 200, 235, 255), on);
                    snprintf(t, sizeof t, "%d", r.vs[k].w); dl->AddText(F, sfs, ImVec2(sx, sy - sfs * 0.5f), win, t);
                    float ux = sx + hs_w(F, sfs, t); dl->AddText(F, sfs, ImVec2(ux, sy - sfs * 0.5f), dim, " - "); ux += hs_w(F, sfs, " - ");
                    snprintf(t, sizeof t, "%d", r.vs[k].l); dl->AddText(F, sfs, ImVec2(ux, sy - sfs * 0.5f), loss, t);
                }
                y += rh * 0.15f;
            }
        }
        if (g_ldy_n == 0) {
            const char *m = g_ldy_state == 2 ? "Nobody has played today yet." : g_ldy_state == -1 ? "No day leaders to show right now." : "Loading...";
            dl->AddText(f, fs * 0.9f, ImVec2(dx0 + W * 0.004f, ly0 + rh * 0.5f), dim, m);
        }
    }
    float bx = p0.x + W * 0.025f, by = p1.y - H * 0.04f, bs = H * 0.024f;
    hs_button(dl, f, bs, &bx, by, "UP/DOWN", "Move"); hs_button(dl, f, bs, &bx, by, "LEFT/RIGHT", g_lr_side ? "Ranking" : "Day leaders");
    hs_button(dl, f, bs, &bx, by, "L/R", "Page");
    if (g_lr_side == 1) hs_button(dl, f, bs, &bx, by, "A", g_ldy_open == g_ldy_sel ? "Hide rivals" : "Rivals of the day"); else hs_button(dl, f, bs, &bx, by, "Y", "Me");
    hs_button(dl, f, bs, &bx, by, "B", "Close");
    {   const char *ct = "CLOSE"; float cs = H * 0.022f, cw = hs_w(f, cs, ct) + cs * 1.4f;      /* (a mouse: a close button) */
        ImVec2 b0(p1.x - cw - W * 0.02f, p0.y + H * 0.025f), b1(p1.x - W * 0.02f, p0.y + H * 0.025f + cs * 1.6f);
        ImVec2 mp = io.MousePos; int over = mp.x >= b0.x && mp.x <= b1.x && mp.y >= b0.y && mp.y <= b1.y;
        dl->AddRectFilled(b0, b1, over ? IM_COL32(120, 70, 215, 240) : IM_COL32(15, 12, 30, 215), cs * 0.8f);
        dl->AddRect(b0, b1, IM_COL32(190, 180, 255, 200), cs * 0.8f, 0, H * 0.002f);
        dl->AddText(f, cs, ImVec2(b0.x + cs * 0.7f, (b0.y + b1.y) * 0.5f - cs * 0.5f), white, ct);
        if (over && io.MouseClicked[0]) { g_lr_open = 0; printf("menu: ranking screen closed (click)\n"); fflush(stdout); }
    }
}
