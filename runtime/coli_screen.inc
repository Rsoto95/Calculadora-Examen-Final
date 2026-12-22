/* coli_screen.inc - (2026-12-15, owner: "una sala ... tipo coliseo o pelea de gallos en las que podes [poner] sotocoins para
 * saber quien va ganar un ft5 o ft 10 ... solo se podria hacer una a la vez ... cuando elijan comenzar tienen que esperar
 * 5mins y un anuncio le cae a todos") the screen of Smash Town's one big fight, included by menu.cpp after juke_screen.inc.
 * (2026-12-21, owner: "en lugar de ser coliseo tiene que ser como un palenque, un estanco de mala muerte que vendan bebidas
 * y ahi se apueste") the place is EL PALENQUE now, on every screen; the code, the files and the protocol keep "coli" /
 * "Coliseo" (the set's name still begins "Coliseo:": older games know it by that). The rooms (Smash Town, the Palenque) are
 * hall_map.inc's rooms 2 and 3; the lobby's part is tools/net/coliseo.py (COLI / COLI_STATE, net_coli_*).
 *
 * Words (owner's rule, changed 2026-12-21): here players "apuestan SotoCoins" ("bet SotoCoins"); the pool is still "el
 * pozo". One line of the rules still says it is the game's SotoCoins only, no real money. Spanish when the game's language
 * is Spanish, English otherwise.
 *
 *   - cl_frame (every frame of the room's screen): the lobby's state, asked again every 2 s while it matters; its messages
 *     as toasts;
 *   - the screen (A at the betting table: set up a fight; A at the pit or at the town's board: the fight; A at the bar:
 *     the drinks):
 *       set up     the rival (a player inside the Palenque), first to 3 / 5 / 7 / 10, the SotoCoins each, A: challenge
 *       the offer  the rival: A accept, X no; then both press A (START): the 5-minute countdown, told to the whole club
 *       the fight  the two fighters, the score, the pool of each side and what 100 SotoCoins bet now would pay;
 *                  the public: left / right the fighter, up / down how many, A: bet them; X: watch the game being played
 *       the bar    four drinks for a few SotoCoins: up / down, A buys; the buyer carries it 3 minutes (cl_drink_draw)
 *       Y          the rules, on screen
 *   - cl_ring_draw: in the Palenque's room, the two fighters in the pit during their set, the board over it. */

extern "C" void nnmisc_language(char out[16]);                     /* nnmisc.c: the game's language ("es-419", "en-US", ...) */
static int cl_es(void) { static int es = -1; if (es < 0) { char l[16]; nnmisc_language(l); es = (l[0] == 'e' && l[1] == 's'); } return es; }
#define CT(es, en) (cl_es() ? (es) : (en))

static NetColi g_cl; static int g_cl_known; static double g_cl_look_t = -100;
static int g_cl_tab;                                    /* 0 the fight, 1 set one up, 2 the bar (2026-12-21) */
static int g_cl_drink;                                  /* the bar: the drink chosen (0..3) */
static int g_cl_row, g_cl_rival, g_cl_fti = 1, g_cl_coins = 100;      /* the set-up form */
static int g_cl_side, g_cl_amti = 3;                    /* the public: the fighter (0 / 1) and the amount chosen */
static int g_cl_help, g_cl_msg_n = -1, g_cl_bal; static double g_cl_cancel_t = -100;
static const int k_cl_ft[4] = {3, 5, 7, 10};
static const int k_cl_amt[7] = {10, 25, 50, 100, 250, 500, 1000};
enum { CL_PUT_MOST = 1000, CL_COINS_MIN = 100, CL_COINS_MAX = 5000 };
static struct { uint32_t ip; int rank; char name[33]; } g_cl_riv[24]; static int g_cl_nriv;      /* the players inside the Palenque, but this one */
static struct { uint32_t ip, code; int av; } g_cl_look[2];      /* the two fighters' looks, as last seen walking */
static uint32_t g_cl_me;
enum { CL_IDLE = 0, CL_SETUP, CL_MY_OFFER, CL_OFFER_TO_ME, CL_AGREED, CL_FIGHTER_WAIT, CL_FIGHTER_SET, CL_PUBLIC, CL_BUSY, CL_BAR };

static int ho_keys(uint64_t down);                      /* house_screen.inc */
static void ho_draw(ImDrawList *dl, ImFont *f, ImFont *F, float W, float H);
static int cl_fight_on(void) { return g_cl_known && g_cl.state >= NET_COLI_COUNTDOWN; }
static int cl_fighter(uint32_t ip) { return g_cl_known && g_cl.state == NET_COLI_SET && ip && (ip == g_cl.ip[0] || ip == g_cl.ip[1]); }
static int cl_ctx(void) {
    if (!g_cl_known || g_cl.off) return CL_IDLE;
    if (g_cl_tab == 2) return CL_BAR;                   /* (the bar: whatever the fight is doing) */
    switch (g_cl.state) {
    case NET_COLI_OFFERED: return g_cl.role == 1 ? CL_MY_OFFER : g_cl.role == 2 ? CL_OFFER_TO_ME : CL_BUSY;
    case NET_COLI_AGREED: return g_cl.role ? CL_AGREED : CL_BUSY;
    case NET_COLI_COUNTDOWN: return g_cl.role ? CL_FIGHTER_WAIT : CL_PUBLIC;
    case NET_COLI_SET: return g_cl.role ? CL_FIGHTER_SET : CL_PUBLIC;
    default: break;
    }
    if (g_cl.busy) return CL_BUSY;
    return g_cl_tab == 1 ? CL_SETUP : CL_IDLE;
}
static void cl_open(int tab, const char *why) {
    g_cl_open = 1; g_cl_tab = tab; g_cl_help = 0; g_cl_row = 0;
    net_coli_op(NET_COLI_LOOK, 0, 0, 0); g_cl_look_t = ImGui::GetTime();
    if (g_cl_known && g_cl.side) g_cl_side = g_cl.side - 1;
    printf("menu: coliseo: screen opened (%s, %s)\n", tab == 2 ? "the bar" : tab ? "set up" : "the fight", why); fflush(stdout);
}
/* every frame of the room's screen */
static void cl_frame(const NetHall *h) {
    double now = ImGui::GetTime();
    NetColi c;
    g_cl_known = net_coli_state(&c);
    if (g_cl_known) g_cl = c;
    g_cl_me = h->me; g_cl_bal = h->mm_known ? h->mm_balance : -1;
    const int near_ = g_hm_view == 1 && g_hm_room >= HM_TOWN;
    if ((g_cl_open || near_ || (g_cl_known && g_cl.state != NET_COLI_IDLE)) && now - g_cl_look_t >= (g_cl_open ? 1.0 : 3.0)) { net_coli_op(NET_COLI_LOOK, 0, 0, 0); g_cl_look_t = now; }
    else if (!g_cl_known && now - g_cl_look_t >= 10.0) { net_coli_op(NET_COLI_LOOK, 0, 0, 0); g_cl_look_t = now; }
    if (g_cl_known && g_cl.msg[0] && g_cl.msg_n != g_cl_msg_n) {      /* the lobby's word for this player (Spanish, as the moneymatch's) */
        if (g_cl_msg_n >= 0 || g_cl.state != NET_COLI_IDLE) hs_toast(g_cl.msg, IM_COL32(255, 210, 110, 255));
        g_cl_msg_n = g_cl.msg_n;
        printf("menu: coliseo: the lobby says: %s\n", g_cl.msg); fflush(stdout);
    }
    /* who is inside the Palenque (the rivals to choose from), and the fighters' looks */
    static NetHallWalker wk[NET_HALL_MEMBERS];
    int nwk = net_hall_walk_get(wk, NET_HALL_MEMBERS);
    g_cl_nriv = 0;
    for (int i = 0; i < nwk; i++) {
        if (wk[i].look == 0xFF) continue;
        for (int k = 0; k < 2; k++) if (g_cl_known && wk[i].ip == g_cl.ip[k]) { g_cl_look[k].ip = wk[i].ip; g_cl_look[k].code = wk[i].code; g_cl_look[k].av = wk[i].avatar; }
        if (wk[i].ip == h->me || hm_look_room(wk[i].look) != HM_COLI || g_cl_nriv >= 24) continue;
        const NetHallMember *m = hm_member(h, wk[i].ip);
        if (!m) continue;
        g_cl_riv[g_cl_nriv].ip = m->ip; g_cl_riv[g_cl_nriv].rank = m->rank; snprintf(g_cl_riv[g_cl_nriv].name, sizeof g_cl_riv[0].name, "%s", m->name); g_cl_nriv++;
    }
    if (g_cl_rival >= g_cl_nriv) g_cl_rival = 0;
    if (g_cl_open && !(g_hm_view == 1)) g_cl_open = 0;   /* (the list: no Palenque there) */
}
static int cl_amt_most(void) {                          /* the most this player may still put on this fight */
    int most = CL_PUT_MOST - g_cl.put;
    if (g_cl_bal >= 0 && g_cl_bal < most) most = g_cl_bal;
    return most < 0 ? 0 : most;
}
enum { CL_A_OFFER = 1, CL_A_ACCEPT, CL_A_NO, CL_A_START, CL_A_CANCEL, CL_A_PUT, CL_A_WATCH, CL_A_SETSCREEN, CL_A_TO_SETUP, CL_A_CLOSE, CL_A_HELP, CL_A_DRINK };
static void cl_act(int a) {
    switch (a) {
    case CL_A_OFFER:
        if (g_hm_room != HM_COLI) { hs_toast(CT("Las peleas se arman dentro del Palenque, en la mesa de apuestas", "Fights are set up inside the Palenque, at the betting table"), IM_COL32(255, 200, 90, 255)); break; }
        if (g_cl_nriv <= 0) { hs_toast(CT("Tu rival tiene que estar dentro del Palenque contigo", "Your rival has to be inside the Palenque with you"), IM_COL32(255, 200, 90, 255)); break; }
        net_coli_op(NET_COLI_OFFER, k_cl_ft[g_cl_fti], g_cl_riv[g_cl_rival].ip, g_cl_coins);
        break;
    case CL_A_ACCEPT: net_coli_op(NET_COLI_ACCEPT, 0, 0, 0); break;
    case CL_A_NO: net_coli_op(NET_COLI_DECLINE, 0, 0, 0); break;
    case CL_A_START: net_coli_op(NET_COLI_START, 0, 0, 0); break;
    case CL_A_CANCEL:                                   /* (in the countdown: asked twice, the whole club was told) */
        if (ImGui::GetTime() - g_cl_cancel_t > 4.0) { g_cl_cancel_t = ImGui::GetTime(); hs_toast(CT("Otra vez X para cancelar la pelea: todas las SotoCoins se devuelven", "X again to cancel the fight: every SotoCoin goes back"), IM_COL32(255, 160, 120, 255)); }
        else { net_coli_op(NET_COLI_CANCEL, 0, 0, 0); g_cl_cancel_t = -100; }
        break;
    case CL_A_PUT: {
        int amt = k_cl_amt[g_cl_amti], most = cl_amt_most();
        if (!g_cl.open) { hs_toast(CT("Apuestas cerradas: un peleador esta a un game de ganar", "Bets are closed: a fighter is one game from winning"), IM_COL32(255, 200, 90, 255)); break; }
        if (amt > most) { hs_toast(most < 10 ? CT("No puedes apostar mas SotoCoins en esta pelea", "You cannot bet more SotoCoins on this fight") : CT("Elige una cantidad mas baja", "Choose a lower amount"), IM_COL32(255, 200, 90, 255)); break; }
        net_coli_op(NET_COLI_PUT, 0, (uint32_t)((g_cl.side ? g_cl.side - 1 : g_cl_side) + 1), amt);
        break; }
    case CL_A_WATCH:
        if (g_cl.state != NET_COLI_SET || !g_cl.tid) { hs_toast(CT("El set todavia no empieza", "The set has not started yet"), IM_COL32(200, 210, 240, 255)); break; }
        net_tourney_watch(g_cl.tid, 0);
        hs_toast(CT("Viendo la pelea: tu juego entra solo a su proximo game", "Watching the fight: your game goes to their next game by itself"), IM_COL32(110, 200, 255, 255));
        printf("menu: coliseo: watch the set (tournament %d)\n", g_cl.tid); fflush(stdout);
        break;
    case CL_A_SETSCREEN: g_cl_open = 0; menu_tourney_open(); break;
    case CL_A_TO_SETUP:
        if (g_hm_room != HM_COLI) hs_toast(CT("Entra al Palenque y ve a la mesa de apuestas para armar una pelea", "Go into the Palenque, to the betting table, to set up a fight"), IM_COL32(200, 210, 240, 255));
        else { g_cl_tab = 1; g_cl_row = 0; }
        break;
    case CL_A_CLOSE: g_cl_open = 0; g_cl_help = 0; printf("menu: coliseo: screen closed\n"); fflush(stdout); break;
    case CL_A_HELP: g_cl_help = !g_cl_help; break;
    case CL_A_DRINK: {                                  /* (2026-12-21) the bar */
        const int price = g_cl.drink_price[g_cl_drink];
        if (g_hm_room != HM_COLI) { hs_toast(CT("La barra esta dentro del Palenque", "The bar is inside the Palenque"), IM_COL32(255, 200, 90, 255)); break; }
        if (price <= 0) { hs_toast(CT("La barra esta cerrada (el servidor todavia no la tiene)", "The bar is closed (the server does not have it yet)"), IM_COL32(255, 200, 90, 255)); break; }
        if (g_cl_bal >= 0 && g_cl_bal < price) { hs_toast(CT("No te alcanza. Aqui no fiamos.", "Not enough SotoCoins. No credit here."), IM_COL32(255, 160, 120, 255)); break; }
        net_coli_op(NET_COLI_DRINK, 0, (uint32_t)(g_cl_drink + 1), 0);
        g_cl_look_t = ImGui::GetTime() - 0.6;           /* (its answer comes by itself; the others' at the next look) */
        break; }
    }
}
static int cl_keys(uint64_t down) {                     /* its keys while open (1 = taken) */
    if (g_cl_open == 2) return ho_keys(down);            /* (2026-12-22) the team houses' screen (house_screen.inc): the same flag, value 2 */
    if (!g_cl_open) return 0;
    if (g_cl_help) { if (down & (BIT(B_A) | BIT(B_B) | BIT(B_Y))) g_cl_help = 0; return 1; }
    if (down & BIT(B_B)) { if (cl_ctx() == CL_SETUP && g_cl_tab == 1 && 0) g_cl_tab = 0; else cl_act(CL_A_CLOSE); return 1; }
    if (down & BIT(B_Y)) { cl_act(CL_A_HELP); return 1; }
    switch (cl_ctx()) {
    case CL_BAR:
        if (down & BIT(B_UP)) g_cl_drink = (g_cl_drink + NET_COLI_DRINKS - 1) % NET_COLI_DRINKS;
        if (down & BIT(B_DOWN)) g_cl_drink = (g_cl_drink + 1) % NET_COLI_DRINKS;
        if (down & BIT(B_A)) cl_act(CL_A_DRINK);
        break;
    case CL_SETUP:
        if (down & BIT(B_UP)) g_cl_row = (g_cl_row + 3) % 4;
        if (down & BIT(B_DOWN)) g_cl_row = (g_cl_row + 1) % 4;
        if (down & (BIT(B_LEFT) | BIT(B_RIGHT))) {
            int d = (down & BIT(B_RIGHT)) ? 1 : -1;
            if (g_cl_row == 0 && g_cl_nriv > 0) g_cl_rival = (g_cl_rival + d + g_cl_nriv) % g_cl_nriv;
            else if (g_cl_row == 1) g_cl_fti = (g_cl_fti + d + 4) % 4;
            else if (g_cl_row == 2) { g_cl_coins += d * (g_cl_coins >= 1000 + (d < 0) ? 500 : 100); if (g_cl_coins < CL_COINS_MIN) g_cl_coins = CL_COINS_MIN; if (g_cl_coins > CL_COINS_MAX) g_cl_coins = CL_COINS_MAX; }
        }
        if (down & BIT(B_A)) cl_act(CL_A_OFFER);
        break;
    case CL_MY_OFFER: if (down & BIT(B_X)) cl_act(CL_A_NO); break;
    case CL_OFFER_TO_ME: if (down & BIT(B_A)) cl_act(CL_A_ACCEPT); else if (down & BIT(B_X)) cl_act(CL_A_NO); break;
    case CL_AGREED: if (down & BIT(B_A)) cl_act(CL_A_START); else if (down & BIT(B_X)) cl_act(CL_A_NO); break;
    case CL_FIGHTER_WAIT: if (down & BIT(B_X)) cl_act(CL_A_CANCEL); break;
    case CL_FIGHTER_SET: if (down & BIT(B_A)) cl_act(CL_A_SETSCREEN); break;
    case CL_PUBLIC:
        if (!g_cl.side && (down & (BIT(B_LEFT) | BIT(B_RIGHT)))) g_cl_side = !g_cl_side;
        if (down & BIT(B_UP)) { if (g_cl_amti < 6) g_cl_amti++; }
        if (down & BIT(B_DOWN)) { if (g_cl_amti > 0) g_cl_amti--; }
        if (down & BIT(B_A)) cl_act(CL_A_PUT);
        if (down & BIT(B_X)) cl_act(CL_A_WATCH);
        break;
    case CL_IDLE: if (down & BIT(B_A)) cl_act(CL_A_TO_SETUP); break;
    default: break;
    }
    return 1;
}
/* (2026-12-21) the bar's drinks (kinds 1..4, as tools/net/coliseo.py DRINKS): the name, a small picture (u: one of its 8 x 12
 * units, at: the middle of its foot), and the one a player carries, beside its hand on the map */
static const char *cl_drink_name(int kind) {
    switch (kind) {
    case 1: return CT("Agua de horchata", "Horchata");
    case 2: return CT("Cerveza", "Beer");
    case 3: return CT("Michelada", "Michelada");
    case 4: return CT("Tequila", "Tequila");
    }
    return "";
}
static void cl_drink_icon(ImDrawList *dl, ImVec2 at, float u, int kind) {
    const ImU32 line = IM_COL32(30, 20, 14, 255);
    auto box = [&](float x0, float y0, float x1, float y1, ImU32 c) { dl->AddRectFilled(ImVec2(at.x + x0 * u, at.y - y1 * u), ImVec2(at.x + x1 * u, at.y - y0 * u), c); };
    switch (kind) {
    case 1:                                             /* a glass of horchata: white, a straw */
        box(-3.4f, 0, 3.4f, 9.4f, line); box(-2.6f, 0.8f, 2.6f, 8.6f, IM_COL32(238, 230, 210, 255)); box(-2.6f, 7.0f, 2.6f, 8.6f, IM_COL32(250, 250, 245, 255));
        box(0.6f, 6.0f, 1.6f, 12.0f, IM_COL32(220, 50, 60, 255));
        break;
    case 2:                                             /* a bottle of beer: brown, a label, a cap */
        box(-2.8f, 0, 2.8f, 7.6f, line); box(-2.0f, 0.8f, 2.0f, 7.0f, IM_COL32(134, 78, 30, 255)); box(-1.6f, 7.0f, 1.6f, 11.2f, line); box(-0.9f, 7.0f, 0.9f, 10.6f, IM_COL32(134, 78, 30, 255));
        box(-2.0f, 2.4f, 2.0f, 5.0f, IM_COL32(240, 222, 150, 255)); box(-1.3f, 10.6f, 1.3f, 11.8f, IM_COL32(230, 200, 70, 255));
        break;
    case 3:                                             /* a michelada: a tall red glass, salt on the rim, a lime */
        box(-3.4f, 0, 3.4f, 10.6f, line); box(-2.6f, 0.8f, 2.6f, 9.8f, IM_COL32(200, 70, 34, 255)); box(-2.6f, 8.2f, 2.6f, 9.8f, IM_COL32(246, 232, 190, 255)); box(-3.4f, 10.0f, 3.4f, 11.0f, IM_COL32(250, 250, 250, 255));
        box(1.6f, 9.6f, 4.4f, 12.0f, IM_COL32(120, 200, 70, 255));
        break;
    case 4:                                             /* a shot of tequila, a lime beside it */
        box(-2.4f, 0, 2.4f, 5.6f, line); box(-1.7f, 0.8f, 1.7f, 5.0f, IM_COL32(236, 190, 80, 255)); box(-1.7f, 4.0f, 1.7f, 5.0f, IM_COL32(250, 240, 200, 255));
        box(2.8f, 0, 5.6f, 2.4f, IM_COL32(120, 200, 70, 255));
        break;
    }
}
static void cl_drink_draw(ImDrawList *dl, uint32_t ip, ImVec2 at, float z) {
    if (!g_cl_known || !ip) return;
    for (int i = 0; i < g_cl.ndrink && i < NET_COLI_DRINKERS; i++) if (g_cl.drink[i].ip == ip) { cl_drink_icon(dl, at, z * 0.62f, g_cl.drink[i].kind); return; }
}
/* a button of the screen: drawn, 1 when clicked */
static int cl_btn(ImDrawList *dl, ImFont *f, ImVec2 a, ImVec2 b, const char *text, ImU32 fill, int on) {
    ImVec2 mp = ImGui::GetIO().MousePos; int over = mp.x >= a.x && mp.x <= b.x && mp.y >= a.y && mp.y <= b.y;
    float r = (b.y - a.y) * 0.3f, s = (b.y - a.y) * 0.5f;
    dl->AddRectFilled(a, b, over ? IM_COL32(150, 100, 240, 255) : fill, r);
    if (on) dl->AddRect(a, b, IM_COL32(255, 255, 255, 255), r, 0, s * 0.12f);
    while (s > 6 && hs_w(f, s, text) > (b.x - a.x) * 0.92f) s *= 0.94f;
    dl->AddText(f, s, ImVec2((a.x + b.x - hs_w(f, s, text)) * 0.5f, (a.y + b.y - s) * 0.5f), IM_COL32(245, 245, 250, 255), text);
    return over && ImGui::IsMouseClicked(0);
}
static void cl_mmss(char *out, size_t n, int s) { snprintf(out, n, "%d:%02d", s / 60, s % 60); }
static void cl_draw_help(ImDrawList *dl, ImFont *f, ImFont *F, float W, float H) {
    ImVec2 p0(W * 0.16f, H * 0.1f), p1(W * 0.84f, H * 0.9f);
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, 170));
    hs_slant(dl, p0, p1, H * 0.035f, IM_COL32(60, 40, 16, 252), IM_COL32(20, 12, 6, 252));
    hs_slant_edge(dl, p0, p1, H * 0.035f, IM_COL32(255, 191, 64, 255), H * 0.004f);
    hs_text_outline(dl, F, H * 0.045f, ImVec2(p0.x + W * 0.04f, p0.y + H * 0.03f), IM_COL32(245, 245, 250, 255), IM_COL32(90, 40, 0, 255), CT("EL PALENQUE: COMO FUNCIONA", "EL PALENQUE: HOW IT WORKS"));
    static const char *const es[] = {
        "Aqui se APUESTAN SotoCoins del juego. No es dinero real.",
        "Solo hay UNA pelea a la vez en todo el club.",
        "1. Dos jugadores entran al Palenque. En la MESA DE APUESTAS uno reta al otro:",
        "   a cuantos games (3, 5, 7 o 10) y cuantas SotoCoins apuesta cada uno (100 a 5000).",
        "2. El rival acepta y los dos presionan COMENZAR.",
        "3. Empieza una cuenta de 5 minutos y todo el club recibe el aviso.",
        "4. Se juega el set. El ganador se lleva las SotoCoins de los dos.",
        "EL PUBLICO: en el REDONDEL eliges a un peleador y apuestas de 10 a 1000 SotoCoins",
        "   (a un solo lado). Todo va a un POZO: los que acertaron recuperan lo suyo",
        "   y se reparten lo del otro lado. Si nadie aposto al otro lado, se devuelve.",
        "   Apostar tarde o al que va ganando PAGA MENOS (el x que ves en pantalla).",
        "   Las apuestas cierran cuando a un peleador le falta un game.",
        "Si un peleador se va, tiene 8 MINUTOS para volver o pierde el set.",
        "LA BARRA: una bebida cuesta unas SotoCoins y la llevas en la mano 3 minutos.",
    };
    static const char *const en[] = {
        "Here you BET the game's SotoCoins. It is not real money.",
        "There is only ONE fight at a time in the whole club.",
        "1. Two players go into the Palenque. At the BETTING TABLE one challenges the other:",
        "   first to 3, 5, 7 or 10 games, and the SotoCoins each one bets (100 to 5000).",
        "2. The rival accepts and both press START.",
        "3. A 5-minute countdown begins and the whole club is told.",
        "4. The set is played. The winner takes both players' SotoCoins.",
        "THE PUBLIC: at the PIT you choose a fighter and bet 10 to 1000 SotoCoins",
        "   (one side only). It all goes to a POOL: those who got it right get theirs",
        "   back and share the other side's. Nobody on the other side: all goes back.",
        "   Betting late, or on the one who is winning, PAYS LESS (the x shown).",
        "   Bets close when a fighter is one game from winning.",
        "A fighter who leaves has 8 MINUTES to come back, or loses the set.",
        "THE BAR: a drink costs a few SotoCoins and you carry it for 3 minutes.",
    };
    float y = p0.y + H * 0.11f, s = H * 0.0235f;
    for (int i = 0; i < 14; i++) { hs_text(dl, f, s, ImVec2(p0.x + W * 0.04f, y), i < 2 ? IM_COL32(255, 220, 140, 255) : IM_COL32(235, 238, 248, 255), cl_es() ? es[i] : en[i]); y += s * 1.52f; }
    float bx = p0.x + W * 0.04f; hs_button(dl, f, H * 0.026f, &bx, p1.y - H * 0.045f, "A", CT("Entendido", "Got it"));
}
/* one fighter's card (the pool's side k) */
static void cl_card(ImDrawList *dl, ImFont *f, ImFont *F, ImVec2 a, ImVec2 b, int k, int chosen, float H) {
    const ImU32 col = k ? IM_COL32(40, 90, 200, 255) : IM_COL32(200, 50, 60, 255);
    dl->AddRectFilled(a, b, IM_COL32(24, 22, 44, 245), H * 0.014f);
    dl->AddRectFilled(a, ImVec2(b.x, a.y + H * 0.012f), col, H * 0.014f, ImDrawFlags_RoundCornersTop);
    if (chosen) dl->AddRect(a, b, hs_alpha(IM_COL32(255, 196, 60, 255), 0.6f + 0.4f * hs_pulse(4)), H * 0.014f, 0, H * 0.004f);
    float x = a.x + H * 0.02f, y = a.y + H * 0.028f, ns = H * 0.038f;
    char nm[48]; hs_fit(nm, sizeof nm, F, ns, b.x - a.x - H * 0.1f, g_cl.name[k]);
    if (g_cl.rank[k] > NET_RANK_NONE) { draw_emblem(dl, ImVec2(x + ns * 0.5f, y + ns * 0.5f), ns * 1.2f, g_cl.rank[k]); x += ns * 1.3f; }
    hs_text(dl, F, ns, ImVec2(x, y), IM_COL32(245, 245, 250, 255), nm);
    char t[96];
    snprintf(t, sizeof t, "%d", g_cl.score[k]);
    float ss = H * 0.09f; hs_text_outline(dl, F, ss, ImVec2(b.x - hs_w(F, ss, t) - H * 0.025f, a.y + H * 0.02f), IM_COL32(255, 255, 255, 255), IM_COL32(0, 0, 0, 255), t);
    y += ns * 1.5f;
    snprintf(t, sizeof t, CT("POZO: %d SotoCoins (%d %s)", "POOL: %d SotoCoins (%d %s)"), g_cl.pool[k], g_cl.people[k], g_cl.people[k] == 1 ? CT("persona", "person") : CT("personas", "people"));
    dl->AddText(f, H * 0.024f, ImVec2(a.x + H * 0.02f, y), IM_COL32(255, 220, 140, 255), t); y += H * 0.034f;
    if (g_cl.mult[k] > 0) snprintf(t, sizeof t, CT("100 apostadas AHORA pagan %d si gana  (x%d.%02d)", "100 bet NOW pay %d if this one wins  (x%d.%02d)"), g_cl.mult[k], g_cl.mult[k] / 100, g_cl.mult[k] % 100);
    else snprintf(t, sizeof t, "%s", g_cl.state >= NET_COLI_COUNTDOWN ? CT("Apuestas cerradas", "Bets are closed") : "");
    dl->AddText(f, H * 0.021f, ImVec2(a.x + H * 0.02f, y), IM_COL32(200, 210, 240, 255), t);
}
static void cl_draw(ImDrawList *dl, ImFont *f, ImFont *F, float W, float H) {
    if (g_cl_open == 2) { ho_draw(dl, f, F, W, H); return; }
    if (!g_cl_open) return;
    if (g_cl_help) { cl_draw_help(dl, f, F, W, H); return; }
    const ImU32 white = IM_COL32(245, 245, 250, 255), dim = IM_COL32(200, 205, 230, 255), gold = IM_COL32(255, 196, 60, 255);
    ImVec2 p0(W * 0.14f, H * 0.11f), p1(W * 0.86f, H * 0.89f);
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, 160));
    hs_slant(dl, p0, p1, H * 0.035f, IM_COL32(60, 40, 16, 252), IM_COL32(20, 12, 6, 252));
    hs_slant_edge(dl, p0, p1, H * 0.035f, gold, H * 0.004f);
    const int ctx_bar = g_cl_tab == 2;
    hs_text_outline(dl, F, H * 0.05f, ImVec2(p0.x + W * 0.035f, p0.y + H * 0.025f), white, IM_COL32(90, 40, 0, 255), "EL PALENQUE");
    dl->AddText(f, H * 0.022f, ImVec2(p0.x + W * 0.035f + hs_w(F, H * 0.05f, "EL PALENQUE") + H * 0.02f, p0.y + H * 0.045f), IM_COL32(255, 220, 140, 255), ctx_bar ? CT("la barra  -  aqui no fiamos", "the bar  -  no credit here") : CT("apuestas con SotoCoins  -  una pelea a la vez", "bets with SotoCoins  -  one fight at a time"));
    char t[200];
    if (g_cl_bal >= 0) { snprintf(t, sizeof t, CT("Tienes %d SotoCoins", "You have %d SotoCoins"), g_cl_bal); dl->AddText(f, H * 0.022f, ImVec2(p1.x - hs_w(f, H * 0.022f, t) - W * 0.04f, p0.y + H * 0.045f), dim, t); }
    const float x0 = p0.x + W * 0.04f, x1 = p1.x - W * 0.04f, top = p0.y + H * 0.11f, by = p1.y - H * 0.045f, bs = H * 0.025f;
    float bx = x0;
    const int ctx = cl_ctx();
    if (!g_cl_known || g_cl.off) {
        hs_text(dl, f, H * 0.03f, ImVec2(x0, top + H * 0.05f), white, !g_cl_known ? CT("Preguntando al servidor...", "Asking the server...") : CT("Este servidor no tiene Palenque.", "This server has no Palenque."));
        hs_button(dl, f, bs, &bx, by, "B", CT("Cerrar", "Close"));
        return;
    }
    if (ctx == CL_BAR) {                                 /* (2026-12-21) the bar: four drinks */
        hs_text(dl, F, H * 0.034f, ImVec2(x0, top), gold, CT("LA BARRA: QUE VA A SER?", "THE BAR: WHAT WILL IT BE?"));
        float ry = top + H * 0.065f, rh = H * 0.08f;
        for (int r = 0; r < NET_COLI_DRINKS; r++) {
            ImVec2 a(x0, ry + rh * r), b(x1, ry + rh * r + rh * 0.88f);
            const int on = r == g_cl_drink, price = g_cl.drink_price[r], can = price > 0 && (g_cl_bal < 0 || g_cl_bal >= price);
            dl->AddRectFilled(a, b, on ? IM_COL32(120, 80, 30, 255) : IM_COL32(44, 34, 24, 235), rh * 0.22f);
            if (on) dl->AddRect(a, b, white, rh * 0.22f, 0, H * 0.003f);
            cl_drink_icon(dl, ImVec2(a.x + rh * 0.55f, (a.y + b.y) * 0.5f + rh * 0.24f), rh * 0.085f, r + 1);
            float s = H * 0.03f, ty = (a.y + b.y - s) * 0.5f;
            dl->AddText(f, s, ImVec2(a.x + rh * 1.15f, ty), can ? white : IM_COL32(150, 150, 160, 255), cl_drink_name(r + 1));
            if (price > 0) snprintf(t, sizeof t, "%d SotoCoins", price); else snprintf(t, sizeof t, "--");
            dl->AddText(f, s, ImVec2(b.x - hs_w(f, s, t) - s * 0.7f, ty), on ? IM_COL32(255, 220, 140, 255) : dim, t);
            ImVec2 mp = ImGui::GetIO().MousePos;
            if (ImGui::IsMouseClicked(0) && mp.x >= a.x && mp.x <= b.x && mp.y >= a.y && mp.y <= b.y) { if (on) cl_act(CL_A_DRINK); else g_cl_drink = r; }
        }
        float y = ry + rh * NET_COLI_DRINKS + H * 0.03f;
        if (g_cl.my_drink > 0 && g_cl.my_drink <= NET_COLI_DRINKS && g_cl.my_drink_left > 0) {
            char cd[16]; cl_mmss(cd, sizeof cd, g_cl.my_drink_left);
            snprintf(t, sizeof t, CT("Llevas: %s  (%s). Todos en el Palenque te la ven en la mano.", "You carry: %s  (%s). Everybody in the Palenque sees it in your hand."), cl_drink_name(g_cl.my_drink), cd);
            hs_text(dl, f, H * 0.026f, ImVec2(x0, y), IM_COL32(120, 230, 150, 255), t);
        } else hs_text(dl, f, H * 0.026f, ImVec2(x0, y), white, !g_cl.drink_price[0] ? CT("La barra esta cerrada: el servidor todavia no la tiene.", "The bar is closed: the server does not have it yet.") : CT("Elige una bebida (arriba / abajo) y presiona A. La llevas en la mano 3 minutos.", "Choose a drink (up / down) and press A. You carry it in your hand for 3 minutes."));
        y += H * 0.04f;
        dl->AddText(f, H * 0.021f, ImVec2(x0, y), dim, CT("Es solo de adorno: no da nada en las peleas. Las SotoCoins de la bebida no vuelven.", "It is only for show: it gives nothing in a fight. The drink's SotoCoins do not come back."));
        hs_button(dl, f, bs, &bx, by, "A", CT("Comprar", "Buy")); hs_button(dl, f, bs, &bx, by, "Y", CT("Reglas", "Rules")); hs_button(dl, f, bs, &bx, by, "B", CT("Cerrar", "Close"));
        return;
    }
    if (ctx == CL_SETUP) {
        hs_text(dl, F, H * 0.034f, ImVec2(x0, top), gold, CT("ARMAR UNA PELEA", "SET UP A FIGHT"));
        const char *names[4] = {CT("Rival (dentro del Palenque)", "Rival (inside the Palenque)"), CT("El set es a", "The set is first to"), CT("SotoCoins de cada uno", "SotoCoins each"), ""};
        float ry = top + H * 0.06f, rh = H * 0.068f;
        for (int r = 0; r < 4; r++) {
            ImVec2 a(x0, ry + rh * r), b(x1, ry + rh * r + rh * 0.86f);
            int on = r == g_cl_row;
            if (r == 3) {
                snprintf(t, sizeof t, g_cl_nriv > 0 ? CT("RETAR A %s", "CHALLENGE %s") : "%s", g_cl_nriv > 0 ? g_cl_riv[g_cl_rival].name : CT("Nadie mas esta en el Palenque: tu rival tiene que entrar", "Nobody else is in the Palenque: your rival has to come in"));
                if (cl_btn(dl, f, ImVec2(a.x, a.y + H * 0.01f), ImVec2(b.x, b.y + H * 0.02f), t, g_cl_nriv > 0 ? IM_COL32(190, 120, 20, 255) : IM_COL32(70, 60, 50, 255), on)) cl_act(CL_A_OFFER);
                continue;
            }
            dl->AddRectFilled(a, b, on ? IM_COL32(120, 80, 30, 255) : IM_COL32(44, 34, 24, 235), rh * 0.25f);
            if (on) dl->AddRect(a, b, white, rh * 0.25f, 0, H * 0.003f);
            float s = H * 0.027f, ty = (a.y + b.y - s) * 0.5f;
            dl->AddText(f, s, ImVec2(a.x + s * 0.7f, ty), white, names[r]);
            char v[80];
            if (r == 0) snprintf(v, sizeof v, "%s", g_cl_nriv > 0 ? g_cl_riv[g_cl_rival].name : CT("(nadie)", "(nobody)"));
            else if (r == 1) snprintf(v, sizeof v, CT("%d games", "%d games"), k_cl_ft[g_cl_fti]);
            else snprintf(v, sizeof v, "%d", g_cl_coins);
            char vv[96]; snprintf(vv, sizeof vv, on ? "<  %s  >" : "%s", v);
            dl->AddText(f, s, ImVec2(b.x - hs_w(f, s, vv) - s * 0.7f, ty), on ? IM_COL32(255, 220, 140, 255) : dim, vv);
            ImVec2 mp = ImGui::GetIO().MousePos;
            if (ImGui::IsMouseClicked(0) && mp.x >= a.x && mp.x <= b.x && mp.y >= a.y && mp.y <= b.y) {      /* a click: the row; its right half the next value, its left half the one before */
                g_cl_row = r; int d = mp.x > (a.x + b.x) * 0.5f ? 1 : -1;
                if (r == 0 && g_cl_nriv > 0) g_cl_rival = (g_cl_rival + d + g_cl_nriv) % g_cl_nriv;
                else if (r == 1) g_cl_fti = (g_cl_fti + d + 4) % 4;
                else if (r == 2) { g_cl_coins += d * 100; if (g_cl_coins < CL_COINS_MIN) g_cl_coins = CL_COINS_MIN; if (g_cl_coins > CL_COINS_MAX) g_cl_coins = CL_COINS_MAX; }
            }
        }
        float y = ry + rh * 4 + H * 0.05f, s = H * 0.022f;
        static const char *const es[3] = {"El ganador del set se lleva las SotoCoins de los dos. Cuando tu rival acepte y los dos presionen", "COMENZAR, empieza una cuenta de 5 minutos y todo el club recibe el aviso para venir a ver.", "Si te vas a mitad del set tienes 8 minutos para volver o lo pierdes."};
        static const char *const en[3] = {"The set's winner takes both players' SotoCoins. When your rival accepts and you both press", "START, a 5-minute countdown begins and the whole club is told to come and watch.", "If you leave in the middle of the set you have 8 minutes to come back, or you lose it."};
        for (int i = 0; i < 3; i++) { dl->AddText(f, s, ImVec2(x0, y), dim, cl_es() ? es[i] : en[i]); y += s * 1.45f; }
        hs_button(dl, f, bs, &bx, by, "A", CT("Retar", "Challenge")); hs_button(dl, f, bs, &bx, by, "Y", CT("Reglas", "Rules")); hs_button(dl, f, bs, &bx, by, "B", CT("Cerrar", "Close"));
        dl->AddText(f, H * 0.018f, ImVec2(bx + bs, by - H * 0.009f), IM_COL32(170, 160, 140, 230), CT("Arriba / abajo: fila. Izquierda / derecha: cambiar.", "Up / down: a row. Left / right: change it."));
        return;
    }
    if (ctx == CL_IDLE || ctx == CL_BUSY) {
        float y = top;
        hs_text(dl, F, H * 0.034f, ImVec2(x0, y), gold, ctx == CL_BUSY ? CT("DOS JUGADORES ESTAN ARMANDO UNA PELEA", "TWO PLAYERS ARE SETTING UP A FIGHT") : CT("NO HAY PELEA AHORA", "NO FIGHT RIGHT NOW")); y += H * 0.06f;
        if (g_cl.rs_fight) {
            snprintf(t, sizeof t, CT("Ultima pelea:  %s  %d - %d  %s", "Last fight:  %s  %d - %d  %s"), g_cl.rs_name[0], g_cl.rs_score[0], g_cl.rs_score[1], g_cl.rs_name[1]);
            hs_text(dl, f, H * 0.03f, ImVec2(x0, y), white, t); y += H * 0.045f;
            if (g_cl.rs_winner) snprintf(t, sizeof t, CT("Gano %s.", "%s won."), g_cl.rs_name[g_cl.rs_winner - 1]); else snprintf(t, sizeof t, "%s", CT("Se cancelo: todas las SotoCoins se devolvieron.", "It was cancelled: every SotoCoin went back."));
            hs_text(dl, f, H * 0.028f, ImVec2(x0, y), IM_COL32(255, 220, 140, 255), t); y += H * 0.042f;
            if (g_cl.rs_delta) { snprintf(t, sizeof t, g_cl.rs_delta > 0 ? CT("Tu ganaste %d SotoCoins.", "You won %d SotoCoins.") : CT("Tu perdiste %d SotoCoins.", "You lost %d SotoCoins."), g_cl.rs_delta > 0 ? g_cl.rs_delta : -g_cl.rs_delta);
                hs_text(dl, f, H * 0.028f, ImVec2(x0, y), g_cl.rs_delta > 0 ? IM_COL32(120, 230, 150, 255) : IM_COL32(255, 150, 140, 255), t); y += H * 0.042f; }
            y += H * 0.02f;
        }
        static const char *const es[4] = {"En el Palenque se pelea por SotoCoins, a 3, 5, 7 o 10 games: una pelea a la vez.", "Para pelear: entra al Palenque con tu rival y ve a la MESA DE APUESTAS.", "Cuando una pelea se arma, todo el club recibe el aviso y tiene 5 minutos para venir.", "Aqui, en el REDONDEL, eliges a un peleador y le apuestas SotoCoins."};
        static const char *const en[4] = {"At the Palenque players fight for SotoCoins, first to 3, 5, 7 or 10: one fight at a time.", "To fight: go into the Palenque with your rival, to the BETTING TABLE.", "When a fight is set, the whole club is told and has 5 minutes to come.", "Here, at the PIT, you choose a fighter and bet SotoCoins on them."};
        for (int i = 0; i < 4; i++) { dl->AddText(f, H * 0.023f, ImVec2(x0, y), dim, cl_es() ? es[i] : en[i]); y += H * 0.034f; }
        if (ctx == CL_IDLE) hs_button(dl, f, bs, &bx, by, "A", CT("Armar una pelea", "Set up a fight"));
        hs_button(dl, f, bs, &bx, by, "Y", CT("Reglas", "Rules")); hs_button(dl, f, bs, &bx, by, "B", CT("Cerrar", "Close"));
        return;
    }
    /* ---- a fight: the two cards, then what this player does */
    const float cy0 = top + H * 0.055f, cy1 = cy0 + H * 0.2f, mid = (x0 + x1) * 0.5f;
    {   char cd[16]; cl_mmss(cd, sizeof cd, g_cl.left);
        if (g_cl.state == NET_COLI_OFFERED) snprintf(t, sizeof t, CT("RETO: a %d games, %d SotoCoins cada uno  (%d s)", "CHALLENGE: first to %d, %d SotoCoins each  (%d s)"), g_cl.ft, g_cl.coins, g_cl.left);
        else if (g_cl.state == NET_COLI_AGREED) snprintf(t, sizeof t, CT("PELEA ACORDADA: a %d games, %d SotoCoins cada uno", "FIGHT AGREED: first to %d, %d SotoCoins each"), g_cl.ft, g_cl.coins);
        else if (g_cl.state == NET_COLI_COUNTDOWN) snprintf(t, sizeof t, CT("EMPIEZA EN %s   -   a %d games, %d SotoCoins cada uno", "STARTS IN %s   -   first to %d, %d SotoCoins each"), cd, g_cl.ft, g_cl.coins);
        else snprintf(t, sizeof t, CT("EN JUEGO   -   a %d games, %d SotoCoins cada uno", "BEING PLAYED   -   first to %d, %d SotoCoins each"), g_cl.ft, g_cl.coins);
        hs_text(dl, F, H * 0.034f, ImVec2(x0, top), gold, t); }
    const int my = g_cl.side ? g_cl.side - 1 : g_cl_side;
    ImVec2 ca(x0, cy0), cb(mid - W * 0.01f, cy1), da(mid + W * 0.01f, cy0), db(x1, cy1);
    cl_card(dl, f, F, ca, cb, 0, ctx == CL_PUBLIC && my == 0, H);
    cl_card(dl, f, F, da, db, 1, ctx == CL_PUBLIC && my == 1, H);
    {   ImVec2 mp = ImGui::GetIO().MousePos;               /* (a click on a card: that fighter) */
        if (ctx == CL_PUBLIC && !g_cl.side && ImGui::IsMouseClicked(0) && mp.y >= cy0 && mp.y <= cy1) { if (mp.x >= ca.x && mp.x <= cb.x) g_cl_side = 0; else if (mp.x >= da.x && mp.x <= db.x) g_cl_side = 1; } }
    float y = cy1 + H * 0.03f;
    switch (ctx) {
    case CL_MY_OFFER:
        snprintf(t, sizeof t, CT("Esperando a que %s acepte...", "Waiting for %s to accept..."), g_cl.name[1]); hs_text(dl, f, H * 0.03f, ImVec2(x0, y), white, t);
        hs_button(dl, f, bs, &bx, by, "X", CT("Retirar el reto", "Take the challenge back"));
        break;
    case CL_OFFER_TO_ME:
        snprintf(t, sizeof t, CT("%s te reta. Si aceptas y pierdes el set, pierdes %d SotoCoins; si lo ganas, ganas %d.", "%s challenges you. Accept and lose the set: you lose %d SotoCoins; win it: you win %d."), g_cl.name[0], g_cl.coins, g_cl.coins);
        hs_text(dl, f, H * 0.026f, ImVec2(x0, y), white, t); y += H * 0.06f;
        if (cl_btn(dl, f, ImVec2(x0, y), ImVec2(mid - W * 0.01f, y + H * 0.07f), CT("ACEPTAR  (A)", "ACCEPT  (A)"), IM_COL32(40, 150, 80, 255), 1)) cl_act(CL_A_ACCEPT);
        if (cl_btn(dl, f, ImVec2(mid + W * 0.01f, y), ImVec2(x1, y + H * 0.07f), CT("NO  (X)", "NO  (X)"), IM_COL32(150, 50, 50, 255), 0)) cl_act(CL_A_NO);
        hs_button(dl, f, bs, &bx, by, "A", CT("Aceptar", "Accept")); hs_button(dl, f, bs, &bx, by, "X", CT("No", "No"));
        break;
    case CL_AGREED: {
        int me_pressed = g_cl.pressed[g_cl.role - 1], other = g_cl.pressed[2 - g_cl.role];
        hs_text(dl, f, H * 0.026f, ImVec2(x0, y), white, CT("Cuando los dos presionen COMENZAR: cuenta de 5 minutos, aviso a todo el club, y sus SotoCoins quedan apartadas.", "When you both press START: a 5-minute countdown, the whole club is told, and your SotoCoins are set aside.")); y += H * 0.045f;
        snprintf(t, sizeof t, "%s: %s      %s: %s", CT("Tu", "You"), me_pressed ? CT("LISTO", "READY") : CT("falta", "not yet"), g_cl.name[2 - g_cl.role], other ? CT("LISTO", "READY") : CT("falta", "not yet"));
        hs_text(dl, f, H * 0.028f, ImVec2(x0, y), IM_COL32(255, 220, 140, 255), t); y += H * 0.055f;
        if (cl_btn(dl, f, ImVec2(x0, y), ImVec2(mid - W * 0.01f, y + H * 0.07f), me_pressed ? CT("YA PRESIONASTE COMENZAR", "YOU PRESSED START") : CT("COMENZAR  (A)", "START  (A)"), me_pressed ? IM_COL32(70, 70, 70, 255) : IM_COL32(40, 150, 80, 255), !me_pressed)) cl_act(CL_A_START);
        if (cl_btn(dl, f, ImVec2(mid + W * 0.01f, y), ImVec2(x1, y + H * 0.07f), CT("CANCELAR  (X)", "CANCEL  (X)"), IM_COL32(150, 50, 50, 255), 0)) cl_act(CL_A_NO);
        hs_button(dl, f, bs, &bx, by, "A", CT("Comenzar", "Start")); hs_button(dl, f, bs, &bx, by, "X", CT("Cancelar", "Cancel"));
        break; }
    case CL_FIGHTER_WAIT:
        hs_text(dl, f, H * 0.028f, ImVec2(x0, y), white, CT("Tu pelea esta anunciada a todo el club. Quedate aqui: cuando la cuenta llegue a 0 se abre la pantalla del set.", "Your fight is announced to the whole club. Stay here: when the countdown ends the set's screen opens.")); y += H * 0.045f;
        hs_text(dl, f, H * 0.024f, ImVec2(x0, y), dim, CT("Tus SotoCoins ya estan apartadas. Si cancelas ahora, todo se devuelve a todos.", "Your SotoCoins are set aside. Cancel now and everything goes back to everyone."));
        hs_button(dl, f, bs, &bx, by, "X", CT("Cancelar la pelea", "Cancel the fight"));
        break;
    case CL_FIGHTER_SET:
        hs_text(dl, f, H * 0.028f, ImVec2(x0, y), white, CT("Tu set esta en juego. Si te vas tienes 8 minutos para volver o lo pierdes.", "Your set is being played. If you leave you have 8 minutes to come back, or you lose it."));
        hs_button(dl, f, bs, &bx, by, "A", CT("La pantalla del set", "The set's screen"));
        break;
    case CL_PUBLIC: {
        if (g_cl.put > 0) {
            snprintf(t, sizeof t, CT("Apostaste %d SotoCoins a %s. Si gana cobras %d.", "You bet %d SotoCoins on %s. If they win you get %d."), g_cl.put, g_cl.name[my], g_cl.would);
            hs_text(dl, f, H * 0.028f, ImVec2(x0, y), IM_COL32(120, 230, 150, 255), t);
        } else hs_text(dl, f, H * 0.026f, ImVec2(x0, y), white, CT("Elige a un peleador (izquierda / derecha) y cuantas SotoCoins le apuestas (arriba / abajo).", "Choose a fighter (left / right) and how many SotoCoins you bet on them (up / down)."));
        y += H * 0.05f;
        const int most = cl_amt_most();
        float cw_ = (x1 - x0) / 7.0f;
        for (int i = 0; i < 7; i++) {
            char a_[16]; snprintf(a_, sizeof a_, "%d", k_cl_amt[i]);
            int can = g_cl.open && k_cl_amt[i] <= most;
            if (cl_btn(dl, f, ImVec2(x0 + cw_ * i + 3, y), ImVec2(x0 + cw_ * (i + 1) - 3, y + H * 0.055f), a_, !can ? IM_COL32(50, 46, 44, 255) : i == g_cl_amti ? IM_COL32(190, 120, 20, 255) : IM_COL32(80, 60, 30, 255), i == g_cl_amti)) g_cl_amti = i;
        }
        y += H * 0.075f;
        if (g_cl.open) snprintf(t, sizeof t, CT("APOSTAR %d SotoCoins A %s  (A)", "BET %d SotoCoins ON %s  (A)"), k_cl_amt[g_cl_amti], g_cl.name[my]);
        else snprintf(t, sizeof t, "%s", CT("APUESTAS CERRADAS", "BETS ARE CLOSED"));
        if (cl_btn(dl, f, ImVec2(x0, y), ImVec2(mid - W * 0.01f, y + H * 0.07f), t, g_cl.open ? IM_COL32(40, 150, 80, 255) : IM_COL32(70, 70, 70, 255), g_cl.open)) cl_act(CL_A_PUT);
        if (cl_btn(dl, f, ImVec2(mid + W * 0.01f, y), ImVec2(x1, y + H * 0.07f), g_cl.state == NET_COLI_SET ? CT("VER LA PELEA  (X)", "WATCH THE FIGHT  (X)") : CT("VER: cuando empiece el set  (X)", "WATCH: when the set starts  (X)"), g_cl.state == NET_COLI_SET ? IM_COL32(40, 100, 190, 255) : IM_COL32(60, 64, 80, 255), 0)) cl_act(CL_A_WATCH);
        y += H * 0.085f;
        dl->AddText(f, H * 0.019f, ImVec2(x0, y), dim, CT("De 10 a 1000 por pelea, a un solo lado. Los que aciertan recuperan lo suyo y se reparten el pozo del otro lado.", "10 to 1000 a fight, one side only. Those who get it right get theirs back and share the other side's pool."));
        dl->AddText(f, H * 0.019f, ImVec2(x0, y + H * 0.027f), dim, CT("Apostar tarde o al favorito paga menos. Si nadie aposto al otro lado, se devuelve. Solo SotoCoins del juego.", "Betting late or on the favourite pays less. Nobody on the other side: it goes back. The game's SotoCoins only."));
        hs_button(dl, f, bs, &bx, by, "A", CT("Apostar", "Bet")); hs_button(dl, f, bs, &bx, by, "X", CT("Ver la pelea", "Watch"));
        break; }
    default: break;
    }
    hs_button(dl, f, bs, &bx, by, "Y", CT("Reglas", "Rules")); hs_button(dl, f, bs, &bx, by, "B", CT("Cerrar", "Close"));
}
/* in the Palenque's room: the fighters in the ring during their set, the board over the ring */
static void cl_ring_draw(ImDrawList *dl, ImFont *f, ImFont *F, ImVec2 o, float z, float H, int ctex, int cw, int ch) {
    const HmRoom &R = g_hmr[HM_COLI];
    if (!R.has_ring) return;
    auto S = [&](float x, float y) { return ImVec2(o.x + x * z, o.y + y * z); };
    const float cx = (R.ring[0] + R.ring[2]) * 0.5f, cy = (R.ring[1] + R.ring[3]) * 0.5f;
    double now = ImGui::GetTime();
    char t[160];
    float s = 6.0f * z; if (s < H * 0.026f) s = H * 0.026f;
    ImVec2 top = S(cx, (float)R.ring[1] - 22);
    if (!g_cl_known || g_cl.state < NET_COLI_COUNTDOWN) {
        hs_pill(dl, F, s * 0.8f, top.x, top.y, CT("REDONDEL LIBRE: la mesa de apuestas arma una pelea", "THE PIT IS FREE: the betting table sets up a fight"), IM_COL32(30, 20, 10, 220), IM_COL32(255, 220, 140, 255), 1);
        return;
    }
    if (g_cl.state == NET_COLI_SET) {
        for (int k = 0; k < 2; k++) {
            int av = g_cl_look[k].ip == g_cl.ip[k] ? g_cl_look[k].av : hm_avatar_of(g_cl.ip[k]);
            uint32_t code = g_cl_look[k].ip == g_cl.ip[k] ? g_cl_look[k].code : 0;
            if (g_hmr[0].chars > 0) av = ((av % g_hmr[0].chars) + g_hmr[0].chars) % g_hmr[0].chars;
            float bob = sinf((float)now * 7 + k * 2.1f) * 3.0f;
            ImVec2 feet = S(cx + (k ? 20 : -20) + (k ? -bob : bob), cy + 10);
            dl->AddCircleFilled(ImVec2(feet.x, feet.y - z), 5 * z, IM_COL32(0, 0, 0, 70), 12);
            hm_sprite(dl, ctex, cw, ch, av, k ? 2 : 0, 1, (int)(now * 10) % 6, feet, z, 32, IM_COL32(255, 255, 255, 255), code);
            float ns = 3.2f * z; if (ns < H * 0.02f) ns = H * 0.02f;
            char nm[40]; hs_fit(nm, sizeof nm, f, ns, 70 * z, g_cl.name[k]);
            hs_pill(dl, f, ns, feet.x + (k ? 14 : -14) * z, feet.y - 38 * z, nm, k ? IM_COL32(30, 60, 150, 230) : IM_COL32(150, 30, 40, 230), IM_COL32(255, 255, 255, 255), 1);
        }
        snprintf(t, sizeof t, "%s  %d - %d  %s", g_cl.name[0], g_cl.score[0], g_cl.score[1], g_cl.name[1]);
    } else { char cd[16]; cl_mmss(cd, sizeof cd, g_cl.left); snprintf(t, sizeof t, CT("%s vs %s   EMPIEZA EN %s", "%s vs %s   STARTS IN %s"), g_cl.name[0], g_cl.name[1], cd); }
    float g = hs_pulse(3);
    hs_pill(dl, F, s * (1.0f + 0.03f * g), top.x, top.y, t, IM_COL32(60, 30, 6, 235), IM_COL32(255, 220, 140, 255), 1);
    snprintf(t, sizeof t, CT("a %d games  -  pozo: %d / %d  -  A en el REDONDEL: apostar, ver", "first to %d  -  pool: %d / %d  -  A at the PIT: bet, watch"), g_cl.ft, g_cl.pool[0], g_cl.pool[1]);
    hs_pill(dl, f, s * 0.55f, top.x, top.y + s * 1.25f, t, IM_COL32(20, 14, 8, 220), IM_COL32(235, 238, 248, 255), 1);
}
