#include <time.h>                                      /* (2026-12-05) the start time, in this PC's own time */
/* tourney_screen.inc - (2026-12-05, owner) THE TOURNAMENT SCREEN, included by menu.cpp after the Ranked Room's screen
 * (it draws with the same hs_* helpers, the game's font and pictures).
 *
 * Opened by the main menu's side-panel item "Tournament" (the old Local Wireless: match_start.c tourney_button), by
 * Capture / F3 while this player is in a tournament, and by itself on the main menu when this player's set (or its next
 * game) is ready. The lobby runs the tournament (tools/net/tournament.py, lobby 2.6): double elimination, best of 3 (top 8
 * and the finals best of 5), 3 stocks, 7:00, items off, the 8 legal stages; the games count for the ranking.
 *
 * Four tabs (L / R):
 *   MY SET    the tournaments (A: look at one; the owner: Y creates one), sign up / check in, and this player's set: the
 *             stage strikes (game 1: 1-2-1 on the 5 starters), then the winner bans and the loser picks; the fighter (X);
 *             + ready. When both are ready the game goes from the main menu straight to the fight (net_tourney_start).
 *             Y: report a problem (lag, wrong stage or rules, cheating, other) to the organizer.
 *             (2026-12-06, lobby 2.9) a game cut by a disconnection or a desync: A play it again (both must), X dispute it
 *             (the organizer or a mod decides; nobody online or nobody in 5 min: the lobby's rule by the stocks and who
 *             cut it). A set with spectators waits up to a minute for them to be back on the main menu.
 *   BRACKET   the whole bracket as a tree: winners on top (red), losers below (blue), the grand final on the right; the
 *             sets being played pulse LIVE with their game and stage; lines join each set to the one its winner went to;
 *             this player's path is gold, X lights the path of a player of the set under the cursor. D-pad / stick:
 *             move between the sets; ZL / ZR (mouse wheel): zoom; mouse drag: pan; A: the set's games.
 *   PLAYERS   everyone with medal, rating and where they are (Winners, Losers, out and their place, champion).
 *   ORGANIZER (the organizer only) open the check-in, start, cancel; the sets waiting for a decision (disputes, problems,
 *             a held game, a cut game): give the game to one player, or play it again. Its mods (the organizer names
 *             them on the web page) see it as MOD while a set waits for them, with only the sets. */
static NetTourney g_ts;                                 /* (big: static) the lobby's last word */
enum { TT_SET = 0, TT_BRACKET, TT_PLAYERS, TT_ORG };
enum { TA_NONE = 0, TA_WITHDRAW, TA_START, TA_CANCEL, TA_DQ, TA_CHECKIN_OPEN, TA_LEAVE_SET, TA_SETWIN };
/* (2026-12-16, owner: "yo como admin desde el juego deberia de poder poner quien gano y a quien darle dq en el torneo")
 * TA_SETWIN: the organizer gives set g_tt_ask_set to side g_tt_ask_arg (the other one: DQ of that set only) */
static int g_tt_ask_set = -1;
static int tt_is_org(const NetTourney *t);
static int tt_open_set_of(const NetTourney *t, int e) {     /* the index of entrant e's set to play now (ready / playing), -1 none */
    for (int i = 0; e >= 0 && i < t->nsets; i++) {
        const NetTourneySet *s = &t->sets[i];
        if ((s->p[0] == e || s->p[1] == e) && s->p[0] >= 0 && s->p[1] >= 0 && (!strcmp(s->state, "ready") || !strcmp(s->state, "playing"))) return i;
    }
    return -1;
}
static int tt_can_give(const NetTourney *t, const NetTourneySet *s) {     /* the organizer may give this set to a player */
    return tt_is_org(t) && s->p[0] >= 0 && s->p[1] >= 0 && (!strcmp(s->state, "ready") || !strcmp(s->state, "playing")) && !strcmp(t->tstate, "running");
}
/* (2026-12-12, owner: "un modo torneo que cuando lo estes creando podas elegir entre este o el otro") Create: after the
 * name, the format (g_tt_fmt 1: the bracket or the arena; 2: the arena's duration), then the tournament is made */
static int g_tt_fmt, g_tt_fmt_at, g_tt_dur = 2;
static const int k_tt_dur_min[3] = {60, 120, 180};
static int tt_arena_item(const NetTourney *t) {         /* the list's item of the tournament looked at when it is an arena, else -1 */
    for (int i = 0; i < t->n; i++) if (t->list[i].id == t->focus && t->l_arena[i]) return i;
    return -1;
}
static void tt_span(char *out, size_t n, long long secs) {      /* "2 h 13 min", "45 min", "50 s" */
    if (secs >= 3600) snprintf(out, n, "%lld h %02lld min", secs / 3600, secs % 3600 / 60);
    else if (secs >= 60) snprintf(out, n, "%lld min", (secs + 59) / 60);
    else snprintf(out, n, "%lld s", secs < 0 ? 0 : secs);
}
static int g_tt_arm = -1, g_tt_arm_n = -1;              /* (2026-12-10, owner: a stage struck by mistake) a strike / ban waits for a second A: the stage armed, at this count of struck */
static int g_tt_tab, g_tt_row, g_tt_stage_at, g_tt_pick_open, g_tt_pick_at, g_tt_prob_open, g_tt_prob_at, g_tt_dec = -1, g_tt_dec_at, g_tt_ask, g_tt_ask_arg;
static int g_tt_prow, g_tt_orow;                        /* the players' and the organizer's rows */
static char g_tt_fighter[24];                           /* the fighter chosen here (a k_hall_fighters id; "" none) */
static int g_tt_ctl_open;                               /* (2026-12-06, owner) the controls list (the Ranked Room's name tags: g_hs_ctl_*) */
static int g_tb_sel = -1, g_tb_detail, g_tb_hl = -1;    /* bracket: the set under the cursor (index in g_ts.sets), its games shown, the entrant whose path is lit (-1: this player) */
static float g_tb_cx, g_tb_cy, g_tb_zoom = 1.0f; static int g_tb_cam_ok, g_tb_free;      /* the camera (bracket units), the zoom; g_tb_free: moved by the mouse */
static volatile LONG g_tt_req, g_tt_create_busy, g_tt_create_done;      /* (g_tt_toggle: menu.cpp, F3 / Capture) */
static char g_tt_create_name[40];
static int g_tt_seen_set = -2, g_tt_seen_game = -1, g_tt_after_game;
static int g_tt_watch_room;                             /* (2026-12-15) the watched game was gone to from the rooms: back to them after it */
/* (2026-12-11, Lenzzz) a new rival straight after a set: a gold line on the set's screen for 15 s from when it is first seen */
static int g_tt_new_set = -1, g_tt_last_set = -2; static ULONGLONG g_tt_new_until; static char g_tt_prev_opp[33], g_tt_last_opp[33];
static char g_tt_toast[160]; static double g_tt_toast_t;

static void tt_toast(const char *t) { snprintf(g_tt_toast, sizeof g_tt_toast, "%s", t); g_tt_toast_t = ImGui::GetTime(); }
static void tourney_screen_show(int on, const char *why) {
    if (on == (g_t_open != 0)) return;
    InterlockedExchange(&g_t_open, on ? 1 : 0);
    InterlockedExchange(&g_guard, 1);                    /* (closing: nothing reaches the game until every button is up) */
    if (!on) g_closed_at = g_frame;
    g_tt_pick_open = g_tt_prob_open = g_tt_ctl_open = 0; g_tt_dec = -1; g_tt_ask = TA_NONE; g_tb_detail = 0;
    if (!on && (!strcmp(why, "B") || !strcmp(why, "-"))) { if (g_hm_tsit) hm_tback(); else if (g_tt_from_map) hm_map_back("the Tournament screen closed: back to the map"); else if (g_hall_stay && net_hall_member() && !net_tourney_in_match()) hall_screen_show(1, "the Tournament screen closed: back to the room"); }      /* (2026-12-16) opened with its button from the rooms: back to them at once, never the main menu */      /* (2026-12-14) seated at its Tournament Room station: back to the seat on the map; (2026-12-16) opened from the map: back to it */
    if (!on) g_tt_tv = g_tt_from_map = 0;
    if (on) { net_tourney_get(&g_ts); g_tt_tab = g_tt_tv && !(g_ts.focus && (!strcmp(g_ts.tstate, "signup") || !strcmp(g_ts.tstate, "checkin"))) ? TT_BRACKET : TT_SET; }
    if (on && g_tt_tv && !g_ts.focus) {                 /* (2026-12-16) the BRACKET TV: on the player's own tournament, else the first one going on */
        int id = g_ts.own_id;
        for (int i = 0; !id && i < g_ts.n; i++) if (!strcmp(g_ts.list[i].state, "running")) id = g_ts.list[i].id;
        if (!id && g_ts.n) id = g_ts.list[0].id;
        if (id) net_tourney_look(id);
    }
    if (on && !g_tt_tv && !g_ts.focus && !(g_ts.set >= 0 || (g_ts.own_id && strcmp(g_ts.own_state, "done") && strcmp(g_ts.own_state, "cancelled"))))
        for (int i = 0; i < g_ts.nads && i < NET_ADS; i++) if (g_ts.ads[i].tid) { net_tourney_look(g_ts.ads[i].tid); break; }      /* (2026-12-08) on the banner's tournament: A signs up */
    printf("menu: tournament screen %s (%s)\n", on ? "opened" : "closed", why); fflush(stdout);
}
extern "C" int menu_tourney_open(void) {                /* any thread (match_start.c: the side panel's Tournament item): 1 = the screen opens */
    if (g_enabled <= 0) return 0;
    InterlockedIncrement(&g_tt_req);
    return 1;
}
/* (2026-12-13, owner: "no deberia de abrir una match de torneo las money matches deberia de ser una match completamente
 * aparte"; he chose "its own screen" over a second set engine) a moneymatch's set shows as its own MONEYMATCH screen: its
 * title, the rival, best of and coins, no tabs, bracket, players or tournament words. The set's steps (strikes, bans,
 * fighter, ready, problems) are the same code as a tournament set's. 1: the set looked at is this player's moneymatch;
 * *coins: its stake (0 unknown: the name is cut at 32 bytes, so the Ranked Room's last word is asked first). */
static int tt_coli(const NetTourney *t) { return t->known && t->own_id && t->own_id == t->focus && !strncmp(t->own_name, "Coliseo:", 8); }      /* (2026-12-15) the Coliseo's set: a moneymatch first to N */
static int tt_money(const NetTourney *t, int *coins) {
    if (tt_coli(t)) { if (coins) { static NetColi c; *coins = net_coli_state(&c) ? c.coins : 0; } return 1; }
    if (!t->known || !t->own_id || t->own_id != t->focus || strncmp(t->own_name, "Moneymatch:", 11)) return 0;
    if (coins) {
        static NetHall h; net_hall_get(&h);
        const char *p = strrchr(t->own_name, '(');
        *coins = h.mm_known && h.mm_coins > 0 ? h.mm_coins : p && strchr(p, ')') ? atoi(p + 1) : 0;
    }
    return 1;
}
static int tt_in(const NetTourney *t) {                 /* this player is in a tournament that is not over */
    return t->known && (t->set >= 0 || (t->own_id && strcmp(t->own_state, "done") && strcmp(t->own_state, "cancelled")));
}
static int tt_in_now(void) { return tt_in(&g_ts); }    /* (2026-12-16) menu.cpp's F3 */
/* (2026-12-16, owner: "las views donde se elijen los sets y todo lo demas solo sale cuando estas en el set") opened from the
 * BRACKET TV, MY SET is there only to sign up or check in: the set's own screen is at its station */
static int tt_set_hidden(const NetTourney *t) {
    if (!g_tt_tv || !t->focus) return 0;
    return !((!strcmp(t->tstate, "signup") || !strcmp(t->tstate, "checkin")) && t->set < 0);
}
static void tourney_screen_show(int on, const char *why);
static void tt_back_b(const NetTourney *t) {            /* B on a tab: MY SET, or (MY SET hidden) the screen closed */
    if (tt_set_hidden(t)) tourney_screen_show(0, "B"); else g_tt_tab = TT_SET;
}
extern "C" int match_start_on_main_menu(void);           /* match_start.c */
extern "C" int nnro_fighter_modules(void);               /* nnro.c: the fighters' script modules loaded now */

/* ---- small helpers */
static uint64_t tt_chara_value(const char *id) {       /* "mario" -> its ui_chara value (as net_hall_pick_set) */
    if (!strcmp(id, "ptrainer")) id = "pzenigame";      /* (2026-12-06) the select panel is no fighter (the match got Mario): the trainer who starts with Squirtle, as net_hall_pick_set */
    char nm[48]; snprintf(nm, sizeof nm, "ui_chara_%s", id);
    uint32_t crc = 0xffffffffu; size_t n = strlen(nm);
    for (size_t i = 0; i < n; i++) { crc ^= (uint8_t)nm[i]; for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1))); }
    return 0xc100000000000000ull | ((uint64_t)n << 32) | (uint32_t)~crc;
}
static int tt_fighter_of(uint64_t v) {                  /* the k_hall_fighters index of a ui_chara value, -1 unknown */
    if (!v) return -1;
    static uint64_t vals[HALL_FIGHTERS]; static int done;
    if (!done) { for (int i = 0; i < HALL_FIGHTERS; i++) vals[i] = tt_chara_value(k_hall_fighters[i].id); done = 1; }
    for (int i = 0; i < HALL_FIGHTERS; i++) if (vals[i] == v) return i;
    return -1;
}
static const char *tt_fighter_name(int i) { return i >= 0 && i < HALL_FIGHTERS ? k_hall_fighters[i].name : "?"; }
static int tt_rank(int rating) {                        /* the medal a rating is worth by itself (tools/net/ladder.py rank_of_rating) */
    if (rating <= 0) return NET_RANK_PLACEMENT;
    if (rating >= 2100) return NET_RANK_GRAN_MAESTRO;
    if (rating >= 1950) return NET_RANK_MAESTRO;
    int d = (rating - 1050) / 50; if (d < 0) d = 0; if (d > NET_RANK_LAST_DIV - NET_RANK_FIRST) d = NET_RANK_LAST_DIV - NET_RANK_FIRST;
    return NET_RANK_FIRST + d;
}
static const char *tt_ename(const NetTourney *t, int e) {
    if (e == -1) return "(bye)";
    if (e < 0 || e >= t->nent) return "To be decided";
    return t->ent[e].name;
}
static int tt_erating(const NetTourney *t, int e) { return e >= 0 && e < t->nent ? t->ent[e].rating : -1; }
static int tt_find_ent(const NetTourney *t, const char *name) { for (int i = 0; i < t->nent; i++) if (!strcmp(t->ent[i].name, name)) return i; return -1; }
static int tt_max_round(const NetTourney *t, char br) { int m = 0; for (int i = 0; i < t->nsets; i++) if (t->sets[i].br == br && t->sets[i].round > m) m = t->sets[i].round; return m; }
static void tt_round_name(const NetTourney *t, char br, int round, char *out, size_t n) {
    int last = tt_max_round(t, br);
    if (br == 'G') { snprintf(out, n, round > 1 ? "Grand Final (reset)" : "Grand Final"); return; }
    const char *side = br == 'L' ? "Losers" : "Winners";
    if (round == last) snprintf(out, n, "%s Final", side);
    else if (round == last - 1) snprintf(out, n, "%s Semis", side);
    else if (round == last - 2 && br == 'W') snprintf(out, n, "%s Quarters", side);
    else snprintf(out, n, "%s Round %d", side, round);
}
static const char *tt_ord(int n) {                      /* 1st, 2nd, 3rd, 4th, 5th... */
    static char b[4][12]; static int k; k = (k + 1) & 3;
    int t = n % 100, u = n % 10;
    snprintf(b[k], sizeof b[k], "%d%s", n, (t >= 11 && t <= 13) ? "th" : u == 1 ? "st" : u == 2 ? "nd" : u == 3 ? "rd" : "th");
    return b[k];
}
static int tt_stage_can(const NetTourney *t, const NetTourneySet *s) {      /* (lobby 3.8) X in a set's window: on / off the stage */
    return t->can_stage && strcmp(t->tstate, "running") == 0 && s->p[0] >= 0 && s->p[1] >= 0 && s->winner < 0 && strcmp(s->state, "bye") && strcmp(s->state, "done");
}
static int tt_is_org(const NetTourney *t) {             /* this player organizes the tournament looked at */
    for (int i = 0; i < t->n; i++) if (t->list[i].id == t->focus) return t->list[i].organizer;
    return 0;
}
static int tt_place_of(const NetTourney *t, int e) { for (int i = 0; i < t->nplaces; i++) if (t->places[i][1] == e) return t->places[i][0]; return 0; }
static int tt_live_of(const NetTourney *t, int e) { for (int i = 0; i < t->nsets; i++) if (t->sets[i].live && (t->sets[i].p[0] == e || t->sets[i].p[1] == e)) return i; return -1; }
static int tt_lost_once(const NetTourney *t, int e) {
    for (int i = 0; i < t->nsets; i++) { const NetTourneySet *s = &t->sets[i];
        if ((s->p[0] == e || s->p[1] == e) && s->winner >= 0 && s->winner != e && strcmp(s->state, "bye")) return 1; }
    return 0;
}
static const char *tt_status_of(const NetTourney *t, int e, ImU32 *col) {      /* where entrant e is now */
    static char b[48];
    if (e >= 0 && e < t->nent && t->ent[e].dq) { *col = IM_COL32(150, 150, 165, 255); return "Disqualified"; }
    int pl = tt_place_of(t, e);
    if (pl == 1) { *col = IM_COL32(255, 200, 60, 255); return "CHAMPION"; }
    if (pl) { *col = IM_COL32(170, 170, 190, 255); snprintf(b, sizeof b, "Out - %s place", tt_ord(pl)); return b; }
    if (!strcmp(t->tstate, "signup") || !strcmp(t->tstate, "checkin")) { *col = IM_COL32(120, 200, 255, 255); return "Signed up"; }
    int live = tt_live_of(t, e) >= 0;
    if (tt_lost_once(t, e)) { *col = IM_COL32(80, 160, 255, 255); return live ? "Losers - playing now" : "Losers bracket"; }
    *col = IM_COL32(255, 96, 96, 255); return live ? "Winners - playing now" : "Winners bracket";
}
static DWORD WINAPI tt_create_thread(LPVOID) {
    wchar_t out[40] = L"";
    int r = osk_run(L"New tournament", L"Its name (the players see it)", L"Weekly", 32, 1, 0, out);
    if (r == 1) WideCharToMultiByte(CP_UTF8, 0, out, -1, g_tt_create_name, sizeof g_tt_create_name, NULL, NULL);
    InterlockedExchange(&g_tt_create_done, r == 1 ? 1 : 2);
    InterlockedExchange(&g_tt_create_busy, 0);
    return 0;
}

/* (2026-12-18, owner: "poner un chat para que los jugadores que estan jugando se puedan comunicar y resolver problemas
 * entre ellos") the chat of this player's set (lobby 3.19): its box in MY SET, typed with T (keyboard) or the right stick's
 * click on the on-screen keyboard */
static int g_tt_test_reported;                         /* (test: SSBU_TOURNEY_TEST_PROBLEM reported its game once) */
static volatile LONG g_tt_chat_busy;                   /* (g_tt_chat_req: menu.cpp, the T key) */
static DWORD WINAPI tt_chat_thread(LPVOID) {
    wchar_t out[100] = L""; char u[256] = "";
    int r = osk_run(L"Chat del set", L"Mensaje para tu rival", L"", 80, 1, 0, out);
    if (r == 1) { WideCharToMultiByte(CP_UTF8, 0, out, -1, u, sizeof u, NULL, NULL); u[80] = 0; if (u[0]) net_tourney_chat(u); }
    InterlockedExchange(&g_tt_chat_busy, 0);
    return 0;
}
static void tt_chat_type(void) {
    if (osk_active() || InterlockedCompareExchange(&g_tt_chat_busy, 1, 0)) return;
    HANDLE th = CreateThread(NULL, 0, tt_chat_thread, NULL, 0, NULL);
    if (th) CloseHandle(th); else InterlockedExchange(&g_tt_chat_busy, 0);
}

/* ---- the bracket's layout: a column per round; winners above, losers below, the grand final at the right (bracket units) */
#define TB_CW 230.0f
#define TB_CH 58.0f
#define TB_GAP 70.0f
#define TB_ROWGAP 18.0f
typedef struct { float x, y; int shown; } TbPos;
static TbPos g_tb_pos[NET_T_SETS];
static float g_tb_wtop, g_tb_wbot, g_tb_ltop, g_tb_lbot, g_tb_right;
static int tb_shown(const NetTourneySet *s) {           /* not the byes, not a grand-final reset that is not needed */
    if (!strcmp(s->state, "skipped")) return 0;
    if (s->p[0] == -1 || s->p[1] == -1 || !strcmp(s->state, "bye")) return 0;
    return 1;
}
static void tb_layout(const NetTourney *t) {
    memset(g_tb_pos, 0, sizeof g_tb_pos);
    int wr = tt_max_round(t, 'W'), lr = tt_max_round(t, 'L');
    int most_w = 1, most_l = 1;
    for (int r = 1; r <= wr; r++) { int n = 0; for (int i = 0; i < t->nsets; i++) if (t->sets[i].br == 'W' && t->sets[i].round == r && tb_shown(&t->sets[i])) n++; if (n > most_w) most_w = n; }
    for (int r = 1; r <= lr; r++) { int n = 0; for (int i = 0; i < t->nsets; i++) if (t->sets[i].br == 'L' && t->sets[i].round == r && tb_shown(&t->sets[i])) n++; if (n > most_l) most_l = n; }
    float wh = most_w * (TB_CH + TB_ROWGAP), lh = most_l * (TB_CH + TB_ROWGAP);
    g_tb_wtop = 0; g_tb_wbot = wh; g_tb_ltop = wh + 110.0f; g_tb_lbot = g_tb_ltop + (lr ? lh : 0);
    for (int pass = 0; pass < 2; pass++) {
        char br = pass ? 'L' : 'W'; int rr = pass ? lr : wr; float top = pass ? g_tb_ltop : g_tb_wtop, h = pass ? lh : wh;
        for (int r = 1; r <= rr; r++) {
            int idx[NET_T_SETS], n = 0;
            for (int i = 0; i < t->nsets; i++) if (t->sets[i].br == br && t->sets[i].round == r && tb_shown(&t->sets[i])) idx[n++] = i;
            for (int j = 0; j < n; j++) {
                TbPos *p = &g_tb_pos[idx[j]];
                p->x = (r - 1) * (TB_CW + TB_GAP); p->y = top + (j + 0.5f) * h / n - TB_CH * 0.5f; p->shown = 1;
            }
        }
    }
    float gx = (wr > lr ? wr : lr) * (TB_CW + TB_GAP), wf = -1, lf = -1;
    for (int i = 0; i < t->nsets; i++) if (g_tb_pos[i].shown) {
        if (t->sets[i].br == 'W' && t->sets[i].round == wr) wf = g_tb_pos[i].y;
        if (t->sets[i].br == 'L' && t->sets[i].round == lr) lf = g_tb_pos[i].y;
    }
    float gy = wf >= 0 && lf >= 0 ? (wf + lf) * 0.5f : wf >= 0 ? wf : 0;
    g_tb_right = gx;
    for (int i = 0; i < t->nsets; i++) if (t->sets[i].br == 'G' && tb_shown(&t->sets[i])) {
        g_tb_pos[i].x = gx + (t->sets[i].round - 1) * (TB_CW + TB_GAP); g_tb_pos[i].y = gy; g_tb_pos[i].shown = 1;
        if (g_tb_pos[i].x > g_tb_right) g_tb_right = g_tb_pos[i].x;
    }
}
static int tb_next_of(const NetTourney *t, int i) {    /* the set the winner of set i went to (-1 none) */
    const NetTourneySet *s = &t->sets[i];
    if (s->winner < 0) return -1;
    int best = -1;
    for (int k = 0; k < t->nsets; k++) {
        const NetTourneySet *o = &t->sets[k];
        if (k == i || !g_tb_pos[k].shown || (o->p[0] != s->winner && o->p[1] != s->winner)) continue;
        int later = (o->br == s->br && o->round > s->round) || (o->br == 'G' && s->br != 'G');
        if (!later) continue;
        if (best < 0 || (t->sets[best].br != s->br && o->br == s->br) || (t->sets[best].br == o->br && o->round < t->sets[best].round)) best = k;
    }
    return best;
}
static int tb_has(const NetTourneySet *s, int e) { return e >= 0 && (s->p[0] == e || s->p[1] == e); }
/* (2026-12-05, lobby 2.7) watching a set from the bracket: Y on a LIVE set (again: stop) */
static int tt_watching(const NetTourney *t, const NetTourneySet *s) { return t->w_tid && t->w_tid == t->focus && t->w_set == s->id; }
static void tt_watch_toggle(const NetTourney *t, const NetTourneySet *s) {
    if (tt_watching(t, s)) { net_tourney_watch(t->focus, -1); tt_toast("You stopped watching this set."); printf("menu: tournament screen: stop watching set %d\n", s->id); fflush(stdout); return; }
    if (t->set >= 0) { tt_toast("You have a set to play: watch the others after it."); return; }
    if (tb_has(s, t->me)) { tt_toast("You play this set."); return; }
    if (!s->live) { tt_toast("Only a set being played (LIVE) can be watched."); return; }
    net_tourney_watch(t->focus, s->id);
    tt_toast("Watching: your game goes to their next game by itself.");
    printf("menu: tournament screen: watch set %d\n", s->id); fflush(stdout);
}
static void tb_move(const NetTourney *t, int dx, int dy) {      /* the cursor to the nearest set in that direction */
    if (g_tb_sel < 0 || g_tb_sel >= t->nsets || !g_tb_pos[g_tb_sel].shown) { for (int i = 0; i < t->nsets; i++) if (g_tb_pos[i].shown) { g_tb_sel = i; break; } return; }
    const TbPos *c = &g_tb_pos[g_tb_sel]; int best = -1; float bd = 1e30f;
    for (int i = 0; i < t->nsets; i++) {
        if (i == g_tb_sel || !g_tb_pos[i].shown) continue;
        float ddx = g_tb_pos[i].x - c->x, ddy = g_tb_pos[i].y - c->y;
        if (dx && (dx > 0 ? ddx <= 1 : ddx >= -1)) continue;
        if (dy && (dy > 0 ? ddy <= 1 : ddy >= -1)) continue;
        float d = dx ? fabsf(ddx) + fabsf(ddy) * 2.5f : fabsf(ddy) + fabsf(ddx) * 2.5f;
        if (d < bd) { bd = d; best = i; }
    }
    if (best >= 0) { g_tb_sel = best; g_tb_free = 0; }
}

/* (2026-12-06, owner: "in tournaments the players could not choose their controls") the name-tag profile, as in the Ranked
 * Room: the same list (hall_profiles), the same remembered choice per fighter (hall_controls.txt), the same net_hall_ctl()
 * that match_start.c puts on player 1's panel (each game's own controls go to the other in the handshake) */
static void tt_ctl_list(void) {
    hall_ctl_load();
    g_tt_ctl_open = 1; g_hs_ctl_at = 0;
    for (int i = 0; i < g_hs_ctl_n; i++) if (g_hs_ctl_idx[i] == net_hall_ctl()) g_hs_ctl_at = i + 1;
}
static void tt_ctl_for_fighter(const char *fighter) {   /* the fighter's remembered controls; none remembered: the list */
    char nm[64];
    hall_ctl_load();
    if (hall_ctl_saved(fighter, nm, sizeof nm)) {
        if (!nm[0]) { net_hall_ctl_set(-1, ""); return; }
        for (int i = 0; i < g_hs_ctl_n; i++) if (!strcmp(g_hs_ctl_names[i], nm)) { net_hall_ctl_set(g_hs_ctl_idx[i], nm); return; }
    }
    if (g_hs_ctl_n > 0) tt_ctl_list();                  /* (no name tag in the save: nothing to choose) */
}

/* ---------------------------------------------------------------- the keys */
/* (2026-12-18, owner: "para ir a torneos nunca nos salimos de esas views"; his choice: the main menu's Tournament screen
 * is gone, one way in) the Tournament screen asked for by a player who is NOT in the rooms (its button, F3 / Capture, its
 * set ready, a game over): this game joins the Ranked Room, goes to the Tournament Room and the screen opens there, a
 * panel over the map. In the rooms' list view: the map first. tt_open: 1 = on its way (or open). A game that cannot use
 * the rooms (offline, an old program, no map art, 8 s without getting in): the screen as before, nobody is locked out. */
static ULONGLONG g_tt_room_want; static char g_tt_room_why[64];
int ver_rr_blocked(void);                               /* menu.cpp: this game program is too old for the Ranked Room */
static void tt_open(const char *why) {
    if (net_hall_member()) {
        if (g_hm_view != 1 && hm_ready()) hm_set_view(1, "the Tournament panel");
        if (g_hall_open) hall_screen_show(0, "the Tournament panel");
        if (hm_ready()) g_hall_stay = 1;
        tourney_screen_show(1, why); return;
    }
    if (g_tt_room_want) return;
    if (net_online() <= 0 || ver_rr_blocked() || !hm_ready() || !hm_troom_ready()) { tourney_screen_show(1, why); return; }
    if (!gfx_hall()) gfx_set_hall(1);
    net_hall_op(NET_HALL_MAKE, 0, "");
    g_tt_room_want = GetTickCount64(); snprintf(g_tt_room_why, sizeof g_tt_room_why, "%s", why);
    printf("menu: tournament: asked for outside the rooms (%s): joining the Ranked Room, then the Tournament Room%c", why, 10); fflush(stdout);
}
static void tt_room_arrive(int fight) {                /* (every frame) */
    if (!g_tt_room_want) return;
    if (fight || g_t_open) { g_tt_room_want = 0; return; }
    if (net_hall_member() && hm_ready()) {
        g_tt_room_want = 0;
        NetTourney tn; net_tourney_peek(&tn);
        if (hm_troom_go("the Tournament screen: its room")) {
            if (tn.known && tn.set >= 0 && hm_tflow() && (hm_go_station("the Tournament screen") || g_hm_auto_want || g_hm_auto)) return;      /* (a set to play: the map walks this player to its station, the panel opens there) */
            hall_screen_show(0, "the Tournament panel"); g_hall_stay = 1; g_tt_from_map = 1;
        }
        tourney_screen_show(1, g_tt_room_why);
    } else if (GetTickCount64() - g_tt_room_want > 8000) {
        g_tt_room_want = 0; printf("menu: tournament: not in the rooms after 8 s: the screen over the main menu%c", 10); fflush(stdout);
        tourney_screen_show(1, g_tt_room_why);
    }
}
static void tourney_screen_tick(uint64_t b, uint64_t down) {
    {   /* (2026-12-16, owner) F1 opens OVER the Tournament screen (it stays open behind F1): nothing of the pad reaches it,
         * and after F1 closes not until every button is up */
        static int cov_was, cov_wait; int cov = g_open && g_t_open;
        if (cov && !cov_was) { printf("menu: tournament screen: F1 opened over it (it stays, without keys)%c", 10); fflush(stdout); }
        if (!cov && cov_was) { cov_wait = 1; printf("menu: tournament screen: F1 closed: its keys again%c", 10); fflush(stdout); }
        cov_was = cov;
        if (cov) { b = 0; down = 0; }
        else if (cov_wait) { if (b == 0) cov_wait = 0; b = 0; down = 0; }
    }
    static int peek_n;
    if (g_t_open) net_tourney_get(&g_ts); else if ((++peek_n % 15) == 0) net_tourney_peek(&g_ts);
    NetTourney &t = g_ts;
    hm_tsit_keep();                                     /* (2026-12-14) seated at a Tournament Room station: still there for the others */
    /* (2026-12-06, Fumino) the FighterManager's ready-go stays set after a local fight left from the pause menu: the screen
     * closed at once ("a fight began") on every Tournament press. A fight needs its fighters' script modules loaded too. */
    int fight = rbg_score_slot() >= 0 || (dm_fight_on() && nnro_fighter_modules() > 0);
    int asked = InterlockedExchange(&g_tt_req, 0) > 0, ask_now = InterlockedExchange(&g_t_open_ask, 0) != 0, toggle = 0;
    for (LONG k = InterlockedExchange(&g_tt_toggle, 0); k > 0; k--) toggle ^= 1;
    tt_room_arrive(fight);
    int chat_key = InterlockedExchange(&g_tt_chat_req, 0) != 0;      /* (T: only this frame, never kept for later) */
    if (!fight && match_start_on_main_menu() && !osk_active()) {      /* (2026-12-18, owner) "a set needs a mod": only out of a fight */
        char note[200];
        if (net_tourney_staff_note(note, sizeof note, 1)) {
            char who[120], m[300]; const char *co = strstr(note, ": ");
            snprintf(who, sizeof who, "%.*s", co ? (int)(co - note) : 110, note);
            snprintf(m, sizeof m, "UN SET NECESITA UN MOD:\n%s\nAbre TORNEO > ORGANIZER para decidir.", who);
            menu_popup("TORNEO", m);
            printf("menu: tournament: a set waits for a mod: shown now (%s)\n", who); fflush(stdout);
        }
    }
    if (asked && !g_open) { if (g_hall_open) hall_screen_show(0, "the Tournament button"); tt_open("the Tournament button"); down = 0; }
    if (ask_now && !g_open && !g_hall_open && !fight) { tt_open("the start was cancelled"); down = 0; }
    if (toggle) { if (g_t_open) tourney_screen_show(0, "asked"); else if (!g_open && !g_hall_open && !fight) { tt_open("asked"); down = 0; } }
    /* (2026-12-18, owner: the tournament started with his panel open and he walked about) a set to play and this player
     * not at its station: the panel closes and the avatar walks there by itself (hm_go_station: once per game) */
    if (g_t_open && !g_open && !fight && t.known && t.set >= 0 && net_hall_member() && hm_ready() && hm_tflow() && g_hm_tsit != hm_tflow()
        && !rbn_hs_waiting() && !net_tourney_in_match() && match_start_on_main_menu() && hm_go_station("the set is ready: the panel closes")) {
        tourney_screen_show(0, "walking to the set's station"); return;
    }
    {   static int was_match;                           /* (a game just ended: the screen once the main menu is back) */
        int im = net_tourney_in_match();
        if (was_match && !im) g_tt_after_game = 1;
        was_match = im;
    }
    if (g_tt_after_game && g_tt_watch_room && g_hall_open) g_tt_after_game = g_tt_watch_room = 0;      /* (the rooms opened again by themselves) */
    /* (2026-12-18, the two-bot test: after the first game both sat on the map for ever) a set's game played WITHOUT leaving
     * the room: after the results the room's map is back by itself (menu.cpp: "the results are over"), and everything
     * below waits for a closed room. The set goes on: to its station (the panel opens when the avatar sits), or the panel
     * at once when it sits there already. The set over: the Tournament Room, its map. */
    if (g_tt_after_game && !g_tt_watch_room && g_hall_open && !g_t_open && !g_open && !fight && t.known && net_hall_member() && hm_ready()
        && !rbn_hs_waiting() && !net_tourney_in_match() && !nnhid_pilot_on() && match_start_on_main_menu()) {
        g_tt_after_game = 0;
        if (t.set >= 0) {
            hm_troom_go("a tournament game is over: the set goes on");
            if (!(hm_tflow() && g_hm_tsit != hm_tflow() && hm_go_station("the set's next game"))) tt_open("a tournament game is over: the set goes on");
        } else if (!t.w_tid) {
            if (hm_troom_go("a tournament set is over: back to the Tournament Room")) hs_toast("YOUR SET IS OVER: the BRACKET TV here shows what comes next", IM_COL32(255, 196, 60, 255));
        }
    }
    if (!g_t_open && !g_open && !g_hall_open && !fight && t.known && !rbn_hs_waiting() && !net_tourney_in_match() && match_start_on_main_menu()) {
        /* (2026-12-15, owner: "cuando inicia la view te manda a main menu y no te deja en las rooms, deberias aparecer en las
         * rooms") a game WATCHED from the rooms: the rooms again after it (where this player stood), not the Tournament screen */
        if (g_tt_after_game && g_tt_watch_room && t.set < 0 && net_hall_member()) { g_tt_after_game = 0; g_tt_watch_room = 0; hall_screen_show(1, "the watched game is over: back to the rooms"); }
        else if (g_tt_after_game && t.set < 0 && !t.w_tid && hm_troom_go("a tournament set is over: back to the Tournament Room")) {      /* (2026-12-16, owner: a set over: the Tournament Room, not the main menu) */
            g_tt_after_game = 0; g_tt_watch_room = 0;
            hs_toast("YOUR SET IS OVER: the BRACKET TV here shows what comes next", IM_COL32(255, 196, 60, 255));
        }
        else if (g_tt_after_game && (tt_in(&t) || t.w_tid)) { g_tt_after_game = 0; g_tt_watch_room = 0; tt_open("a tournament game is over: back on the main menu"); }
        else if (t.set >= 0 && (t.set != g_tt_seen_set || t.game != g_tt_seen_game)) {
            if (hm_tflow() && g_hm_tsit != hm_tflow() && hm_go_station("the main menu")) {}      /* (2026-12-14) the Tournament Room: walk to the set's station and sit (once; then as before) */
            else tt_open("this player's set (or its next game) is ready");
        }
    }
    {   /* (test, 2026-12-18) SSBU_TOURNEY_TEST_WATCH=1: this game watches the first set being played, by itself */
        static const char *tw = getenv("SSBU_TOURNEY_TEST_WATCH"); static ULONGLONG wlast;
        ULONGLONG now = GetTickCount64();
        if (tw && tw[0] == '1' && t.known && now - wlast > 4000 && !fight && !net_tourney_in_match()) {
            wlast = now;
            if (!t.focus && t.n) { net_tourney_look(t.list[0].id); printf("tourney test: watcher: looking at %d%c", t.list[0].id, 10); }
            else if (t.focus && !t.w_tid && !t.pending) {
                for (int i = 0; i < t.nsets; i++) if (!strcmp(t.sets[i].state, "ready") || !strcmp(t.sets[i].state, "playing")) { net_tourney_watch(t.focus, t.sets[i].id); printf("tourney test: watcher: watching set %d%c", t.sets[i].id, 10); break; }
            }
            fflush(stdout);
        }
    }
    {   /* (test) SSBU_TOURNEY_TEST=<fighter>: this game plays its tournament by itself: signs up to the first one, strikes
         * / bans / picks the first stage left, readies with that fighter (the two-game test of the whole plumbing) */
        static const char *tst = getenv("SSBU_TOURNEY_TEST"); static ULONGLONG last;
        ULONGLONG now = GetTickCount64();
        if (tst && *tst && t.known && now - last > 1500 && !fight && !net_tourney_in_match()) {
            last = now;
            {   static const char *tc = getenv("SSBU_TOURNEY_TEST_COLOUR");      /* (test) a colour, as L / R in the grid would choose it (1..8) */
                if (tc && *tc && net_pick_colour() != atoi(tc) - 1) { net_pick_colour_set(atoi(tc) - 1); printf("tourney test: colour %d%c", atoi(tc), 10); } }
            if (!g_t_open && !g_open && !g_hall_open && !g_tt_room_want && match_start_on_main_menu() && !rbn_hs_waiting()) tt_open("test");
            static const char *torg = getenv("SSBU_TOURNEY_TEST_ORG");      /* (=1: this game organizes: makes one, starts it with 2 players) */
            if (torg && torg[0] == '1' && !t.n && t.can_create && !t.pending) { static const char *tar = getenv("SSBU_TOURNEY_TEST_ARENA"); net_tourney_create("Night Cup", 3, 5, 5, 3, 3, 10, tar && tar[0] == '1' ? 60 : 0); printf("tourney test: creating one%s%c", tar && tar[0] == '1' ? " (an arena)" : "", 10); }
            else if (torg && torg[0] == '1' && t.focus && t.is_arena && !strcmp(t.tstate, "signup") && !t.pending) { net_tourney_simple(NET_T_START, t.focus); printf("tourney test: starting the arena%c", 10); }
            else if (t.focus && t.is_arena && !strcmp(t.tstate, "running") && tt_arena_item(&t) >= 0 && t.l_me[tt_arena_item(&t)] == 0 && !t.pending) { net_tourney_simple(NET_T_SIGNUP, t.focus); printf("tourney test: entering the arena%c", 10); }
            else if (torg && torg[0] == '1' && t.focus && !strcmp(t.tstate, "signup") && t.nent >= 2 && t.me >= 0 && !t.pending) { net_tourney_simple(NET_T_START, t.focus); printf("tourney test: starting it%c", 10); }
            else if (!t.focus && t.n) { net_tourney_look(t.list[0].id); printf("tourney test: looking at %d%c", t.list[0].id, 10); }
            else if (t.focus && (!strcmp(t.tstate, "signup") || !strcmp(t.tstate, "checkin")) && t.me < 0 && !t.pending) { net_tourney_simple(NET_T_SIGNUP, t.focus); printf("tourney test: sign up%c", 10); }
            else if (t.set >= 0 && !strcmp(t.phase, "cut") && !t.pending) {
                /* (2026-12-18) the same as the rival (its choice comes as this game sees it: the same code agrees), after 20 s (the screen can be looked at); nobody chose in 45 s:
                 * again. SSBU_TOURNEY_TEST_PROBLEM: this game writes in the set's chat, then chooses 1 again, 2 "it is
                 * mine", 3 call a mod, after 30 s */
                static const char *tpr = getenv("SSBU_TOURNEY_TEST_PROBLEM");
                int rep_ = tpr && *tpr, age = t.cut_secs >= 0 ? 120 - t.cut_secs : 0;
                int want = rep_ ? (age >= 30 ? (tpr[0] == '2' ? 3 : tpr[0] == '3' ? 2 : 1) : 0)
                         : t.cut_ctheirs && age < 20 ? 0 : (t.cut_ctheirs == 1 || t.cut_ctheirs == 3 || t.cut_ctheirs == 4) ? t.cut_ctheirs : (!t.cut_ctheirs && !t.cut_cmine && age >= 45) ? 1 : 0;
                if (rep_ && g_tt_test_reported != 2 && age >= 8) { g_tt_test_reported = 2; net_tourney_chat("fue lag, lo repetimos?"); }
                else if (want && want != t.cut_cmine) { net_tourney_cut(t.focus, want); printf("tourney test: the game to agree on: choice %d (the rival's: %d)%c", want, t.cut_ctheirs, 10); }
            }
            else if (t.set >= 0 && t.mine + t.theirs > 0 && !t.pending && !strcmp(t.phase, "chars") && getenv("SSBU_TOURNEY_TEST_PROBLEM") && getenv("SSBU_TOURNEY_TEST_PROBLEM")[0] && !g_tt_test_reported) {
                g_tt_test_reported = 1; net_tourney_agree(0); printf("tourney test: reporting the game that ended (the two agree on it)%c", 10);
            }
            else if (t.set >= 0 && t.my_turn && (!strcmp(t.phase, "strike") || !strcmp(t.phase, "ban") || !strcmp(t.phase, "pick")) && !t.pending) {
                for (int i = 0; i < t.npool; i++) { int s_ = 0; for (int k = 0; k < t.nstruck; k++) if (!strcmp(t.pool[i], t.struck[k])) s_ = 1;
                    if (!s_) { net_tourney_stage(t.focus, t.set, t.pool[i]); printf("tourney test: %s %s%c", t.phase, t.pool[i], 10); break; } }
            } else if (t.set >= 0 && (!strcmp(t.phase, "chars") || !strcmp(t.phase, "go")) && !t.ready_me && !t.pending && (t.first != 2 || t.ready_them) && match_start_on_main_menu()) {
                snprintf(g_tt_fighter, sizeof g_tt_fighter, "%s", tst);
                net_tourney_ready(tt_chara_value(tst), t.first == 2); printf("tourney test: ready with %s (game %d, %d - %d)%c", tst, t.game, t.mine, t.theirs, 10);
            }
            fflush(stdout);
        }
    }
    if (g_t_open && (fight || g_hall_open)) tourney_screen_show(0, fight ? "a fight began" : "the Ranked Room opened");      /* (2026-12-16: F1 no longer closes it) */
    /* (2026-12-15) the rooms' screen is over the main menu too: a watcher walking in the rooms is ready, and its game goes
     * to the watched fight from there (before: only with the rooms closed, so A at a station of the Tournament Room never
     * went to the fight and the set's players waited their minute) */
    int room_busy = 0;                                  /* (at a Ranked Room station or in its line, or on an arcade: not taken away from it) */
    if (t.w_tid && net_hall_member()) { NetHall hh; net_hall_get(&hh); room_busy = (hh.known && hh.state != NET_HP_FREE) || g_ac_open; }
    if (t.w_tid && t.set < 0) net_tourney_watch_ready(!fight && !g_open && !room_busy && !rbn_hs_waiting() && !net_tourney_in_match() && !nnhid_pilot_on() && match_start_on_main_menu());   /* (lobby 2.9) */
    if (t.w_tid && (t.w_go || t.w_on) && t.set < 0 && !fight && !g_open && !room_busy && !rbn_hs_waiting() && !net_tourney_in_match() && match_start_on_main_menu()) {      /* (lobby 2.7) the watched set's game starts: off to watch it */
        int room = g_hall_open || net_hall_member();
        if (net_tourney_watch_start()) {
            g_tt_watch_room = room;
            if (g_t_open) tourney_screen_show(0, "the watched set's game starts: off to watch it");
            g_hall_go_t = GetTickCount64();
            if (g_hall_open) hall_screen_show(0, "the watched set's game starts: off to watch it");
            return;
        }
    }
    if (t.known && t.set >= 0 && t.set != g_tt_last_set) {
        if (g_tt_last_set >= 0) { g_tt_new_set = t.set; g_tt_new_until = 0; snprintf(g_tt_prev_opp, sizeof g_tt_prev_opp, "%s", g_tt_last_opp); }
        g_tt_last_set = t.set;
    }
    if (t.set >= 0) snprintf(g_tt_last_opp, sizeof g_tt_last_opp, "%s", t.opp);
    if (!g_t_open) return;
    if (g_tt_new_set >= 0 && g_tt_new_set == t.set && !g_tt_new_until) g_tt_new_until = GetTickCount64() + 15000;
    if (t.set >= 0) { g_tt_seen_set = t.set; g_tt_seen_game = t.game; }
    if (t.set >= 0 && t.go && !net_tourney_in_match()) {      /* both ready: the fight */
        if (rbn_hs_waiting()) { tourney_screen_show(0, "both ready: the game finds the rival now"); return; }
        if (net_tourney_start()) { tourney_screen_show(0, "both ready: off to the fight"); return; }
    }
    if (InterlockedExchange(&g_tt_create_done, 0) == 1 && g_tt_create_name[0]) { g_tt_fmt = 1; g_tt_fmt_at = 0; down = 0; }      /* (2026-12-12) its format next */
    if (g_tt_fmt) {
        if (g_tt_fmt == 1) {
            if (down & (BIT(B_UP) | BIT(B_DOWN))) g_tt_fmt_at ^= 1;
            if ((down & BIT(B_A)) && g_tt_fmt_at == 1) g_tt_fmt = 2;
            else if (down & BIT(B_A)) {
                net_tourney_create(g_tt_create_name, 3, 5, 5, 3, 3, 5, 0);     /* (2026-12-05, owner: 5 min to show up; the first set 15: the lobby's rule) */
                printf("menu: tournament screen: creating \"%s\" (a bracket: best of 3, top 8 and finals best of 5, 3 stocks, 3 bans, no-show 5 min)\n", g_tt_create_name); fflush(stdout);
                tt_toast("Creating the tournament..."); g_tt_fmt = 0;
            } else if (down & BIT(B_B)) { g_tt_fmt = 0; tt_toast("Not created."); }
        } else {
            if (down & BIT(B_LEFT)) g_tt_dur = (g_tt_dur + 2) % 3;
            if (down & BIT(B_RIGHT)) g_tt_dur = (g_tt_dur + 1) % 3;
            if (down & BIT(B_A)) {
                net_tourney_create(g_tt_create_name, 3, 3, 3, 3, 3, 5, k_tt_dur_min[g_tt_dur]);
                printf("menu: tournament screen: creating \"%s\" (an arena of %d min: best of 3, 3 stocks, 3 bans)\n", g_tt_create_name, k_tt_dur_min[g_tt_dur]); fflush(stdout);
                tt_toast("Creating the arena..."); g_tt_fmt = 0;
            } else if (down & BIT(B_B)) g_tt_fmt = 1;
        }
        return;
    }
    int org = t.focus && tt_is_org(&t), tabs = org || (t.focus && t.nflags) ? 4 : 3;      /* (lobby 2.9: a mod sees the tab while a set waits for it) */
    if (tt_money(&t, NULL)) tabs = 1;                    /* (2026-12-13) a moneymatch: its set only */
    if (g_tt_tab >= tabs) g_tt_tab = TT_SET;
    if (g_tt_tab == TT_SET && tabs > 1 && tt_set_hidden(&t)) g_tt_tab = TT_BRACKET;      /* (2026-12-16) the BRACKET TV */
    /* ---- the questions first */
    if (g_tt_ask) {
        if (down & BIT(B_A)) {
            switch (g_tt_ask) {
            case TA_WITHDRAW: net_tourney_simple(NET_T_WITHDRAW, t.focus); break;
            case TA_START: net_tourney_simple(NET_T_START, t.focus); break;
            case TA_CANCEL: net_tourney_simple(NET_T_CANCEL, t.focus); break;
            case TA_DQ: net_tourney_dq(t.focus, g_tt_ask_arg); break;
            case TA_CHECKIN_OPEN: net_tourney_simple(NET_T_OPEN_CHECKIN, t.focus); break;
            case TA_LEAVE_SET: net_tourney_simple(NET_T_LEAVE_SET, t.own_id ? t.own_id : t.focus); break;      /* (2026-12-12) */
            case TA_SETWIN: if (g_tt_ask_set >= 0) { net_tourney_result(t.focus, g_tt_ask_set, g_tt_ask_arg); tt_toast("Done: the set is given; the bracket moves on."); } break;      /* (2026-12-16) */
            }
            printf("menu: tournament screen: confirmed %d (%d)\n", g_tt_ask, g_tt_ask_arg); fflush(stdout);
            g_tt_ask = TA_NONE;
        } else if (down & BIT(B_B)) g_tt_ask = TA_NONE;
        return;
    }
    if (g_tt_ctl_open) {                                /* (2026-12-06) the controls list: row 0 = the default controls */
        int rows_ = g_hs_ctl_n + 1;
        if (down & BIT(B_UP)) g_hs_ctl_at = (g_hs_ctl_at + rows_ - 1) % rows_;
        if (down & BIT(B_DOWN)) g_hs_ctl_at = (g_hs_ctl_at + 1) % rows_;
        if (down & BIT(B_A)) {
            if (g_hs_ctl_at == 0) { net_hall_ctl_set(-1, ""); if (g_tt_fighter[0]) hall_ctl_save(g_tt_fighter, ""); }
            else { net_hall_ctl_set(g_hs_ctl_idx[g_hs_ctl_at - 1], g_hs_ctl_names[g_hs_ctl_at - 1]); if (g_tt_fighter[0]) hall_ctl_save(g_tt_fighter, g_hs_ctl_names[g_hs_ctl_at - 1]); }
            printf("menu: tournament screen: controls %s for %s\n", g_hs_ctl_at ? g_hs_ctl_names[g_hs_ctl_at - 1] : "(default)", g_tt_fighter[0] ? g_tt_fighter : "(no fighter yet)"); fflush(stdout);
            g_tt_ctl_open = 0;
        } else if (down & (BIT(B_B) | BIT(B_ZL))) g_tt_ctl_open = 0;
        return;
    }
    if (g_tt_pick_open) {                               /* the fighter grid */
        int mii_ok = 0; if (g_mii_open) { mii_ok = mii_keys(down); if (!mii_ok) return; down = BIT(B_A); }      /* (2026-12-27) a Mii Fighter: which Mii, its specials */
        int rows_ = (HALL_FIGHTERS + HALL_PICK_COLS - 1) / HALL_PICK_COLS, r = g_tt_pick_at / HALL_PICK_COLS, c = g_tt_pick_at % HALL_PICK_COLS;
        if (down & BIT(B_LEFT)) c = (c + HALL_PICK_COLS - 1) % HALL_PICK_COLS;
        if (down & BIT(B_RIGHT)) c = (c + 1) % HALL_PICK_COLS;
        if (down & BIT(B_UP)) r = (r + rows_ - 1) % rows_;
        if (down & BIT(B_DOWN)) r = (r + 1) % rows_;
        g_tt_pick_at = r * HALL_PICK_COLS + c; if (g_tt_pick_at >= HALL_FIGHTERS) g_tt_pick_at = HALL_FIGHTERS - 1;
        if (down & (BIT(B_L) | BIT(B_R)))               /* (2026-12-05, owner) L / R: the fighter's colour (2026-12-10: then its skins) */
            look_step(k_hall_fighters[g_tt_pick_at].id, (down & BIT(B_R)) ? 1 : -1, "tournament screen");
        if ((down & BIT(B_A)) && !mii_ok && mii_kind_of_id(k_hall_fighters[g_tt_pick_at].id) >= 0) { mii_open(mii_kind_of_id(k_hall_fighters[g_tt_pick_at].id)); return; }
        if (down & BIT(B_A)) {
            snprintf(g_tt_fighter, sizeof g_tt_fighter, "%s", k_hall_fighters[g_tt_pick_at].id);
            look_fix_colour(g_tt_fighter, "tournament screen");
            net_hall_pick_set(g_tt_fighter);            /* (the Ranked Room remembers it too) */
            printf("menu: tournament screen: fighter %s\n", g_tt_fighter); fflush(stdout);
            g_tt_pick_open = 0;
            tt_ctl_for_fighter(g_tt_fighter);           /* (2026-12-06) its remembered controls, or the list */
            if (t.set >= 0 && t.ready_me) net_tourney_ready(tt_chara_value(g_tt_fighter), t.first == 2);      /* (ready already: with the new one) */
        } else if (down & (BIT(B_B) | BIT(B_X))) g_tt_pick_open = 0;
        return;
    }
    if (g_tt_prob_open) {                               /* report a problem */
        if (down & BIT(B_UP)) g_tt_prob_at = (g_tt_prob_at + 3) % 4;
        if (down & BIT(B_DOWN)) g_tt_prob_at = (g_tt_prob_at + 1) % 4;
        if (down & BIT(B_A)) {
            int between = t.set >= 0 && t.mine + t.theirs > 0 && (!strcmp(t.phase, "strike") || !strcmp(t.phase, "ban") || !strcmp(t.phase, "pick") || !strcmp(t.phase, "chars"));
            if (between) { net_tourney_agree(g_tt_prob_at); tt_toast("Listo: ahora tú y tu rival eligen qué pasa con ese juego."); }
            else { net_tourney_problem(g_tt_prob_at); tt_toast("Enviado: el organizador lo ve. Sigue jugando."); }
            g_tt_prob_open = 0;
        }
        else if (down & (BIT(B_B) | BIT(B_Y))) g_tt_prob_open = 0;
        return;
    }
    if (g_tt_dec >= 0) {                                /* the organizer's decision on a flagged set */
        if (g_tt_dec >= t.nflags) { g_tt_dec = -1; return; }
        if (down & BIT(B_UP)) g_tt_dec_at = (g_tt_dec_at + 4) % 5;
        if (down & BIT(B_DOWN)) g_tt_dec_at = (g_tt_dec_at + 1) % 5;
        if (down & BIT(B_A)) {
            const NetTourneyFlag *fl = &t.flags[g_tt_dec];
            if (g_tt_dec_at <= 1) net_tourney_decide(fl->tid, fl->set, g_tt_dec_at);
            else if (g_tt_dec_at == 2) net_tourney_decide(fl->tid, fl->set, -1);
            else if (g_tt_dec_at == 3) net_tourney_hold(fl->tid, fl->set);
            if (g_tt_dec_at <= 3) printf("menu: tournament screen: organizer: set %d: choice %d\n", fl->set, g_tt_dec_at);
            fflush(stdout);
            g_tt_dec = -1;
        } else if (down & BIT(B_B)) g_tt_dec = -1;
        return;
    }
    if (g_tb_detail) {
        if ((down & BIT(B_Y)) && g_tb_sel >= 0 && g_tb_sel < t.nsets) tt_watch_toggle(&t, &t.sets[g_tb_sel]);      /* (lobby 2.7) */
        if ((down & BIT(B_X)) && g_tb_sel >= 0 && g_tb_sel < t.nsets && tt_stage_can(&t, &t.sets[g_tb_sel])) {      /* (lobby 3.8) the set on the stage */
            const NetTourneySet *s = &t.sets[g_tb_sel]; int on = !(t.onst_tid == t.focus && t.onst_set == s->id);
            net_tourney_on_stage(t.focus, s->id, on);
            printf("menu: tournament screen: set %d %s the stage\n", s->id, on ? "put on" : "taken off"); fflush(stdout);
            tt_toast(on ? "On the stage: its players sit at the stage's desk in the Tournament Room, under the big screen." : "Taken off the stage.");
        }
        if ((down & (BIT(B_L) | BIT(B_R))) && g_tb_sel >= 0 && g_tb_sel < t.nsets && tt_can_give(&t, &t.sets[g_tb_sel])) {      /* (2026-12-16) the organizer: who wins it */
            g_tt_ask = TA_SETWIN; g_tt_ask_set = t.sets[g_tb_sel].id; g_tt_ask_arg = (down & BIT(B_L)) ? 0 : 1; g_tb_detail = 0;
            return;
        }
        if (down & (BIT(B_A) | BIT(B_B))) g_tb_detail = 0;
        return;
    }
    if (down & BIT(B_L)) { g_tt_tab = (g_tt_tab + tabs - 1) % tabs; if (g_tt_tab == TT_SET && tabs > 1 && tt_set_hidden(&t)) g_tt_tab = tabs - 1; }
    if (down & BIT(B_R)) { g_tt_tab = (g_tt_tab + 1) % tabs; if (g_tt_tab == TT_SET && tabs > 1 && tt_set_hidden(&t)) g_tt_tab = TT_BRACKET; }
    if (down & (BIT(B_MINUS))) { tourney_screen_show(0, "-"); return; }
    if (g_tt_tab == TT_SET) {
        if (!t.focus) {                                  /* the list */
            if (t.n) {
                if (down & BIT(B_UP)) g_tt_row = (g_tt_row + t.n - 1) % t.n;
                if (down & BIT(B_DOWN)) g_tt_row = (g_tt_row + 1) % t.n;
                if (g_tt_row >= t.n) g_tt_row = t.n - 1;
                if (down & BIT(B_A)) { net_tourney_look(t.list[g_tt_row].id); g_tb_cam_ok = 0; g_tb_sel = -1; g_tb_hl = -1; }
            }
            if ((down & BIT(B_Y)) && t.can_create && !g_tt_create_busy) {
                InterlockedExchange(&g_tt_create_busy, 1);
                HANDLE th = CreateThread(NULL, 0, tt_create_thread, NULL, 0, NULL); if (th) CloseHandle(th); else InterlockedExchange(&g_tt_create_busy, 0);
            }
            if (down & BIT(B_B)) tourney_screen_show(0, "B");
            return;
        }
        if (down & BIT(B_ZL)) { tt_ctl_list(); if (!g_hs_ctl_n) tt_toast("No name tags in your save: make one in Smash's Options > Controls."); return; }      /* (2026-12-06) */
        int pre = !strcmp(t.tstate, "signup") || !strcmp(t.tstate, "checkin");
        int ai = tt_arena_item(&t);                     /* (2026-12-12) an arena: entered, paused and entered again at any time */
        if (ai >= 0 && t.set < 0 && !strcmp(t.tstate, "running") && !t.pending) {
            if ((down & BIT(B_A)) && t.l_me[ai] != 1) { net_tourney_simple(NET_T_SIGNUP, t.focus); printf("menu: tournament screen: arena: %s\n", t.l_me[ai] == 2 ? "back from the pause" : "entered"); fflush(stdout); tt_toast(t.l_me[ai] == 2 ? "You are back: your next set appears here." : "You are in: your first set appears here."); }
            if ((down & BIT(B_Y)) && t.l_me[ai] == 1) { net_tourney_simple(NET_T_WITHDRAW, t.focus); printf("menu: tournament screen: arena: paused\n"); fflush(stdout); tt_toast("Paused: no new sets. A: come back when you want."); }
        }
        if (t.set >= 0 && (down & BIT(B_ZR)) && t.leave_secs == 0 && strcmp(t.phase, "playing") && !t.pending) { g_tt_ask = TA_LEAVE_SET; return; }      /* (2026-12-12) a set nobody plays */
        if (pre) {
            if ((down & BIT(B_A)) && t.me < 0) { net_tourney_simple(NET_T_SIGNUP, t.focus); printf("menu: tournament screen: sign up\n"); fflush(stdout); }
            else if ((down & BIT(B_A)) && !strcmp(t.tstate, "checkin") && !t.own_in) { net_tourney_simple(NET_T_CHECKIN, t.focus); printf("menu: tournament screen: check in\n"); fflush(stdout); }
            if ((down & BIT(B_Y)) && t.me >= 0) g_tt_ask = TA_WITHDRAW;
        }
        if (t.set >= 0) {
            if ((down & BIT(B_RS)) || chat_key) { tt_chat_type(); return; }      /* (2026-12-18) the set's chat */
            if (!strcmp(t.phase, "cut") || !strcmp(t.phase, "review")) {      /* (2026-12-18, lobby 3.19) the two players agree: A again, X mine, Y the other's, + a mod */
                if (!strcmp(t.phase, "cut") && !t.pending) {
                    int ch = (down & BIT(B_A)) ? 1 : (down & BIT(B_X)) ? 3 : (down & BIT(B_Y)) ? 4 : (down & BIT(B_PLUS)) ? 2 : 0;
                    if (ch && t.cut_cmine != ch) { net_tourney_cut(t.focus, ch); printf("menu: tournament screen: the game to agree on: choice %d\n", ch); fflush(stdout); }
                }
                if (down & BIT(B_B)) tourney_screen_show(0, "B");
                return;
            }
            int stagey = !strcmp(t.phase, "strike") || !strcmp(t.phase, "ban") || !strcmp(t.phase, "pick");
            if (stagey && t.my_turn && t.npool) {
                int free_[NET_T_STAGES], nf = 0;
                for (int i = 0; i < t.npool; i++) { int s_ = 0; for (int k = 0; k < t.nstruck; k++) if (!strcmp(t.pool[i], t.struck[k])) s_ = 1; if (!s_) free_[nf++] = i; }
                int at = 0; for (int k = 0; k < nf; k++) if (free_[k] == g_tt_stage_at) at = k;
                if (nf) {
                    if (down & (BIT(B_LEFT) | BIT(B_UP))) at = (at + nf - 1) % nf;
                    if (down & (BIT(B_RIGHT) | BIT(B_DOWN))) at = (at + 1) % nf;
                    if (free_[at] != g_tt_stage_at || g_tt_arm_n != t.nstruck) g_tt_arm = -1;      /* (moved, or a stage went: ask again) */
                    g_tt_stage_at = free_[at];
                    int removes = strcmp(t.phase, "pick") != 0;  /* (2026-12-10) a strike / ban takes the stage OUT: A arms it, A again removes it, B cancels */
                    if ((down & BIT(B_B)) && removes && g_tt_arm >= 0) { g_tt_arm = -1; down &= ~BIT(B_B); }
                    if (down & BIT(B_A)) {
                        if (removes && g_tt_arm != g_tt_stage_at) { g_tt_arm = g_tt_stage_at; g_tt_arm_n = t.nstruck; printf("menu: tournament screen: %s %s? (A again to confirm)\n", t.phase, t.pool[g_tt_stage_at]); fflush(stdout); }
                        else { g_tt_arm = -1; net_tourney_stage(t.focus, t.set, t.pool[g_tt_stage_at]); printf("menu: tournament screen: %s %s\n", t.phase, t.pool[g_tt_stage_at]); fflush(stdout); }
                    }
                }
            } else g_tt_arm = -1;
            int chars = !strcmp(t.phase, "chars") || !strcmp(t.phase, "go");
            if (!g_tt_fighter[0] && net_hall_pick()[0]) snprintf(g_tt_fighter, sizeof g_tt_fighter, "%s", net_hall_pick());
            if (down & BIT(B_X)) { g_tt_pick_open = 1; for (int i = 0; g_tt_fighter[0] && i < HALL_FIGHTERS; i++) if (!strcmp(k_hall_fighters[i].id, g_tt_fighter)) g_tt_pick_at = i; }
            if ((down & BIT(B_PLUS)) && chars) {
                if (!g_tt_fighter[0]) g_tt_pick_open = 1;
                else if (t.ready_me) { net_tourney_unready(); printf("menu: tournament screen: not ready\n"); fflush(stdout); }
                else if (t.first == 2 && !t.ready_them) { char m[120]; snprintf(m, sizeof m, "%s won the last game: they choose their fighter first.", t.opp); tt_toast(m); }
                else if (!match_start_on_main_menu() && !rbn_hs_waiting()) tt_toast("Go back to the main menu first: the game starts from there.");
                else { net_tourney_ready(tt_chara_value(g_tt_fighter), t.first == 2); printf("menu: tournament screen: ready with %s\n", g_tt_fighter); fflush(stdout); }
            }
            if (down & BIT(B_Y)) { g_tt_prob_open = 1; g_tt_prob_at = 0; }
            if (down & BIT(B_B)) {
                if (t.ready_me && chars) { net_tourney_unready(); printf("menu: tournament screen: B: not ready\n"); fflush(stdout); }
                else tourney_screen_show(0, "B");
            }
            return;
        }
        if (down & BIT(B_B)) { if (tt_in(&t) && t.own_id == t.focus) tourney_screen_show(0, "B"); else net_tourney_look(0); }
        return;
    }
    if (g_tt_tab == TT_BRACKET) {
        if (!t.focus || !t.nsets || t.is_arena) { if (down & BIT(B_B)) tt_back_b(&t); return; }
        tb_layout(&t);
        static ULONGLONG rep_t; static uint64_t held_dir;
        uint64_t dirs = b & (BIT(B_LEFT) | BIT(B_RIGHT) | BIT(B_UP) | BIT(B_DOWN));
        ULONGLONG now = GetTickCount64(); int step = 0;
        if (down & dirs) { step = 1; rep_t = now + 380; held_dir = dirs; }
        else if (dirs && dirs == held_dir && now >= rep_t) { step = 1; rep_t = now + 120; }
        if (step) {
            if (dirs & BIT(B_LEFT)) tb_move(&t, -1, 0); else if (dirs & BIT(B_RIGHT)) tb_move(&t, 1, 0);
            else if (dirs & BIT(B_UP)) tb_move(&t, 0, -1); else if (dirs & BIT(B_DOWN)) tb_move(&t, 0, 1);
        }
        if (b & BIT(B_ZL)) g_tb_zoom *= 0.97f;
        if (b & BIT(B_ZR)) g_tb_zoom *= 1.03f;
        if (g_tb_zoom < 0.35f) g_tb_zoom = 0.35f; if (g_tb_zoom > 1.8f) g_tb_zoom = 1.8f;
        if ((down & BIT(B_A)) && g_tb_sel >= 0) g_tb_detail = 1;
        if ((down & BIT(B_Y)) && g_tb_sel >= 0 && g_tb_sel < t.nsets) tt_watch_toggle(&t, &t.sets[g_tb_sel]);      /* (lobby 2.7) */
        if ((down & BIT(B_X)) && g_tb_sel >= 0) {       /* light: the set's first player, its second, this player again */
            const NetTourneySet *s = &t.sets[g_tb_sel];
            g_tb_hl = g_tb_hl == s->p[0] && s->p[1] >= 0 ? s->p[1] : g_tb_hl == s->p[1] && g_tb_hl >= 0 ? -1 : s->p[0] >= 0 ? s->p[0] : -1;
        }
        if (down & BIT(B_B)) tt_back_b(&t);
        return;
    }
    if (g_tt_tab == TT_PLAYERS) {
        int n = t.nent;
        if (n) {
            if (down & BIT(B_UP)) g_tt_prow = (g_tt_prow + n - 1) % n;
            if (down & BIT(B_DOWN)) g_tt_prow = (g_tt_prow + 1) % n;
            if (g_tt_prow >= n) g_tt_prow = n - 1;
            if ((down & BIT(B_A)) && t.nsets) { g_tb_hl = g_tt_prow; g_tt_tab = TT_BRACKET; int ls = tt_live_of(&t, g_tt_prow); if (ls >= 0) g_tb_sel = ls; g_tb_free = 0; }
            if ((down & BIT(B_Y)) && org && strcmp(t.tstate, "done") && strcmp(t.tstate, "cancelled")) { g_tt_ask = TA_DQ; g_tt_ask_arg = g_tt_prow; }
            if ((down & BIT(B_X)) && org) {             /* (2026-12-16) DQ of the set only: the player's set to play now goes to the other one */
                int si = tt_open_set_of(&t, g_tt_prow);
                if (si >= 0 && tt_can_give(&t, &t.sets[si])) { g_tt_ask = TA_SETWIN; g_tt_ask_set = t.sets[si].id; g_tt_ask_arg = t.sets[si].p[0] == g_tt_prow ? 1 : 0; }
                else tt_toast("This player has no set to play now.");
            }
        }
        if (down & BIT(B_B)) tt_back_b(&t);
        return;
    }
    if (g_tt_tab == TT_ORG) {                           /* rows: the actions, then the flagged sets */
        int nact = org ? 3 : 0, rows_ = nact + t.nflags; if (rows_ < 1) rows_ = 1;      /* (a mod: only the sets) */
        if (down & BIT(B_UP)) g_tt_orow = (g_tt_orow + rows_ - 1) % rows_;
        if (down & BIT(B_DOWN)) g_tt_orow = (g_tt_orow + 1) % rows_;
        if (g_tt_orow >= rows_) g_tt_orow = rows_ - 1;
        if (down & BIT(B_A)) {
            int pre = !strcmp(t.tstate, "signup") || !strcmp(t.tstate, "checkin");
            if (!org) { if (g_tt_orow < t.nflags) { g_tt_dec = g_tt_orow; g_tt_dec_at = 2; } }
            else if (g_tt_orow == 0 && !strcmp(t.tstate, "signup")) g_tt_ask = TA_CHECKIN_OPEN;
            else if (g_tt_orow == 1 && pre) g_tt_ask = TA_START;
            else if (g_tt_orow == 2 && strcmp(t.tstate, "done") && strcmp(t.tstate, "cancelled")) g_tt_ask = TA_CANCEL;
            else if (g_tt_orow >= nact) { g_tt_dec = g_tt_orow - nact; g_tt_dec_at = 2; }
        }
        if (down & BIT(B_B)) tt_back_b(&t);
    }
}

/* ---------------------------------------------------------------- the drawing */
static void tt_card_bg(ImDrawList *dl, ImVec2 a, ImVec2 b, float k, ImU32 top, ImU32 bot, ImU32 edge, float th) {
    hs_slant(dl, a, b, k, top, bot); hs_slant_edge(dl, a, b, k, edge, th);
}
static void tt_box(ImDrawList *dl, ImFont *f, float W, float H, const char *title, ImU32 accent_) {      /* a question box's frame */
    ImVec2 p0(W * 0.24f, H * 0.33f), p1(W * 0.76f, H * 0.67f);
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, 160));
    hs_slant(dl, p0, p1, H * 0.035f, IM_COL32(28, 30, 72, 252), IM_COL32(10, 10, 28, 252));
    hs_slant(dl, p0, ImVec2(p1.x, p0.y + H * 0.008f), H * 0.001f, accent_, accent_);
    hs_slant_edge(dl, p0, p1, H * 0.035f, hs_alpha(accent_, 0.7f + 0.3f * hs_pulse(4)), H * 0.004f);
    char cut[160]; float qs = H * 0.032f; hs_fit(cut, sizeof cut, f, qs, (p1.x - p0.x) * 0.9f, title);
    hs_text(dl, f, qs, ImVec2((W - hs_w(f, qs, cut)) * 0.5f, p0.y + H * 0.035f), IM_COL32(255, 205, 60, 255), cut);
}
static void tt_draw_set_card(ImDrawList *dl, ImFont *f, const NetTourney *t, int i, ImVec2 a, float z, int sel, int hl, int me) {
    const NetTourneySet *s = &t->sets[i];
    float w = TB_CW * z, h = TB_CH * z, k = h * 0.25f;
    ImVec2 b(a.x + w, a.y + h);
    int done = s->winner >= 0, live = s->live;
    ImU32 edge = sel ? hs_alpha(IM_COL32(255, 255, 255, 255), 0.75f + 0.25f * hs_pulse(6)) : hl ? IM_COL32(255, 196, 60, 255) : me ? IM_COL32(255, 196, 60, 160) : s->flag ? IM_COL32(255, 170, 40, 220) : IM_COL32(110, 120, 190, 160);
    ImU32 top = s->br == 'L' ? IM_COL32(26, 48, 96, 245) : s->br == 'G' ? IM_COL32(80, 60, 20, 245) : IM_COL32(70, 26, 40, 245);
    tt_card_bg(dl, a, b, k, top, IM_COL32(12, 12, 26, 245), edge, sel ? z * 3.5f : hl || me ? z * 2.6f : z * 1.3f);
    if (live) { float g = hs_pulse(5); dl->AddRect(ImVec2(a.x - z * 4, a.y - z * 4), ImVec2(b.x + z * 4, b.y + z * 4), hs_alpha(IM_COL32(255, 70, 70, 255), 0.25f + 0.5f * g), z * 4, 0, z * 2.0f); }
    float fs = h * 0.34f, es = h * 0.36f;
    for (int r = 0; r < 2; r++) {
        int e = s->p[r];
        float y = a.y + h * (r ? 0.52f : 0.06f), x = a.x + k * 0.9f;
        int won = done && e >= 0 && s->winner == e, lost = done && e >= 0 && s->winner != e;
        ImU32 col = lost ? IM_COL32(140, 140, 160, 255) : won ? IM_COL32(255, 255, 255, 255) : e >= 0 ? IM_COL32(225, 228, 245, 255) : IM_COL32(120, 125, 150, 255);
        if (e >= 0 && fs > 7.0f) { draw_emblem(dl, ImVec2(x + es * 0.42f, y + fs * 0.62f), es, tt_rank(tt_erating(t, e)), lost ? 0.45f : 1.0f); x += es * 0.95f; }
        char cut[64]; hs_fit(cut, sizeof cut, f, fs, w * 0.62f, tt_ename(t, e));
        if (fs > 5.0f) dl->AddText(f, fs, ImVec2(x, y + h * 0.02f), (hl && e == g_tb_hl) ? IM_COL32(255, 210, 90, 255) : col, cut);
        if ((done || live || !strcmp(s->state, "playing")) && fs > 5.0f) {
            char sc[8]; snprintf(sc, sizeof sc, "%d", s->score[r]);
            dl->AddText(f, fs * 1.1f, ImVec2(b.x - k - hs_w(f, fs * 1.1f, sc) - h * 0.1f, y), won ? IM_COL32(255, 200, 60, 255) : col, sc);
        }
    }
    dl->AddLine(ImVec2(a.x + k * 0.5f, a.y + h * 0.5f), ImVec2(b.x - k * 0.5f, a.y + h * 0.5f), IM_COL32(255, 255, 255, 30), 1.0f);
    if (live && fs > 6.0f) {                            /* LIVE, its game and stage */
        char lt[64]; snprintf(lt, sizeof lt, "LIVE  G%d%s%s", s->live_game, s->live_stage[0] ? "  " : "", s->live_stage[0] ? net_tourney_stage_name(s->live_stage) : "");
        float ls = fs * 0.8f, lw = hs_w(f, ls, lt) + ls;
        ImVec2 l0(b.x - lw, a.y - ls * 1.35f), l1(b.x, a.y - ls * 0.1f);
        dl->AddRectFilled(l0, l1, hs_alpha(IM_COL32(220, 40, 50, 255), 0.75f + 0.25f * hs_pulse(5)), ls * 0.3f);
        dl->AddText(f, ls, ImVec2(l0.x + ls * 0.5f, l0.y + ls * 0.12f), IM_COL32(255, 255, 255, 255), lt);
    } else if (s->flag && fs > 6.0f) {
        float ls = fs * 0.8f; const char *lt = "REVIEW"; float lw = hs_w(f, ls, lt) + ls;
        ImVec2 l0(b.x - lw, a.y - ls * 1.35f), l1(b.x, a.y - ls * 0.1f);
        dl->AddRectFilled(l0, l1, IM_COL32(230, 150, 30, 235), ls * 0.3f);
        dl->AddText(f, ls, ImVec2(l0.x + ls * 0.5f, l0.y + ls * 0.12f), IM_COL32(20, 10, 0, 255), lt);
    }
    if (s->bo && fs > 6.0f) { char bo[12]; snprintf(bo, sizeof bo, "BO%d", s->bo); float bs = fs * 0.62f; dl->AddText(f, bs, ImVec2(a.x + k * 0.6f, b.y + bs * 0.15f), IM_COL32(150, 155, 190, 200), bo); }
}
static void tt_draw_bracket(ImDrawList *dl, ImFont *f, ImFont *F, const NetTourney *t, float W, float H, ImVec2 v0, ImVec2 v1) {
    tb_layout(t);
    int mine = t->me;
    int hl = g_tb_hl >= 0 ? g_tb_hl : mine;
    if (g_tb_sel < 0 || g_tb_sel >= t->nsets || !g_tb_pos[g_tb_sel].shown) {      /* start: this player's set, else the first live one, else the first */
        g_tb_sel = -1;
        if (t->set >= 0 && t->set < t->nsets && g_tb_pos[t->set].shown) g_tb_sel = t->set;
        for (int i = 0; g_tb_sel < 0 && i < t->nsets; i++) if (g_tb_pos[i].shown && t->sets[i].live) g_tb_sel = i;
        for (int i = 0; g_tb_sel < 0 && i < t->nsets; i++) if (g_tb_pos[i].shown) g_tb_sel = i;
    }
    ImGuiIO &io = ImGui::GetIO();
    float z = g_tb_zoom * H / 900.0f;
    ImVec2 mid((v0.x + v1.x) * 0.5f, (v0.y + v1.y) * 0.5f);
    {   /* the mouse: the wheel zooms, a drag pans */
        int in_view = io.MousePos.x >= v0.x && io.MousePos.x <= v1.x && io.MousePos.y >= v0.y && io.MousePos.y <= v1.y;
        if (in_view && io.MouseWheel != 0.0f) { g_tb_zoom *= io.MouseWheel > 0 ? 1.12f : 1 / 1.12f; if (g_tb_zoom < 0.35f) g_tb_zoom = 0.35f; if (g_tb_zoom > 1.8f) g_tb_zoom = 1.8f; }
        if (in_view && io.MouseDown[0] && (io.MouseDelta.x != 0 || io.MouseDelta.y != 0)) { g_tb_cx -= io.MouseDelta.x / z; g_tb_cy -= io.MouseDelta.y / z; g_tb_free = 1; }
        if (in_view && io.MouseClicked[0]) {           /* a click on a set: it is the cursor's */
            for (int i = 0; i < t->nsets; i++) if (g_tb_pos[i].shown) {
                ImVec2 a(mid.x + (g_tb_pos[i].x - g_tb_cx) * z, mid.y + (g_tb_pos[i].y - g_tb_cy) * z);
                if (io.MousePos.x >= a.x && io.MousePos.x <= a.x + TB_CW * z && io.MousePos.y >= a.y && io.MousePos.y <= a.y + TB_CH * z) g_tb_sel = i;
            }
        }
    }
    if (g_tb_sel >= 0 && !g_tb_free) {                  /* the camera follows the cursor */
        float tx = g_tb_pos[g_tb_sel].x + TB_CW * 0.5f, ty = g_tb_pos[g_tb_sel].y + TB_CH * 0.5f;
        if (!g_tb_cam_ok) { g_tb_cx = tx; g_tb_cy = ty; g_tb_cam_ok = 1; }
        g_tb_cx += (tx - g_tb_cx) * 0.18f; g_tb_cy += (ty - g_tb_cy) * 0.18f;
    }
    dl->PushClipRect(v0, v1, true);
    #define TBX(vx) (mid.x + ((vx) - g_tb_cx) * z)
    #define TBY(vy) (mid.y + ((vy) - g_tb_cy) * z)
    {   /* the bands: WINNERS / LOSERS */
        float wy0 = TBY(g_tb_wtop - 70), wy1 = TBY(g_tb_wbot + 20), ly0 = TBY(g_tb_ltop - 70), ly1 = TBY(g_tb_lbot + 20);
        dl->AddRectFilledMultiColor(ImVec2(v0.x, wy0), ImVec2(v1.x, wy1), IM_COL32(120, 20, 30, 60), IM_COL32(120, 20, 30, 10), IM_COL32(120, 20, 30, 10), IM_COL32(120, 20, 30, 60));
        if (g_tb_lbot > g_tb_ltop) dl->AddRectFilledMultiColor(ImVec2(v0.x, ly0), ImVec2(v1.x, ly1), IM_COL32(20, 60, 140, 60), IM_COL32(20, 60, 140, 10), IM_COL32(20, 60, 140, 10), IM_COL32(20, 60, 140, 60));
        float bs = 34.0f * z;
        if (bs > 8) {
            hs_text_outline(dl, F, bs, ImVec2(TBX(-20) - hs_w(F, bs, "WINNERS") - bs * 0.4f > v0.x + 8 ? TBX(-20) - hs_w(F, bs, "WINNERS") - bs * 0.4f : v0.x + 8, wy0 + bs * 0.2f), IM_COL32(255, 120, 120, 255), IM_COL32(90, 0, 10, 255), "WINNERS");
            if (g_tb_lbot > g_tb_ltop) hs_text_outline(dl, F, bs, ImVec2(TBX(-20) - hs_w(F, bs, "LOSERS") - bs * 0.4f > v0.x + 8 ? TBX(-20) - hs_w(F, bs, "LOSERS") - bs * 0.4f : v0.x + 8, ly0 + bs * 0.2f), IM_COL32(130, 180, 255, 255), IM_COL32(0, 20, 80, 255), "LOSERS");
        }
    }
    {   /* the rounds' names over their columns */
        int wr = tt_max_round(t, 'W'), lr = tt_max_round(t, 'L'); float rs = 15.0f * z; char rn[48];
        if (rs > 6) {
            for (int r = 1; r <= wr; r++) { tt_round_name(t, 'W', r, rn, sizeof rn); dl->AddText(f, rs, ImVec2(TBX((r - 1) * (TB_CW + TB_GAP)), TBY(g_tb_wtop - 40)), IM_COL32(255, 190, 190, 230), rn); }
            for (int r = 1; r <= lr; r++) { tt_round_name(t, 'L', r, rn, sizeof rn); dl->AddText(f, rs, ImVec2(TBX((r - 1) * (TB_CW + TB_GAP)), TBY(g_tb_ltop - 40)), IM_COL32(190, 215, 255, 230), rn); }
            for (int i = 0; i < t->nsets; i++) if (t->sets[i].br == 'G' && g_tb_pos[i].shown) { tt_round_name(t, 'G', t->sets[i].round, rn, sizeof rn); dl->AddText(f, rs * 1.15f, ImVec2(TBX(g_tb_pos[i].x), TBY(g_tb_pos[i].y - 48)), IM_COL32(255, 215, 120, 255), rn); }
        }
    }
    /* the lines: each set to the one its winner went to (lit: the path of the lit player) */
    for (int i = 0; i < t->nsets; i++) {
        if (!g_tb_pos[i].shown) continue;
        int n = tb_next_of(t, i); if (n < 0) continue;
        const NetTourneySet *s = &t->sets[i];
        int lit = hl >= 0 && s->winner == hl;
        ImU32 c = lit ? IM_COL32(255, 196, 60, 255) : IM_COL32(150, 160, 210, 110);
        float x0_ = TBX(g_tb_pos[i].x + TB_CW), y0_ = TBY(g_tb_pos[i].y + TB_CH * 0.5f), x1_ = TBX(g_tb_pos[n].x), y1_ = TBY(g_tb_pos[n].y + TB_CH * 0.5f);
        float xm = x0_ + (x1_ - x0_) * 0.5f; if (x1_ < x0_) xm = x0_ + TB_GAP * z * 0.5f;
        ImVec2 pts[4] = {ImVec2(x0_, y0_), ImVec2(xm, y0_), ImVec2(xm, y1_), ImVec2(x1_, y1_)};
        dl->AddPolyline(pts, 4, c, 0, lit ? z * 3.2f : z * 1.6f);
    }
    for (int i = 0; i < t->nsets; i++) {
        if (!g_tb_pos[i].shown) continue;
        ImVec2 a(TBX(g_tb_pos[i].x), TBY(g_tb_pos[i].y));
        if (a.x > v1.x + 10 || a.y > v1.y + 10 || a.x + TB_CW * z < v0.x - 10 || a.y + TB_CH * z < v0.y - 10) continue;
        const NetTourneySet *s = &t->sets[i];
        tt_draw_set_card(dl, f, t, i, a, z, i == g_tb_sel, hl >= 0 && tb_has(s, hl), mine >= 0 && tb_has(s, mine));
    }
    #undef TBX
    #undef TBY
    dl->PopClipRect();
    {   /* the corner: who is lit, the keys */
        char tt_[120]; ImU32 sc; const char *st = hl >= 0 ? tt_status_of(t, hl, &sc) : "";
        if (hl >= 0) snprintf(tt_, sizeof tt_, "Path lit: %s (%s)", tt_ename(t, hl), st); else snprintf(tt_, sizeof tt_, "X on a set: light a player's path");
        float s_ = H * 0.022f; dl->AddRectFilled(ImVec2(v0.x, v1.y - s_ * 1.7f), ImVec2(v0.x + hs_w(f, s_, tt_) + s_, v1.y), IM_COL32(0, 0, 0, 170), s_ * 0.3f);
        dl->AddText(f, s_, ImVec2(v0.x + s_ * 0.5f, v1.y - s_ * 1.35f), hl >= 0 ? IM_COL32(255, 205, 80, 255) : IM_COL32(190, 195, 220, 255), tt_);
    }
}
static void tt_stage_card(ImDrawList *dl, ImFont *f, const char *id, ImVec2 a, ImVec2 b, int on, int struck, int chosen, float H, int removing = 0) {
    float k = (b.y - a.y) * 0.14f;
    hs_slant(dl, a, b, k, IM_COL32(50, 56, 110, 255), IM_COL32(18, 20, 46, 255));
    if (!hs_slant_image(dl, ART_STAGE, id, a, b, k, struck ? IM_COL32(110, 110, 120, 200) : IM_COL32(255, 255, 255, 255)))
        hs_spinner(dl, ImVec2((a.x + b.x) * 0.5f, (a.y + b.y) * 0.45f), (b.y - a.y) * 0.12f, IM_COL32(255, 255, 255, 120));
    ImVec2 n0(a.x, b.y - (b.y - a.y) * 0.24f);
    hs_slant(dl, n0, b, k * 0.24f, IM_COL32(0, 0, 0, 180), IM_COL32(0, 0, 0, 235));
    if (struck) {                                       /* a red cross */
        dl->AddRectFilled(a, b, IM_COL32(20, 0, 0, 90));
        float m = (b.y - a.y) * 0.18f;
        dl->AddLine(ImVec2(a.x + m * 1.6f, a.y + m), ImVec2(b.x - m * 1.6f, b.y - m * 1.6f), IM_COL32(235, 50, 60, 230), H * 0.006f);
        dl->AddLine(ImVec2(b.x - m * 1.6f, a.y + m), ImVec2(a.x + m * 1.6f, b.y - m * 1.6f), IM_COL32(235, 50, 60, 230), H * 0.006f);
    }
    if (removing && !struck) {                          /* (2026-12-10) the stage A takes out: red (1: under the cursor, 2: armed, A again removes it) */
        dl->AddRectFilled(a, b, removing == 2 ? hs_alpha(IM_COL32(200, 20, 30, 255), 0.45f + 0.2f * hs_pulse(6)) : IM_COL32(170, 20, 30, 70));
        if (removing == 2) { float m = (b.y - a.y) * 0.18f;
            dl->AddLine(ImVec2(a.x + m * 1.6f, a.y + m), ImVec2(b.x - m * 1.6f, b.y - m * 1.6f), IM_COL32(255, 90, 90, 200), H * 0.004f);
            dl->AddLine(ImVec2(b.x - m * 1.6f, a.y + m), ImVec2(a.x + m * 1.6f, b.y - m * 1.6f), IM_COL32(255, 90, 90, 200), H * 0.004f); }
        const char *rt = removing == 2 ? "A AGAIN: REMOVE" : "REMOVE?"; float rs = (b.y - a.y) * 0.13f;
        hs_text(dl, f, rs, ImVec2((a.x + b.x - hs_w(f, rs, rt)) * 0.5f, a.y + (b.y - a.y) * 0.1f), IM_COL32(255, 235, 235, 255), rt);
    }
    hs_slant_edge(dl, a, b, k, removing && on ? hs_alpha(IM_COL32(255, 70, 80, 255), 0.7f + 0.3f * hs_pulse(6)) : on ? hs_alpha(IM_COL32(255, 255, 255, 255), 0.7f + 0.3f * hs_pulse(6)) : chosen ? IM_COL32(255, 196, 60, 255) : IM_COL32(255, 255, 255, 60), on ? H * 0.005f : chosen ? H * 0.004f : H * 0.0015f);
    float fs = (b.y - n0.y) * 0.62f; char cut[64];
    hs_fit(cut, sizeof cut, f, fs, (b.x - a.x) * 0.9f, net_tourney_stage_name(id));
    hs_text(dl, f, fs, ImVec2((a.x + b.x - hs_w(f, fs, cut)) * 0.5f, n0.y + (b.y - n0.y - fs) * 0.5f), struck ? IM_COL32(150, 150, 160, 255) : chosen ? IM_COL32(255, 205, 80, 255) : IM_COL32(255, 255, 255, 255), cut);
}
static void tt_fighter_card(ImDrawList *dl, ImFont *f, ImFont *F, int idx, ImVec2 a, ImVec2 b, const char *label, int ready, float H) {
    float k = (b.y - a.y) * 0.18f;
    hs_slant(dl, a, b, k, IM_COL32(30, 34, 80, 250), IM_COL32(10, 12, 30, 250));
    if (idx >= 0) hs_slant_image(dl, ART_WIDE, k_hall_fighters[idx].id, a, b, k, IM_COL32(255, 255, 255, 255));
    else { float qs = (b.y - a.y) * 0.55f; hs_text_outline(dl, F, qs, ImVec2((a.x + b.x - hs_w(F, qs, "?")) * 0.5f, a.y + (b.y - a.y) * 0.12f), IM_COL32(255, 255, 255, 200), IM_COL32(40, 40, 90, 255), "?"); }
    ImVec2 n0(a.x, b.y - (b.y - a.y) * 0.3f);
    hs_slant(dl, n0, b, k * 0.3f, IM_COL32(0, 0, 0, 170), IM_COL32(0, 0, 0, 235));
    hs_slant_edge(dl, a, b, k, ready ? IM_COL32(96, 220, 120, 255) : IM_COL32(255, 255, 255, 90), ready ? H * 0.005f : H * 0.002f);
    float fs = (b.y - n0.y) * 0.42f; char cut[64], nm[48];
    snprintf(nm, sizeof nm, "%s", idx >= 0 ? tt_fighter_name(idx) : "not chosen"); { size_t L = strlen(nm); if (L > 2 && nm[L - 1] == '*') nm[L - 2] = 0; }
    hs_fit(cut, sizeof cut, f, fs, (b.x - a.x) * 0.8f, nm);
    dl->AddText(f, fs, ImVec2(a.x + k * 1.2f, n0.y + (b.y - n0.y) * 0.08f), IM_COL32(255, 255, 255, 255), cut);
    dl->AddText(f, fs * 0.8f, ImVec2(a.x + k * 1.2f, n0.y + (b.y - n0.y) * 0.5f), ready ? IM_COL32(96, 220, 120, 255) : IM_COL32(180, 185, 210, 255), label);
}
static void draw_tourney_screen_(void);
static void tt_draw_chat(ImDrawList *dl, ImFont *f, ImFont *F, const NetTourney *t, ImVec2 a, ImVec2 b, float H, int mine) {
    const ImU32 white = IM_COL32(240, 240, 250, 255), dim = IM_COL32(170, 175, 205, 255), gold = IM_COL32(255, 200, 60, 255), blue = IM_COL32(120, 200, 255, 255);
    int set = mine ? t->set : -1; char tx[200], cut[220];
    dl->AddRectFilled(a, b, IM_COL32(12, 14, 40, 235), H * 0.012f);
    dl->AddRect(a, b, IM_COL32(120, 130, 220, 200), H * 0.012f, 0, H * 0.002f);
    float s = H * 0.022f, x = a.x + s * 0.6f, w = b.x - a.x - s * 1.2f;
    snprintf(tx, sizeof tx, "CHAT CON %s", t->opp); hs_fit(cut, sizeof cut, F, s * 1.05f, w, mine ? tx : "LO QUE HABLARON");
    dl->AddText(F, s * 1.05f, ImVec2(x, a.y + s * 0.4f), gold, cut);
    float y0 = a.y + s * 2.0f, y1 = b.y - s * (mine ? 1.9f : 0.5f), lh = s * 1.25f;
    int rows = (int)((y1 - y0) / (lh * 2)); if (rows < 1) rows = 1;      /* (a line: the name, then its text under it) */
    int n = 0; for (int i = 0; i < t->nch; i++) if (set < 0 || t->ch[i].set == set) n++;
    int skip = n > rows ? n - rows : 0, k = 0; float y = y0;
    for (int i = 0; i < t->nch; i++) {
        if (set >= 0 && t->ch[i].set != set) continue;
        if (k++ < skip) continue;
        int me = mine;                                  /* (the lobby's name: _ for a space, 14 characters; not the rival's = mine) */
        if (mine) { int same = 1; const char *q = t->ch[i].name, *o = t->opp; for (int c = 0; c < 14 && (q[c] || o[c]); c++) if (q[c] != (o[c] == ' ' ? '_' : o[c])) { same = 0; break; } me = !same; }
        snprintf(tx, sizeof tx, "%s:", me ? "TÚ" : t->ch[i].name);
        dl->AddText(F, s * 0.85f, ImVec2(x, y), me ? gold : blue, tx);
        hs_fit(cut, sizeof cut, f, s, w, t->ch[i].text); dl->AddText(f, s, ImVec2(x, y + lh * 0.85f), white, cut);
        y += lh * 2;
    }
    if (!n) dl->AddText(f, s * 0.95f, ImVec2(x, y0), dim, mine ? "Nadie ha escrito todavía." : "No escribieron nada.");
    if (mine) { float bx = x + s * 0.6f; hs_button(dl, f, s * 0.95f, &bx, b.y - s * 1.0f, "RS", "Escribir (teclado: T)"); }
}
/* (2026-12-18, owner: "porque no hacemos las views de torneo ... en el UI de los avatars ... nunca nos salimos de esas
 * views") a player in the rooms, on the map: the whole Tournament screen (my set, bracket, players, organizer: every
 * tab, nothing left out) is a PANEL over the live map, not a screen of its own. It is drawn as ever, at the size of
 * the whole window, and what it drew is then shrunk into the panel's place (its vertices and its clip rectangles);
 * the mouse is given to it in its own coordinates meanwhile. The map stays behind, bright, the player at its left
 * (hall_map.inc moves the camera: g_tt_panel_on). Not in the rooms, or in their list view: the screen as before. */
static int g_tt_panel;                                  /* draw_tourney_screen_ is drawing the panel now (no veil of its own) */
/* (2026-12-18, owner: "todo quede dentro de la hall asi como los torneos ... las replays y la tienda todavia abren
 * aparte") the same panel for every screen opened from the rooms: room_panel_on (a screen may be one now),
 * room_panel_draw (its frame, the screen drawn whole and shrunk into it). The Replays / Shop / Locker screen too */
static int room_panel_on(void) {
    return g_hall_stay && net_hall_member() && g_hm_view == 1 && hm_ready() && rbg_score_slot() < 0 && !rpl_play_active() && match_start_on_main_menu();
}
static int tt_panel_on(void) { return g_t_open && room_panel_on(); }
static int room_panel_any(void) { return (g_t_open || g_rs_open) && room_panel_on(); }      /* (hall_map.inc: the camera leaves this player in sight) */
static void tt_panel_place(float W, float H, ImVec2 *o, float *k) { *k = 0.80f; o->x = W - W * *k - W * 0.012f; o->y = (H - H * *k) * 0.5f; }
static void draw_tourney_screen_(void);
static void room_panel_draw(void (*draw)(void)) {
    ImGuiIO &io = ImGui::GetIO();
    ImDrawList *dl = g_open ? ImGui::GetBackgroundDrawList() : ImGui::GetForegroundDrawList();
    const float W = io.DisplaySize.x, H = io.DisplaySize.y;
    ImVec2 o; float k; tt_panel_place(W, H, &o, &k);
    const ImVec2 p0 = o, p1(o.x + W * k, o.y + H * k);
    /* the panel's frame, under what the screen draws: the window of LimeZu's "Modern User Interface" pack (hall_ui.rgba,
     * tools/hall_map/bake.py ui_pieces: 28 x 29 px, drawn in 9 parts with corners of 9 px) around a dark inside; a game
     * without the file: a plain frame */
    int uw = 0, uh = 0, ut = hall_art(ART_OURS, "hall_ui", &uw, &uh);
    if (ut && uw >= 32 && uh >= 32) {
        const float px = floorf(H / 270.0f) < 2 ? 2.0f : floorf(H / 270.0f), c = 9 * px, in = 4 * px;      /* (a pixel of the art; the frame's corner; how far the frame is over the panel's edge) */
        const float xs[4] = {p0.x - c + in, p0.x + in, p1.x - in, p1.x + c - in}, ys[4] = {p0.y - c + in, p0.y + in, p1.y - in, p1.y + c - in};
        const float us[4] = {0, 9.0f / uw, 19.0f / uw, 28.0f / uw}, vs[4] = {0, 9.0f / uh, 20.0f / uh, 29.0f / uh};
        dl->AddRectFilled(ImVec2(xs[0] + px * 2, ys[0] + px * 4), ImVec2(xs[3] + px * 2, ys[3] + px * 3), IM_COL32(0, 0, 0, 90), c);      /* (its shadow) */
        dl->AddRectFilled(ImVec2(xs[0] + px * 3, ys[0] + px * 3), ImVec2(xs[3] - px * 3, ys[3] - px * 3), IM_COL32(18, 16, 34, 255));      /* (opaque: a dark veil over the bright map reads far lighter on screen than its alpha says) */
        for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) if (!(i == 1 && j == 1))
            dl->AddImage((ImTextureID)(intptr_t)ut, ImVec2(xs[i], ys[j]), ImVec2(xs[i + 1], ys[j + 1]), ImVec2(us[i], vs[j]), ImVec2(us[i + 1], vs[j + 1]));
    } else {
        const float b = H * 0.006f;
        dl->AddRectFilled(ImVec2(p0.x - b * 2, p0.y - b * 2 + b), ImVec2(p1.x + b * 2, p1.y + b * 2 + b), IM_COL32(0, 0, 0, 110));      /* (its shadow) */
        dl->AddRectFilled(ImVec2(p0.x - b * 2, p0.y - b * 2), ImVec2(p1.x + b * 2, p1.y + b * 2), IM_COL32(24, 20, 44, 255));
        dl->AddRectFilled(ImVec2(p0.x - b, p0.y - b), ImVec2(p1.x + b, p1.y + b), IM_COL32(222, 214, 240, 255));
        dl->AddRectFilled(p0, p1, IM_COL32(18, 16, 34, 255)); }
    dl->PushClipRect(ImVec2(-1, -1), ImVec2(W + 1, H + 1), false);      /* (a draw command of its own: only what follows is moved) */
    const int c0 = dl->CmdBuffer.Size - 1, v0 = dl->VtxBuffer.Size;
    const ImVec2 mp = io.MousePos;
    io.MousePos = ImVec2((mp.x - o.x) / k, (mp.y - o.y) / k);
    g_tt_panel = 1; draw(); g_tt_panel = 0;
    io.MousePos = mp;
    const int c1 = dl->CmdBuffer.Size, v1 = dl->VtxBuffer.Size;
    dl->PopClipRect();
    for (int i = v0; i < v1; i++) { ImDrawVert &v = dl->VtxBuffer[i]; v.pos.x = o.x + v.pos.x * k; v.pos.y = o.y + v.pos.y * k; }
    for (int i = c0 < 0 ? 0 : c0; i < c1 && i < dl->CmdBuffer.Size; i++) {
        ImVec4 &r = dl->CmdBuffer[i].ClipRect;
        r.x = o.x + r.x * k; r.y = o.y + r.y * k; r.z = o.x + r.z * k; r.w = o.y + r.w * k;
        if (r.x < p0.x) r.x = p0.x; if (r.y < p0.y) r.y = p0.y; if (r.z > p1.x) r.z = p1.x; if (r.w > p1.y) r.w = p1.y;
    }
}
static void draw_tourney_panel(void) { room_panel_draw(draw_tourney_screen_); }
static void tt_mod_sign(void) {                        /* (2026-12-18) on the map, while a set waits for a mod: a fixed sign for the organizer / the mods */
    if (g_t_open || g_open || !g_hall_open || osk_active() || !g_ts.known) return;
    int n = 0, last = -1; for (int i = 0; i < g_ts.nflags; i++) if (g_ts.flags[i].review) { n++; last = i; }
    if (!n) return;
    ImGuiIO &io = ImGui::GetIO(); ImDrawList *dl = ImGui::GetForegroundDrawList();
    ImFont *f = g_font_game ? g_font_game : ImGui::GetFont();
    float W = io.DisplaySize.x, H = io.DisplaySize.y, s = H * 0.026f; char tx[200], who[120];
    const char *t0 = g_ts.flags[last].text, *co = strstr(t0, ": ");
    snprintf(who, sizeof who, "%.*s", co ? (int)(co - t0) : 100, t0);
    if (n == 1) snprintf(tx, sizeof tx, "UN SET NECESITA UN MOD: %s  (abre TORNEO > ORGANIZER)", who);
    else snprintf(tx, sizeof tx, "%d SETS NECESITAN UN MOD  (abre TORNEO > ORGANIZER)", n);
    float w = hs_w(f, s, tx); ImVec2 a((W - w) * 0.5f - s, H * 0.105f), b((W + w) * 0.5f + s, H * 0.105f + s * 1.9f);
    dl->AddRectFilled(a, b, IM_COL32(110, 60, 0, 235), s * 0.5f);
    dl->AddRect(a, b, hs_alpha(IM_COL32(255, 200, 60, 255), 0.6f + 0.4f * hs_pulse(4)), s * 0.5f, 0, H * 0.003f);
    dl->AddText(f, s, ImVec2((W - w) * 0.5f, a.y + s * 0.42f), IM_COL32(255, 240, 200, 255), tx);
}
static void draw_tourney_screen(void) {
    tt_mod_sign();
    if (!g_t_open) return;
    if (osk_active()) return;                             /* (2026-12-18) the on-screen keyboard is drawn under this screen: it shows alone (a tournament's name) */
    if (tt_panel_on()) {
        if (g_open) { MouseOff m; mouse_off(&m); draw_tourney_panel(); mouse_back(&m); } else draw_tourney_panel();
        return;
    }
    if (!(g_open && g_t_open)) { draw_tourney_screen_(); return; }
    MouseOff m; mouse_off(&m); draw_tourney_screen_(); mouse_back(&m);      /* (2026-12-16) under F1: without the mouse */
}
static void draw_tourney_screen_(void) {
    if (!g_t_open) return;
    NetTourney &t = g_ts;
    ImGuiIO &io = ImGui::GetIO();
    ImDrawList *dl = g_open ? ImGui::GetBackgroundDrawList() : ImGui::GetForegroundDrawList();      /* (2026-12-16) behind F1's window */
    ImFont *f = g_font_game ? g_font_game : ImGui::GetFont(), *F = g_font_game_big ? g_font_game_big : f;
    const float W = io.DisplaySize.x, H = io.DisplaySize.y;
    const ImU32 white = IM_COL32(245, 245, 250, 255), dim = IM_COL32(165, 170, 195, 255), gold = IM_COL32(255, 196, 60, 255), green = IM_COL32(96, 220, 120, 255),
                amber = IM_COL32(255, 205, 60, 255), red = IM_COL32(240, 80, 80, 255), blue = IM_COL32(80, 160, 255, 255);
    char tx[256], cut[200];
    if (!g_tt_panel) hs_background(dl, W, H);          /* (the panel over the map: no veil, the map stays bright around it) */
    int org = t.focus && tt_is_org(&t), tabs = org || (t.focus && t.nflags) ? 4 : 3;      /* (lobby 2.9: a mod sees the tab while a set waits for it) */
    int mm_coins = 0; const int money = tt_money(&t, &mm_coins);      /* (2026-12-13) a moneymatch: its own screen */
    if (money) tabs = 1;
    /* ---- the header */
    {   const float hy0 = H * 0.022f, hy1 = H * 0.118f, k = (hy1 - hy0) * 0.45f;
        dl->AddRectFilledMultiColor(ImVec2(0, hy0), ImVec2(W, hy1), IM_COL32(0, 0, 0, 170), IM_COL32(0, 0, 0, 120), IM_COL32(0, 0, 0, 120), IM_COL32(0, 0, 0, 170));
        if (money) hs_slant(dl, ImVec2(-k, hy0), ImVec2(W * 0.36f, hy1), k, IM_COL32(40, 170, 96, 255), IM_COL32(12, 84, 48, 255));
        else hs_slant(dl, ImVec2(-k, hy0), ImVec2(W * 0.36f, hy1), k, IM_COL32(236, 54, 62, 255), IM_COL32(150, 16, 30, 255));
        hs_slant(dl, ImVec2(W * 0.36f - k * 0.2f, hy0), ImVec2(W * 0.375f, hy1), k, IM_COL32(255, 200, 70, 255), IM_COL32(230, 140, 20, 255));
        float ts = H * 0.062f;
        hs_text_outline(dl, F, ts, ImVec2(W * 0.035f, (hy0 + hy1 - ts) * 0.5f), white, money ? IM_COL32(0, 60, 30, 255) : IM_COL32(110, 0, 10, 255), tt_coli(&t) ? "EL PALENQUE" : money ? "MONEYMATCH" : "TOURNAMENT");
        if (money) {
            float ns = H * 0.034f;
            if (t.set >= 0 && t.opp[0]) snprintf(tx, sizeof tx, "Against %s", t.opp); else snprintf(tx, sizeof tx, "Moneymatch");
            hs_fit(cut, sizeof cut, F, ns, W * 0.36f, tx);
            hs_text(dl, F, ns, ImVec2(W * 0.405f, hy0 + H * 0.012f), white, cut);
            int o = tt_coli(&t) ? snprintf(tx, sizeof tx, "First to %d", ((t.set_bo ? t.set_bo : 5) + 1) / 2) : snprintf(tx, sizeof tx, "Best of %d", t.set_bo ? t.set_bo : 3);
            if (mm_coins > 0) o += snprintf(tx + o, sizeof tx - (size_t)o, "   -   %d SotoCoins each", mm_coins);
            snprintf(tx + o, sizeof tx - (size_t)o, "   -   3 stocks, 7:00, no items   -   it counts for your rating");
            dl->AddText(f, H * 0.021f, ImVec2(W * 0.405f, hy0 + H * 0.058f), dim, tx);
        } else if (t.focus && t.name[0]) {
            float ns = H * 0.034f; hs_fit(cut, sizeof cut, F, ns, W * 0.36f, t.name);
            hs_text(dl, F, ns, ImVec2(W * 0.405f, hy0 + H * 0.012f), white, cut);
            const char *st = !strcmp(t.tstate, "signup") ? "Sign-ups open" : !strcmp(t.tstate, "checkin") ? "Check-in open" : !strcmp(t.tstate, "running") ? "In progress" : !strcmp(t.tstate, "done") ? "Finished" : !strcmp(t.tstate, "cancelled") ? "Cancelled" : t.tstate;
            snprintf(tx, sizeof tx, "%s   -   %d players   -   organizer %s", st, t.nent, t.organizer[0] ? t.organizer : "?");
            dl->AddText(f, H * 0.021f, ImVec2(W * 0.405f, hy0 + H * 0.058f), dim, tx);
        } else dl->AddText(f, H * 0.024f, ImVec2(W * 0.405f, (hy0 + hy1) * 0.5f - H * 0.012f), dim, "Double elimination  -  best of 3, top 8 and finals best of 5  -  3 stocks  -  legal stages");
        dl->AddLine(ImVec2(0, hy1), ImVec2(W, hy1), IM_COL32(255, 255, 255, 40), H * 0.002f);
        {   float lh = (hy1 - hy0) * 1.24f, lw = hs_logo_w(lh);      /* (2026-12-08) the owner's logo, at the right */
            if (lw > 0) hs_logo(dl, ImVec2(W * 0.985f - lw, hy0 - (hy1 - hy0) * 0.12f), lh, 1.0f); }
    }
    /* ---- the tabs */
    if (money) { if (t.err[0]) { float es = H * 0.021f; hs_fit(cut, sizeof cut, f, es, W * 0.6f, t.err); dl->AddText(f, es, ImVec2(W * 0.965f - hs_w(f, es, cut), H * 0.143f), amber, cut); } }
    else {   const char *names[4] = {"MY SET", t.is_arena ? "TABLE" : "BRACKET", "PLAYERS", org ? "ORGANIZER" : "MOD"};
        float x = W * 0.035f, y = H * 0.135f, s = H * 0.026f;
        dl->AddText(f, s * 0.8f, ImVec2(x, y + s * 0.22f), dim, "L"); x += s * 1.3f;
        for (int i = 0; i < tabs; i++) {
            if (i == TT_SET && tabs > 1 && tt_set_hidden(&t)) continue;      /* (2026-12-16) the BRACKET TV: no MY SET */
            const char *nm = i == TT_SET && !t.focus ? "TOURNAMENTS" : i == TT_SET && g_tt_tv ? "SIGN UP" : names[i];
            float w = hs_w(F, s, nm) + s * 2.0f; ImVec2 a(x, y), b(x + w, y + s * 1.5f);
            hs_slant(dl, a, b, s * 0.4f, i == g_tt_tab ? IM_COL32(255, 210, 90, 255) : IM_COL32(40, 44, 90, 230), i == g_tt_tab ? IM_COL32(225, 130, 30, 255) : IM_COL32(20, 22, 50, 230));
            dl->AddText(F, s, ImVec2(x + s, y + s * 0.25f), i == g_tt_tab ? IM_COL32(30, 16, 0, 255) : white, nm);
            if (i == TT_ORG && t.nflags) { char nb[8]; snprintf(nb, sizeof nb, "%d", t.nflags); dl->AddCircleFilled(ImVec2(b.x - s * 0.2f, a.y), s * 0.45f, red); dl->AddText(f, s * 0.6f, ImVec2(b.x - s * 0.2f - hs_w(f, s * 0.6f, nb) * 0.5f, a.y - s * 0.32f), white, nb); }
            x += w + s * 0.5f;
        }
        dl->AddText(f, s * 0.8f, ImVec2(x, y + s * 0.22f), dim, "R");
        if (t.err[0]) { float es = H * 0.021f; hs_fit(cut, sizeof cut, f, es, W * 0.4f, t.err); dl->AddText(f, es, ImVec2(W * 0.965f - hs_w(f, es, cut), y + s * 0.3f), amber, cut); }
    }
    const ImVec2 v0(W * 0.035f, H * 0.2f), v1(W * 0.965f, H * 0.9f);
    float bx = W * 0.035f, by = H * 0.935f, bs = H * 0.026f;
    if (!t.known) {
        const char *m = net_online() <= 0 ? "Online play is off: turn it on in F1 > Online." : "Asking the lobby for the tournaments...";
        float ms = H * 0.03f; dl->AddText(f, ms, ImVec2((W - hs_w(f, ms, m)) * 0.5f, H * 0.5f), amber, m);
        hs_button(dl, f, bs, &bx, by, "B", "Back");
        return;
    }
    if (t.off) {
        const char *m = "This lobby server has no tournaments (an older version).";
        float ms = H * 0.03f; dl->AddText(f, ms, ImVec2((W - hs_w(f, ms, m)) * 0.5f, H * 0.5f), amber, m);
        hs_button(dl, f, bs, &bx, by, "B", "Back");
        return;
    }
    if (g_tt_tab == TT_SET && !t.focus) {               /* ---- the list */
        float y = v0.y + H * 0.02f, rh = H * 0.085f;
        if (!t.n) {
            const char *m1 = "No tournaments right now.", *m2 = t.can_create ? "Y: create one. The players sign up here; you start it when everyone is in." : "When the organizer opens one it appears here: press A on it to sign up.";
            dl->AddText(F, H * 0.04f, ImVec2((W - hs_w(F, H * 0.04f, m1)) * 0.5f, H * 0.42f), white, m1);
            dl->AddText(f, H * 0.025f, ImVec2((W - hs_w(f, H * 0.025f, m2)) * 0.5f, H * 0.5f), dim, m2);
        }
        for (int i = 0; i < t.n; i++) {
            const NetTourneyItem *it = &t.list[i];
            int on = i == g_tt_row;
            ImVec2 a(v0.x + W * 0.05f, y + rh * i), b(v1.x - W * 0.05f, y + rh * i + rh * 0.85f);
            tt_card_bg(dl, a, b, rh * 0.2f, on ? IM_COL32(120, 70, 215, 255) : IM_COL32(40, 44, 96, 240), on ? IM_COL32(60, 30, 120, 255) : IM_COL32(16, 18, 44, 240), on ? white : IM_COL32(110, 120, 190, 140), on ? H * 0.004f : H * 0.0015f);
            float ns = rh * 0.38f; hs_fit(cut, sizeof cut, F, ns, (b.x - a.x) * 0.45f, it->name);
            hs_text(dl, F, ns, ImVec2(a.x + rh * 0.45f, a.y + rh * 0.2f), white, cut);
            const char *st = !strcmp(it->state, "signup") ? "SIGN-UPS OPEN" : !strcmp(it->state, "checkin") ? "CHECK-IN" : !strcmp(it->state, "running") ? "IN PROGRESS" : !strcmp(it->state, "done") ? "FINISHED" : "CANCELLED";
            ImU32 sc = !strcmp(it->state, "running") ? red : !strcmp(it->state, "done") ? dim : green;
            hs_pill(dl, f, rh * 0.26f, a.x + (b.x - a.x) * 0.62f, a.y + rh * 0.42f, st, sc, IM_COL32(10, 10, 20, 255), 0);
            snprintf(tx, sizeof tx, "%d players%s%s", it->players, it->signed_up ? "   -   you are in" : "", it->organizer ? "   -   yours" : "");
            if (t.l_arena[i]) {                         /* (2026-12-12) an arena: by time, entered at any moment */
                char sp[32] = ""; if (t.l_left[i] > 0) tt_span(sp, sizeof sp, t.l_left[i]);
                snprintf(tx, sizeof tx, "ARENA%s%s  -  %d playing%s", sp[0] ? "  -  ends in " : "", sp, t.l_in[i], t.l_me[i] == 1 ? "  -  you are in" : t.l_me[i] == 2 ? "  -  you are paused" : !strcmp(it->state, "running") ? "  -  enter any time" : "");
            }
            dl->AddText(f, rh * 0.25f, ImVec2(a.x + (b.x - a.x) * 0.72f, a.y + rh * 0.29f), it->signed_up ? gold : dim, tx);
        }
        if (t.n) hs_button(dl, f, bs, &bx, by, "A", "Look");
        if (t.can_create) hs_button(dl, f, bs, &bx, by, "Y", "Create a tournament");
        hs_button(dl, f, bs, &bx, by, "B", "Close");
    } else if (g_tt_tab == TT_SET) {                   /* ---- the tournament looked at: this player's place in it */
        int pre = !strcmp(t.tstate, "signup") || !strcmp(t.tstate, "checkin");
        if (money && t.set < 0) {                       /* (2026-12-13) between the lobby's words: nothing of a tournament */
            hs_text_outline(dl, F, H * 0.05f, ImVec2(v0.x, v0.y + H * 0.06f), white, IM_COL32(20, 20, 50, 255), "Getting your moneymatch...");
            dl->AddText(f, H * 0.026f, ImVec2(v0.x, v0.y + H * 0.135f), white, "Its stage steps appear here by themselves.");
            hs_button(dl, f, bs, &bx, by, "B", "Close");
        } else if (t.set < 0) {
            float y = v0.y + H * 0.03f, s = H * 0.03f;
            int ai = tt_arena_item(&t);                 /* (2026-12-12) an arena */
            dl->AddText(f, s * 0.8f, ImVec2(v0.x, y), dim, ai >= 0 || t.is_arena ? "Rules: ARENA: play set after set until the time is over  -  a set won = 1 point  -  the most points wins  -  enter, pause and come back when you want"
                                                                                 : "Rules: double elimination (lose two sets and you are out)  -  best of 3, top 8 and the finals best of 5");
            dl->AddText(f, s * 0.8f, ImVec2(v0.x, y + s * 1.2f), dim, ai >= 0 || t.is_arena ? "every set: best of 3, 3 stocks, 7:00, items off  -  game 1: strike the starter stages; then the winner bans 3 and the loser picks  -  the sets count for your rating"
                                                                                           : "3 stocks, 7:00, items off  -  game 1: strike the starter stages; then the winner bans 3 and the loser picks  -  the games count for your rating");
            y += s * 3.2f;
            const char *head = "", *line = "";
            ImU32 hc = white;
            static char atx[220]; char sp[32] = "";
            if (ai >= 0 && t.l_left[ai] > 0) tt_span(sp, sizeof sp, t.l_left[ai]);
            if (ai >= 0 && pre && t.l_me[ai] == 0) { head = "You are not in yet"; line = "A: enter. You can also enter later, while the arena is on."; }
            else if (ai >= 0 && pre) { head = "You are in"; line = "Keep the game open: when the arena starts, your first set appears here by itself. Y: leave."; hc = green; }
            else if (ai >= 0 && !strcmp(t.tstate, "running") && t.l_me[ai] == 0) { head = "The arena is on"; snprintf(atx, sizeof atx, "It ends in %s. A: enter now and play: your first set appears here by itself. R: the table.", sp[0] ? sp : "a moment"); line = atx; hc = gold; }
            else if (ai >= 0 && !strcmp(t.tstate, "running") && t.l_me[ai] == 2) { head = "You are paused"; snprintf(atx, sizeof atx, "No new sets for you. Your %d point%s stay. A: come back and play (it ends in %s).", t.l_points[ai], t.l_points[ai] == 1 ? "" : "s", sp[0] ? sp : "a moment"); line = atx; hc = amber; }
            else if (ai >= 0 && !strcmp(t.tstate, "running")) {
                head = t.l_left[ai] > 0 ? "Looking for your next rival..." : "Time is over: the last sets are ending"; hc = green;
                snprintf(atx, sizeof atx, "%d point%s  -  %s place  -  %s%s. Your set appears here by itself: keep the game open. Y: pause.", t.l_points[ai], t.l_points[ai] == 1 ? "" : "s",
                         t.l_place[ai] ? tt_ord(t.l_place[ai]) : "-", sp[0] ? "ends in " : "no new sets", sp);
                line = atx;
            }
            else if (pre && t.me < 0) { head = "You are not signed up"; line = "A: sign up. The bracket is seeded by rating when it starts."; }
            else if (pre && !strcmp(t.tstate, "checkin") && !t.own_in) { head = "Check in now!"; line = "A: check in, or you are left out when the organizer starts."; hc = amber; }
            else if (pre) { head = "You are in"; line = "Keep the game open: when it starts, your first set appears here by itself. Y: withdraw."; hc = green; }
            else if (!strcmp(t.status, "wait")) {
                head = "Waiting for your next set"; hc = green;
                if (t.next_br) { char rn[48]; tt_round_name(&t, t.next_br, t.next_round, rn, sizeof rn); snprintf(tx, sizeof tx, "Next: %s against %s. It appears here by itself when it is ready.", rn, t.next_who[0] ? t.next_who : "the winner of another set"); line = tx; }
                else line = "It appears here by itself when it is ready: keep the game open. R: the bracket.";
            }
            else if (!strcmp(t.status, "out")) { head = "You are out of the tournament"; snprintf(tx, sizeof tx, "%s%s  -  thanks for playing! R: see how it goes.", t.place ? "Your place: " : "", t.place ? tt_ord(t.place) : ""); line = tx; hc = dim; }
            else if (!strcmp(t.status, "dq")) { head = "You were disqualified by the organizer"; line = ""; hc = red; }
            else if (!strcmp(t.status, "done")) { head = t.place == 1 ? "CHAMPION!" : "The tournament is over"; snprintf(tx, sizeof tx, "Your place: %s. R: the final standings.", t.place ? tt_ord(t.place) : "-"); line = tx; hc = t.place == 1 ? gold : white; }
            else if (!strcmp(t.tstate, "running")) { head = "You are watching"; line = "R: the bracket, live."; }
            else if (!strcmp(t.tstate, "done")) { head = "The tournament is over"; line = "R: the bracket and the final standings."; }
            hs_text_outline(dl, F, H * 0.05f, ImVec2(v0.x, y), hc, IM_COL32(20, 20, 50, 255), head);
            dl->AddText(f, H * 0.026f, ImVec2(v0.x, y + H * 0.075f), white, line);
            if (pre && t.start_at > 0) {                /* (2026-12-05) a start time: in this PC's own time, and how long until then */
                time_t st = (time_t)t.start_at; struct tm lt; char when[64], tl[48];
#ifdef _WIN32
                localtime_s(&lt, &st);
#else
                localtime_r(&st, &lt);
#endif
                strftime(when, sizeof when, "%A %d %B, %I:%M %p", &lt);
                long long left = t.start_at - (long long)time(NULL);
                if (left > 86400) snprintf(tl, sizeof tl, "in %lld d %lld h", left / 86400, left % 86400 / 3600);
                else if (left > 3600) snprintf(tl, sizeof tl, "in %lld h %lld min", left / 3600, left % 3600 / 60);
                else if (left > 0) snprintf(tl, sizeof tl, "in %lld min", (left + 59) / 60);
                else snprintf(tl, sizeof tl, "now");
                snprintf(tx, sizeof tx, "Starts by itself %s (%s)", when, tl);
                dl->AddText(F, H * 0.03f, ImVec2(v0.x, y + H * 0.115f), gold, tx);
            }
            if (pre && t.nprizes > 0) {                 /* (2026-12-08) the prizes: rating points of the top 3 */
                char pz[160]; int o = snprintf(pz, sizeof pz, "Prizes (ranking points):");
                for (int i = 0; i < t.nprizes && i < 3; i++) if (t.prizes[i] > 0) o += snprintf(pz + o, sizeof pz - (size_t)o, "   %s +%d", tt_ord(i + 1), t.prizes[i]);
                dl->AddText(F, H * 0.028f, ImVec2(v0.x, y + H * 0.155f), gold, pz);
            }
            if (t.nplaces) {                            /* the standings so far */
                float sy = y + H * 0.14f; dl->AddText(F, H * 0.03f, ImVec2(v0.x, sy), gold, "STANDINGS"); sy += H * 0.05f;
                for (int i = 0; i < t.nplaces && i < 8; i++) {
                    int e = t.places[i][1], p = t.places[i][0];
                    snprintf(tx, sizeof tx, "%s", tt_ord(p));
                    dl->AddText(F, H * 0.028f, ImVec2(v0.x, sy), p == 1 ? gold : white, tx);
                    draw_emblem(dl, ImVec2(v0.x + W * 0.07f, sy + H * 0.016f), H * 0.034f, tt_rank(tt_erating(&t, e)));
                    dl->AddText(f, H * 0.026f, ImVec2(v0.x + W * 0.09f, sy + H * 0.002f), white, tt_ename(&t, e));
                    if (p >= 1 && p <= t.nprizes && t.prizes[p - 1] > 0) {      /* (2026-12-08) its prize */
                        char pz[24]; snprintf(pz, sizeof pz, "+%d pts", t.prizes[p - 1]);
                        dl->AddText(F, H * 0.024f, ImVec2(v0.x + W * 0.09f + hs_w(f, H * 0.026f, tt_ename(&t, e)) + W * 0.015f, sy + H * 0.003f), gold, pz);
                    }
                    sy += H * 0.042f;
                }
            }
            if (ai >= 0 && !strcmp(t.tstate, "running")) {
                if (t.l_me[ai] != 1) hs_button(dl, f, bs, &bx, by, "A", t.l_me[ai] == 2 ? "Come back" : "Enter the arena");
                else hs_button(dl, f, bs, &bx, by, "Y", "Pause");
            }
            else if (pre && t.me < 0) hs_button(dl, f, bs, &bx, by, "A", ai >= 0 ? "Enter the arena" : "Sign up");
            if (pre && !strcmp(t.tstate, "checkin") && t.me >= 0 && !t.own_in) hs_button(dl, f, bs, &bx, by, "A", "Check in");
            if (pre && t.me >= 0) hs_button(dl, f, bs, &bx, by, "Y", ai >= 0 ? "Leave" : "Withdraw");
            hs_button(dl, f, bs, &bx, by, "L/R", t.is_arena ? "Table / Players" : "Bracket / Players");
            hs_button(dl, f, bs, &bx, by, "B", tt_in(&t) && t.own_id == t.focus ? "Close" : "All tournaments");
        } else {                                        /* ---- this player's set */
            char rn[48]; tt_round_name(&t, t.br ? t.br : 'W', t.round, rn, sizeof rn);
            int oe = tt_find_ent(&t, t.opp), orat = tt_erating(&t, oe), me_rat = tt_erating(&t, t.me);
            /* the top: round, me vs them, score */
            {   float y = v0.y, s = H * 0.03f;
                int fresh = g_tt_new_set == t.set && g_tt_new_until && GetTickCount64() < g_tt_new_until;
                if (fresh) snprintf(tx, sizeof tx, "NEW RIVAL: %s  -  %s, best of %d  (your set against %s is over)", t.opp, rn, t.set_bo ? t.set_bo : 3, g_tt_prev_opp);
                else if (money) snprintf(tx, sizeof tx, "MONEYMATCH  -  best of %d  -  game %d", t.set_bo ? t.set_bo : 3, t.game);
                else snprintf(tx, sizeof tx, "%s  -  best of %d  -  game %d", rn, t.set_bo ? t.set_bo : 3, t.game);
                hs_text(dl, F, s, ImVec2(v0.x, y), fresh ? (((GetTickCount64() / 400) & 1) ? gold : white) : t.br == 'L' ? IM_COL32(140, 190, 255, 255) : t.br == 'G' ? gold : IM_COL32(255, 140, 140, 255), tx);
                float cy = y + H * 0.055f, ch = H * 0.1f;
                ImVec2 a0(v0.x, cy), a1(W * 0.42f, cy + ch), b0(W * 0.58f, cy), b1(v1.x, cy + ch);
                tt_card_bg(dl, a0, a1, ch * 0.25f, IM_COL32(110, 40, 60, 245), IM_COL32(30, 10, 20, 245), gold, H * 0.003f);
                tt_card_bg(dl, b0, b1, ch * 0.25f, IM_COL32(40, 50, 110, 245), IM_COL32(10, 12, 32, 245), IM_COL32(255, 255, 255, 120), H * 0.002f);
                draw_emblem(dl, ImVec2(a0.x + ch * 0.6f, cy + ch * 0.5f), ch * 0.7f, tt_rank(me_rat));
                draw_emblem(dl, ImVec2(b1.x - ch * 0.6f, cy + ch * 0.5f), ch * 0.7f, tt_rank(orat));
                const char *myname = t.me >= 0 ? tt_ename(&t, t.me) : "You";
                hs_fit(cut, sizeof cut, F, ch * 0.36f, (a1.x - a0.x) * 0.6f, myname); hs_text(dl, F, ch * 0.36f, ImVec2(a0.x + ch * 1.1f, cy + ch * 0.12f), white, cut);
                if (me_rat > 0) { snprintf(tx, sizeof tx, "Rating %d", me_rat); dl->AddText(f, ch * 0.22f, ImVec2(a0.x + ch * 1.1f, cy + ch * 0.6f), dim, tx); }
                hs_fit(cut, sizeof cut, F, ch * 0.36f, (b1.x - b0.x) * 0.6f, t.opp); hs_text(dl, F, ch * 0.36f, ImVec2(b1.x - ch * 1.1f - hs_w(F, ch * 0.36f, cut), cy + ch * 0.12f), white, cut);
                if (orat > 0) { snprintf(tx, sizeof tx, "Rating %d", orat); dl->AddText(f, ch * 0.22f, ImVec2(b1.x - ch * 1.1f - hs_w(f, ch * 0.22f, tx), cy + ch * 0.6f), dim, tx); }
                snprintf(tx, sizeof tx, "%d - %d", t.mine, t.theirs);
                float ss = ch * 0.75f; hs_text_outline(dl, F, ss, ImVec2((W - hs_w(F, ss, tx)) * 0.5f, cy + ch * 0.05f), white, IM_COL32(40, 20, 80, 255), tx);
                snprintf(tx, sizeof tx, "first to %d", t.need ? t.need : 2); dl->AddText(f, ch * 0.2f, ImVec2((W - hs_w(f, ch * 0.2f, tx)) * 0.5f, cy + ch * 0.82f), dim, tx);
            }
            float py = v0.y + H * 0.185f;
            if (t.dcw_who >= 0) {                       /* a disconnected player's clock */
                if (t.dcw_who == 1) snprintf(tx, sizeof tx, "%s lost the connection. If they are not back in %d:%02d, the game is yours.", t.opp, t.dcw_secs / 60, t.dcw_secs % 60);
                else snprintf(tx, sizeof tx, "You lost the connection. Get back within %d:%02d or the game goes to %s.", t.dcw_secs / 60, t.dcw_secs % 60, t.opp);
                float s = H * 0.026f; ImVec2 a(v0.x, py), b(v1.x, py + s * 1.8f);
                dl->AddRectFilled(a, b, hs_alpha(IM_COL32(200, 60, 30, 255), 0.55f + 0.3f * hs_pulse(3)), s * 0.4f);
                dl->AddText(f, s, ImVec2(a.x + s, a.y + s * 0.4f), white, tx);
                py += s * 2.4f;
            }
            if (t.ns_secs >= 0 && t.dcw_who < 0) {      /* (2026-12-05) the set waits for a player to show up */
                if (t.ns_me) snprintf(tx, sizeof tx, "Get ready (+) within %d:%02d or you lose the set. If neither of you is ready, one of you goes on at random.", t.ns_secs / 60, t.ns_secs % 60);
                else snprintf(tx, sizeof tx, "%s has %d:%02d to show up and get ready. If not, the set is yours.", t.opp, t.ns_secs / 60, t.ns_secs % 60);
                float s = H * 0.026f; ImVec2 a(v0.x, py), b(v1.x, py + s * 1.8f);
                dl->AddRectFilled(a, b, hs_alpha(t.ns_me ? IM_COL32(200, 140, 20, 255) : IM_COL32(40, 120, 200, 255), 0.55f + 0.3f * hs_pulse(3)), s * 0.4f);
                dl->AddText(f, s, ImVec2(a.x + s, a.y + s * 0.4f), white, tx);
                py += s * 2.4f;
            }
            if (t.spw_n > 0 && (!strcmp(t.phase, "chars") || !strcmp(t.phase, "go"))) {      /* (lobby 2.9) the game waits for its watchers */
                snprintf(tx, sizeof tx, "Waiting for %d spectator%s to get back to the main menu (at most %d:%02d more): then the game starts.", t.spw_n, t.spw_n == 1 ? "" : "s", t.spw_secs / 60, t.spw_secs % 60);
                float s = H * 0.026f; ImVec2 a(v0.x, py), b(v1.x, py + s * 1.8f);
                dl->AddRectFilled(a, b, hs_alpha(IM_COL32(40, 120, 200, 255), 0.55f + 0.3f * hs_pulse(3)), s * 0.4f);
                dl->AddText(f, s, ImVec2(a.x + s, a.y + s * 0.4f), white, tx);
                py += s * 2.4f;
            }
            const char *ph = t.phase;
            int stagey = !strcmp(ph, "strike") || !strcmp(ph, "ban") || !strcmp(ph, "pick");
            if (stagey) {                               /* ---- the stages: strike / ban / pick */
                const char *title = !strcmp(ph, "strike") ? "GAME 1: STRIKE THE STAGES" : !strcmp(ph, "ban") ? "BAN STAGES" : "PICK THE STAGE";
                hs_text_outline(dl, F, H * 0.04f, ImVec2(v0.x, py), white, IM_COL32(110, 0, 10, 255), title);
                const char *how = !strcmp(ph, "strike") ? "Take turns removing stages (1, then 2, then 1): the stage left is game 1's." :
                                  !strcmp(ph, "ban") ? "The winner of the last game bans stages the loser may not pick." : "The loser of the last game picks the stage of this one.";
                dl->AddText(f, H * 0.022f, ImVec2(v0.x + hs_w(F, H * 0.04f, title) + W * 0.02f, py + H * 0.012f), dim, how);
                if (t.my_turn && !strcmp(ph, "pick")) snprintf(tx, sizeof tx, "YOUR TURN: pick the stage to play  (A)");
                else if (t.my_turn) snprintf(tx, sizeof tx, "YOUR TURN: REMOVE %d stage%s  (A, then A again)", t.left > 0 ? t.left : 1, t.left == 1 || t.left <= 0 ? "" : "s");
                else snprintf(tx, sizeof tx, "%s %s...", t.opp, !strcmp(ph, "pick") ? "picks the stage" : !strcmp(ph, "ban") ? "bans" : "strikes");
                float ts_ = H * 0.03f;
                hs_text(dl, F, ts_, ImVec2(v0.x, py + H * 0.055f), t.my_turn ? hs_alpha(gold, 0.75f + 0.25f * hs_pulse(5)) : dim, tx);
                if (t.turn_secs >= 0) { snprintf(tx, sizeof tx, "%d s", t.turn_secs); dl->AddText(F, ts_, ImVec2(v1.x - hs_w(F, ts_, tx), py + H * 0.055f), t.turn_secs <= 10 ? red : white, tx); }
                int n = t.npool; int cols = n > 5 ? 4 : n; if (cols < 1) cols = 1;
                int rows_ = (n + cols - 1) / cols;
                float gy = py + H * 0.11f, gw = (v1.x - v0.x) / cols, gh = (v1.y - gy - H * 0.01f) / (rows_ ? rows_ : 1); if (gh > gw * 0.5f) gh = gw * 0.5f;
                for (int i = 0; i < n; i++) {
                    int struck = 0; for (int k = 0; k < t.nstruck; k++) if (!strcmp(t.pool[i], t.struck[k])) struck = 1;
                    float cx = v0.x + gw * (i % cols), cy = gy + gh * (i / cols);
                    int on = t.my_turn && i == g_tt_stage_at && !struck;
                    float g_ = on ? gw * 0.01f * (0.6f + 0.4f * hs_pulse(6)) : 0;
                    int rm = on && strcmp(ph, "pick") ? (g_tt_arm == i ? 2 : 1) : 0;
                    tt_stage_card(dl, f, t.pool[i], ImVec2(cx + gw * 0.03f - g_, cy + gh * 0.05f - g_), ImVec2(cx + gw * 0.97f + g_, cy + gh * 0.95f + g_), on, struck, 0, H, rm);
                }
                if (t.my_turn && !strcmp(ph, "pick")) hs_button(dl, f, bs, &bx, by, "A", "Pick");
                else if (t.my_turn && g_tt_arm >= 0 && g_tt_arm < t.npool) { char cl[96]; snprintf(cl, sizeof cl, "Confirm: remove %s", net_tourney_stage_name(t.pool[g_tt_arm])); hs_button(dl, f, bs, &bx, by, "A", cl); hs_button(dl, f, bs, &bx, by, "B", "Cancel"); }
                else if (t.my_turn) hs_button(dl, f, bs, &bx, by, "A", "Remove");
            } else if (!strcmp(ph, "chars") || !strcmp(ph, "go")) {      /* ---- the fighters, ready */
                float sw = (v1.x - v0.x) * 0.36f, sh = sw * 0.5f;
                if (sh > v1.y - py - H * 0.1f) { sh = v1.y - py - H * 0.1f; sw = sh * 2; }
                ImVec2 s0(v0.x, py + H * 0.05f), s1(v0.x + sw, py + H * 0.05f + sh);
                dl->AddText(F, H * 0.028f, ImVec2(v0.x, py), gold, "STAGE");
                tt_stage_card(dl, f, t.stage[0] ? t.stage : "battle_field", s0, s1, 0, 0, 1, H);
                float fx = v0.x + sw + W * 0.03f, fw = (v1.x - fx - W * 0.02f) * 0.5f, fh = fw * 0.5f; if (fh > sh) { fh = sh; fw = fh * 2; }
                int mi = -1; for (int i = 0; g_tt_fighter[0] && i < HALL_FIGHTERS; i++) if (!strcmp(k_hall_fighters[i].id, g_tt_fighter)) mi = i;
                int oi = tt_fighter_of(t.their_chara);
                dl->AddText(F, H * 0.028f, ImVec2(fx, py), gold, "YOU");
                tt_fighter_card(dl, f, F, mi, ImVec2(fx, py + H * 0.05f), ImVec2(fx + fw, py + H * 0.05f + fh), t.ready_me ? "READY" : mi < 0 ? "X: choose" : "+ when ready", t.ready_me, H);
                dl->AddText(F, H * 0.028f, ImVec2(fx + fw + W * 0.02f, py), dim, t.opp);
                tt_fighter_card(dl, f, F, oi, ImVec2(fx + fw + W * 0.02f, py + H * 0.05f), ImVec2(fx + fw * 2 + W * 0.02f, py + H * 0.05f + fh), t.ready_them ? "READY" : "choosing...", t.ready_them, H);
                float iy = py + H * 0.07f + (sh > fh ? sh : fh);
                const char *msg;
                if (t.first == 2 && !t.ready_them) { snprintf(tx, sizeof tx, "%s won the last game: they choose their fighter first, then you.", t.opp); msg = tx; }
                else if (t.first == 1 && !t.ready_me) msg = "You won the last game: choose your fighter first (+), then the other player chooses.";
                else if (t.ready_me && t.ready_them) msg = "Both ready: the game starts now...";
                else if (t.ready_me) { snprintf(tx, sizeof tx, "Waiting for %s to be ready. B: not ready (change your fighter).", t.opp); msg = tx; }
                else msg = "X: choose your fighter   +: ready. The game starts from the main menu when both players are ready.";
                dl->AddText(f, H * 0.026f, ImVec2(v0.x, iy), t.ready_me && t.ready_them ? green : white, msg);
                if (!match_start_on_main_menu() && !rbn_hs_waiting()) dl->AddText(f, H * 0.022f, ImVec2(v0.x, iy + H * 0.04f), amber, "Go back to the main menu: the game starts from there.");
                {   char cl[96]; snprintf(cl, sizeof cl, "Your controls: %s", net_hall_ctl() >= 0 ? net_hall_ctl_name() : "the default ones (ZL: choose)");      /* (2026-12-06) */
                    dl->AddText(f, H * 0.022f, ImVec2(v0.x, iy + H * 0.075f), net_hall_ctl() >= 0 ? gold : dim, cl); }
                hs_button(dl, f, bs, &bx, by, "X", "Fighter");
                hs_button(dl, f, bs, &bx, by, "ZL", "Controls");
                hs_button(dl, f, bs, &bx, by, "+", t.ready_me ? "Not ready" : "Ready");
            } else if (!strcmp(ph, "playing")) {
                snprintf(tx, sizeof tx, "Game %d is being played%s%s", t.game, t.stage[0] ? " on " : "", t.stage[0] ? net_tourney_stage_name(t.stage) : "");
                hs_spinner(dl, ImVec2(v0.x + H * 0.02f, py + H * 0.03f), H * 0.018f, green);
                hs_text(dl, F, H * 0.035f, ImVec2(v0.x + H * 0.05f, py + H * 0.01f), white, tx);
                dl->AddText(f, H * 0.022f, ImVec2(v0.x + H * 0.05f, py + H * 0.065f), dim, "Its result comes by itself from both games. If something went wrong, Y: report a problem.");
            } else if (!strcmp(ph, "cut") || !strcmp(ph, "review")) {
                /* (2026-12-18, owner: "darles la potestad ... si los dos estan de acuerdo puedan tomar esa decision solos. y
                 * solo llamar un mod cuando una decision no se pueda tomar sola ... sencillo y claro en las pantallas como que
                 * si fuera para ninos de 10 anios"; in Spanish, his choice) the two players choose what happens with the game
                 * that was cut (or that one of them reported): the SAME choice = done. Else a mod. The set's chat beside it. */
                int rev = !strcmp(ph, "review");
                float s = H * 0.03f, bot = v1.y - H * 0.012f;
                ImVec2 a(v0.x, py), b(v0.x + (v1.x - v0.x) * 0.60f, bot);
                hs_slant(dl, a, b, H * 0.02f, rev ? IM_COL32(110, 70, 10, 245) : IM_COL32(120, 30, 20, 245), rev ? IM_COL32(50, 30, 0, 245) : IM_COL32(50, 10, 5, 245));
                if (rev) snprintf(tx, sizeof tx, "UN MOD VA A DECIDIR");
                else if (t.cut_last) snprintf(tx, sizeof tx, "PROBLEMA CON EL JUEGO ANTERIOR");
                else snprintf(tx, sizeof tx, "EL JUEGO %d SE CORTÓ", t.game);
                hs_text(dl, F, s * 1.25f, ImVec2(a.x + s, a.y + s * 0.4f), amber, tx);
                if (!rev && t.cut_secs >= 0) { snprintf(tx, sizeof tx, "%d:%02d", t.cut_secs / 60, t.cut_secs % 60); hs_text(dl, F, s * 1.25f, ImVec2(b.x - s - hs_w(F, s * 1.25f, tx), a.y + s * 0.4f), t.cut_secs <= 30 ? red : white, tx); }
                float ly = a.y + s * 2.1f, ls = s * 0.74f, iw = b.x - a.x - s * 2;
                if (t.cut_last) snprintf(tx, sizeof tx, "Reportado por %s. Ese juego lo ganó %s.", t.cut_why[0] ? t.cut_why : "un jugador", t.cut_was == 1 ? "TÚ" : t.cut_was == 2 ? t.opp : "?");
                else if (t.cut_mine >= 0 && t.cut_theirs >= 0) snprintf(tx, sizeof tx, "Vidas cuando se cortó: tú %d, %s %d.%s", t.cut_mine, t.opp, t.cut_theirs, t.cut_culprit == 1 ? " El corte fue de TU lado." : t.cut_culprit == 2 ? " El corte fue del lado del rival." : "");
                else snprintf(tx, sizeof tx, "%s", t.cut_culprit == 1 ? "El corte fue de TU lado." : t.cut_culprit == 2 ? "El corte fue del lado del rival." : "No se sabe de qué lado se cortó.");
                hs_fit(cut, sizeof cut, f, ls, iw, tx); dl->AddText(f, ls, ImVec2(a.x + s, ly), white, cut); ly += ls * 1.7f;
                if (rev) {
                    dl->AddText(F, s * 0.95f, ImVec2(a.x + s, ly), white, "ESPERA AQUÍ."); ly += s * 1.5f;
                    dl->AddText(f, ls, ImVec2(a.x + s, ly), white, "Un mod va a ver este juego y decide quién lo gana"); ly += ls * 1.35f;
                    dl->AddText(f, ls, ImVec2(a.x + s, ly), white, "o si se juega otra vez. No tienes que hacer nada."); ly += ls * 1.9f;
                    dl->AddText(f, ls, ImVec2(a.x + s, ly), dim, "Mientras, pueden hablar en el chat: el mod lo lee."); ly += ls * 1.6f;
                } else {
                    dl->AddText(F, s * 0.95f, ImVec2(a.x + s, ly), white, "¿QUÉ HACEMOS? ELIGE UNA:"); ly += s * 1.6f;
                    char o3[64]; snprintf(o3, sizeof o3, "GANÓ %s", t.opp);
                    const struct { int code; const char *key, *what; } op[4] = {
                        {1, "A", t.cut_last ? "NO CUENTA: JUGARLO OTRA VEZ" : "JUGARLO OTRA VEZ"}, {3, "X", "GANÉ YO"}, {4, "Y", o3}, {2, "+", "LLAMAR A UN MOD"}};
                    float rh = (bot - ly - s * 3.4f) / 4; if (rh > H * 0.062f) rh = H * 0.062f;
                    for (int k = 0; k < 4; k++) {
                        ImVec2 r0(a.x + s, ly + rh * k), r1(b.x - s, ly + rh * k + rh * 0.88f);
                        int mine = t.cut_cmine == op[k].code, theirs = t.cut_ctheirs == op[k].code;
                        dl->AddRectFilled(r0, r1, mine ? IM_COL32(150, 110, 10, 235) : IM_COL32(20, 22, 60, 215), rh * 0.2f);
                        if (mine || theirs) dl->AddRect(r0, r1, mine && theirs ? green : mine ? gold : IM_COL32(120, 200, 255, 255), rh * 0.2f, 0, H * 0.004f);
                        float kx = r0.x + rh * 0.45f;
                        hs_button(dl, F, rh * 0.42f, &kx, r0.y + rh * 0.44f, op[k].key, op[k].what);
                        const char *tag = mine && theirs ? "LOS DOS" : mine ? "TÚ" : theirs ? t.opp : NULL;
                        if (tag) { hs_fit(cut, sizeof cut, F, rh * 0.36f, iw * 0.3f, tag); dl->AddText(F, rh * 0.36f, ImVec2(r1.x - rh * 0.3f - hs_w(F, rh * 0.36f, cut), r0.y + rh * 0.24f), mine ? white : IM_COL32(120, 200, 255, 255), cut); }
                    }
                    ly += rh * 4 + s * 0.3f;
                    int same = t.cut_cmine && t.cut_cmine == t.cut_ctheirs, diff = t.cut_cmine && t.cut_ctheirs && !same;
                    const char *m1 = same ? "DE ACUERDO: se hace ahora..." : diff ? "NO ELIGIERON LO MISMO. Hablen en el chat y cambien," : "Si los dos eligen LO MISMO, se hace.";
                    const char *m2 = same ? "" : diff ? "o llamen a un mod (+)." : "Si no se ponen de acuerdo, decide un mod.";
                    dl->AddText(F, ls * 1.05f, ImVec2(a.x + s, ly), same ? green : diff ? red : gold, m1); ly += ls * 1.4f;
                    dl->AddText(F, ls * 1.05f, ImVec2(a.x + s, ly), diff ? red : gold, m2);
                }
                tt_draw_chat(dl, f, F, &t, ImVec2(b.x + W * 0.012f, py), ImVec2(v1.x, bot), H, 1);
            } else {
                snprintf(tx, sizeof tx, "Your set against %s is about to begin...", t.opp);
                hs_text(dl, F, H * 0.035f, ImVec2(v0.x, py + H * 0.01f), white, tx);
            }
            if (strcmp(ph, "cut") && strcmp(ph, "review")) {      /* (2026-12-18) the set's chat: its last line, all through the set */
                int last = -1; for (int i = 0; i < t.nch; i++) if (t.ch[i].set == t.set) last = i;
                if (last >= 0) snprintf(tx, sizeof tx, "CHAT  %s: %s", t.ch[last].name, t.ch[last].text); else snprintf(tx, sizeof tx, "CHAT con %s: RS o tecla T para escribirle.", t.opp);
                hs_fit(cut, sizeof cut, f, H * 0.021f, (v1.x - v0.x) * 0.55f, tx);
                dl->AddText(f, H * 0.021f, ImVec2(v1.x - hs_w(f, H * 0.021f, cut), v1.y - H * 0.03f * (t.nlog + 1) - H * 0.004f), last >= 0 ? IM_COL32(120, 200, 255, 255) : dim, cut);
            }
            if (t.nlog && strcmp(ph, "cut") && strcmp(ph, "review")) {      /* the set's history (not under the agreement: it fills the panel) */
                float ly = v1.y - H * 0.025f * t.nlog;
                for (int i = 0; i < t.nlog; i++) { hs_fit(cut, sizeof cut, f, H * 0.019f, v1.x - v0.x, t.log[i]); dl->AddText(f, H * 0.019f, ImVec2(v0.x, ly + H * 0.025f * i), IM_COL32(190, 195, 220, 220), cut); }
            }
            if (strcmp(ph, "cut") && strcmp(ph, "review")) hs_button(dl, f, bs, &bx, by, "Y", "Problema");
            hs_button(dl, f, bs, &bx, by, "RS", "Chat");
            if (t.leave_secs == 0 && strcmp(t.phase, "playing")) hs_button(dl, f, bs, &bx, by, "ZR", "Cancel this set");      /* (2026-12-12) a set nobody plays */
            else if (t.leave_secs > 0) { char lv[96]; snprintf(lv, sizeof lv, "Rival not playing? You can cancel this set in %d s (ZR).", t.leave_secs); dl->AddText(f, H * 0.02f, ImVec2(v0.x, v1.y - H * 0.03f), dim, lv); }
            if (!money) hs_button(dl, f, bs, &bx, by, "L/R", t.is_arena ? "Table" : "Bracket");
            if (g_tt_arm < 0) hs_button(dl, f, bs, &bx, by, "B", t.ready_me ? "Not ready" : "Close");      /* (armed: B cancels, said above) */
        }
    } else if (g_tt_tab == TT_BRACKET && t.focus && t.is_arena) {      /* ---- (2026-12-12) an arena's table */
        float y = v0.y + H * 0.02f, rh = H * 0.043f, x0 = v0.x, tw = (v1.x - v0.x) * 0.66f;
        long long left = !strcmp(t.tstate, "running") ? t.ar_end - (long long)time(NULL) : 0;
        char sp[32]; tt_span(sp, sizeof sp, left);
        snprintf(tx, sizeof tx, "%s", !strcmp(t.tstate, "running") ? (left > 0 ? "ENDS IN " : "TIME IS OVER: THE LAST SETS ARE ENDING") : !strcmp(t.tstate, "done") ? "FINAL TABLE" : "THE ARENA HAS NOT STARTED");
        if (!strcmp(t.tstate, "running") && left > 0) snprintf(tx + strlen(tx), sizeof tx - strlen(tx), "%s", sp);
        dl->AddText(F, H * 0.034f, ImVec2(x0, y), gold, tx);
        dl->AddText(f, H * 0.021f, ImVec2(x0 + tw + W * 0.03f, y + H * 0.008f), dim, "A set won = 1 point. Same points: the better share of sets won.");
        y += H * 0.06f;
        const float cx[5] = {0.0f, 0.07f, 0.52f, 0.63f, 0.76f};
        const char *hd[5] = {"#", "PLAYER", "POINTS", "W - L", "NOW"};
        for (int k = 0; k < 5; k++) dl->AddText(f, H * 0.02f, ImVec2(x0 + tw * cx[k], y), dim, hd[k]);
        y += H * 0.032f;
        if (!t.nar) dl->AddText(f, H * 0.026f, ImVec2(x0, y + H * 0.02f), dim, "Nobody is in yet. MY SET (L): A to enter.");
        int mine = -1; for (int i = 0; i < t.nar; i++) if (t.me >= 0 && t.own_id == t.focus && t.ar[i].ent == t.me) mine = i;
        int rows = 13;
        for (int k = 0; k < t.nar && k < rows; k++) {
            int i = (k == rows - 1 && mine >= rows) ? mine : k;      /* (this player's own row is always there) */
            int e = t.ar[i].ent; ImU32 col = i == mine ? gold : t.ar[i].state == 2 || t.ar[i].state == 3 ? dim : white;
            ImVec2 a(x0 - W * 0.006f, y + rh * k - rh * 0.1f), b(x0 + tw, y + rh * k + rh * 0.82f);
            if (i == mine) dl->AddRectFilled(a, b, IM_COL32(90, 70, 20, 150), rh * 0.2f); else if (k % 2 == 0) dl->AddRectFilled(a, b, IM_COL32(40, 44, 96, 110), rh * 0.2f);
            dl->AddText(F, rh * 0.62f, ImVec2(x0, y + rh * k), t.ar[i].place == 1 && t.ar[i].won > 0 ? gold : col, tt_ord(t.ar[i].place));
            draw_emblem(dl, ImVec2(x0 + tw * cx[1] + rh * 0.3f, y + rh * k + rh * 0.36f), rh * 0.8f, tt_rank(tt_erating(&t, e)));
            hs_fit(cut, sizeof cut, f, rh * 0.6f, tw * 0.38f, tt_ename(&t, e));
            dl->AddText(f, rh * 0.6f, ImVec2(x0 + tw * cx[1] + rh * 0.8f, y + rh * k), col, cut);
            snprintf(tx, sizeof tx, "%d", t.ar[i].won); dl->AddText(F, rh * 0.66f, ImVec2(x0 + tw * cx[2], y + rh * k - rh * 0.03f), col, tx);
            snprintf(tx, sizeof tx, "%d - %d", t.ar[i].won, t.ar[i].lost); dl->AddText(f, rh * 0.55f, ImVec2(x0 + tw * cx[3], y + rh * k + rh * 0.04f), col, tx);
            if (t.ar[i].state == 1 && t.ar[i].vs >= 0) { snprintf(tx, sizeof tx, "vs %s", tt_ename(&t, t.ar[i].vs)); hs_fit(cut, sizeof cut, f, rh * 0.5f, tw * 0.24f, tx); dl->AddText(f, rh * 0.5f, ImVec2(x0 + tw * cx[4], y + rh * k + rh * 0.07f), red, cut); }
            else dl->AddText(f, rh * 0.5f, ImVec2(x0 + tw * cx[4], y + rh * k + rh * 0.07f), t.ar[i].state == 0 ? green : dim, t.ar[i].state == 0 ? "free" : t.ar[i].state == 2 ? "paused" : t.ar[i].state == 1 ? "playing" : "away");
        }
        if (t.nar > rows) { snprintf(tx, sizeof tx, "... and %d more", t.nar - rows); dl->AddText(f, H * 0.02f, ImVec2(x0, y + rh * rows), dim, tx); }
        float rx = x0 + tw + W * 0.03f, ry = v0.y + H * 0.08f;
        dl->AddText(F, H * 0.026f, ImVec2(rx, ry), gold, "LAST SETS"); ry += H * 0.045f;
        if (!t.narm) dl->AddText(f, H * 0.021f, ImVec2(rx, ry), dim, "None yet.");
        for (int k = 0; k < t.narm; k++) {
            int wa = t.arm[k].winner == t.arm[k].a;
            snprintf(tx, sizeof tx, "%s %d - %d %s", tt_ename(&t, wa ? t.arm[k].a : t.arm[k].b), wa ? t.arm[k].sa : t.arm[k].sb, wa ? t.arm[k].sb : t.arm[k].sa, tt_ename(&t, wa ? t.arm[k].b : t.arm[k].a));
            hs_fit(cut, sizeof cut, f, H * 0.021f, (v1.x - rx), tx);
            dl->AddText(f, H * 0.021f, ImVec2(rx, ry + H * 0.03f * k), white, cut);
        }
        hs_button(dl, f, bs, &bx, by, "L/R", "My set / Players");
        hs_button(dl, f, bs, &bx, by, "B", "Back");
    } else if (g_tt_tab == TT_BRACKET) {
        if (!t.focus || !t.nsets) {
            const char *m = !t.focus ? "Look at a tournament first (MY SET: A on one)." : "The bracket is made when the organizer starts the tournament.";
            dl->AddText(f, H * 0.03f, ImVec2((W - hs_w(f, H * 0.03f, m)) * 0.5f, H * 0.5f), dim, m);
        } else tt_draw_bracket(dl, f, F, &t, W, H, v0, v1);
        if (t.w_tid && t.w_tid == t.focus) {             /* (lobby 2.7) the set this player watches */
            char st[300]; int wc = net_tourney_watch_status(st, sizeof st);      /* (2026-12-16) and what the set waits for */
            if (wc > 0) snprintf(tx, sizeof tx, "WATCHING %s  -  %s", t.w_names, st);
            else snprintf(tx, sizeof tx, "WATCHING %s%s", t.w_names, t.w_on ? "  -  their game is on: your game joins it (or their next one)" : "  -  your game goes to their game by itself");
            char fit[320]; hs_fit(fit, sizeof fit, f, H * 0.024f, v1.x - v0.x, tx);
            dl->AddText(f, H * 0.024f, ImVec2(v0.x, v1.y - H * 0.005f), wc == 2 || wc == 3 || wc == 4 || wc == 6 ? IM_COL32(255, 120, 110, 255) : wc == 1 || wc == 5 ? IM_COL32(255, 200, 90, 255) : green, fit);
        }
        if (t.nsets) { hs_button(dl, f, bs, &bx, by, "A", "Set details"); hs_button(dl, f, bs, &bx, by, "X", "Light a path"); hs_button(dl, f, bs, &bx, by, "ZL/ZR", "Zoom"); }
        if (t.nsets && g_tb_sel >= 0 && g_tb_sel < t.nsets && (t.sets[g_tb_sel].live || tt_watching(&t, &t.sets[g_tb_sel])) && t.set < 0 && !tb_has(&t.sets[g_tb_sel], t.me))
            hs_button(dl, f, bs, &bx, by, "Y", tt_watching(&t, &t.sets[g_tb_sel]) ? "Stop watching" : "Spectate");
        hs_button(dl, f, bs, &bx, by, "B", "Back");
    } else if (g_tt_tab == TT_PLAYERS) {
        float y = v0.y, rh = H * 0.052f; int vis = (int)((v1.y - y) / rh), first = g_tt_prow >= vis ? g_tt_prow - vis + 1 : 0;
        if (!t.nent) dl->AddText(f, H * 0.03f, ImVec2(v0.x, y), dim, t.focus ? "Nobody has signed up yet." : "Look at a tournament first.");
        for (int v = 0; v < vis && first + v < t.nent; v++) {
            int e = first + v, on = e == g_tt_prow; float ry = y + rh * v;
            ImVec2 a(v0.x, ry), b(v1.x, ry + rh * 0.88f);
            tt_card_bg(dl, a, b, rh * 0.2f, on ? IM_COL32(120, 70, 215, 255) : IM_COL32(36, 40, 88, 230), on ? IM_COL32(60, 30, 120, 255) : IM_COL32(14, 16, 40, 230), on ? white : e == t.me ? gold : IM_COL32(110, 120, 190, 90), on ? H * 0.003f : H * 0.0015f);
            snprintf(tx, sizeof tx, "%d", e + 1); dl->AddText(F, rh * 0.45f, ImVec2(a.x + rh * 0.4f, ry + rh * 0.18f), dim, tx);
            draw_emblem(dl, ImVec2(a.x + rh * 1.6f, ry + rh * 0.44f), rh * 0.72f, tt_rank(tt_erating(&t, e)));
            dl->AddText(F, rh * 0.42f, ImVec2(a.x + rh * 2.2f, ry + rh * 0.18f), e == t.me ? gold : white, tt_ename(&t, e));
            if (tt_erating(&t, e) > 0) { snprintf(tx, sizeof tx, "%d", tt_erating(&t, e)); dl->AddText(f, rh * 0.36f, ImVec2(a.x + (b.x - a.x) * 0.45f, ry + rh * 0.22f), dim, tx); }
            ImU32 sc; const char *st = tt_status_of(&t, e, &sc);
            hs_pill(dl, f, rh * 0.34f, a.x + (b.x - a.x) * 0.75f, ry + rh * 0.44f, st, sc, IM_COL32(10, 10, 20, 255), 0);
        }
        if (t.nent && t.nsets) hs_button(dl, f, bs, &bx, by, "A", "Their path in the bracket");
        if (t.nent && org && !strcmp(t.tstate, "running") && tt_open_set_of(&t, g_tt_prow) >= 0) hs_button(dl, f, bs, &bx, by, "X", "DQ of this set only");
        if (t.nent && org && strcmp(t.tstate, "done") && strcmp(t.tstate, "cancelled")) hs_button(dl, f, bs, &bx, by, "Y", !strcmp(t.tstate, "running") ? "DQ of the whole tournament" : "Disqualify");
        hs_button(dl, f, bs, &bx, by, "B", "Back");
    } else if (g_tt_tab == TT_ORG) {
        int pre = !strcmp(t.tstate, "signup") || !strcmp(t.tstate, "checkin");
        const char *acts[3] = {!strcmp(t.tstate, "signup") ? "Open the check-in (players confirm they are here)" : "Check-in: already open or over",
                               pre ? "Start the tournament (seeded by rating)" : "Started", strcmp(t.tstate, "done") && strcmp(t.tstate, "cancelled") ? "Cancel the tournament" : "Over"};
        int act_ok[3] = {!strcmp(t.tstate, "signup"), pre, strcmp(t.tstate, "done") && strcmp(t.tstate, "cancelled")};
        float y = v0.y, rh = H * 0.062f;
        int nact = org ? 3 : 0;                          /* (lobby 2.9: a mod sees only the sets) */
        for (int i = 0; i < nact; i++) {
            int on = g_tt_orow == i; ImVec2 a(v0.x, y + rh * i), b(v0.x + (v1.x - v0.x) * 0.55f, y + rh * i + rh * 0.85f);
            tt_card_bg(dl, a, b, rh * 0.2f, on ? IM_COL32(120, 70, 215, 255) : IM_COL32(36, 40, 88, 230), on ? IM_COL32(60, 30, 120, 255) : IM_COL32(14, 16, 40, 230), on ? white : IM_COL32(110, 120, 190, 90), on ? H * 0.003f : H * 0.0015f);
            dl->AddText(f, rh * 0.38f, ImVec2(a.x + rh * 0.4f, a.y + rh * 0.2f), act_ok[i] ? (i == 2 ? red : white) : dim, acts[i]);
        }
        float fy = org ? y + rh * 3.4f : y;
        hs_text(dl, F, H * 0.03f, ImVec2(v0.x, fy), amber, t.nflags ? (org ? "SETS WAITING FOR YOU" : "SETS WAITING FOR YOU (YOU ARE A MOD OF THIS TOURNAMENT)") : "No set needs you now. Disputes, problems and held games appear here.");
        fy += H * 0.05f;
        for (int i = 0; i < t.nflags; i++) {
            int on = g_tt_orow == nact + i; ImVec2 a(v0.x, fy + rh * i), b(v1.x, fy + rh * i + rh * 0.85f);
            tt_card_bg(dl, a, b, rh * 0.2f, on ? IM_COL32(150, 90, 20, 255) : IM_COL32(70, 46, 14, 230), IM_COL32(24, 16, 4, 230), on ? white : amber, on ? H * 0.003f : H * 0.0015f);
            snprintf(tx, sizeof tx, "%s%s", t.flags[i].review ? "[HELD] " : "", t.flags[i].text);
            hs_fit(cut, sizeof cut, f, rh * 0.36f, b.x - a.x - rh, tx); dl->AddText(f, rh * 0.36f, ImVec2(a.x + rh * 0.4f, a.y + rh * 0.22f), white, cut);
        }
        hs_button(dl, f, bs, &bx, by, "A", g_tt_orow >= nact ? "Decide" : "Do it");
        hs_button(dl, f, bs, &bx, by, "B", "Back");
        dl->AddText(f, H * 0.019f, ImVec2(v0.x, v1.y - H * 0.01f), dim, "Also on the web: the lobby's /tournament page (seeds, results, disqualifications).");
    }
    /* ---- the boxes over everything */
    if (g_tb_detail && g_tb_sel >= 0 && g_tb_sel < t.nsets) {
        const NetTourneySet *s = &t.sets[g_tb_sel];
        ImVec2 p0(W * 0.18f, H * 0.18f), p1(W * 0.82f, H * 0.86f);
        dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, 160));
        hs_slant(dl, p0, p1, H * 0.035f, IM_COL32(28, 30, 72, 252), IM_COL32(10, 10, 28, 252));
        hs_slant_edge(dl, p0, p1, H * 0.035f, IM_COL32(255, 255, 255, 160), H * 0.003f);
        char rn[48]; tt_round_name(&t, s->br, s->round, rn, sizeof rn);
        snprintf(tx, sizeof tx, "%s  -  best of %d", rn, s->bo ? s->bo : 3);
        hs_text(dl, F, H * 0.034f, ImVec2(p0.x + W * 0.03f, p0.y + H * 0.025f), gold, tx);
        float y = p0.y + H * 0.085f;
        for (int r = 0; r < 2; r++) {
            int e = s->p[r];
            draw_emblem(dl, ImVec2(p0.x + W * 0.05f, y + H * 0.025f), H * 0.05f, tt_rank(tt_erating(&t, e)));
            snprintf(tx, sizeof tx, "%s%s", tt_ename(&t, e), s->winner >= 0 && s->winner == e ? "   (won)" : "");
            dl->AddText(F, H * 0.032f, ImVec2(p0.x + W * 0.08f, y + H * 0.006f), s->winner >= 0 && s->winner == e ? gold : white, tx);
            snprintf(tx, sizeof tx, "%d", s->score[r]); dl->AddText(F, H * 0.04f, ImVec2(p1.x - W * 0.05f, y), white, tx);
            y += H * 0.06f;
        }
        y += H * 0.015f;
        int ng = 0;
        for (int i = 0; i < t.ngames; i++) {
            const NetTourneyGame *g = &t.games[i];
            if (g->set != s->id) continue;
            ng++;
            snprintf(tx, sizeof tx, "Game %d:  %s  won%s%s", g->game, g->winner >= 0 ? tt_ename(&t, s->p[g->winner & 1]) : "nobody", g->stage[0] ? "  on  " : "", g->stage[0] ? net_tourney_stage_name(g->stage) : "");
            dl->AddText(f, H * 0.026f, ImVec2(p0.x + W * 0.03f, y), white, tx);
            for (int k = 0; k < 2; k++) { int fi = tt_fighter_of(g->chara[k]); if (fi >= 0) hs_slant_image(dl, ART_SQUARE, k_hall_fighters[fi].id, ImVec2(p1.x - W * (0.12f - 0.045f * k), y - H * 0.008f), ImVec2(p1.x - W * (0.08f - 0.045f * k), y + H * 0.035f), H * 0.006f, IM_COL32(255, 255, 255, 255)); }
            y += H * 0.048f;
        }
        if (!ng) dl->AddText(f, H * 0.024f, ImVec2(p0.x + W * 0.03f, y), dim, s->live ? "Game 1 is being played." : s->p[0] < 0 || s->p[1] < 0 ? "Waiting for its players (from earlier sets)." : "No game played yet.");
        if (s->live) { snprintf(tx, sizeof tx, "LIVE: game %d, %s%s%s", s->live_game, s->live_phase, s->live_stage[0] ? ", " : "", s->live_stage[0] ? net_tourney_stage_name(s->live_stage) : ""); dl->AddText(f, H * 0.024f, ImVec2(p0.x + W * 0.03f, p1.y - H * 0.09f), red, tx); }
        if (s->flag) dl->AddText(f, H * 0.024f, ImVec2(p0.x + W * 0.03f, p1.y - H * 0.06f), amber, "This set waits for the organizer.");
        else if (tt_watching(&t, s)) dl->AddText(f, H * 0.024f, ImVec2(p0.x + W * 0.03f, p1.y - H * 0.06f), green, t.w_on ? "You are watching this set: your game joins the game in progress (or their next one)." : "You are watching this set: your game goes to their next game by itself.");
        float bx2 = p0.x + W * 0.03f, by2 = p1.y - H * 0.04f; hs_button(dl, f, bs, &bx2, by2, "B", "Close");
        if ((s->live || tt_watching(&t, s)) && t.set < 0 && !tb_has(s, t.me)) hs_button(dl, f, bs, &bx2, by2, "Y", tt_watching(&t, s) ? "Stop watching" : "Spectate");      /* (lobby 2.7) */
        if (tt_can_give(&t, s)) {                       /* (2026-12-16) the organizer: who wins it (the other one: DQ of this set) */
            char g0[64], g1[64]; snprintf(g0, sizeof g0, "%s wins", tt_ename(&t, s->p[0])); snprintf(g1, sizeof g1, "%s wins", tt_ename(&t, s->p[1]));
            hs_button(dl, f, bs, &bx2, by2, "L", g0); hs_button(dl, f, bs, &bx2, by2, "R", g1);
        }
        if (tt_stage_can(&t, s)) hs_button(dl, f, bs, &bx2, by2, "X", t.onst_tid == t.focus && t.onst_set == s->id ? "Take it off the stage" : "Put it on the STAGE (the stream)");      /* (lobby 3.8) */
        if (t.onst_tid == t.focus && t.onst_set == s->id) dl->AddText(f, H * 0.024f, ImVec2(p0.x + W * 0.03f, p1.y - H * 0.12f), IM_COL32(255, 120, 200, 255), "ON THE STAGE: played at the stage's desk, under the big screen.");
    }
    if (g_tt_ask) {
        char sw[96] = "", sw2[160] = "";
        if (g_tt_ask == TA_SETWIN) for (int i = 0; i < t.nsets; i++) if (t.sets[i].id == g_tt_ask_set) {
            const NetTourneySet *s = &t.sets[i]; int w = g_tt_ask_arg & 1;
            snprintf(sw, sizeof sw, "Give this set to %s?", tt_ename(&t, s->p[w]));
            snprintf(sw2, sizeof sw2, "%s loses it (DQ of this set only)%s", tt_ename(&t, s->p[1 - w]), s->br == 'W' ? ": drops to the losers bracket." : ".");
        }
        const char *q = g_tt_ask == TA_SETWIN ? sw : g_tt_ask == TA_LEAVE_SET ? "Cancel this set?" : g_tt_ask == TA_WITHDRAW ? "Withdraw from the tournament?" : g_tt_ask == TA_START ? "Start the tournament now?" : g_tt_ask == TA_CANCEL ? "Cancel the whole tournament?" :
                        g_tt_ask == TA_DQ ? (!strcmp(t.tstate, "running") ? "Out of the WHOLE tournament?" : "Disqualify this player?") : "Open the check-in?";
        tt_box(dl, f, W, H, q, g_tt_ask == TA_CANCEL || g_tt_ask == TA_DQ ? red : gold);
        const char *t2 = g_tt_ask == TA_SETWIN ? sw2 : g_tt_ask == TA_LEAVE_SET ? "Nobody played a game of it: nothing changes in your ranking, and you are free to play again." : g_tt_ask == TA_START && t.is_arena ? "The clock starts now. Players can enter while it runs." : g_tt_ask == TA_START ? "The bracket is made now (seeded by rating): nobody else can sign up." : g_tt_ask == TA_CANCEL ? "Every set ends; the games already played still count for the ratings." :
                         g_tt_ask == TA_DQ ? tt_ename(&t, g_tt_ask_arg) : g_tt_ask == TA_WITHDRAW ? "You can sign up again while the sign-ups are open." : "Who does not check in is left out at the start.";
        float ts2 = H * 0.024f; dl->AddText(f, ts2, ImVec2((W - hs_w(f, ts2, t2)) * 0.5f, H * 0.33f + H * 0.1f), white, t2);
        float bx2 = W * 0.36f, by2 = H * 0.67f - H * 0.06f; hs_button(dl, f, H * 0.026f, &bx2, by2, "A", "Yes"); hs_button(dl, f, H * 0.026f, &bx2, by2, "B", "No");
    }
    if (g_tt_fmt) {                                     /* (2026-12-12) Create: the format, then an arena's duration */
        tt_box(dl, f, W, H, g_tt_fmt == 1 ? "Which kind of tournament?" : "How long is the arena?", gold);
        float ts2 = H * 0.024f, yy = H * 0.33f + H * 0.085f;
        if (g_tt_fmt == 1) {
            const char *o[2] = {"BRACKET", "ARENA"};
            const char *d2[2] = {"Double elimination: lose two sets and you are out. Everyone signs up before it starts.",
                                 "By time: everyone plays set after set, a set won = 1 point. Players enter whenever they want."};
            for (int k = 0; k < 2; k++) {
                ImU32 c = k == g_tt_fmt_at ? gold : dim;
                snprintf(tx, sizeof tx, "%s %s", k == g_tt_fmt_at ? ">" : " ", o[k]);
                dl->AddText(F, H * 0.034f, ImVec2(W * 0.3f, yy + H * 0.085f * k), c, tx);
                dl->AddText(f, H * 0.02f, ImVec2(W * 0.3f + H * 0.03f, yy + H * 0.085f * k + H * 0.04f), k == g_tt_fmt_at ? white : dim, d2[k]);
            }
            float bx2 = W * 0.36f, by2 = H * 0.67f - H * 0.06f; hs_button(dl, f, H * 0.026f, &bx2, by2, "Up/Down", "Choose"); hs_button(dl, f, H * 0.026f, &bx2, by2, "A", "OK"); hs_button(dl, f, H * 0.026f, &bx2, by2, "B", "Cancel");
        } else {
            snprintf(tx, sizeof tx, "<   %d hour%s   >", k_tt_dur_min[g_tt_dur] / 60, k_tt_dur_min[g_tt_dur] == 60 ? "" : "s");
            dl->AddText(F, H * 0.045f, ImVec2((W - hs_w(F, H * 0.045f, tx)) * 0.5f, yy + H * 0.01f), gold, tx);
            const char *t3 = "After creating it: ORGANIZER tab > Start (the clock starts then), or set a start time on the web page.";
            dl->AddText(f, ts2 * 0.9f, ImVec2((W - hs_w(f, ts2 * 0.9f, t3)) * 0.5f, yy + H * 0.09f), white, t3);
            float bx2 = W * 0.36f, by2 = H * 0.67f - H * 0.06f; hs_button(dl, f, H * 0.026f, &bx2, by2, "Left/Right", "Duration"); hs_button(dl, f, H * 0.026f, &bx2, by2, "A", "Create the arena"); hs_button(dl, f, H * 0.026f, &bx2, by2, "B", "Back");
        }
    }
    if (g_tt_prob_open) {
        tt_box(dl, f, W, H, "¿QUÉ PROBLEMA HUBO CON EL JUEGO?", amber);
        static const char *why[4] = {"Lag (el juego iba mal)", "Escenario o reglas equivocadas", "Trampa", "Otra cosa"};
        for (int i = 0; i < 4; i++) dl->AddText(f, H * 0.028f, ImVec2(W * 0.32f, H * 0.42f + H * 0.045f * i), i == g_tt_prob_at ? gold : white, why[i]);
        dl->AddText(f, H * 0.028f, ImVec2(W * 0.295f, H * 0.42f + H * 0.045f * g_tt_prob_at), gold, ">");
        float bx2 = W * 0.36f, by2 = H * 0.67f - H * 0.045f; hs_button(dl, f, H * 0.024f, &bx2, by2, "A", "Enviar"); hs_button(dl, f, H * 0.024f, &bx2, by2, "B", "Volver");
    }
    if (g_tt_dec >= 0 && g_tt_dec < t.nflags) {
        const NetTourneyFlag *fl = &t.flags[g_tt_dec];
        tt_box(dl, f, W, H, fl->text, amber);
        char a_[80] = "side A", b_[80] = "side B";
        {   const char *vs = strstr(fl->text, " vs "), *co = vs ? strchr(vs + 4, ':') : NULL;
            if (vs) { snprintf(a_, sizeof a_, "%.*s", (int)(vs - fl->text), fl->text); if (co) snprintf(b_, sizeof b_, "%.*s", (int)(co - vs - 4), vs + 4); } }
        char o0[120], o1[120]; snprintf(o0, sizeof o0, "GAME PARA %s", a_); snprintf(o1, sizeof o1, "GAME PARA %s", b_);
        const char *opts[5] = {o0, o1, "REPETIR EL JUEGO", "Detener el set (hasta que decidas)", "Volver"};
        {   int nc = 0; for (int i = 0; i < t.nch; i++) if (t.ch[i].set == fl->set) nc++;      /* (2026-12-18) what the two said, beside the box */
            if (nc) {
                static NetTourney only; only = t; only.nch = 0;
                for (int i = 0; i < t.nch; i++) if (t.ch[i].set == fl->set) only.ch[only.nch++] = t.ch[i];
                tt_draw_chat(dl, f, F, &only, ImVec2(W * 0.77f, H * 0.33f), ImVec2(W * 0.985f, H * 0.67f), H, 0);
            } }
        for (int i = 0; i < 5; i++) dl->AddText(f, H * 0.026f, ImVec2(W * 0.32f, H * 0.41f + H * 0.04f * i), i == g_tt_dec_at ? gold : white, opts[i]);
        dl->AddText(f, H * 0.026f, ImVec2(W * 0.295f, H * 0.41f + H * 0.04f * g_tt_dec_at), gold, ">");
    }
    if (g_tt_ctl_open) {                                /* (2026-12-06) the controls list (the Ranked Room's look) */
        ImVec2 p0(W * 0.3f, H * 0.14f), p1(W * 0.7f, H * 0.91f);
        dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, 150));
        hs_slant(dl, p0, p1, H * 0.03f, IM_COL32(28, 30, 72, 252), IM_COL32(10, 10, 28, 252));
        hs_slant_edge(dl, p0, p1, H * 0.03f, white, H * 0.004f);
        int mi_ = -1; for (int i = 0; g_tt_fighter[0] && i < HALL_FIGHTERS; i++) if (!strcmp(k_hall_fighters[i].id, g_tt_fighter)) mi_ = i;
        char tt[96]; snprintf(tt, sizeof tt, "Controls for %s", mi_ >= 0 ? tt_fighter_name(mi_) : "your fighter");
        dl->AddText(f, H * 0.034f, ImVec2(p0.x + W * 0.02f, p0.y + H * 0.012f), gold, tt);
        dl->AddText(f, H * 0.02f, ImVec2(p0.x + W * 0.02f, p1.y - H * 0.062f), dim, "Your name tags (their controls). Remembered for this");
        dl->AddText(f, H * 0.02f, ImVec2(p0.x + W * 0.02f, p1.y - H * 0.036f), dim, "fighter.   A: choose   B: back");
        int rows_ = g_hs_ctl_n + 1, vis = 12, first = g_hs_ctl_at >= vis ? g_hs_ctl_at - vis + 1 : 0;
        float gy = p0.y + H * 0.065f, gh = (p1.y - gy - H * 0.075f) / vis, gx = p0.x + W * 0.02f, gw = p1.x - p0.x - W * 0.04f;
        for (int v = 0; v < vis && first + v < rows_; v++) {
            int i = first + v; float cy = gy + gh * v;
            int on = i == g_hs_ctl_at, chosen = i == 0 ? net_hall_ctl() < 0 : g_hs_ctl_idx[i - 1] == net_hall_ctl();
            ImVec2 c0(gx, cy + 2), c1(gx + gw, cy + gh - 2);
            dl->AddRectFilled(c0, c1, on ? IM_COL32(60, 70, 140, 240) : IM_COL32(20, 22, 50, 230));
            if (on || chosen) dl->AddRect(c0, c1, on ? white : gold, 0.0f, 0, H * 0.003f);
            float fs = gh * 0.55f; if (fs > H * 0.03f) fs = H * 0.03f;
            dl->AddText(f, fs, ImVec2(gx + gw * 0.05f, cy + (gh - fs) * 0.5f), chosen ? gold : white, i == 0 ? "Default controls (no name tag)" : g_hs_ctl_names[i - 1]);
        }
    }
    if (g_tt_pick_open) {                               /* the fighter grid (the Ranked Room's look) */
        dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, 200));
        ImVec2 p0(W * 0.03f, H * 0.05f), p1(W * 0.97f, H * 0.95f);
        hs_slant(dl, ImVec2(p0.x - H * 0.03f, p0.y), ImVec2(W * 0.42f, p0.y + H * 0.075f), H * 0.03f, IM_COL32(236, 54, 62, 255), IM_COL32(150, 16, 30, 255));
        hs_text_outline(dl, F, H * 0.05f, ImVec2(p0.x + W * 0.01f, p0.y + H * 0.012f), white, IM_COL32(110, 0, 10, 255), "CHOOSE YOUR FIGHTER");
        dl->AddText(f, H * 0.026f, ImVec2(W * 0.45f, p0.y + H * 0.025f), gold, tt_fighter_name(g_tt_pick_at));
        {   char cl[160]; look_label(cl, sizeof cl, k_hall_fighters[g_tt_pick_at].id, 0);      /* (2026-12-05; 2026-12-10: or the skin, and its picture) */
            float ps = H * 0.085f, px = W * 0.635f, py = p0.y - H * 0.005f;
            look_image(dl, ART_SQUARE, k_hall_fighters[g_tt_pick_at].id, ImVec2(px, py), ImVec2(px + ps, py + ps), ps * 0.15f);
            hs_slant_edge(dl, ImVec2(px, py), ImVec2(px + ps, py + ps), ps * 0.15f, IM_COL32(140, 220, 255, 255), H * 0.0025f);
            char fit[160]; hs_fit(fit, sizeof fit, f, H * 0.024f, W * 0.97f - (px + ps + W * 0.01f), cl);
            dl->AddText(f, H * 0.024f, ImVec2(px + ps + W * 0.01f, p0.y + H * 0.027f), IM_COL32(140, 220, 255, 255), fit); }
        int rows_ = (HALL_FIGHTERS + HALL_PICK_COLS - 1) / HALL_PICK_COLS;
        float gx = p0.x, gy = p0.y + H * 0.1f, gw = (p1.x - p0.x) / HALL_PICK_COLS, gh = (p1.y - gy - H * 0.05f) / rows_; const float kt = gh * 0.16f;
        for (int i = 0; i < HALL_FIGHTERS; i++) {
            float cx = gx + gw * (i % HALL_PICK_COLS), cy = gy + gh * (i / HALL_PICK_COLS);
            int on = i == g_tt_pick_at, chosen = !strcmp(g_tt_fighter, k_hall_fighters[i].id);
            ImVec2 c0(cx + gw * 0.03f, cy + gh * 0.04f), c1(cx + gw * 0.97f, cy + gh * 0.96f);
            hs_slant(dl, c0, c1, kt, on ? IM_COL32(255, 210, 90, 255) : IM_COL32(58, 64, 120, 255), on ? IM_COL32(220, 120, 30, 255) : IM_COL32(22, 24, 56, 255));
            if (!(on ? look_image(dl, ART_SQUARE, k_hall_fighters[i].id, c0, ImVec2(c1.x, c1.y - (c1.y - c0.y) * 0.2f), kt * 0.8f)      /* (2026-12-10: the cursor's in the colour / skin) */
                     : hs_slant_image(dl, ART_SQUARE, k_hall_fighters[i].id, c0, ImVec2(c1.x, c1.y - (c1.y - c0.y) * 0.2f), kt * 0.8f, IM_COL32(255, 255, 255, 255), 1.0f)))
                hs_spinner(dl, ImVec2((c0.x + c1.x) * 0.5f, (c0.y + c1.y) * 0.4f), gh * 0.12f, IM_COL32(255, 255, 255, 120));
            hs_slant_edge(dl, c0, c1, kt, on ? white : chosen ? gold : IM_COL32(255, 255, 255, 60), on ? H * 0.004f : chosen ? H * 0.003f : H * 0.0015f);
            float fs = (c1.y - c0.y) * 0.16f; char nm[48]; snprintf(nm, sizeof nm, "%s", k_hall_fighters[i].name); { size_t L = strlen(nm); if (L > 2 && nm[L - 1] == '*') nm[L - 2] = 0; }
            hs_fit(cut, sizeof cut, f, fs, (c1.x - c0.x) * 0.92f, nm);
            dl->AddText(f, fs, ImVec2((c0.x + c1.x - hs_w(f, fs, cut)) * 0.5f, c1.y - fs * 1.15f), chosen ? gold : white, cut);
        }
        float bx2 = p0.x, by2 = p1.y + H * 0.005f; hs_button(dl, f, bs, &bx2, by2, "A", "Choose"); hs_button(dl, f, bs, &bx2, by2, "L/R", "Colour"); hs_button(dl, f, bs, &bx2, by2, "B", "Back");
        if (g_mii_open) mii_draw(dl, f, F, W, H);       /* (2026-12-27) a Mii Fighter: which Mii, its specials */
    }
    if (g_tt_toast[0] && ImGui::GetTime() - g_tt_toast_t < 4.0) {
        float s = H * 0.026f;
        float tw = hs_w(f, s, g_tt_toast) + s * 2; ImVec2 a((W - tw) * 0.5f, H * 0.84f), b2((W + tw) * 0.5f, H * 0.84f + s * 1.9f);
        dl->AddRectFilled(a, b2, IM_COL32(16, 14, 36, 245), s * 0.5f); dl->AddRect(a, b2, amber, s * 0.5f, 0, H * 0.003f);
        dl->AddText(f, s, ImVec2(a.x + s, a.y + s * 0.45f), amber, g_tt_toast);
    }
}
/* (2026-12-16, owner: "cuando una partida este crasheada o algo asi y se este espectando se tiene que decir a los espectadores
 * para que no crean que esta jugando... y si no entro tambien le tiene que decir para que no solo esperen sin saber") a
 * watcher outside the fight (the rooms, the main menu): a bar at the top with the set it watches and what that set waits for
 * (net_tourney_watch_status: the lobby's "wn"): red when the game is NOT being played (cut, a lost connection, a review),
 * amber while a player is awaited or the set-up goes on, green when its game is played or about to be. */
static void draw_watch_note(void) {
    NetTourney &t = g_ts;
    if (!t.known || !t.w_tid || t.set >= 0 || g_t_open || g_open || g_rs_open || g_room_open || rpl_play_active()) return;
    if (rbg_score_slot() >= 0 || (dm_fight_on() && nnro_fighter_modules() > 0) || net_tourney_in_match()) return;
    if (g_jk_open || g_lr_open || g_tv_open || g_cl_open || g_tw_open || g_yt_open || g_ac_open || g_hs_pick_open || g_hs_stage_open) return;
    if (!g_hall_open && !match_start_on_main_menu()) return;
    char st[300], tx[420], fit[420];
    int code = net_tourney_watch_status(st, sizeof st);
    if (code < 0 || !st[0]) return;
    ImGuiIO &io = ImGui::GetIO();
    ImDrawList *dl = ImGui::GetForegroundDrawList();
    ImFont *f = g_font_game ? g_font_game : ImGui::GetFont();
    const float W = io.DisplaySize.x, H = io.DisplaySize.y, s = H * 0.022f;
    int bad = code == 2 || code == 3 || code == 4 || code == 6, wait = code == 1 || code == 5;
    snprintf(tx, sizeof tx, "%s %s:  %s", cl_es() ? "VIENDO" : "WATCHING", t.w_names, st);
    hs_fit(fit, sizeof fit, f, s, W * 0.9f, tx);
    float w = hs_w(f, s, fit) + s * 2.0f, y0 = H * (g_hall_open ? 0.058f : 0.02f);
    ImVec2 p0((W - w) * 0.5f, y0), p1((W + w) * 0.5f, y0 + s * 1.9f);
    ImU32 edge = bad ? IM_COL32(255, 110, 100, 255) : wait ? IM_COL32(255, 196, 80, 255) : IM_COL32(110, 230, 140, 255);
    dl->AddRectFilled(p0, p1, bad ? IM_COL32(70, 12, 18, 240) : IM_COL32(12, 12, 26, 235), s * 0.9f);
    dl->AddRect(p0, p1, bad ? hs_alpha(edge, 0.6f + 0.4f * hs_pulse(3)) : edge, s * 0.9f, 0, H * 0.003f);
    dl->AddText(f, s, ImVec2(p0.x + s, (p0.y + p1.y) * 0.5f - s * 0.5f), bad ? IM_COL32(255, 225, 220, 255) : IM_COL32(240, 242, 250, 255), fit);
    {   static int said = -2; if (code != said) { said = code; printf("menu: watching %s: the bar says: %s\n", t.w_names, st); fflush(stdout); } }
}
