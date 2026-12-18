/* shop_screen.inc - (2026-12-10, owner: "una tienda de skins con SotoCoins") THE SHOP and THE LOCKER: two tabs beside REPLAYS
 * (the Ranked Room's Y), L / R go from one to the other. Included by replay_screen.inc (the same hs_* helpers, its g_rs_open:
 * the three tabs are one screen). The data: net_shop.inc (NetShop, the skins' files); the lobby: tools/net/shop.py.
 *   SHOP     (2026-12-10, owner: "group the skins per character ... search the character and open it up") this week's
 *            skins (a new list every Monday, 2 of each fighter played) as a grid of FIGHTERS: the arrows move, X types a
 *            name to search (keyboard: Enter keeps it, Esc clears it), A opens the fighter: its skins, each with the
 *            picture, its name and author (the credit, always), the price. A: buy (asked first); the skin downloads by
 *            itself. Y: the author's page in the browser. B: back to the fighters.
 *   LOCKER   the skins this player owns: A puts it on its fighter (A again: the normal colours). One skin per fighter. It shows
 *            in every match: in the Ranked Room the rival sees it too once its file came (a skin only changes what is drawn).
 *   B: back to the Ranked Room. */
enum { SS_REPLAYS = 0, SS_SHOP, SS_LOCKER, SS_TABS };
static int g_ss_tab;                                    /* the tab shown (g_rs_open) */
static int g_ss_row[SS_TABS];
static int g_ss_ask_buy;                                /* the item asked about (0: no question) */
static NetShop g_ss;                                    /* (render / tick threads: the menu's) the last state */
static volatile LONG g_ss_req;                          /* (2026-12-10, owner: "a button in the bar") the ZR side panel's Shop item asked */
static char g_ss_fig[24];                               /* (SHOP) the fighter opened ("": the grid of fighters) */
static int g_ss_cell;                                   /* (SHOP) the grid's cursor */
static char g_ss_q[64];                                 /* (SHOP) the search typed (UTF-8; "": every fighter) */
#define SS_GRID_COLS 10
/* any thread (match_start.c: the side panel's "Help" item is "Shop", HelpSequenceScene not started): 1 = the shop opens */
extern "C" int menu_shop_open(void) {
    if (g_enabled <= 0) return 0;
    InterlockedIncrement(&g_ss_req);
    return 1;
}
static const char *ss_fighter_name(const char *f) {
    for (int i = 0; i < HALL_FIGHTERS; i++) if (!strcmp(k_hall_fighters[i].id, f)) return k_hall_fighters[i].name;
    if (!strcmp(f, "popo") || !strcmp(f, "nana")) return "Ice Climbers";
    if (!strcmp(f, "eflame")) return "Pyra"; if (!strcmp(f, "elight")) return "Mythra";
    return f;
}
static const char *ss_fighter_art(const char *f) {      /* the fighter's picture id (k_hall_fighters) */
    for (int i = 0; i < HALL_FIGHTERS; i++) if (!strcmp(k_hall_fighters[i].id, f)) return k_hall_fighters[i].id;
    if (!strcmp(f, "popo") || !strcmp(f, "nana")) return "ice_climber";
    if (!strcmp(f, "eflame")) return "element"; if (!strcmp(f, "elight")) return "element";
    return f;
}
static ImU32 ss_rarity_col(const char *r) {
    if (!strcmp(r, "legendaria")) return IM_COL32(255, 191, 64, 255);
    if (!strcmp(r, "epica")) return IM_COL32(200, 120, 255, 255);
    if (!strcmp(r, "rara")) return IM_COL32(90, 170, 255, 255);
    return IM_COL32(190, 195, 210, 255);
}
static const char *ss_rarity_name(const char *r) {
    return !strcmp(r, "legendaria") ? "Legendary" : !strcmp(r, "epica") ? "Epic" : !strcmp(r, "rara") ? "Rare" : "Common";
}
static int ss_rows(const NetShop *s, int tab, int *idx, int most) {     /* the items of a tab: indexes into s->items */
    int n = 0;
    for (int i = 0; i < s->n && n < most; i++)
        if (tab == SS_SHOP ? s->items[i].in_week && (!g_ss_fig[0] || !strcmp(s->items[i].fighter, g_ss_fig)) : s->items[i].owned) idx[n++] = i;
    return n;
}
static int ss_has(const char *hay, const char *q) {      /* q in hay, ignoring case (ASCII) */
    if (!q[0]) return 1;
    for (; *hay; hay++) { int k = 0; while (q[k] && hay[k] && tolower((unsigned char)hay[k]) == tolower((unsigned char)q[k])) k++; if (!q[k]) return 1; }
    return 0;
}
typedef struct { char f[24]; int n, owned, cheap, first; } SsFig;
static int ss_figs(const NetShop *s, SsFig *o, int most) {      /* the week's fighters, in the server's order (this player's first), searched */
    int n = 0;
    for (int i = 0; i < s->n; i++) {
        const NetShopItem *it = &s->items[i];
        if (!it->in_week) continue;
        int k = 0; while (k < n && strcmp(o[k].f, it->fighter)) k++;
        if (k == n) { if (n >= most || !ss_has(ss_fighter_name(it->fighter), g_ss_q)) continue; memset(&o[n], 0, sizeof o[n]); snprintf(o[n].f, sizeof o[n].f, "%s", it->fighter); o[n].cheap = it->price; o[n].first = i; n++; }
        o[k].n++; if (it->owned) o[k].owned++; if (it->price < o[k].cheap) o[k].cheap = it->price;
    }
    return n;
}
static void ss_search_stop(void) { if (g_ct_mode && g_ct_on) ct_stop("the shop's search closed"); }
static uint32_t ss_equipped(const NetShop *s, const char *fighter) {
    for (int i = 0; i < s->neq; i++) if (!strcmp(s->eq[i].fighter, fighter)) return s->eq[i].id;
    return 0;
}
static void ss_show(int tab, const char *why) {
    g_ss_tab = tab; g_ss_ask_buy = 0; g_ss_fig[0] = 0; ss_search_stop();
    if (tab) net_shop_watch();
    printf("menu: %s tab (%s)\n", tab == SS_SHOP ? "shop" : tab == SS_LOCKER ? "locker" : "replays", why); fflush(stdout);
}
static void ss_open_link(const char *url) {
    if (strncmp(url, "https://", 8)) return;
#ifdef _WIN32
    ShellExecuteA(NULL, "open", url, NULL, NULL, SW_SHOWNORMAL);
#else
    char cmd[300]; int ok = 1; for (const char *q = url; *q; q++) if (!isalnum((unsigned char)*q) && !strchr(":/._-?=&%#", *q)) ok = 0;
    if (ok) { snprintf(cmd, sizeof cmd, "xdg-open '%s' >/dev/null 2>&1 &", url); if (system(cmd)) {} }
#endif
    printf("menu: shop: opened %s\n", url); fflush(stdout);
}
/* L / R on any of the three tabs (the Replays list: only when nothing else is open there) */
static int ss_tab_keys(uint64_t down) {
    int d = (down & BIT(B_R)) ? 1 : (down & BIT(B_L)) ? -1 : 0;
    if (!d) return 0;
    ss_show((g_ss_tab + d + SS_TABS) % SS_TABS, d > 0 ? "R" : "L");
    return 1;
}
static int shop_screen_tick(uint64_t b, uint64_t down) {      /* (g_rs_open, g_ss_tab != 0) */
    (void)b;
    net_shop_watch();
    net_shop_get(&g_ss);
    if (g_ss_ask_buy) {                                  /* "buy it?" A yes, B no */
        if (down & BIT(B_A)) { net_shop_op(NET_SH_BUY, (uint32_t)g_ss_ask_buy, ""); printf("menu: shop: buy item %d\n", g_ss_ask_buy); fflush(stdout); g_ss_ask_buy = 0; }
        else if (down & BIT(B_B)) g_ss_ask_buy = 0;
        return 1;
    }
    static int clear_next;                               /* (the key that opened the search may still type its letter: dropped) */
    if (clear_next > 0 && g_ct_on && g_ct_mode) { clear_next--; AcquireSRWLockExclusive(&g_ct_lock); g_ct_len = 0; g_ct_buf[0] = 0; ReleaseSRWLockExclusive(&g_ct_lock); }
    if (g_ct_mode) { char q[sizeof g_ss_q * 2]; ct_text(q, sizeof q); snprintf(g_ss_q, sizeof g_ss_q, "%s", q); }      /* (the search typed, live) */
    if (g_ct_on && g_ct_mode) { if (down & BIT(B_B)) ct_stop("B (search)"); g_ss_cell = 0; return 1; }      /* typing: the keyboard is the search's */
    if (ss_tab_keys(down)) return 1;
    if (g_ss_tab == SS_SHOP && !g_ss_fig[0]) {           /* the grid of fighters */
        SsFig fg[NET_SHOP_ITEMS]; int nf = ss_figs(&g_ss, fg, NET_SHOP_ITEMS), c = g_ss_cell;
        if (nf) {
            if (down & BIT(B_LEFT)) c = c % SS_GRID_COLS ? c - 1 : c;
            if (down & BIT(B_RIGHT)) c = c % SS_GRID_COLS < SS_GRID_COLS - 1 && c + 1 < nf ? c + 1 : c;
            if (down & BIT(B_UP)) c = c >= SS_GRID_COLS ? c - SS_GRID_COLS : c;
            if (down & BIT(B_DOWN)) c = c + SS_GRID_COLS < nf ? c + SS_GRID_COLS : (c / SS_GRID_COLS < (nf - 1) / SS_GRID_COLS ? nf - 1 : c);
            if (c >= nf) c = nf - 1;
            g_ss_cell = c;
            if (down & BIT(B_A)) { snprintf(g_ss_fig, sizeof g_ss_fig, "%s", fg[c].f); g_ss_row[SS_SHOP] = 0; printf("menu: shop: opened fighter %s (%d skins)\n", fg[c].f, fg[c].n); fflush(stdout); return 1; }
        }
        if (down & BIT(B_Y)) { menu_guide_open(3); printf("menu: shop: Y, the invite panel%c", 10); fflush(stdout); return 1; }      /* (2026-12-10) invite a friend */
        if (down & BIT(B_X)) {                           /* search: type a fighter's name */
            AcquireSRWLockExclusive(&g_ct_lock); g_ct_len = 0; g_ct_buf[0] = 0; ReleaseSRWLockExclusive(&g_ct_lock);
            InterlockedExchange(&g_ct_mode, 1); InterlockedExchange(&g_ct_send, 0); InterlockedExchange(&g_ct_on, 1); g_ss_q[0] = 0; g_ss_cell = 0; clear_next = 3;
            printf("menu: shop: searching a fighter%c", 10); fflush(stdout);
            return 1;
        }
        if (down & BIT(B_B)) {
            if (g_ss_q[0]) { g_ss_q[0] = 0; AcquireSRWLockExclusive(&g_ct_lock); g_ct_len = 0; g_ct_buf[0] = 0; ReleaseSRWLockExclusive(&g_ct_lock); return 1; }      /* (B: the search off first) */
            rs_show(0, "B in the shop"); g_ss_tab = SS_REPLAYS;
            NetHall h; net_hall_get(&h);
            if (h.known && h.status == NET_HALL_IN) hall_screen_show(1, "back from the shop");
        }
        return 1;
    }
    int idx[NET_SHOP_ITEMS], n = ss_rows(&g_ss, g_ss_tab, idx, NET_SHOP_ITEMS), *row = &g_ss_row[g_ss_tab];
    if (n) {
        if (down & BIT(B_UP)) *row = (*row + n - 1) % n;
        if (down & BIT(B_DOWN)) *row = (*row + 1) % n;
        if (*row >= n) *row = n - 1;
    }
    const NetShopItem *it = n ? &g_ss.items[idx[*row]] : NULL;
    if ((down & BIT(B_A)) && it && !g_ss.pending) {
        if (g_ss_tab == SS_SHOP && !it->owned) g_ss_ask_buy = (int)it->id;
        else if (g_ss_tab == SS_SHOP && it->owned) { g_ss_tab = SS_LOCKER; g_ss_fig[0] = 0; for (int k = 0, m = 0; k < g_ss.n; k++) if (g_ss.items[k].owned) { if (g_ss.items[k].id == it->id) g_ss_row[SS_LOCKER] = m; m++; } }
        else if (g_ss_tab == SS_LOCKER) {
            int on = ss_equipped(&g_ss, it->fighter) == it->id;
            net_shop_op(NET_SH_EQUIP, on ? 0 : it->id, it->fighter);
            printf("menu: locker: %s %d on %s\n", on ? "took off" : "put on", (int)it->id, it->fighter); fflush(stdout);
            if (!on && net_skin_status(it->id, NULL) == 0) net_skin_fetch(it->id, it->size, it->sha);
        }
    }
    if ((down & BIT(B_Y)) && it && it->link[0]) ss_open_link(it->link);
    if ((down & BIT(B_B)) && g_ss_tab == SS_SHOP && g_ss_fig[0]) { g_ss_fig[0] = 0; return 1; }      /* back to the fighters */
    if (down & BIT(B_B)) {
        rs_show(0, "B in the shop");
        g_ss_tab = SS_REPLAYS;
        NetHall h; net_hall_get(&h);
        if (h.known && h.status == NET_HALL_IN) hall_screen_show(1, "back from the shop");
    }
    return 1;
}
static void ss_draw_tabs(ImDrawList *dl, ImFont *f, float W, float H) {      /* "L  REPLAYS  SHOP  LOCKER  R" over every tab */
    static const char *const names[SS_TABS] = {"REPLAYS", "SHOP", "LOCKER"};
    float s = H * 0.03f, x = W * 0.42f, y = H * 0.055f;
    hs_text(dl, f, s * 0.8f, ImVec2(x, y + s * 0.1f), IM_COL32(160, 165, 185, 255), "L");
    x += hs_w(f, s, "L") + W * 0.015f;
    for (int i = 0; i < SS_TABS; i++) {
        float w = hs_w(f, s, names[i]);
        if (i == g_ss_tab) hs_slant(dl, ImVec2(x - W * 0.008f, y - H * 0.006f), ImVec2(x + w + W * 0.008f, y + s + H * 0.006f), H * 0.008f, IM_COL32(120, 70, 215, 255), IM_COL32(80, 40, 160, 255));
        hs_text(dl, f, s, ImVec2(x, y), i == g_ss_tab ? IM_COL32(255, 255, 255, 255) : IM_COL32(160, 165, 185, 255), names[i]);
        x += w + W * 0.03f;
    }
    hs_text(dl, f, s * 0.8f, ImVec2(x - W * 0.012f, y + s * 0.1f), IM_COL32(160, 165, 185, 255), "R");
}
static void ss_draw_grid(ImDrawList *dl, ImFont *f, float W, float H, const NetShop *s) {      /* (SHOP) the week's fighters */
    const ImU32 white = IM_COL32(245, 245, 250, 255), dim = IM_COL32(160, 165, 185, 255), gold = IM_COL32(255, 191, 64, 255), green = IM_COL32(110, 230, 140, 255);
    SsFig fg[NET_SHOP_ITEMS]; int nf = ss_figs(s, fg, NET_SHOP_ITEMS);
    const float lx = W * 0.035f, lw = W * 0.93f, top = H * 0.215f, gap = W * 0.006f;
    const float tw = (lw - gap * (SS_GRID_COLS - 1)) / SS_GRID_COLS, th = H * 0.158f;
    {   char q[120];                                     /* the search box */
        float z = H * 0.026f, bx0 = lx, by0 = H * 0.163f, bw = W * 0.36f, bh = z * 1.6f;
        int typing = g_ct_on && g_ct_mode;
        dl->AddRectFilled(ImVec2(bx0, by0), ImVec2(bx0 + bw, by0 + bh), IM_COL32(20, 18, 44, 235), bh * 0.25f);
        dl->AddRect(ImVec2(bx0, by0), ImVec2(bx0 + bw, by0 + bh), typing ? gold : IM_COL32(110, 96, 200, 255), bh * 0.25f, 0, typing ? H * 0.003f : H * 0.0015f);
        if (typing) snprintf(q, sizeof q, "Search: %s%s", g_ss_q, (GetTickCount64() / 500) & 1 ? "_" : " ");
        else if (g_ss_q[0]) snprintf(q, sizeof q, "Search: %s   (B: clear)", g_ss_q);
        else snprintf(q, sizeof q, "X: search a fighter");
        char fit[120]; hs_fit(fit, sizeof fit, f, z, bw * 0.95f, q);
        hs_text(dl, f, z, ImVec2(bx0 + bh * 0.3f, by0 + (bh - z) * 0.5f), typing || g_ss_q[0] ? white : dim, fit);
        char t[80]; snprintf(t, sizeof t, "%d fighters", nf);
        hs_text(dl, f, z * 0.85f, ImVec2(bx0 + bw + W * 0.015f, by0 + (bh - z * 0.85f) * 0.5f), dim, t);
    }
    if (!nf) { if (s->known && !s->off[0]) { const char *t = g_ss_q[0] ? "No fighter with that name in this week's shop." : "The new skins are on their way: come back in a while.";
        hs_text(dl, f, H * 0.028f, ImVec2((W - hs_w(f, H * 0.028f, t)) * 0.5f, H * 0.45f), dim, t); } return; }
    int rows = (int)((H * 0.84f - top) / (th + gap)), crow = g_ss_cell / SS_GRID_COLS, first = crow - rows + 1 > 0 ? crow - rows + 1 : 0;
    for (int i = first * SS_GRID_COLS; i < nf && i < (first + rows) * SS_GRID_COLS; i++) {
        int c = i % SS_GRID_COLS, r = i / SS_GRID_COLS - first, sel = i == g_ss_cell;
        float x = lx + c * (tw + gap), y = top + r * (th + gap);
        hs_slant(dl, ImVec2(x, y), ImVec2(x + tw, y + th), H * 0.008f, sel ? IM_COL32(120, 70, 215, 255) : IM_COL32(30, 28, 62, 235), sel ? IM_COL32(80, 40, 160, 255) : IM_COL32(20, 18, 44, 235));
        hs_slant_edge(dl, ImVec2(x, y), ImVec2(x + tw, y + th), H * 0.008f, sel ? white : IM_COL32(110, 96, 200, 255), sel ? H * 0.0035f : H * 0.0012f);
        float ps = th * 0.6f, px = x + (tw - ps) * 0.5f, py = y + th * 0.05f;
        if (!hs_slant_image(dl, ART_SQUARE, ss_fighter_art(fg[i].f), ImVec2(px, py), ImVec2(px + ps, py + ps), 0, IM_COL32(255, 255, 255, 255)))
            dl->AddRectFilled(ImVec2(px, py), ImVec2(px + ps, py + ps), IM_COL32(60, 60, 90, 255));
        char nm[48]; float z = H * 0.018f; hs_fit(nm, sizeof nm, f, z, tw * 0.94f, ss_fighter_name(fg[i].f));
        hs_text(dl, f, z, ImVec2(x + (tw - hs_w(f, z, nm)) * 0.5f, y + th * 0.68f), white, nm);
        char sb[48]; float z2 = H * 0.015f;
        if (fg[i].owned == fg[i].n) snprintf(sb, sizeof sb, "%d skin%s: yours", fg[i].n, fg[i].n == 1 ? "" : "s");
        else snprintf(sb, sizeof sb, "%d skin%s  from %d", fg[i].n, fg[i].n == 1 ? "" : "s", fg[i].cheap);
        char sf[48]; hs_fit(sf, sizeof sf, f, z2, tw * 0.94f, sb);
        hs_text(dl, f, z2, ImVec2(x + (tw - hs_w(f, z2, sf)) * 0.5f, y + th * 0.83f), fg[i].owned == fg[i].n ? green : gold, sf);
        if (fg[i].owned && fg[i].owned < fg[i].n) dl->AddCircleFilled(ImVec2(x + tw * 0.9f, y + th * 0.1f), H * 0.007f, green);      /* (one of them is yours) */
    }
    int total_rows = (nf + SS_GRID_COLS - 1) / SS_GRID_COLS;
    if (total_rows > rows) {                             /* more rows: a scroll bar */
        float sx = lx + lw + W * 0.008f, sy0 = top, sy1 = top + rows * (th + gap) - gap, k = (sy1 - sy0) / total_rows;
        dl->AddRectFilled(ImVec2(sx, sy0), ImVec2(sx + W * 0.004f, sy1), IM_COL32(40, 40, 70, 255), W * 0.002f);
        dl->AddRectFilled(ImVec2(sx, sy0 + first * k), ImVec2(sx + W * 0.004f, sy0 + (first + rows) * k), gold, W * 0.002f);
    }
}
static void draw_shop_screen(void) {
    ImGuiIO &io = ImGui::GetIO(); ImDrawList *dl = g_open ? ImGui::GetBackgroundDrawList() : ImGui::GetForegroundDrawList(); ImFont *f = ImGui::GetFont();      /* (2026-12-16) behind F1's window */
    const float W = io.DisplaySize.x, H = io.DisplaySize.y;
    const ImU32 white = IM_COL32(245, 245, 250, 255), dim = IM_COL32(160, 165, 185, 255), amber = IM_COL32(255, 205, 60, 255), gold = IM_COL32(255, 191, 64, 255),
                green = IM_COL32(110, 230, 140, 255), panel = IM_COL32(30, 28, 62, 235), edge = IM_COL32(110, 96, 200, 255), sel_fill = IM_COL32(120, 70, 215, 255);
    if (!g_tt_panel) hs_background(dl, W, H);          /* (2026-12-18: a panel over the room's map) */
    {   char ttl[64]; snprintf(ttl, sizeof ttl, "%s", g_ss_tab == SS_LOCKER ? "LOCKER" : g_ss_fig[0] ? ss_fighter_name(g_ss_fig) : "SHOP");
        float z = H * 0.07f; while (z > H * 0.035f && hs_w(f, z, ttl) > W * 0.36f) z *= 0.92f;      /* (a long fighter name: smaller) */
        hs_text_outline(dl, f, z, ImVec2(W * 0.035f, H * 0.04f + (H * 0.07f - z) * 0.5f), white, IM_COL32(110, 0, 10, 255), ttl); }
    ss_draw_tabs(dl, f, W, H);
    const NetShop *s = &g_ss;
    {   char t[200];                                     /* the coins, the week's time left */
        if (s->known && !s->off[0]) {
            if (s->held) snprintf(t, sizeof t, "%d SotoCoins   (%d held in a moneymatch)", s->balance, s->held); else snprintf(t, sizeof t, "%d SotoCoins", s->balance);
            hs_text(dl, f, H * 0.034f, ImVec2(W * 0.965f - hs_w(f, H * 0.034f, t), H * 0.05f), gold, t);
            if (g_ss_tab == SS_SHOP && s->week[0]) {
                int d = s->week_left / 86400, hh = s->week_left % 86400 / 3600;
                if (s->gift_left > 0) snprintf(t, sizeof t, "New skins in %d d %d h    1000 SotoCoins in %d d %d h", d, hh, s->gift_left / 86400, s->gift_left % 86400 / 3600);
                else snprintf(t, sizeof t, "New skins in %d d %d h", d, hh);
                hs_text(dl, f, H * 0.024f, ImVec2(W * 0.965f - hs_w(f, H * 0.024f, t), H * 0.095f), dim, t);
            }
        }
        const char *sub = g_ss_tab == SS_SHOP ? !menu_skins_on() ? "Skins are OFF on this PC (F1 > Online > Show skins): you can buy, but you see normal colours."
                                              : g_ss_fig[0] ? "This week's skins of this fighter. A: buy. B: back to the fighters."
                                              : "2 skins of each fighter you all play (yours first). New skins every Monday; 1000 SotoCoins every 2 weeks (3 ranked games)."
                                              : "Your skins. A: put it on its fighter (A again: normal colours). Your rival sees it too.";
        hs_text(dl, f, H * 0.026f, ImVec2(W * 0.035f, H * 0.125f), dim, sub);
    }
    if (g_ss_tab == SS_SHOP && !g_ss_fig[0]) {           /* (2026-12-10) the grid of fighters */
        ss_draw_grid(dl, f, W, H, s);
        const char *st = !s->known ? "Asking the server for the shop..." : s->off[0] ? s->off : s->msg;
        if (st[0]) { float z = H * 0.024f; char fit[260]; hs_fit(fit, sizeof fit, f, z, W * 0.93f, st); hs_text(dl, f, z, ImVec2((W - hs_w(f, z, fit)) * 0.5f, H * 0.87f), s->msg[0] ? amber : dim, fit); }
        dl->AddRectFilledMultiColor(ImVec2(0, H * 0.918f), ImVec2(W, H), IM_COL32(0, 0, 0, 90), IM_COL32(0, 0, 0, 90), IM_COL32(0, 0, 0, 200), IM_COL32(0, 0, 0, 200));
        float bx = W * 0.035f, by = H * 0.955f, bs = H * 0.026f;
        if (g_ct_on && g_ct_mode) { hs_button(dl, f, bs, &bx, by, "Enter", "Done"); hs_button(dl, f, bs, &bx, by, "Esc", "Clear"); }
        else { hs_button(dl, f, bs, &bx, by, "A", "See its skins"); hs_button(dl, f, bs, &bx, by, "X", "Search"); hs_button(dl, f, bs, &bx, by, "Y", "Invite a friend: +500 each"); hs_button(dl, f, bs, &bx, by, "L/R", "Tabs"); hs_button(dl, f, bs, &bx, by, "B", g_ss_q[0] ? "Clear search" : "Back"); }
        if (s->pending || !s->known) hs_spinner(dl, ImVec2(W * 0.5f, H * 0.8f), H * 0.02f, gold);
        (void)green; (void)panel; (void)edge; (void)sel_fill;
        return;
    }
    int idx[NET_SHOP_ITEMS], n = ss_rows(s, g_ss_tab, idx, NET_SHOP_ITEMS), row = g_ss_row[g_ss_tab];
    const float lx = W * 0.035f, lw = W * 0.93f, rh = H * 0.092f, gap = H * 0.008f, top = H * 0.175f;
    int show = 7, first = row >= show - 1 ? row - (show - 2) : 0;
    if (first > n - show) first = n - show > 0 ? n - show : 0;
    for (int v = 0; v < show && first + v < n; v++) {
        int i = first + v, sel = row == i;
        const NetShopItem *it = &s->items[idx[i]];
        float y = top + v * (rh + gap);
        hs_slant(dl, ImVec2(lx, y), ImVec2(lx + lw, y + rh), H * 0.012f, sel ? sel_fill : panel, sel ? IM_COL32(80, 40, 160, 255) : IM_COL32(20, 18, 44, 235));
        hs_slant_edge(dl, ImVec2(lx, y), ImVec2(lx + lw, y + rh), H * 0.012f, sel ? white : edge, sel ? H * 0.004f : H * 0.0015f);
        float ph = rh * 0.86f, pw = ph * 16.0f / 9.0f, px = lx + lw * 0.015f, py = y + (rh - ph) * 0.5f;
        char tp[MAX_PATH], tid[24]; snprintf(tid, sizeof tid, "%u", it->id);
        int pic = net_skin_thumb(it->id, tp, sizeof tp) && hs_slant_image(dl, ART_SKIN, tid, ImVec2(px, py), ImVec2(px + pw, py + ph), 0, IM_COL32(255, 255, 255, 255));
        if (!pic && !hs_slant_image(dl, ART_SQUARE, ss_fighter_art(it->fighter), ImVec2(px + (pw - ph) * 0.5f, py), ImVec2(px + (pw + ph) * 0.5f, py + ph), 0, IM_COL32(255, 255, 255, 255)))
            dl->AddRectFilled(ImVec2(px, py), ImVec2(px + pw, py + ph), IM_COL32(60, 60, 90, 255));
        float tx = px + pw + lw * 0.015f, fs = H * 0.03f;
        char base[96]; int pc = skin_pack_colour(it->name, it->slot, base, sizeof base);     /* (a pack: only one of its colours) */
        char nm[80]; hs_fit(nm, sizeof nm, f, fs, lw * (pc ? 0.30f : 0.45f), pc ? base : it->name);
        hs_text(dl, f, fs, ImVec2(tx, y + rh * 0.1f), white, nm);
        if (pc) {                                        /* a badge: COLOUR N ONLY (the picture may show the whole pack) */
            char b[64]; snprintf(b, sizeof b, " PACK: ONLY COLOUR %d ", pc);
            float bz = H * 0.022f, bx0 = tx + hs_w(f, fs, nm) + lw * 0.012f, by0 = y + rh * 0.12f;
            dl->AddRectFilled(ImVec2(bx0, by0), ImVec2(bx0 + hs_w(f, bz, b), by0 + bz * 1.3f), IM_COL32(230, 150, 20, 255), bz * 0.25f);
            hs_text(dl, f, bz, ImVec2(bx0, by0 + bz * 0.12f), IM_COL32(20, 10, 0, 255), b);
            char c[16]; snprintf(c, sizeof c, "COLOUR %d", pc);          /* and on the picture */
            float cz = ph * 0.2f, cw = hs_w(f, cz, c);
            dl->AddRectFilled(ImVec2(px, py + ph - cz * 1.25f), ImVec2(px + cw + cz * 0.5f, py + ph), IM_COL32(230, 150, 20, 235));
            hs_text(dl, f, cz, ImVec2(px + cz * 0.25f, py + ph - cz * 1.15f), IM_COL32(20, 10, 0, 255), c);
        }
        char sub[160]; snprintf(sub, sizeof sub, "%s   |   by %s", ss_fighter_name(it->fighter), it->author);
        char sf[160]; hs_fit(sf, sizeof sf, f, H * 0.021f, lw * 0.5f, sub);
        hs_text(dl, f, H * 0.021f, ImVec2(tx, y + rh * 0.52f), dim, sf);
        hs_text(dl, f, H * 0.019f, ImVec2(tx, y + rh * 0.76f), ss_rarity_col(it->rarity), ss_rarity_name(it->rarity));
        char right[80] = ""; ImU32 rc = white; float done = 0;
        int st = it->owned ? net_skin_status(it->id, &done) : 0;
        int on = it->owned && ss_equipped(s, it->fighter) == it->id;
        if (g_ss_tab == SS_SHOP && !it->owned) { snprintf(right, sizeof right, "%d SotoCoins", it->price); rc = it->price > s->balance ? IM_COL32(255, 110, 100, 255) : gold; }
        else if (on) { snprintf(right, sizeof right, "ON"); rc = green; }
        else if (it->owned) { snprintf(right, sizeof right, g_ss_tab == SS_SHOP ? "YOURS" : "Owned"); rc = dim; }
        hs_text(dl, f, H * 0.03f, ImVec2(lx + lw * 0.985f - hs_w(f, H * 0.03f, right), y + rh * 0.12f), rc, right);
        if (it->owned) {                                 /* its file on this PC */
            const char *fs_ = st == 2 ? "On this PC" : st == 1 ? "Downloading..." : st == -1 ? "Download failed: it tries again" : it->on_server ? "Not downloaded yet" : "Coming to the server (a few minutes)";
            char t[80]; if (st == 1) snprintf(t, sizeof t, "Downloading %d%%", (int)(done * 100)); else snprintf(t, sizeof t, "%s", fs_);
            hs_text(dl, f, H * 0.02f, ImVec2(lx + lw * 0.985f - hs_w(f, H * 0.02f, t), y + rh * 0.6f), st == 2 ? dim : amber, t);
            if (st == 1) { float bx0 = lx + lw * 0.78f, bx1 = lx + lw * 0.985f, by = y + rh * 0.86f;
                dl->AddRectFilled(ImVec2(bx0, by), ImVec2(bx1, by + H * 0.006f), IM_COL32(40, 40, 70, 255));
                dl->AddRectFilled(ImVec2(bx0, by), ImVec2(bx0 + (bx1 - bx0) * (done > 1 ? 1 : done), by + H * 0.006f), gold); }
        }
    }
    const char *st = s->msg;
    if (!s->known) st = "Asking the server for the shop...";
    else if (s->off[0]) st = s->off;
    else if (!st[0] && !n) st = g_ss_tab == SS_SHOP ? "The new skins are on their way: come back in a while." : "No skins yet: buy one in the SHOP tab (R / L).";
    else if (!st[0] && n && g_ss_row[g_ss_tab] < n) {    /* the credit of the one chosen */
        static char cr[220]; const NetShopItem *it = &s->items[idx[g_ss_row[g_ss_tab]]];
        char base[96]; int pc = skin_pack_colour(it->name, it->slot, base, sizeof base);
        if (pc) snprintf(cr, sizeof cr, "Colour %d of the pack \"%s\" by %s   %s", pc, base, it->author, it->link);
        else snprintf(cr, sizeof cr, "\"%s\" by %s   %s", it->name, it->author, it->link);
        st = cr;
    }
    if (st[0]) { float z = H * 0.024f; char fit[260]; hs_fit(fit, sizeof fit, f, z, W * 0.93f, st); hs_text(dl, f, z, ImVec2((W - hs_w(f, z, fit)) * 0.5f, H * 0.87f), s->msg[0] ? amber : dim, fit); }
    dl->AddRectFilledMultiColor(ImVec2(0, H * 0.918f), ImVec2(W, H), IM_COL32(0, 0, 0, 90), IM_COL32(0, 0, 0, 90), IM_COL32(0, 0, 0, 200), IM_COL32(0, 0, 0, 200));
    float bx = W * 0.035f, by = H * 0.955f, bs = H * 0.026f;
    if (g_ss_tab == SS_SHOP) hs_button(dl, f, bs, &bx, by, "A", "Buy");
    else hs_button(dl, f, bs, &bx, by, "A", "Put on / take off");
    hs_button(dl, f, bs, &bx, by, "Y", "Author's page");
    hs_button(dl, f, bs, &bx, by, "L/R", "Tabs");
    hs_button(dl, f, bs, &bx, by, "B", g_ss_tab == SS_SHOP ? "Fighters" : "Back");
    if (s->pending || !s->known) hs_spinner(dl, ImVec2(W * 0.5f, H * 0.8f), H * 0.02f, gold);
    if (g_ss_ask_buy) {                                  /* the question */
        const NetShopItem *it = NULL; for (int k = 0; k < s->n; k++) if ((int)s->items[k].id == g_ss_ask_buy) it = &s->items[k];
        float bw = W * 0.5f, bh = H * 0.22f, x0 = (W - bw) * 0.5f, y0 = H * 0.36f;
        dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, 140));
        hs_slant(dl, ImVec2(x0, y0), ImVec2(x0 + bw, y0 + bh), H * 0.014f, IM_COL32(40, 30, 90, 250), IM_COL32(20, 14, 50, 250));
        hs_slant_edge(dl, ImVec2(x0, y0), ImVec2(x0 + bw, y0 + bh), H * 0.014f, gold, H * 0.003f);
        char base[96]; int pc = it ? skin_pack_colour(it->name, it->slot, base, sizeof base) : 0;
        char t[200];
        if (pc) snprintf(t, sizeof t, "Buy COLOUR %d of \"%s\" for %d SotoCoins?", pc, base, it->price);
        else snprintf(t, sizeof t, "Buy \"%s\" for %d SotoCoins?", it ? it->name : "?", it ? it->price : 0);
        char fit[200]; hs_fit(fit, sizeof fit, f, H * 0.032f, bw * 0.92f, t);
        hs_text(dl, f, H * 0.032f, ImVec2(x0 + (bw - hs_w(f, H * 0.032f, fit)) * 0.5f, y0 + bh * 0.2f), white, fit);
        if (pc) {                                        /* (said plainly: one outfit, not the pack) */
            snprintf(t, sizeof t, "It is a pack: you get ONLY colour %d (one outfit), not the whole pack.", pc);
            char ft[200]; hs_fit(ft, sizeof ft, f, H * 0.024f, bw * 0.94f, t);
            hs_text(dl, f, H * 0.024f, ImVec2(x0 + (bw - hs_w(f, H * 0.024f, ft)) * 0.5f, y0 + bh * 0.4f), IM_COL32(255, 175, 40, 255), ft);
        }
        snprintf(t, sizeof t, "You have %d. It is yours forever; put it on in the LOCKER.", s->balance);
        hs_text(dl, f, H * 0.023f, ImVec2(x0 + (bw - hs_w(f, H * 0.023f, t)) * 0.5f, y0 + bh * (pc ? 0.57f : 0.48f)), dim, t);
        float qx = x0 + bw * 0.3f; hs_button(dl, f, H * 0.026f, &qx, y0 + bh * 0.75f, "A", "Buy"); hs_button(dl, f, H * 0.026f, &qx, y0 + bh * 0.75f, "B", "No");
    }
}
