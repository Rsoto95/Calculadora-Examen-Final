/* daily.inc - (2026-12-14, owner: "vamos a hacer dailies osea que si la gente juega 5 partidas al dia le da 200 soto coins
 * hay que promocionar eso en el main menu ... y hay que poner animacion de cuando se las dan una bonita") THE DAILY,
 * included by menu.cpp after the main menu's banners (it draws with the same hs_* helpers and the game's font).
 *
 * The lobby counts the day's ranked games and pays (tools/net/shop.py daily_pay; the "dly" line of SHOP_STATE, asked every
 * minute: net_shop.inc net_daily_get). Here:
 *   - on the main menu only (no screen of ours open, no fight): a chip at the top right, under the banners' ribbon: the
 *     day's games as 5 pips, the coins, and once it is done the time to the next one;
 *   - when the day's coins were given: a celebration (a coin that flips in, rays, a burst of coins, the coins counted
 *     up), once per day (config\daily_seen.txt), on the main menu or over the Ranked Room / Tournament screens, never in
 *     a fight. It takes no input and lasts DL_FX_S seconds.
 * SSBU_DAILY=0: neither. (test) SSBU_DAILY_TEST=<games>: no lobby: that many games of 5 (5: paid, the celebration every
 * run), and pictures of the chip and of the celebration into SSBU_SHOT_DIR (menu_test_daily_*.bmp). */
#define DL_FX_S 5.4
static struct { int armed, on; double t0; int coins, balance; char day[12]; } g_dl_fx;
static char g_dl_seen[12]; static int g_dl_seen_loaded;

static const char *dl_seen_path(void) {
    static char path[MAX_PATH + 64];
    if (!path[0]) { char exe[MAX_PATH], tmp[MAX_PATH + 48]; GetModuleFileNameA(NULL, exe, MAX_PATH); char *sl = strrchr(exe, '\\'); if (sl) *sl = 0;
        snprintf(tmp, sizeof tmp, "%s\\..\\config\\daily_seen.txt", exe); if (!_fullpath(path, tmp, MAX_PATH)) snprintf(path, sizeof path, "%s", tmp); }
    return path;
}
static void dl_seen_load(void) {
    if (g_dl_seen_loaded) return;
    g_dl_seen_loaded = 1;
    FILE *f = fopen(dl_seen_path(), "r");
    if (f) { if (fscanf(f, "%11s", g_dl_seen) != 1) g_dl_seen[0] = 0; fclose(f); }
}
static void dl_seen_save(const char *day) {
    snprintf(g_dl_seen, sizeof g_dl_seen, "%s", day);
    FILE *f = fopen(dl_seen_path(), "w");
    if (f) { fprintf(f, "%s\n", day); fclose(f); }
}
static void test_shot(const char *what);                 /* menu.cpp (SSBU_MENU_TEST's pictures) */
static int dl_test(void) { static int n = -2; if (n == -2) { const char *e = getenv("SSBU_DAILY_TEST"); n = e && *e ? atoi(e) : -1; } return n; }
static int dl_get(NetDaily *d) {
    if (dl_test() < 0) return net_daily_get(d);
    memset(d, 0, sizeof *d);
    d->known = 1; snprintf(d->day, sizeof d->day, "test"); d->need = 5; d->coins = 200; d->games = dl_test() > 5 ? 5 : dl_test(); d->paid = d->games >= 5;
    d->left_s = 5 * 3600 + 12 * 60; d->balance = 1400;
    return 1;
}
static int dl_off(void) { static int off = -1; if (off < 0) { const char *e = getenv("SSBU_DAILY"); off = e && e[0] == '0'; } return off; }
static int dl_fight(void) { return rbg_score_slot() >= 0 || dm_fight_on() || net_tourney_in_match() || rbn_hs_waiting(); }
static int dl_chip_on(void) {                           /* the chip: the main menu alone, as the banners */
    if (g_open || g_hall_open || g_t_open || g_room_open || g_rs_open || hall_hud_on() || guide_on()) return 0;
    return match_start_on_main_menu() && !dl_fight();
}
static int daily_on(void) {                             /* something of the daily to draw this frame (keeps the overlay's frame on) */
    if (dl_off()) return 0;
    if (g_dl_fx.on) return 1;
    NetDaily d;
    if (!dl_get(&d)) return 0;
    return g_dl_fx.armed || dl_chip_on();
}
static void dl_coin(ImDrawList *dl, ImVec2 c, float rx, float ry, float a, ImFont *F, int letter) {      /* a coin seen at an angle (rx < ry: turned) */
    if (rx < ry * 0.06f) rx = ry * 0.06f;
    dl->AddEllipseFilled(c, ImVec2(rx * 1.09f, ry * 1.09f), hs_alpha(IM_COL32(120, 66, 4, 255), a));
    dl->AddEllipseFilled(c, ImVec2(rx, ry), hs_alpha(IM_COL32(248, 186, 44, 255), a));
    dl->AddEllipseFilled(ImVec2(c.x, c.y - ry * 0.05f), ImVec2(rx * 0.80f, ry * 0.80f), hs_alpha(IM_COL32(255, 222, 110, 255), a));
    dl->AddEllipse(c, ImVec2(rx * 0.80f, ry * 0.80f), hs_alpha(IM_COL32(176, 110, 10, 255), a), 0.0f, 0, ry * 0.045f);
    if (letter && rx > ry * 0.55f) {
        float s = ry * 1.15f, w = hs_w(F, s, "S") * (rx / ry);
        hs_text_outline(dl, F, s, ImVec2(c.x - w * 0.5f, c.y - s * 0.52f), hs_alpha(IM_COL32(255, 246, 200, 255), a), hs_alpha(IM_COL32(140, 80, 0, 255), a), "S");
    }
}
static void dl_left(int s, char *out, size_t n) {       /* "5 h 12 min" */
    if (s >= 3600) snprintf(out, n, "%d h %d min", s / 3600, s % 3600 / 60);
    else snprintf(out, n, "%d min", s > 60 ? (s + 59) / 60 : 1);
}
static void draw_daily(void) {
    if (dl_off()) return;
    NetDaily d; int known = dl_get(&d);
    double now = ImGui::GetTime();
    ImGuiIO &io = ImGui::GetIO();
    ImDrawList *dl = ImGui::GetForegroundDrawList();
    ImFont *f = g_font_game ? g_font_game : ImGui::GetFont(), *F = g_font_game_big ? g_font_game_big : f;
    const float W = io.DisplaySize.x, H = io.DisplaySize.y;
    const ImU32 white = IM_COL32(245, 245, 250, 255), dim = IM_COL32(175, 180, 205, 255), gold = IM_COL32(255, 204, 70, 255), green = IM_COL32(110, 232, 140, 255);
    char tx[160];
    /* ---- the day's coins were given: the celebration, once */
    if (known && d.paid && d.day[0] && !g_dl_fx.on && !g_dl_fx.armed) {
        dl_seen_load();
        if (strcmp(g_dl_seen, d.day)) { g_dl_fx.armed = 1; g_dl_fx.coins = d.coins; g_dl_fx.balance = d.balance; snprintf(g_dl_fx.day, sizeof g_dl_fx.day, "%s", d.day);
            printf("menu: daily: the coins of %s were given (%d): the celebration waits for a quiet screen\n", d.day, d.coins); fflush(stdout); }
    }
    if (g_dl_fx.armed && !g_dl_fx.on && !dl_fight() && !g_open && !guide_on() && !popup_on() && (match_start_on_main_menu() || g_hall_open || g_t_open)) {
        g_dl_fx.armed = 0; g_dl_fx.on = 1; g_dl_fx.t0 = now;
        if (known && d.balance > 0) g_dl_fx.balance = d.balance;
        if (dl_test() < 0) dl_seen_save(g_dl_fx.day); else snprintf(g_dl_seen, sizeof g_dl_seen, "%s", g_dl_fx.day);
        printf("menu: daily: celebration drawn (+%d SotoCoins, day %s)\n", g_dl_fx.coins, g_dl_fx.day); fflush(stdout);
    }
    if (g_dl_fx.on && (dl_fight() || now - g_dl_fx.t0 >= DL_FX_S)) g_dl_fx.on = 0;
    if (g_dl_fx.on) {
        float T = (float)(now - g_dl_fx.t0);
        if (dl_test() >= 0) { static int shots; if ((shots == 0 && T > 0.9f) || (shots == 1 && T > 1.7f) || (shots == 2 && T > 3.0f)) { static const char *nm[3] = {"daily_fx1", "daily_fx2", "daily_fx3"}; test_shot(nm[shots++]); } }
        float A = (T < 0.35f ? T / 0.35f : 1.0f) * (T > DL_FX_S - 0.6f ? (float)(DL_FX_S - T) / 0.6f : 1.0f);
        dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(4, 6, 20, (int)(200 * A)));
        ImVec2 c(W * 0.5f, H * 0.43f); const float R = H * 0.125f, PI_ = 3.14159265f;
        {   float grow = T < 0.8f ? T / 0.8f : 1.0f; grow = 1.0f - (1.0f - grow) * (1.0f - grow);      /* the rays */
            const int NR = 14; float L = H * 0.62f * grow, spin = T * 0.35f;
            for (int i = 0; i < NR; i++) {
                float a0 = spin + i * 2 * PI_ / NR, a1 = a0 + PI_ / NR * 0.85f;
                dl->AddTriangleFilled(c, ImVec2(c.x + cosf(a0) * L, c.y + sinf(a0) * L), ImVec2(c.x + cosf(a1) * L, c.y + sinf(a1) * L), IM_COL32(255, 206, 80, (int)(30 * A)));
            }
            dl->AddCircleFilled(c, R * (1.9f + 0.08f * sinf(T * 3.0f)) * grow, IM_COL32(255, 210, 90, (int)(26 * A)), 64);
            dl->AddCircleFilled(c, R * 1.45f * grow, IM_COL32(255, 220, 120, (int)(30 * A)), 64);
        }
        for (int i = 0; i < 48; i++) {                  /* the burst: small coins thrown out, falling */
            unsigned h = (unsigned)(i + 1) * 2654435761u;
            float ang = (float)(h & 1023) / 1023.0f * 2 * PI_, spd = H * (0.22f + (float)((h >> 10) & 255) / 255.0f * 0.46f);
            float tt = T - 0.55f - (float)((h >> 18) & 63) / 63.0f * 0.45f, life = 1.9f;
            if (tt < 0 || tt > life) continue;
            float x = c.x + cosf(ang) * spd * tt, y = c.y + sinf(ang) * spd * tt * 0.75f - H * 0.16f * tt + H * 0.42f * tt * tt;
            float r = H * 0.011f * (0.7f + (float)((h >> 24) & 7) / 7.0f * 0.9f);
            dl_coin(dl, ImVec2(x, y), r * fabsf(cosf(tt * 8.0f + (float)i)), r, A * (1.0f - tt / life) * 1.3f, F, 0);
        }
        {   float p = T < 0.6f ? T / 0.6f : 1.0f, back = 1.0f + 2.2f * (p - 1) * (p - 1) * (p - 1) + 1.2f * (p - 1) * (p - 1);      /* the coin: in with a bounce, three half turns, then it breathes */
            float s = T < 0.6f ? back : 1.0f + 0.025f * sinf((T - 0.6f) * 4.0f);
            float turn = T < 1.3f ? fabsf(cosf(T / 1.3f * 3 * PI_)) : 1.0f;
            dl_coin(dl, c, R * s * turn, R * s, A, F, 1);
        }
        {   float e = T < 0.25f ? 0 : T < 0.75f ? (T - 0.25f) / 0.5f : 1.0f; e = 1.0f - (1.0f - e) * (1.0f - e);      /* the words */
            const char *t1 = "\xC2\xA1" "DAILY COMPLETO!";
            float s1 = H * 0.072f;
            hs_text_outline(dl, F, s1, ImVec2((W - hs_w(F, s1, t1)) * 0.5f, c.y - R * 2.25f - (1.0f - e) * H * 0.03f), hs_alpha(white, e * A), hs_alpha(IM_COL32(120, 60, 0, 255), e * A), t1);
            float q = T < 0.7f ? 0 : T > 2.0f ? 1.0f : (T - 0.7f) / 1.3f; q = 1.0f - (1.0f - q) * (1.0f - q) * (1.0f - q);
            int shown = (int)(g_dl_fx.coins * q + 0.5f);
            float bump = T > 2.0f && T < 2.25f ? 1.0f + 0.12f * sinf((T - 2.0f) / 0.25f * PI_) : 1.0f, s2 = H * 0.088f * bump;
            snprintf(tx, sizeof tx, "+%d SOTOCOINS", shown);
            if (T > 0.7f) hs_text_outline(dl, F, s2, ImVec2((W - hs_w(F, s2, tx)) * 0.5f, c.y + R * 1.42f - (s2 - H * 0.088f) * 0.5f), hs_alpha(gold, A), hs_alpha(IM_COL32(90, 40, 0, 255), A), tx);
            float e3 = T < 2.2f ? 0 : T < 2.7f ? (T - 2.2f) / 0.5f : 1.0f, s3 = H * 0.028f;
            const char *t3 = "Jugaste tus 5 partidas de hoy. Ma\xC3\xB1" "ana hay otro daily.";
            hs_text(dl, f, s3, ImVec2((W - hs_w(f, s3, t3)) * 0.5f, c.y + R * 1.42f + H * 0.105f), hs_alpha(white, e3 * A), t3);
            if (g_dl_fx.balance > 0) { snprintf(tx, sizeof tx, "Ahora tienes %d SotoCoins", g_dl_fx.balance); hs_text(dl, f, s3 * 0.9f, ImVec2((W - hs_w(f, s3 * 0.9f, tx)) * 0.5f, c.y + R * 1.42f + H * 0.145f), hs_alpha(dim, e3 * A), tx); }
        }
        return;
    }
    /* ---- the chip on the main menu */
    if (!known || !dl_chip_on()) return;
    int ads = ads_on();
    if (ads && g_ad_menu_at >= 0 && now - g_ad_menu_at < AD_BIG_S) return;      /* (the big banner is up: after it) */
    {   static int logged = -1; int key = d.games * 2 + d.paid;
        if (logged != key) { logged = key; printf("menu: daily chip: %d of %d games, %s (day %s, +%d)\n", d.games, d.need, d.paid ? "paid" : "not yet", d.day, d.coins); fflush(stdout); } }
    if (dl_test() >= 0) { static int frames, shot; if (++frames > 90 && !shot) { shot = 1; test_shot(d.paid ? "daily_chip_done" : "daily_chip"); } }
    const float rw = W * 0.30f, rh = H * 0.072f, k_ = rh * 0.3f;
    const float x0 = W * 0.893f - rw, y0 = H * 0.012f + (ads ? H * 0.075f + H * 0.010f : 0.0f);      /* (left of the main menu's side panel) */
    ImVec2 a(x0, y0), b(x0 + rw, y0 + rh);
    const ImU32 edge = d.paid ? green : gold;
    hs_slant(dl, a, b, k_, d.paid ? IM_COL32(14, 70, 44, 240) : IM_COL32(40, 34, 92, 240), d.paid ? IM_COL32(4, 26, 16, 240) : IM_COL32(12, 10, 36, 240));
    hs_slant_edge(dl, a, b, k_, hs_alpha(edge, 0.55f + 0.45f * hs_pulse(d.paid ? 1.5f : 3.0f)), rh * 0.04f);
    float cx = a.x + k_ + rh * 0.36f, turn = fabsf(cosf((float)now * 1.6f));
    dl_coin(dl, ImVec2(cx, a.y + rh * 0.5f), rh * 0.30f * (d.paid ? 1.0f : turn), rh * 0.30f, 1.0f, F, 1);
    float x = cx + rh * 0.50f, s1 = rh * 0.40f, s2 = rh * 0.25f, y1 = a.y + rh * 0.10f, y2 = a.y + rh * 0.58f;
    if (d.paid) {
        hs_text(dl, F, s1, ImVec2(x, y1), green, "DAILY COMPLETO");
        snprintf(tx, sizeof tx, "+%d", d.coins); hs_text(dl, F, s1, ImVec2(b.x - k_ - hs_w(F, s1, tx), y1), gold, tx);
        char left[32]; dl_left(d.left_s, left, sizeof left); snprintf(tx, sizeof tx, "Nuevo daily en %s", left);
        dl->AddText(f, s2, ImVec2(x, y2), dim, tx);
    } else {
        hs_text(dl, F, s1, ImVec2(x, y1), white, "DAILY");
        float px = x + hs_w(F, s1, "DAILY") + rh * 0.30f, pr = rh * 0.105f;
        for (int i = 0; i < d.need && i < 10; i++) {
            ImVec2 pc(px + i * pr * 2.9f, y1 + s1 * 0.55f);
            if (i < d.games) { dl->AddCircleFilled(pc, pr * 1.2f, IM_COL32(120, 66, 4, 255), 20); dl->AddCircleFilled(pc, pr, gold, 20); }
            else dl->AddCircle(pc, pr, IM_COL32(255, 255, 255, 110), 20, pr * 0.35f);
        }
        snprintf(tx, sizeof tx, "+%d", d.coins); hs_text(dl, F, s1, ImVec2(b.x - k_ - hs_w(F, s1, tx), y1), gold, tx);
        if (d.games > 0) snprintf(tx, sizeof tx, "Llevas %d de %d partidas ranked hoy", d.games, d.need);
        else snprintf(tx, sizeof tx, "Juega %d partidas ranked hoy: %d SotoCoins", d.need, d.coins);
        dl->AddText(f, s2, ImVec2(x, y2), dim, tx);
    }
}
