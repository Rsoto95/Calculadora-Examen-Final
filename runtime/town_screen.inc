/* town_screen.inc - (2026-12-22, owner: "que mas le podriamos meter al smash town para que sea mas interactivo y la gente
 * quiera volver") SMASH TOWN's own things, included by menu.cpp after coli_screen.inc. The lobby's part is
 * tools/net/town.py (TOWN / TOWN_STATE / BALL, net_town_* / net_ball_state); the room is hall_map.inc's room 2.
 *
 *   the FOUNTAIN  (A at the fountain) one coin a day: the fountain gives SotoCoins back; days in a row are a streak, shown
 *                 as a flame beside the name on the map (tw_flame_draw)
 *   the MISSIONS  (A at the board) the week's three, each with its bar; paid by the lobby by itself; X: the Palenque's fight
 *   SE BUSCA      (A at the poster) the ranking's #1 and the last tournament's champion: whoever beats one in a set at EL
 *                 PALENQUE takes what is on its head; under them, the ranked win streaks (the lobby's bounty.py). The
 *                 poster itself is drawn on the map (tw_poster_draw)
 *   the SHOP      (A at its door, the place "soon2") two tabs: CLOTHES for the map's figure (pieces only the shop gives,
 *                 kept for good, put on here or at the mirror) and PETS that follow their owner in every room (tw_pets_draw)
 *   the STATUES   the week's three with most ranked wins and the last champion, on the pedestals (tw_statues_draw)
 *   the BALL      in the square's court: walking into it kicks it; two goals, the day's score (tw_ball_draw)
 *
 * Words: Spanish when the game's language is Spanish, English otherwise (CT). Coins are always "SotoCoins". */

static NetTown g_tw; static int g_tw_known; static double g_tw_look_t = -100;
static int g_tw_row, g_tw_tab, g_tw_help, g_tw_msg_n = -1, g_tw_bal = -1;      /* g_tw_tab: the shop's (0 clothes, 1 pets) */
static int g_tw_ask = -1; static double g_tw_ask_t = -100;                    /* the shop: the row asked "A again to buy" */
static double g_tw_toss_t = -100; static int g_tw_toss_wait;                  /* the fountain: the coin in the air */
static double g_tw_kick_t = -100, g_tw_goal_t = -100; static int g_tw_goal_seq = -1;
static uint32_t g_tw_me;

static int tw_test(void) { static int t = -1; if (t < 0) { const char *e = getenv("SSBU_TOWN_TEST"); t = e && e[0] == '1'; } return t; }
static void tw_fake(NetTown *t) {                       /* TEST ONLY (SSBU_TOWN_TEST=1): a state to look at without a lobby */
    memset(t, 0, sizeof *t);
    t->fn_known = 1; t->fn_streak = 4; t->fn_left = 5 * 3600 + 120;
    t->mi_left = 3 * 86400 + 7200; t->nmis = 3; t->mb_coins = 500;
    static const char *const es[3] = {"Juega 15 partidas ranked", "Gana con 3 peleadores distintos", "Gana 3 ranked seguidas"};
    static const char *const en[3] = {"Play 15 ranked games", "Win with 3 different fighters", "Win 3 ranked games in a row"};
    static const int have[3] = {9, 3, 1}, need[3] = {15, 3, 3}, coins[3] = {300, 300, 200};
    for (int i = 0; i < 3; i++) { t->mis[i].have = have[i]; t->mis[i].need = need[i]; t->mis[i].coins = coins[i]; t->mis[i].paid = have[i] >= need[i]; snprintf(t->mis[i].es, sizeof t->mis[i].es, "%s", es[i]); snprintf(t->mis[i].en, sizeof t->mis[i].en, "%s", en[i]); }
    t->nwt = 2;
    t->wt[0].kind = 1; t->wt[0].coins = 1300; t->wt[0].defenses = 2; t->wt[0].av = 3; snprintf(t->wt[0].name, sizeof t->wt[0].name, "Suko");
    t->wt[1].kind = 2; t->wt[1].coins = 1000; t->wt[1].av = 7; t->wt[1].claimed = 1; snprintf(t->wt[1].name, sizeof t->wt[1].name, "Wolfen"); snprintf(t->wt[1].by, sizeof t->wt[1].by, "Chino");
    t->nsx = 4;
    static const char *const sn[4] = {"Suko", "Chino", "Polar", "Wolfen"};
    for (int i = 0; i < 4; i++) { t->sx[i].place = i + 1; t->sx[i].av = i * 4 + 1; snprintf(t->sx[i].name, sizeof t->sx[i].name, "%s", sn[i]); }
    static const char *const cn[5] = {"Traje dorado", "Traje neon", "Pelo dorado", "Gorra dorada", "Lentes dorados"};
    static const int ck[5] = {2, 2, 3, 4, 4}, ci[5] = {132, 133, 201, 87, 89}, cp[5] = {1200, 900, 800, 1000, 300};
    t->ncs = 5;
    for (int i = 0; i < 5; i++) { t->cs[i].kind = ck[i]; t->cs[i].index = ci[i]; t->cs[i].price = cp[i]; t->cs[i].owned = i == 1; snprintf(t->cs[i].name, sizeof t->cs[i].name, "%s", cn[i]); t->lock[ck[i] - 2][ci[i] >> 3] |= (uint8_t)(1 << (ci[i] & 7)); }
    t->own[0][133 >> 3] |= (uint8_t)(1 << (133 & 7));
    static const char *const pn[7] = {"Gato", "Gato negro", "Honguito rojo", "Honguito morado", "Monstruito", "Fantasmita", "Hongo Rey"};
    static const int pp[7] = {2000, 2500, 2500, 3000, 3500, 4000, 5000};
    t->npt = 7; t->my_pet = 3;
    for (int i = 0; i < 7; i++) { t->pt[i].id = i + 1; t->pt[i].price = pp[i]; t->pt[i].owned = i == 2; snprintf(t->pt[i].name, sizeof t->pt[i].name, "%s", pn[i]); }
}
static int tw_has_shop(void) { return g_tw_known && !g_tw.off && (g_tw.npt > 0 || g_tw.ncs > 0); }
static void tw_open(int panel, const char *why) {
    g_tw_open = panel; g_tw_row = 0; g_tw_help = 0; g_tw_ask = -1;
    net_town_op(NET_TW_LOOK, 0, 0); g_tw_look_t = ImGui::GetTime();
    printf("menu: town: panel %d opened (%s)\n", panel, why); fflush(stdout);
}
/* a piece of the mirror may be chosen: not one of the shop's, or bought */
static int tw_piece_ok(int kind, int index) {
    const int k = kind - HP_OUTFIT;
    if (!g_tw_known || g_tw.off || k < 0 || k > 2 || index < 0 || index > 255) return 1;
    return !(g_tw.lock[k][index >> 3] >> (index & 7) & 1) || (g_tw.own[k][index >> 3] >> (index & 7) & 1);
}
static int tw_pet_of(uint32_t ip) {
    if (!g_tw_known || !ip) return 0;
    if (ip == g_tw_me) return g_tw.my_pet;
    for (int i = 0; i < g_tw.npr; i++) if (g_tw.pr[i].ip == ip) return g_tw.pr[i].pet;
    return 0;
}
static int tw_streak_of(uint32_t ip) {                  /* days in a row at the fountain (0: under 3, nothing shown) */
    if (!g_tw_known || !ip) return 0;
    if (ip == g_tw_me) return g_tw.fn_streak >= 3 ? g_tw.fn_streak : 0;
    for (int i = 0; i < g_tw.nsk; i++) if (g_tw.sk[i].ip == ip) return g_tw.sk[i].days;
    return 0;
}
/* the ball now: where the lobby's run has taken it (the same sum as tools/net/town.py Ball.at), kept inside the court */
static int tw_ball_at(const NetBall *b, float *x, float *y) {
    const float K = 1.4f, f = (1.0f - expf(-K * b->age)) / K;
    *x = b->x + b->vx * f; *y = b->y + b->vy * f;
    const HmRoom &R = g_hmr[HM_TOWN];
    if (R.has_court) { if (*x < R.court[0] + 5) *x = (float)R.court[0] + 5; if (*x > R.court[2] - 5) *x = (float)R.court[2] - 5; if (*y < R.court[1] + 5) *y = (float)R.court[1] + 5; if (*y > R.court[3] - 5) *y = (float)R.court[3] - 5; }
    return 1;
}
/* every frame of the room's screen */
static void tw_frame(const NetHall *h) {
    double now = ImGui::GetTime();
    NetTown t;
    g_tw_known = net_town_state(&t);
    if (g_tw_known) g_tw = t;
    else if (tw_test()) { tw_fake(&g_tw); g_tw_known = 1; }
    g_tw_me = h->me; g_tw_bal = h->mm_known ? h->mm_balance : -1;
    const int in_town = g_hm_view == 1 && g_hm_room == HM_TOWN;
    const double every = g_tw_open ? 1.0 : in_town ? 3.0 : g_tw_known ? 30.0 : 10.0;
    if (now - g_tw_look_t >= every) { net_town_op(NET_TW_LOOK, 0, 0); g_tw_look_t = now; }
    if (g_tw_known && g_tw.msg[0] && g_tw.msg_n != g_tw_msg_n) {      /* the lobby's answer to this player's last op (Spanish) */
        if (g_tw_msg_n >= 0 || g_tw_open) hs_toast(g_tw.msg, IM_COL32(255, 210, 110, 255));
        g_tw_msg_n = g_tw.msg_n; g_tw_toss_wait = 0;
        printf("menu: town: the lobby says: %s\n", g_tw.msg); fflush(stdout);
    }
    if (g_tw_open && g_hm_view != 1) g_tw_open = 0;      /* (the list: no town there) */
    /* the first time in the town with these things on the server: what is here, once (Y on any panel shows it again) */
    if (in_town && g_tw_known && !g_tw.off && !g_tw_intro_seen && !g_tw_open && !g_cl_open && !g_hm_intro && !g_hm_av_open && g_hm_door_to < 0 && now >= g_hm_walk_in_until + 0.4) {
        g_tw_open = TW_P_INTRO; g_tw_help = 1; g_tw_intro_seen = 1; hm_config_save();
        printf("menu: town: the first-time card\n"); fflush(stdout);
    }
    /* a look with a piece of the shop that is not this player's (an older file, a piece sold back): the plain one */
    if (g_tw_known && !g_tw.off && (g_hm_code >> 31)) {
        uint32_t c = g_hm_code;
        if (!tw_piece_ok(HP_OUTFIT, (int)(c >> 7 & 255))) c &= ~(255u << 7);
        if (!tw_piece_ok(HP_HAIR, (int)(c >> 15 & 255))) c &= ~(255u << 15);
        if ((c >> 23 & 255) && !tw_piece_ok(HP_ACC, (int)(c >> 23 & 255) - 1)) c &= ~(255u << 23);
        if (c != g_hm_code) { g_hm_code = c; hm_config_save(); hm_send(h, 1); printf("menu: town: a piece of the shop that is not owned came off the look\n"); fflush(stdout); }
    }
    /* the ball: walking into it kicks it away from this player */
    NetBall b;
    if (in_town && g_hm_walking && !g_tw_open && now - g_tw_kick_t > 0.25 && net_ball_state(&b) && !b.goal) {
        float bx, by; tw_ball_at(&b, &bx, &by);
        float dx = bx - g_hm_x, dy = by - (g_hm_y - 3.0f), d = sqrtf(dx * dx + dy * dy);
        if (d < 13.0f) {
            static const float fx[4] = {1, 0, -1, 0}, fy[4] = {0, -1, 0, 1};
            if (d < 2.0f) { dx = fx[g_hm_dir & 3]; dy = fy[g_hm_dir & 3]; d = 1; }
            dx = dx / d * 0.6f + fx[g_hm_dir & 3] * 0.4f; dy = dy / d * 0.6f + fy[g_hm_dir & 3] * 0.4f;      /* (mostly away from the feet, a bit where it walks) */
            const int ix = (int)(dx * 1000), iy = (int)(dy * 1000);
            net_town_op(NET_TW_KICK, (uint32_t)(uint16_t)(int16_t)ix << 16 | (uint16_t)(int16_t)iy, 0);
            g_tw_kick_t = now;
        }
    }
}
static const char *tw_left(char *out, size_t n, int s) {      /* "3 d 4 h", "5 h 12 min", "8 min" */
    if (s >= 86400) snprintf(out, n, "%d d %d h", s / 86400, s % 86400 / 3600);
    else if (s >= 3600) snprintf(out, n, "%d h %d min", s / 3600, s % 3600 / 60);
    else snprintf(out, n, "%d min", s / 60 + 1);
    return out;
}
static void tw_flame(ImDrawList *dl, ImVec2 c, float r) {      /* a small flame, its foot at c */
    const float k = 0.9f + 0.1f * sinf((float)ImGui::GetTime() * 11.0f);
    dl->AddCircleFilled(ImVec2(c.x, c.y - r * 0.55f), r * 0.62f, IM_COL32(255, 120, 30, 255), 12);
    dl->AddTriangleFilled(ImVec2(c.x - r * 0.55f, c.y - r * 0.75f), ImVec2(c.x + r * 0.55f, c.y - r * 0.75f), ImVec2(c.x + r * 0.1f, c.y - r * 1.9f * k), IM_COL32(255, 120, 30, 255));
    dl->AddCircleFilled(ImVec2(c.x, c.y - r * 0.42f), r * 0.36f, IM_COL32(255, 220, 90, 255), 10);
    dl->AddTriangleFilled(ImVec2(c.x - r * 0.3f, c.y - r * 0.5f), ImVec2(c.x + r * 0.3f, c.y - r * 0.5f), ImVec2(c.x, c.y - r * 1.2f * k), IM_COL32(255, 220, 90, 255));
}
/* the streak's flame and its days, at the left of a player's name tag on the map (x: the tag's left edge, y: its middle) */
static void tw_flame_draw(ImDrawList *dl, ImFont *f, uint32_t ip, float x, float y, float ns) {
    const int days = tw_streak_of(ip);
    if (!days) return;
    char t[8]; snprintf(t, sizeof t, "%d", days);
    const float s = ns * 0.8f, w = hs_w(f, s, t) + ns * 1.25f;
    dl->AddRectFilled(ImVec2(x - w - ns * 0.25f, y - ns * 0.58f), ImVec2(x - ns * 0.25f, y + ns * 0.58f), IM_COL32(60, 20, 6, 215), ns * 0.5f);
    tw_flame(dl, ImVec2(x - w + ns * 0.3f, y + ns * 0.42f), ns * 0.5f);
    dl->AddText(f, s, ImVec2(x - w + ns * 0.78f, y - s * 0.52f), IM_COL32(255, 226, 150, 255), t);
}
/* the pets: each follows its owner a few steps behind, in every room (hall_pets.rgba: a row a pet, 12 cells of 32 x 32:
 * 3 frames looking right, up, left, down) */
static void tw_pets_draw(ImDrawList *dl, const HmEnt *ents, int nents, ImVec2 o, float z, double now, float dt, int room) {
    static struct { uint32_t ip; float x, y; int dir, room; double seen, moved; } pet[NET_HALL_MEMBERS]; static int npet;
    if (!g_tw_known) return;
    int pw = 0, ph = 0; const int tex = hall_art(ART_OURS, "hall_pets", &pw, &ph);
    if (!tex || pw < 12 * 32 || ph < 32) return;
    for (int i = 0; i < nents; i++) {
        const int kind = tw_pet_of(ents[i].ip);
        if (kind < 1 || kind * 32 > ph) continue;
        int at = -1; for (int j = 0; j < npet; j++) if (pet[j].ip == ents[i].ip) at = j;
        const float ox = ents[i].x, oy = ents[i].y + (ents[i].sit ? 12.0f : 0.0f);
        if (at < 0) { if (npet >= NET_HALL_MEMBERS) continue; at = npet++; pet[at].ip = ents[i].ip; pet[at].x = ox - 14; pet[at].y = oy + 2; pet[at].dir = 0; pet[at].room = room; pet[at].moved = -10; }
        float dx = ox - pet[at].x, dy = oy - pet[at].y, d = sqrtf(dx * dx + dy * dy);
        if (pet[at].room != room || d > 140.0f) { pet[at].x = ox - 14; pet[at].y = oy + 2; pet[at].room = room; d = 14; dx = 14; dy = -2; }
        if (d > 17.0f) {
            float step = (50.0f + (d - 17.0f) * 5.0f) * dt; if (step > d - 17.0f) step = d - 17.0f;
            pet[at].x += dx / d * step; pet[at].y += dy / d * step; pet[at].moved = now;
            pet[at].dir = fabsf(dx) >= fabsf(dy) ? (dx > 0 ? 0 : 2) : (dy > 0 ? 3 : 1);
        }
        pet[at].seen = now;
        static const int cyc[4] = {0, 1, 2, 1};
        const int moving = now - pet[at].moved < 0.15, fr = moving ? cyc[(int)(now * 8) % 4] : kind <= 2 ? cyc[(int)(now * 2.5) % 4] : 1;      /* (the cats' tails wag standing too) */
        const float k = 0.72f * z, X = o.x + pet[at].x * z, Y = o.y + pet[at].y * z;
        const float u = (float)((pet[at].dir * 3 + fr) * 32), v = (float)((kind - 1) * 32);
        dl->AddCircleFilled(ImVec2(X, Y - z * 0.6f), 4.2f * k, IM_COL32(0, 0, 0, 55), 10);
        dl->AddImage((ImTextureID)(intptr_t)tex, ImVec2(X - 16 * k, Y - 31 * k), ImVec2(X + 16 * k, Y + k), ImVec2(u / pw, v / ph), ImVec2((u + 32) / pw, (v + 32) / ph));
    }
    for (int j = 0; j < npet; ) if (now - pet[j].seen > 1.5) pet[j] = pet[--npet]; else j++;
}
/* the champions' statues on their pedestals: the figure in stone, its name under it */
static void tw_statues_draw(ImDrawList *dl, ImFont *f, ImVec2 o, float z, float H, int ctex, int cw, int ch) {
    const HmRoom &R = g_hmr[HM_TOWN];
    if (!g_tw_known) return;
    for (int i = 0; i < g_tw.nsx; i++) {
        const int n = g_tw.sx[i].place;
        if (n < 1 || n > 4 || !R.statue[n][0]) continue;
        const ImVec2 feet(o.x + R.statue[n][0] * z, o.y + R.statue[n][1] * z);
        int av = g_tw.sx[i].av & 31; if (g_hmr[0].chars > 0) av %= g_hmr[0].chars;
        const ImU32 stone = n == 4 || n == 1 ? IM_COL32(255, 226, 150, 255) : n == 2 ? IM_COL32(214, 220, 236, 255) : IM_COL32(226, 170, 130, 255);
        hm_sprite(dl, ctex, cw, ch, av, 3, 0, 0, feet, z, 32, stone, g_tw.sx[i].code);
        float s = 3.0f * z; if (s < H * 0.014f) s = H * 0.014f;
        char nm[40], t[64]; hs_fit(nm, sizeof nm, f, s, 52 * z, g_tw.sx[i].name);
        if (n == 4) snprintf(t, sizeof t, "%s", nm); else snprintf(t, sizeof t, "%d. %s", n, nm);
        hs_pill(dl, f, s, feet.x, feet.y + (n == 4 ? 15 : n == 1 ? 13 : 11) * z + s * 0.4f, t, IM_COL32(30, 24, 46, 215), n == 4 ? IM_COL32(255, 220, 140, 255) : IM_COL32(235, 238, 248, 255), 1);
        if (n == 4) hs_pill(dl, f, s * 0.8f, feet.x, feet.y - 36 * z, CT("CAMPEON", "CHAMPION"), IM_COL32(120, 80, 10, 230), IM_COL32(255, 240, 190, 255), 1);
    }
}
/* the ball, the score over the court, GOL when one is scored */
static void tw_ball_draw(ImDrawList *dl, ImFont *f, ImFont *F, ImVec2 o, float z, float H, double now) {
    const HmRoom &R = g_hmr[HM_TOWN];
    NetBall b;
    if (!R.has_court || !net_ball_state(&b)) return;
    float x, y; tw_ball_at(&b, &x, &y);
    const float sp = sqrtf(b.vx * b.vx + b.vy * b.vy) * expf(-1.4f * b.age);
    const ImVec2 c(o.x + x * z, o.y + y * z); const float r = 3.6f * z;
    if (sp > 60.0f && !rooms_light()) {                 /* (its trail) */
        const float tx = -b.vx / (sqrtf(b.vx * b.vx + b.vy * b.vy) + 0.01f), ty = -b.vy / (sqrtf(b.vx * b.vx + b.vy * b.vy) + 0.01f);
        for (int k = 1; k <= 3; k++) dl->AddCircleFilled(ImVec2(c.x + tx * r * 0.9f * k, c.y + ty * r * 0.9f * k), r * (1.0f - 0.2f * k), IM_COL32(255, 255, 255, 70 - 18 * k), 10);
    }
    dl->AddCircleFilled(ImVec2(c.x + z * 0.6f, c.y + r * 0.75f), r * 0.95f, IM_COL32(0, 0, 0, 70), 12);
    dl->AddCircleFilled(c, r, IM_COL32(250, 250, 252, 255), 14);
    dl->AddCircle(c, r, IM_COL32(30, 30, 40, 255), 14, z * 0.5f);
    const float spin = (x + y) * 0.22f;                 /* (its patches turn as it rolls) */
    for (int k = 0; k < 3; k++) dl->AddCircleFilled(ImVec2(c.x + cosf(spin + k * 2.094f) * r * 0.5f, c.y + sinf(spin + k * 2.094f) * r * 0.5f), r * 0.26f, IM_COL32(30, 30, 40, 255), 6);
    char t[48]; snprintf(t, sizeof t, "%d  -  %d", b.score[0], b.score[1]);
    float s = 4.0f * z; if (s < H * 0.02f) s = H * 0.02f;
    const float mx = o.x + (R.court[0] + R.court[2]) * 0.5f * z, my = o.y + (R.court[1] - 13) * z;
    hs_pill(dl, F, s, mx, my, t, IM_COL32(16, 40, 30, 225), IM_COL32(245, 245, 250, 255), 1);
    if (b.seq != g_tw_goal_seq) { if (b.goal && g_tw_goal_seq >= 0) g_tw_goal_t = now; g_tw_goal_seq = b.seq; }
    if (b.goal && now - g_tw_goal_t < 2.2) {
        const float gs = s * (1.9f + 0.25f * hs_pulse(9));
        char g[80]; if (b.last[0]) snprintf(g, sizeof g, CT("GOOOL de %s!", "GOAL by %s!"), b.last); else snprintf(g, sizeof g, "%s", CT("GOOOL!", "GOAL!"));
        hs_text_outline(dl, F, gs, ImVec2(mx - hs_w(F, gs, g) * 0.5f, o.y + (R.court[1] + R.court[3]) * 0.5f * z - gs * 0.6f), IM_COL32(255, 226, 90, 255), IM_COL32(20, 20, 30, 255), g);
    }
}
/* THE WANTED POSTER on the map (its foot at `foot`): the kings (the #1 and the champion: taken at the Palenque) and, under
 * them, the players in the room with the longest ranked win streaks (taken in ranked). Nothing when nobody is wanted. */
static void tw_poster_draw(ImDrawList *dl, ImFont *f, ImFont *F, const NetHall &h, ImVec2 foot, float H) {
    int top3[3] = {-1, -1, -1};
    for (int i = 0; i < h.nmembers; i++) {
        if (!h.members[i].wanted) continue;
        int k = i;
        for (int j = 0; j < 3; j++) if (top3[j] < 0 || h.members[k].wanted > h.members[top3[j]].wanted) { int sw = top3[j]; top3[j] = k; k = sw; if (k < 0) break; }
    }
    const int nk = g_tw_known ? g_tw.nwt : 0, ns = top3[2] >= 0 ? 3 : top3[1] >= 0 ? 2 : top3[0] >= 0 ? 1 : 0;
    if (!nk && !ns) return;
    const float ts = H * 0.017f, pw = H * 0.27f, ph = ts * (2.5f + 1.25f * (nk + ns) + (nk ? 1.0f : 0) + (ns ? 1.0f : 0));
    ImVec2 a(foot.x - pw * 0.5f, foot.y - ph - ts * 0.9f), b(foot.x + pw * 0.5f, foot.y - ts * 0.9f);
    const ImU32 wood = IM_COL32(120, 78, 40, 255), ink = IM_COL32(60, 30, 14, 255), red = IM_COL32(150, 20, 20, 255);
    dl->AddLine(ImVec2(foot.x, b.y), ImVec2(foot.x, foot.y), wood, ts * 0.35f);      /* its post */
    dl->AddRectFilled(ImVec2(a.x + ts * 0.25f, a.y + ts * 0.3f), ImVec2(b.x + ts * 0.25f, b.y + ts * 0.3f), IM_COL32(0, 0, 0, 90));
    dl->AddRectFilled(a, b, IM_COL32(232, 208, 160, 250));                            /* old paper */
    dl->AddRect(a, b, ink, 0, 0, ts * 0.14f);
    const char *t1 = CT("SE BUSCA", "WANTED");
    hs_text(dl, F, ts * 1.5f, ImVec2((a.x + b.x - hs_w(F, ts * 1.5f, t1)) * 0.5f, a.y + ts * 0.25f), red, t1);
    float y = a.y + ts * 2.0f; const float s2 = ts * 0.66f;
    auto row = [&](const char *left, const char *right, int gone) {
        char nm_[64]; hs_fit(nm_, sizeof nm_, f, ts, pw - hs_w(f, ts, right) - ts * 1.6f, left);
        dl->AddText(f, ts, ImVec2(a.x + ts * 0.5f, y), gone ? IM_COL32(130, 110, 90, 255) : ink, nm_);
        dl->AddText(f, ts, ImVec2(b.x - ts * 0.5f - hs_w(f, ts, right), y), gone ? IM_COL32(130, 110, 90, 255) : red, right);
        if (gone) dl->AddLine(ImVec2(a.x + ts * 0.4f, y + ts * 0.55f), ImVec2(b.x - ts * 0.4f, y + ts * 0.55f), IM_COL32(130, 110, 90, 255), ts * 0.1f);
        y += ts * 1.25f;
    };
    auto note = [&](const char *t) {
        char c2[96]; hs_fit(c2, sizeof c2, f, s2, pw - ts * 0.6f, t);
        dl->AddText(f, s2, ImVec2((a.x + b.x - hs_w(f, s2, c2)) * 0.5f, y + ts * 0.05f), ink, c2); y += ts * 1.0f;
    };
    for (int i = 0; i < nk; i++) {
        char l[80], r[24];
        snprintf(l, sizeof l, "%s %s", g_tw.wt[i].kind == 1 ? "#1" : CT("CAMPEON", "CHAMP"), g_tw.wt[i].name);
        snprintf(r, sizeof r, "%d", g_tw.wt[i].coins);
        row(l, r, g_tw.wt[i].claimed);
    }
    if (nk) note(CT("Ganales un set en EL PALENQUE", "Beat them in a set at EL PALENQUE"));
    for (int i = 0; i < ns; i++) {
        const NetHallMember *m = &h.members[top3[i]];
        char r[40]; snprintf(r, sizeof r, "x%d   %d", m->wanted, hm_bounty(&h, m->wanted));
        row(m->name, r, 0);
    }
    if (ns) note(CT("Rachas: ganales una ranked", "Streaks: beat them in ranked"));
}

/* ---- the panels */
enum { TW_A_CLOSE = 1, TW_A_HELP, TW_A_TOSS, TW_A_BUY, TW_A_FIGHT };
static int tw_shop_rows(void) { return g_tw_tab ? g_tw.npt : g_tw.ncs; }
static void tw_wear_on(const NetHall *h, int kind, int index) {      /* put a bought piece on, here */
    if (!(g_hm_code >> 31)) { hs_toast(CT("Tu personaje es uno ya hecho. Ve al ESPEJO de la Smash House y elige \"My own (pieces)\" para ponerte ropa", "Your character is a ready-made one. Go to the MIRROR in the Smash House and choose \"My own (pieces)\" to wear clothes"), IM_COL32(255, 200, 90, 255)); return; }
    uint32_t c = g_hm_code;
    if (kind == 2) c = (c & ~(255u << 7)) | (uint32_t)(index & 255) << 7;
    else if (kind == 3) c = (c & ~(255u << 15)) | (uint32_t)(index & 255) << 15;
    else { const uint32_t cur = c >> 23 & 255; c = (c & ~(255u << 23)) | (cur == (uint32_t)(index + 1) ? 0u : (uint32_t)((index + 1) & 255) << 23); }      /* (an accessory: on / off) */
    g_hm_code = c; hm_config_save(); hm_send(h, 1);
    hs_toast(CT("Listo: ya la traes puesta", "Done: you are wearing it"), IM_COL32(120, 230, 150, 255));
    printf("menu: town: wearing piece %d of kind %d (look %08x)\n", index, kind, (unsigned)c); fflush(stdout);
}
static void tw_act(const NetHall *h, int a) {
    const double now = ImGui::GetTime();
    switch (a) {
    case TW_A_CLOSE: g_tw_open = 0; g_tw_help = 0; printf("menu: town: panel closed\n"); fflush(stdout); break;
    case TW_A_HELP: g_tw_help = !g_tw_help; break;
    case TW_A_TOSS:
        if (!g_tw.fn_known) { hs_toast(CT("La fuente necesita tu cuenta ranked", "The fountain needs your ranked account"), IM_COL32(255, 200, 90, 255)); break; }
        if (g_tw.fn_thrown) { hs_toast(CT("Ya tiraste tu moneda de hoy. Vuelve manana.", "You already threw today's coin. Come back tomorrow."), IM_COL32(200, 210, 240, 255)); break; }
        if (g_tw_toss_wait && now - g_tw_toss_t < 3.0) break;
        net_town_op(NET_TW_TOSS, 0, 0); g_tw_toss_t = now; g_tw_toss_wait = 1; g_tw_look_t = now - 0.5;
        break;
    case TW_A_BUY: {
        const int r = g_tw_row;
        if (r < 0 || r >= tw_shop_rows()) break;
        const int owned = g_tw_tab ? g_tw.pt[r].owned : g_tw.cs[r].owned, price = g_tw_tab ? g_tw.pt[r].price : g_tw.cs[r].price;
        if (owned) {
            if (g_tw_tab) { net_town_op(NET_TW_PET_SET, g_tw.my_pet == g_tw.pt[r].id ? 0u : (uint32_t)g_tw.pt[r].id, 0); g_tw_look_t = now - 0.6; }
            else tw_wear_on(h, g_tw.cs[r].kind, g_tw.cs[r].index);
            break;
        }
        if (g_tw_bal >= 0 && g_tw_bal < price) { hs_toast(CT("No te alcanzan las SotoCoins", "Not enough SotoCoins"), IM_COL32(255, 160, 120, 255)); break; }
        if (g_tw_ask != r || now - g_tw_ask_t > 5.0) { g_tw_ask = r; g_tw_ask_t = now; break; }      /* (asked once more: "A otra vez") */
        g_tw_ask = -1;
        if (g_tw_tab) net_town_op(NET_TW_PET, (uint32_t)g_tw.pt[r].id, 0); else net_town_op(NET_TW_WEAR, (uint32_t)g_tw.cs[r].kind, (uint32_t)g_tw.cs[r].index);
        g_tw_look_t = now - 0.6;
        break; }
    case TW_A_FIGHT: g_tw_open = 0; cl_open(0, "the board's panel"); break;
    }
}
static int tw_keys(const NetHall *h, uint64_t down) {   /* its keys while open (1 = taken) */
    if (!g_tw_open) return 0;
    if (g_tw_help) { if (down & (BIT(B_A) | BIT(B_B) | BIT(B_Y))) { g_tw_help = 0; if (g_tw_open == TW_P_INTRO) g_tw_open = 0; } return 1; }
    if (down & BIT(B_B)) { tw_act(h, TW_A_CLOSE); return 1; }
    if (down & BIT(B_Y)) { tw_act(h, TW_A_HELP); return 1; }
    switch (g_tw_open) {
    case TW_P_FOUNTAIN: if (down & BIT(B_A)) tw_act(h, TW_A_TOSS); break;
    case TW_P_MISSIONS: if (down & BIT(B_X)) tw_act(h, TW_A_FIGHT); break;
    case TW_P_SHOP: {
        const int n = tw_shop_rows();
        if (down & (BIT(B_LEFT) | BIT(B_RIGHT) | BIT(B_L) | BIT(B_R))) { g_tw_tab = !g_tw_tab; g_tw_row = 0; g_tw_ask = -1; }
        else if (n > 0 && (down & BIT(B_UP))) { g_tw_row = (g_tw_row + n - 1) % n; g_tw_ask = -1; }
        else if (n > 0 && (down & BIT(B_DOWN))) { g_tw_row = (g_tw_row + 1) % n; g_tw_ask = -1; }
        else if (down & BIT(B_A)) tw_act(h, TW_A_BUY);
        break; }
    default: break;
    }
    return 1;
}
static void tw_draw_help(ImDrawList *dl, ImFont *f, ImFont *F, float W, float H) {
    ImVec2 p0(W * 0.16f, H * 0.1f), p1(W * 0.84f, H * 0.9f);
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, 170));
    hs_slant(dl, p0, p1, H * 0.035f, IM_COL32(24, 52, 60, 252), IM_COL32(8, 18, 24, 252));
    hs_slant_edge(dl, p0, p1, H * 0.035f, IM_COL32(255, 191, 64, 255), H * 0.004f);
    hs_text_outline(dl, F, H * 0.045f, ImVec2(p0.x + W * 0.04f, p0.y + H * 0.03f), IM_COL32(245, 245, 250, 255), IM_COL32(0, 40, 50, 255), CT("SMASH TOWN: QUE HAY", "SMASH TOWN: WHAT IS HERE"));
    static const char *const es[] = {
        "Todo aqui usa SotoCoins del juego. No es dinero real.",
        "LA FUENTE: tira una moneda UNA VEZ AL DIA y la fuente te da SotoCoins.",
        "   Si vienes dias seguidos sube tu RACHA: cada dia da un poco mas.",
        "   Desde 3 dias seguidos sale una llamita junto a tu nombre.",
        "EL TABLERO: 3 MISIONES cada semana. Se cuentan solas con tus ranked",
        "   y se pagan solas al cumplirlas. Las 3 completas dan un premio extra.",
        "SE BUSCA: el #1 del ranking y el campeon del ultimo torneo tienen recompensa.",
        "   Para cobrarla: retalo en EL PALENQUE y ganale el set.",
        "   Si no acepta el reto, su recompensa sube. Si gana, cuenta una defensa.",
        "   Abajo salen las RACHAS de ranked: a esos se les gana en una ranked.",
        "LA TIENDA: ROPA para tu personaje del mapa y MASCOTAS que te siguen.",
        "   Lo que compras es tuyo para siempre. La ropa cambia cada semana.",
        "LA CANCHA: camina contra el balon para patearlo. Hay dos porterias.",
        "LAS ESTATUAS: los 3 con mas victorias de la semana pasada y el campeon.",
    };
    static const char *const en[] = {
        "Everything here uses the game's SotoCoins. It is not real money.",
        "THE FOUNTAIN: throw a coin ONCE A DAY and the fountain gives you SotoCoins.",
        "   Come on days in a row and your STREAK grows: each day gives a bit more.",
        "   From 3 days in a row a small flame shows beside your name.",
        "THE BOARD: 3 MISSIONS every week. They count by themselves from your ranked",
        "   games and pay by themselves. All 3 done: an extra prize.",
        "WANTED: the ranking's #1 and the last tournament's champion carry a reward.",
        "   To take it: challenge them at EL PALENQUE and win the set.",
        "   If they refuse, their reward grows. If they win, it counts as a defense.",
        "   Under them, the ranked STREAKS: those are beaten in a ranked game.",
        "THE SHOP: CLOTHES for your map character and PETS that follow you.",
        "   What you buy is yours for good. The clothes change every week.",
        "THE COURT: walk into the ball to kick it. There are two goals.",
        "THE STATUES: last week's 3 with most wins, and the champion.",
    };
    float y = p0.y + H * 0.11f, s = H * 0.0235f;
    for (int i = 0; i < 14; i++) { hs_text(dl, f, s, ImVec2(p0.x + W * 0.04f, y), i == 0 ? IM_COL32(255, 220, 140, 255) : IM_COL32(235, 238, 248, 255), cl_es() ? es[i] : en[i]); y += s * 1.52f; }
    float bx = p0.x + W * 0.04f; hs_button(dl, f, H * 0.026f, &bx, p1.y - H * 0.045f, "A", CT("Entendido", "Got it"));
}
static void tw_bar(ImDrawList *dl, ImVec2 a, ImVec2 b, float part, ImU32 col) {
    const float r = (b.y - a.y) * 0.5f;
    dl->AddRectFilled(a, b, IM_COL32(10, 14, 24, 235), r);
    if (part > 1) part = 1;
    if (part > 0.02f) dl->AddRectFilled(a, ImVec2(a.x + (b.x - a.x) * part, b.y), col, r);
}
static void tw_draw(ImDrawList *dl, ImFont *f, ImFont *F, const NetHall &h, float W, float H, int ctex, int cw, int ch) {
    if (!g_tw_open) return;
    if (g_tw_help) { tw_draw_help(dl, f, F, W, H); return; }
    if (g_tw_open == TW_P_INTRO) { g_tw_open = 0; return; }
    const ImU32 white = IM_COL32(245, 245, 250, 255), dim = IM_COL32(200, 205, 230, 255), gold = IM_COL32(255, 196, 60, 255), green = IM_COL32(120, 230, 150, 255);
    const double now = ImGui::GetTime();
    ImVec2 p0(W * 0.14f, H * 0.11f), p1(W * 0.86f, H * 0.89f);
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, 160));
    hs_slant(dl, p0, p1, H * 0.035f, IM_COL32(24, 52, 60, 252), IM_COL32(8, 18, 24, 252));
    hs_slant_edge(dl, p0, p1, H * 0.035f, gold, H * 0.004f);
    const char *title = g_tw_open == TW_P_FOUNTAIN ? CT("LA FUENTE DE LA SUERTE", "THE LUCKY FOUNTAIN") : g_tw_open == TW_P_MISSIONS ? CT("MISIONES DE LA SEMANA", "THIS WEEK'S MISSIONS")
                      : g_tw_open == TW_P_WANTED ? CT("SE BUSCA", "WANTED") : CT("LA TIENDA", "THE SHOP");
    hs_text_outline(dl, F, H * 0.05f, ImVec2(p0.x + W * 0.035f, p0.y + H * 0.025f), white, IM_COL32(0, 40, 50, 255), title);
    char t[240];
    if (g_tw_bal >= 0) { snprintf(t, sizeof t, CT("Tienes %d SotoCoins", "You have %d SotoCoins"), g_tw_bal); dl->AddText(f, H * 0.022f, ImVec2(p1.x - hs_w(f, H * 0.022f, t) - W * 0.04f, p0.y + H * 0.045f), dim, t); }
    const float x0 = p0.x + W * 0.04f, x1 = p1.x - W * 0.04f, top = p0.y + H * 0.115f, by = p1.y - H * 0.045f, bs = H * 0.025f;
    float bx = x0;
    const ImVec2 mp = ImGui::GetIO().MousePos; const int click = ImGui::IsMouseClicked(0);
    if (!g_tw_known || g_tw.off) {
        hs_text(dl, f, H * 0.03f, ImVec2(x0, top + H * 0.05f), white, !g_tw_known ? CT("Preguntando al servidor...", "Asking the server...") : CT("Este servidor todavia no tiene esto.", "This server does not have this yet."));
        hs_button(dl, f, bs, &bx, by, "B", CT("Cerrar", "Close"));
        return;
    }
    switch (g_tw_open) {
    case TW_P_FOUNTAIN: {
        const float cx = (x0 + x1) * 0.5f; float y = top;
        hs_text(dl, f, H * 0.028f, ImVec2(x0, y), dim, CT("Tira una moneda una vez al dia: la fuente te regresa SotoCoins.", "Throw a coin once a day: the fountain gives you SotoCoins back.")); y += H * 0.04f;
        hs_text(dl, f, H * 0.024f, ImVec2(x0, y), dim, CT("Ven dias seguidos y cada dia da un poco mas (tu racha).", "Come on days in a row and each day gives a bit more (your streak).")); y += H * 0.07f;
        /* the fountain, the coin */
        const float fy = y + H * 0.2f, fr = H * 0.1f;
        dl->AddEllipseFilled(ImVec2(cx, fy), ImVec2(fr * 1.5f, fr * 0.6f), IM_COL32(120, 112, 104, 255), 0, 40);
        dl->AddEllipseFilled(ImVec2(cx, fy - fr * 0.06f), ImVec2(fr * 1.32f, fr * 0.48f), IM_COL32(70, 160, 220, 255), 0, 40);
        dl->AddRectFilled(ImVec2(cx - fr * 0.1f, fy - fr * 0.9f), ImVec2(cx + fr * 0.1f, fy - fr * 0.05f), IM_COL32(150, 140, 130, 255));
        for (int k = 0; k < 5 && !rooms_light(); k++) { const float a = (float)now * 2.2f + k * 1.257f, rr = fr * (0.25f + 0.5f * fmodf((float)now * 0.5f + k * 0.2f, 1.0f)); dl->AddCircleFilled(ImVec2(cx + cosf(a) * rr, fy - fr * 0.9f + rr * 0.9f - fr * 0.1f), fr * 0.035f, IM_COL32(200, 235, 255, 200), 8); }
        dl->AddCircleFilled(ImVec2(cx, fy - fr * 0.95f), fr * 0.16f, IM_COL32(190, 230, 255, 240), 14);
        const double tt = now - g_tw_toss_t;
        if (tt >= 0 && tt < 0.9) {                      /* (the coin flying in) */
            const float k = (float)(tt / 0.9), px = cx - fr * 2.2f * (1 - k), py = fy - fr * 0.2f - fr * 1.6f * sinf(k * 3.1416f);
            dl->AddEllipseFilled(ImVec2(px, py), ImVec2(fr * 0.14f * fabsf(cosf(k * 18.0f)) + fr * 0.02f, fr * 0.14f), gold, 0, 14);
        }
        else if (tt >= 0.9 && tt < 1.5 && !rooms_light()) for (int k = 0; k < 8; k++) { const float a = k * 0.785f, rr = fr * (float)(tt - 0.9) * 1.6f; dl->AddCircleFilled(ImVec2(cx + cosf(a) * rr, fy - fr * 0.1f - fabsf(sinf(a)) * rr * 0.7f), fr * 0.04f, IM_COL32(220, 240, 255, 220), 8); }
        y = fy + fr * 0.9f;
        /* the streak */
        snprintf(t, sizeof t, CT("RACHA: %d dia%s", "STREAK: %d day%s"), g_tw.fn_streak, g_tw.fn_streak == 1 ? "" : "s");
        const float ss = H * 0.04f, sw = hs_w(F, ss, t);
        if (g_tw.fn_streak > 0) tw_flame(dl, ImVec2(cx - sw * 0.5f - ss * 0.7f, y + ss * 0.95f), ss * 0.55f);
        hs_text(dl, F, ss, ImVec2(cx - sw * 0.5f, y), g_tw.fn_streak > 0 ? IM_COL32(255, 200, 110, 255) : dim, t); y += ss * 1.5f;
        if (!g_tw.fn_known) snprintf(t, sizeof t, "%s", CT("La fuente necesita tu cuenta ranked (juega una ranked primero).", "The fountain needs your ranked account (play a ranked game first)."));
        else if (g_tw.fn_thrown) { char l[32]; snprintf(t, sizeof t, CT("Hoy la fuente te dio %d SotoCoins. Vuelve en %s.", "Today the fountain gave you %d SotoCoins. Come back in %s."), g_tw.fn_prize, tw_left(l, sizeof l, g_tw.fn_left)); }
        else snprintf(t, sizeof t, "%s", CT("Todavia no tiras tu moneda de hoy.", "You have not thrown today's coin yet."));
        hs_text(dl, f, H * 0.03f, ImVec2(cx - hs_w(f, H * 0.03f, t) * 0.5f, y), g_tw.fn_thrown ? green : white, t);
        if (g_tw.fn_known && !g_tw.fn_thrown) {
            ImVec2 a(cx - W * 0.13f, y + H * 0.06f), b(cx + W * 0.13f, y + H * 0.125f);
            if (cl_btn(dl, F, a, b, CT("A   TIRAR LA MONEDA", "A   THROW THE COIN"), IM_COL32(40, 130, 190, 255), 1)) tw_act(&h, TW_A_TOSS);
        }
        if (g_tw.fn_known && !g_tw.fn_thrown) hs_button(dl, f, bs, &bx, by, "A", CT("Tirar la moneda", "Throw the coin"));
        break; }
    case TW_P_MISSIONS: {
        float y = top; char l[32];
        snprintf(t, sizeof t, CT("Se cuentan solas con tus partidas ranked y se pagan solas. Cambian en %s.", "They count by themselves from your ranked games and pay by themselves. New ones in %s."), tw_left(l, sizeof l, g_tw.mi_left));
        hs_text(dl, f, H * 0.025f, ImVec2(x0, y), dim, t); y += H * 0.055f;
        if (!g_tw.nmis) hs_text(dl, f, H * 0.03f, ImVec2(x0, y + H * 0.03f), white, CT("Las misiones necesitan tu cuenta ranked (juega una ranked primero).", "The missions need your ranked account (play a ranked game first)."));
        const float rh = H * 0.115f;
        for (int i = 0; i < g_tw.nmis; i++) {
            ImVec2 a(x0, y + rh * i), b(x1, y + rh * i + rh * 0.88f);
            const int done = g_tw.mis[i].have >= g_tw.mis[i].need;
            dl->AddRectFilled(a, b, done ? IM_COL32(24, 70, 50, 240) : IM_COL32(20, 34, 48, 240), rh * 0.16f);
            float s = H * 0.03f;
            dl->AddText(f, s, ImVec2(a.x + rh * 0.25f, a.y + rh * 0.12f), white, cl_es() ? g_tw.mis[i].es : g_tw.mis[i].en);
            snprintf(t, sizeof t, "+%d SotoCoins", g_tw.mis[i].coins);
            dl->AddText(f, s, ImVec2(b.x - hs_w(f, s, t) - rh * 0.25f, a.y + rh * 0.12f), g_tw.mis[i].paid ? green : IM_COL32(255, 220, 140, 255), t);
            ImVec2 ba(a.x + rh * 0.25f, a.y + rh * 0.56f), bb(b.x - rh * 1.6f, a.y + rh * 0.72f);
            tw_bar(dl, ba, bb, g_tw.mis[i].need > 0 ? (float)g_tw.mis[i].have / g_tw.mis[i].need : 0, done ? IM_COL32(80, 220, 130, 255) : IM_COL32(60, 150, 230, 255));
            if (g_tw.mis[i].paid) snprintf(t, sizeof t, "%s", CT("PAGADA", "PAID")); else snprintf(t, sizeof t, "%d / %d", g_tw.mis[i].have, g_tw.mis[i].need);
            dl->AddText(f, s * 0.85f, ImVec2(b.x - hs_w(f, s * 0.85f, t) - rh * 0.25f, a.y + rh * 0.5f), g_tw.mis[i].paid ? green : dim, t);
        }
        y += rh * g_tw.nmis + H * 0.02f;
        if (g_tw.nmis) {
            snprintf(t, sizeof t, g_tw.mb_paid ? CT("Las 3 completas: +%d SotoCoins  (PAGADO)", "All 3 done: +%d SotoCoins  (PAID)") : CT("Completa las 3 y ganas +%d SotoCoins mas", "Finish all 3 for +%d SotoCoins more"), g_tw.mb_coins);
            hs_text(dl, F, H * 0.03f, ImVec2(x0, y), g_tw.mb_paid ? green : gold, t);
        }
        if (cl_fight_on()) hs_button(dl, f, bs, &bx, by, "X", CT("La pelea del Palenque", "The Palenque's fight"));
        break; }
    case TW_P_WANTED: {
        float y = top;
        hs_text(dl, f, H * 0.025f, ImVec2(x0, y), dim, CT("Reta a uno de ellos en EL PALENQUE y ganale el set: la recompensa es tuya.", "Challenge one of them at EL PALENQUE and win the set: the reward is yours.")); y += H * 0.034f;
        hs_text(dl, f, H * 0.022f, ImVec2(x0, y), dim, CT("Si no acepta el reto, su recompensa sube. Si te gana, se queda con lo apostado.", "If they refuse, their reward grows. If they beat you, they keep what was bet.")); y += H * 0.05f;
        const float cwid = (x1 - x0 - W * 0.02f) * 0.5f, chh = H * 0.27f;
        if (!g_tw.nwt) hs_text(dl, f, H * 0.03f, ImVec2(x0, y + H * 0.04f), white, CT("Hoy no hay nadie en el cartel.", "Nobody is on the poster today."));
        for (int i = 0; i < g_tw.nwt && i < 2; i++) {
            ImVec2 a(x0 + (cwid + W * 0.02f) * i, y), b(a.x + cwid, y + chh);
            dl->AddRectFilled(a, b, IM_COL32(232, 208, 160, 250), H * 0.008f);
            dl->AddRect(a, b, IM_COL32(60, 30, 14, 255), H * 0.008f, 0, H * 0.003f);
            const ImU32 ink = IM_COL32(60, 30, 14, 255), red = IM_COL32(150, 20, 20, 255);
            const char *k = g_tw.wt[i].kind == 1 ? CT("#1 DEL RANKING", "RANKING'S #1") : CT("CAMPEON DEL TORNEO", "TOURNAMENT CHAMPION");
            dl->AddText(F, H * 0.026f, ImVec2(a.x + H * 0.02f, a.y + H * 0.015f), red, k);
            const float pz = H * 0.0042f;                /* the portrait */
            ImVec2 pa(a.x + H * 0.02f, a.y + H * 0.055f), pb(pa.x + 22 * pz, pa.y + 36 * pz);
            dl->AddRectFilled(pa, pb, IM_COL32(206, 180, 130, 255)); dl->AddRect(pa, pb, ink);
            int av = g_tw.wt[i].av & 31; if (g_hmr[0].chars > 0) av %= g_hmr[0].chars;
            hm_sprite(dl, ctex, cw, ch, av, 3, 0, 0, ImVec2((pa.x + pb.x) * 0.5f, pb.y - 2 * pz), pz, 32, g_tw.wt[i].claimed ? IM_COL32(150, 150, 150, 255) : IM_COL32(255, 255, 255, 255), g_tw.wt[i].code);
            const float tx = pb.x + H * 0.02f;
            char nm[48]; hs_fit(nm, sizeof nm, F, H * 0.036f, b.x - tx - H * 0.015f, g_tw.wt[i].name);
            dl->AddText(F, H * 0.036f, ImVec2(tx, pa.y), ink, nm);
            snprintf(t, sizeof t, "%d SotoCoins", g_tw.wt[i].coins);
            dl->AddText(F, H * 0.034f, ImVec2(tx, pa.y + H * 0.048f), red, t);
            snprintf(t, sizeof t, CT("Defensas: %d", "Defenses: %d"), g_tw.wt[i].defenses);
            dl->AddText(f, H * 0.022f, ImVec2(tx, pa.y + H * 0.094f), ink, t);
            if (g_tw.wt[i].claimed) { char by_[40]; hs_fit(by_, sizeof by_, f, H * 0.022f, b.x - tx - H * 0.11f, g_tw.wt[i].by); snprintf(t, sizeof t, CT("COBRADA por %s", "TAKEN by %s"), by_); }
            else if (g_tw.wt[i].ip == g_tw_me && g_tw_me) snprintf(t, sizeof t, "%s", CT("Eres tu: defiendela", "It is you: defend it"));
            else if (g_tw.wt[i].ip) snprintf(t, sizeof t, "%s", CT("Esta en el cuarto ahora", "In the room now"));
            else snprintf(t, sizeof t, "%s", CT("No esta conectado", "Not online"));
            dl->AddText(f, H * 0.022f, ImVec2(tx, pa.y + H * 0.124f), g_tw.wt[i].claimed ? IM_COL32(110, 90, 70, 255) : g_tw.wt[i].ip ? IM_COL32(20, 110, 50, 255) : IM_COL32(110, 90, 70, 255), t);
        }
        y += chh + H * 0.03f;
        hs_text(dl, F, H * 0.026f, ImVec2(x0, y), gold, CT("RACHAS DE RANKED (se les gana en una ranked):", "RANKED STREAKS (beaten in a ranked game):")); y += H * 0.04f;
        int shown = 0;
        for (int pass = 9; pass >= 1 && shown < 4; pass--) for (int i = 0; i < h.nmembers && shown < 4; i++) {
            const NetHallMember *m = &h.members[i];
            if (!m->wanted || (pass == 9 ? m->wanted < 9 : m->wanted != pass)) continue;
            snprintf(t, sizeof t, CT("%s   x%d seguidas   %d SotoCoins", "%s   x%d in a row   %d SotoCoins"), m->name, m->wanted, hm_bounty(&h, m->wanted));
            dl->AddText(f, H * 0.025f, ImVec2(x0 + H * 0.02f, y), white, t); y += H * 0.034f; shown++;
        }
        if (!shown) dl->AddText(f, H * 0.024f, ImVec2(x0 + H * 0.02f, y), dim, CT("Nadie en el cuarto lleva una racha buscada ahora.", "Nobody in the room has a wanted streak now."));
        break; }
    case TW_P_SHOP: {
        float y = top;
        const float tw_ = (x1 - x0) * 0.24f;
        for (int k = 0; k < 2; k++) {
            ImVec2 a(x0 + (tw_ + H * 0.012f) * k, y), b(a.x + tw_, y + H * 0.05f);
            if (cl_btn(dl, F, a, b, k ? CT("MASCOTAS", "PETS") : CT("ROPA", "CLOTHES"), k == g_tw_tab ? IM_COL32(40, 130, 190, 255) : IM_COL32(30, 44, 60, 255), k == g_tw_tab) && k != g_tw_tab) { g_tw_tab = k; g_tw_row = 0; g_tw_ask = -1; }
        }
        dl->AddText(f, H * 0.021f, ImVec2(x0 + (tw_ + H * 0.012f) * 2 + H * 0.01f, y + H * 0.014f), dim, g_tw_tab ? CT("Te sigue por todos los cuartos y todos la ven", "It follows you in every room, and everyone sees it") : CT("Para tu personaje del mapa. Cambia cada semana", "For your map character. New ones every week"));
        y += H * 0.07f;
        const int n = tw_shop_rows();
        if (g_tw_row >= n) g_tw_row = n > 0 ? n - 1 : 0;
        const float listw = (x1 - x0) * 0.62f, rh = (by - H * 0.035f - y) / 8.0f;
        int first = g_tw_row >= 8 ? g_tw_row - 7 : 0;
        if (!n) hs_text(dl, f, H * 0.028f, ImVec2(x0, y + H * 0.03f), white, g_tw_tab ? CT("No hay mascotas todavia.", "No pets yet.") : CT("La tienda no tiene ropa esta semana.", "The shop has no clothes this week."));
        int pw = 0, ph = 0; const int ptex = hall_art(ART_OURS, "hall_pets", &pw, &ph);
        for (int r = first; r < n && r < first + 8; r++) {
            ImVec2 a(x0, y + rh * (r - first)), b(x0 + listw, y + rh * (r - first) + rh * 0.9f);
            const int on = r == g_tw_row, owned = g_tw_tab ? g_tw.pt[r].owned : g_tw.cs[r].owned, price = g_tw_tab ? g_tw.pt[r].price : g_tw.cs[r].price;
            const char *nm = g_tw_tab ? g_tw.pt[r].name : g_tw.cs[r].name;
            dl->AddRectFilled(a, b, on ? IM_COL32(40, 90, 120, 255) : IM_COL32(20, 34, 48, 235), rh * 0.2f);
            if (on) dl->AddRect(a, b, white, rh * 0.2f, 0, H * 0.003f);
            const float s = rh * 0.42f, ty = (a.y + b.y - s) * 0.5f;
            if (g_tw_tab && ptex && pw > 0 && ph >= g_tw.pt[r].id * 32) {
                const float u = (float)((3 * 3 + 1) * 32), v = (float)((g_tw.pt[r].id - 1) * 32), q = rh * 0.86f;
                dl->AddImage((ImTextureID)(intptr_t)ptex, ImVec2(a.x + rh * 0.1f, a.y + rh * 0.02f), ImVec2(a.x + rh * 0.1f + q, a.y + rh * 0.02f + q), ImVec2(u / pw, v / ph), ImVec2((u + 32) / pw, (v + 32) / ph));
            }
            else if (!g_tw_tab) dl->AddText(f, s * 0.8f, ImVec2(a.x + rh * 0.2f, ty + s * 0.1f), dim, g_tw.cs[r].kind == 2 ? CT("TRAJE", "OUTFIT") : g_tw.cs[r].kind == 3 ? CT("PELO", "HAIR") : CT("ACCESORIO", "EXTRA"));
            dl->AddText(f, s, ImVec2(a.x + (g_tw_tab ? rh * 1.15f : rh * 2.3f), ty), white, nm);
            if (owned) snprintf(t, sizeof t, "%s", g_tw_tab && g_tw.my_pet == g_tw.pt[r].id ? CT("CONTIGO", "WITH YOU") : CT("YA ES TUYA", "YOURS"));
            else snprintf(t, sizeof t, "%d SotoCoins", price);
            dl->AddText(f, s, ImVec2(b.x - hs_w(f, s, t) - s * 0.7f, ty), owned ? green : (g_tw_bal >= 0 && g_tw_bal < price) ? IM_COL32(230, 130, 110, 255) : IM_COL32(255, 220, 140, 255), t);
            if (click && mp.x >= a.x && mp.x <= b.x && mp.y >= a.y && mp.y <= b.y) { if (on) tw_act(&h, TW_A_BUY); else { g_tw_row = r; g_tw_ask = -1; } }
        }
        /* the preview: this player's figure with the piece on, or the pet walking */
        ImVec2 va(x0 + listw + W * 0.02f, y), vb(x1, by - H * 0.045f);
        dl->AddRectFilled(va, vb, IM_COL32(60, 130, 80, 255), H * 0.012f);
        dl->AddRect(va, vb, IM_COL32(10, 20, 14, 255), H * 0.012f, 0, H * 0.003f);
        const float vz = (vb.x - va.x) / 46.0f; const ImVec2 vf((va.x + vb.x) * 0.5f, va.y + (vb.y - va.y) * 0.62f);
        const int dirs[4] = {3, 0, 1, 2}, vd = dirs[(int)(now * 0.7) % 4];
        if (n > 0 && !g_tw_tab) {
            uint32_t c = (g_hm_code >> 31) ? g_hm_code : 0x80000000u;
            const int kd = g_tw.cs[g_tw_row].kind, ix = g_tw.cs[g_tw_row].index;
            if (kd == 2) c = (c & ~(255u << 7)) | (uint32_t)(ix & 255) << 7; else if (kd == 3) c = (c & ~(255u << 15)) | (uint32_t)(ix & 255) << 15; else c = (c & ~(255u << 23)) | (uint32_t)((ix + 1) & 255) << 23;
            dl->AddCircleFilled(ImVec2(vf.x, vf.y - vz), 6 * vz, IM_COL32(0, 0, 0, 60), 16);
            hm_sprite(dl, ctex, cw, ch, 0, vd, 1, (int)(now * 10) % 6, vf, vz, 32, IM_COL32(255, 255, 255, 255), c);
        }
        else if (n > 0 && ptex && pw > 0 && ph >= g_tw.pt[g_tw_row].id * 32) {
            static const int cyc[4] = {0, 1, 2, 1};
            const float u = (float)((vd * 3 + cyc[(int)(now * 8) % 4]) * 32), v = (float)((g_tw.pt[g_tw_row].id - 1) * 32), k = vz * 0.9f;
            dl->AddCircleFilled(ImVec2(vf.x, vf.y - vz), 6 * vz, IM_COL32(0, 0, 0, 60), 16);
            dl->AddImage((ImTextureID)(intptr_t)ptex, ImVec2(vf.x - 16 * k, vf.y - 31 * k), ImVec2(vf.x + 16 * k, vf.y + k), ImVec2(u / pw, v / ph), ImVec2((u + 32) / pw, (v + 32) / ph));
        }
        if (n > 0) {
            const int owned = g_tw_tab ? g_tw.pt[g_tw_row].owned : g_tw.cs[g_tw_row].owned;
            const char *what;
            if (!owned) what = g_tw_ask == g_tw_row && now - g_tw_ask_t <= 5.0 ? CT("A otra vez: COMPRAR", "A again: BUY") : CT("Comprar", "Buy");
            else if (g_tw_tab) what = g_tw.my_pet == g_tw.pt[g_tw_row].id ? CT("Dejarla en casa", "Leave it home") : CT("Sacarla a pasear", "Take it out");
            else what = g_tw.cs[g_tw_row].kind == 4 && (g_hm_code >> 31) && (int)(g_hm_code >> 23 & 255) - 1 == g_tw.cs[g_tw_row].index ? CT("Quitartela", "Take it off") : CT("Ponertela", "Put it on");
            if (g_tw_ask == g_tw_row && !owned && now - g_tw_ask_t <= 5.0) {      /* (asked once more, inside the preview's box) */
                const float qs = H * 0.024f; const char *q1 = CT("A otra vez para comprar", "A again to buy it");
                snprintf(t, sizeof t, "%d SotoCoins", g_tw_tab ? g_tw.pt[g_tw_row].price : g_tw.cs[g_tw_row].price);
                dl->AddRectFilled(ImVec2(va.x + H * 0.006f, vb.y - qs * 3.1f), ImVec2(vb.x - H * 0.006f, vb.y - H * 0.006f), IM_COL32(10, 20, 14, 215), H * 0.01f);
                hs_text(dl, F, qs, ImVec2((va.x + vb.x - hs_w(F, qs, q1)) * 0.5f, vb.y - qs * 2.8f), hs_alpha(gold, 0.6f + 0.4f * hs_pulse(6)), q1);
                hs_text(dl, F, qs, ImVec2((va.x + vb.x - hs_w(F, qs, t)) * 0.5f, vb.y - qs * 1.55f), white, t);
            }
            hs_button(dl, f, bs, &bx, by, "A", what);
        }
        hs_button(dl, f, bs, &bx, by, "L/R", g_tw_tab ? CT("Ropa", "Clothes") : CT("Mascotas", "Pets"));
        break; }
    }
    hs_button(dl, f, bs, &bx, by, "Y", CT("Que hay en Smash Town", "What is in Smash Town"));
    hs_button(dl, f, bs, &bx, by, "B", CT("Cerrar", "Close"));
}
