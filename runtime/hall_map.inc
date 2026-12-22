/* hall_map.inc - (2026-12-14, owner: "the Ranked Room as a 2D pixel-art map where everyone walks, and to play you go to a
 * station and sit, as in Gather") the Ranked Room's second view. Included by menu.cpp before draw_hall_screen.
 *
 * The map is only another view of the same room: sitting, the line, watching, ready, challenges and moneymatches are the
 * same NET_HALL_* operations as the list's (hs_station_a, hs_member_a). Only the positions are new on the network
 * (net_hall_walk_send / net_hall_walk_get, lobby 3.6 HALL_POS / HALL_WALK). Seated players and the ones in a line are drawn
 * at their station from NetHall (the lobby decides), the others where they walk, or at the entrance (a game showing the
 * list, an older game).
 *
 * Two rooms (owner, same day: "the tournaments in a room of their own with about 15 setups: when your set comes you get a
 * station, you go and sit there, and sitting opens the stage bans"): 0 the Ranked Room (hall_map*), 1 the Tournament Room
 * (hall_tmap*), through the Ranked Room's tournaments corner (a door) and back by the Tournament Room's door. The lobby gives
 * a set its station (TOURNEY_STATE "stn", the doc's K lines); A at it sits this player there and opens the Tournament
 * screen (the bans, the fighter, ready: as before); B there brings it back to its seat, B on the map stands it up. A walker
 * says its room in its look (bit 3) and that it sits (bit 4). Without the Tournament Room's files, or out of the Ranked
 * Room, the set's screen opens by itself as before.
 *
 * The looks (owner: "the character generator ... so you can customize your character"): a premade avatar (hall_chars) or
 * one made of LimeZu's Character Generator pieces (hall_parts: body, eyes, outfit, hairstyle, accessory, drawn one over the
 * other), chosen at the mirror; the pieces travel as a 32-bit code in HALL_POS / HALL_WALK (bit 31: made of pieces; bits
 * 0-3 body, 4-6 eyes, 7-14 outfit, 15-22 hairstyle, 23-30 accessory + 1 (0 none), each an index in hall_map.map's part list).
 *
 * Its files come from the server beside the exe (scripts/run.py fetch_server_media; tools/hall_map/bake.py makes them from
 * LimeZu's "Modern Interiors" and "Character Generator", limezu.itch.io): hall_map_lo.rgba (under the players),
 * hall_map_hi.rgba (over them), hall_chars.rgba (the premade looks: 64 px a row, idle and walk, 6 frames per direction:
 * right, up, left, down), hall_parts.rgba (the pieces) and hall_map.map (text: the solid tiles, the spots, the pieces); the
 * same for the Tournament Room (hall_tmap*). Without the Ranked Room's the ZL button is not there and the list is all there
 * is. The choices (view, look, the explanation seen) are kept in config\hall_map.txt. */

extern "C" int menu_shop_open(void);                    /* shop_screen.inc */
extern "C" int menu_tourney_open(void);                 /* tourney_screen.inc */
static void tv_screen_open(const char *why);            /* (2026-12-15) tv_screen.inc: the stream on the whole screen */
static void hm_stage_draw(ImDrawList *dl, ImFont *f, ImFont *F, ImVec2 o, float z, float H, float meX, float meY, int back, int room);
static void tv_mid_open(const char *why);               /* (2026-12-17) the Ranked Room's wall screen, a bit bigger */
static void hm_bracket_tv(ImDrawList *dl, ImFont *f, ImFont *F, ImVec2 o, float z, float H, double now, int px, int py);      /* (2026-12-16) the Tournament Room's BRACKET TV */
static int tv_keys(uint64_t down);
static float g_tv_vol = 0.8f; static int g_tv_lights = 1;
static int g_jk_off;                                   /* (2026-12-15, owner: "una opcion en la rocola de apagarla para el mismo") the Rocola off for this player (hall_map.txt jkoff=) */
static float g_jk_vol = 0.5f;                           /* (2026-12-15) the jukebox's volume (juke_screen.inc; hall_map.txt jkvol=) */
static int jk_keys(uint64_t down);
static void jk_open(const char *why);
static int g_jk_fight;                                 /* (2026-12-16, owner: "un boton que este apagado por default ... para escuchar las canciones de la rocola mientras estas jugando en pelea") the Rocola in this player's fights (hall_map.txt jkfight=) */
static int g_yt_vol = 80;                              /* (2026-12-16) the YouTube TV's volume 0..100 (yt_screen.inc; hall_map.txt ytvol=) */
static void yt_open(const NetHall *h, const char *why);      /* (2026-12-16) yt_screen.inc: the Ranked Room's YouTube TV */
static int yt_seat_ip(uint32_t ip);
static void vc_pill(ImDrawList *dl, ImFont *f, float x, float y, float H);      /* (2026-12-16) voice_screen.inc: the voice chat */
static void vc_speaking(ImDrawList *dl, uint32_t ip, int me, ImVec2 c, float r);
static void vc_range(ImDrawList *dl, ImFont *f, ImVec2 c, float z);      /* (2026-12-21) the circle of who hears this player */
static int vc_card_keys(uint64_t down);                 /* (2026-12-21) the voice chat's first-time card */
static char g_yt_on_now[96];                           /* what the TV plays, for the map ("" nothing; yt_frame writes it) */
static void ad_when(long long when, char *big, size_t nb, char *brief, size_t nbr, char *left, size_t nl);      /* (ad_banner.inc) */
static void test_shot(const char *what);                                                                         /* (menu.cpp, tests) */
/* (2026-12-15, owner: "zoom in y zoom out a las salas para que podas ver todo el panorama"; "para ver bien la pantalla tenes que
 * estar muy cerca") the map's zoom: level 0 = the whole room, 3 = as before, 6 = closest. R stick click / + / the wheel up: in;
 * L stick click / - / the wheel down: out (hall_map.txt zoom=) */
static int g_hm_zoom = 3;
static void hm_config_save(void);
static const float k_hm_zoom[7] = {0.0f, 0.65f, 0.8f, 1.0f, 1.3f, 1.7f, 2.2f};      /* (0: fit the room) */
static double g_hm_zoom_t = -100;                       /* when it last changed (its level shown a moment) */
/* (2026-12-16, owner: "cuando me abre esta ventana ... me saca de las rooms y me regresa al main menu eso esta mal"; his
 * choice: "la sala detras, oscurecida") g_hall_bg: draw_hall_map is drawing the room as the backdrop of the Tournament /
 * Replays / Shop screen (menu.cpp draw_hall_backdrop): a picture only, no click and no wheel reaches it */
static int g_hall_bg;
static int room_panel_any(void);                        /* tourney_screen.inc: the Tournament or the Replays / Shop screen is a panel over this map now */
static int hm_clicked(void) { return !g_hall_bg && ImGui::IsMouseClicked(0); }
static void hm_zoom_step(int d, const char *why) {
    int z = g_hm_zoom + d; if (z < 0) z = 0; if (z > 6) z = 6;
    if (z == g_hm_zoom) return;
    g_hm_zoom = z; g_hm_zoom_t = ImGui::GetTime(); hm_config_save();
    printf("menu: hall map: zoom %d (%s)\n", z, why); fflush(stdout);
}   /* (2026-12-15) the stream's volume, the stage's moving lights (hall_map.txt) */

enum { HM_STATIONS = 30, HM_PLACES = 24, HM_SEEN = 128, HM_LOTS = 8 };
enum { HM_NONE = 0, HM_SEAT, HM_BENCH, HM_PLACE, HM_PLAYER };
struct HmRoom {
    int ok; ULONGLONG try_t;                            /* (try_t: when its files were last looked for) */
    int w, h, ts, chars;
    char solid[128 * 128];
    struct { int on, tvx, tvy, s1x, s1y, s2x, s2y, bx, by, bx0, bx1; } st[HM_STATIONS + 1];
    struct { char name[16]; int x, y; } pl[HM_PLACES]; int npl;
    int ex, ey;
    struct { int to, x0, y0, x1, y1, dir; } dr[4]; int ndr;      /* (2026-12-14) the doors to the other room: walking into one goes through */
    int stg[4], big[4], has_stg, has_big;               /* (2026-12-15) the Tournament Room's stage and its giant screen (px: x0 y0 x1 y1) */
    int ring[4], has_ring;                              /* (2026-12-15) the Coliseo's ring (px) */
    int court[4], has_court, statue[5][2];              /* (2026-12-22) Smash Town: the ball's court (px), the statues' feet (1..3 the week's, 4 the champion; 0: none) */
    int lot[HM_LOTS + 1][4];                            /* (2026-12-22) Smash Town's neighbourhood: the building of lot 1..8 (px: x0 y0 x1 y1; x1 0: none). Its door: the place "lot<n>" */
};
/* (2026-12-15, owner: "para llegar a el tenes que salir de la smash house que te lleva a un pueblito que se llama smash town
 * y ahi esta el edificio de el coliseo") four rooms: 0 the Ranked Room (the Smash House), 1 its Tournament Room, 2 SMASH TOWN
 * (outside: through the Ranked Room's door at the bottom), 3 the COLISEO (a building of the town; coli_screen.inc). A walker's
 * room is two bits of its look: 8 and 0x40 (lobby 3.10). */
/* (2026-12-22, owner: "casas ... para cada uno de los equipos y que ellos puedan decorar"; "cuartos tambien para cada
 * integrante") two more rooms, each one shell for many: 4 a TEAM HOUSE's common room, 5 a member's room. Which house and
 * which member's: g_hm_house / g_hm_hroom (house_screen.inc; on the wire: Smash Town's bits + house * 16 + room, lobby 3.21). */
enum { HM_ROOMS = 6, HM_TOWN = 2, HM_COLI = 3, HM_HOUSE = 4, HM_BROOM = 5 };
static int g_hm_house, g_hm_hroom;                      /* the team house this player is in (rooms 4 / 5) and, in room 5, whose room (the member's slot 1..8) */
static HmRoom g_hmr[HM_ROOMS];
static int g_hm_room;                                   /* the room this player is in */
#define g_hm (g_hmr[g_hm_room])
static const char *const k_hm_base[HM_ROOMS] = {"hall_map", "hall_tmap", "hall_town", "hall_colis", "hall_house", "hall_broom"};
static const char *const k_hm_name[HM_ROOMS] = {"the Ranked Room", "the Tournament Room", "Smash Town", "the Palenque", "a team house", "a member's room"};
static const char *const k_hm_title[HM_ROOMS] = {"RANKED ROOM", "TOURNAMENT ROOM", "SMASH TOWN", "EL PALENQUE", "CASA", "CUARTO"};
static int hm_look_room(int look) { return ((look & 8) ? 1 : 0) | ((look & 0x40) ? 2 : 0); }
static int hm_room_bits(int room) { return room >= HM_HOUSE ? 0x40 : ((room & 1) ? 8 : 0) | ((room & 2) ? 0x40 : 0); }      /* (a house: the town's bits, see above) */
static int hm_where(void) { return g_hm_room >= HM_HOUSE ? g_hm_house * 16 + (g_hm_room == HM_BROOM ? g_hm_hroom : 0) : 0; }
/* a walker the lobby told of is in the room (and the house, and the member's room) this player is in */
static int hm_walk_here(const NetHallWalker *w) {
    const int wr = w->house ? ((w->house & 15) ? HM_BROOM : HM_HOUSE) : hm_look_room(w->look);
    return wr == g_hm_room && (g_hm_room < HM_HOUSE || w->house == hm_where());
}
/* the room to walk into next on the way from one room to another (the town is between the Smash House and the Coliseo) */
static int hm_next_room(int from, int to) {
    if (from == to) return to;
    if (from == HM_BROOM) return HM_HOUSE;
    if (from == HM_HOUSE) return HM_TOWN;
    if (from == 1) return 0;
    if (from == HM_COLI) return HM_TOWN;
    if (from == HM_TOWN) return to == HM_COLI ? HM_COLI : 0;
    return to == 1 ? 1 : HM_TOWN;
}
static void ho_open(const char *why);                   /* house_screen.inc: the team houses' screen (the list; found one) */
static void ho_shop_open(const char *why);              /* ... (2026-12-22) the furniture shop's list */
static const char *ho_lot_name(int lot);                /* ... the house on a lot of the neighbourhood, or "LOTE LIBRE" */
static const char *ho_lot_hint(int lot);                /* ... what A does at its door */
static int ho_lot_of(int house);                        /* ... the lot a house stands on (0: unknown) */
static int ho_lot_at(int lot);                          /* ... -1: that lot is free */
static void ho_lot_a(int lot);                          /* ... A at a lot's door */
static void ho_lots_draw(ImDrawList *dl, ImFont *f, ImVec2 o, float z);      /* ... the houses of the neighbourhood */
static void ho_decor(const char *why);                  /* ... the furniture of the room this player is in */
static void ho_entered(void);                           /* ... this player walked into a house's room: its state is asked for */
static const char *ho_room_of(int slot);                /* ... the member whose room that door of the house is ("": nobody's) */
static int ho_solid(int tx, int ty);                    /* ... a piece of furniture stands on that tile of the room */
static void ho_furn_draw(ImDrawList *dl, ImVec2 o, float z, int pass, float y0, float y1);      /* ... the room's furniture: pass 0 the flat pieces, 1 the standing ones whose foot is in y0 < y <= y1 */
static void ho_map_draw(ImDrawList *dl, ImFont *f, ImVec2 o, float z, float H);      /* ... the piece being placed, the cursor */
static void cl_open(int tab, const char *why);          /* coli_screen.inc: the Coliseo's screen (0: the fight / the pool, 1: set up a fight) */
static int cl_keys(uint64_t down);
static void cl_drink_draw(ImDrawList *dl, uint32_t ip, ImVec2 at, float z);      /* (2026-12-21) the drink a player bought at the bar, in its hand */
/* (2026-12-22) town_screen.inc: Smash Town's fountain, missions, WANTED poster, shop (clothes and pets), statues, ball */
enum { TW_P_FOUNTAIN = 1, TW_P_MISSIONS, TW_P_WANTED, TW_P_SHOP, TW_P_INTRO /* the first time in the town: what is here */ };
static int g_tw_intro_seen;
static void tw_open(int panel, const char *why);
static int tw_keys(const NetHall *h, uint64_t down);
static int tw_piece_ok(int kind, int index);            /* a piece of the mirror may be chosen (not the shop's, or bought) */
static int tw_has_shop(void);                           /* the lobby has the town's shop */
static void tw_flame_draw(ImDrawList *dl, ImFont *f, uint32_t ip, float x, float y, float ns);
static void tw_statues_draw(ImDrawList *dl, ImFont *f, ImVec2 o, float z, float H, int ctex, int cw, int ch);
static void tw_ball_draw(ImDrawList *dl, ImFont *f, ImFont *F, ImVec2 o, float z, float H, double now);
static void tw_poster_draw(ImDrawList *dl, ImFont *f, ImFont *F, const NetHall &h, ImVec2 foot, float H);
/* (2026-12-22, owner: "Se busca (recompensas)") SE BUSCA: the SotoCoins on the head of a player with this ranked win streak
 * (the lobby's rule, tools/net/bounty.py; 0: not wanted) */
static int hm_bounty(const NetHall *h, int streak) {
    if (h->wt_min <= 0 || streak < h->wt_min) return 0;
    int c = h->wt_c0 + h->wt_step * (streak - h->wt_min);
    return c > h->wt_cap ? h->wt_cap : c;
}
static int cl_fight_on(void);                           /* a Coliseo fight is announced or being played */
static int cl_es(void);                                 /* (coli_screen.inc) the game is in Spanish */
static void cl_ring_draw(ImDrawList *dl, ImFont *f, ImFont *F, ImVec2 o, float z, float H, int ctex, int cw, int ch);
static int cl_fighter(uint32_t ip);                     /* this player fights in the Coliseo's set now (drawn in the ring) */
/* the Character Generator's pieces (hall_map.map "part" lines: kind, style, colour, its strip in hall_parts.rgba) */
enum { HP_BODY, HP_EYES, HP_OUTFIT, HP_HAIR, HP_ACC, HP_KINDS };
static struct { int n, sw, sh, row; int nk[HP_KINDS]; struct { short style, colour, strip; } k[HP_KINDS][256]; } g_hp;
static struct { int tex, w, h; } g_hp_tex;              /* hall_parts' texture this frame (0: not loaded) */
static float g_hm_x = -1, g_hm_y = -1;                  /* this player's feet on the map (px) */
static int g_hm_dir = 3, g_hm_walking, g_hm_avatar = -1, g_hm_intro_seen;
static uint32_t g_hm_code;                              /* this player's look of pieces (0: the premade g_hm_avatar) */
static ULONGLONG g_hm_sent_t; static int g_hm_sent_x = -1, g_hm_sent_y = -1, g_hm_sent_look = -1, g_hm_sent_av = -1; static uint32_t g_hm_sent_code;
static int g_hm_was_state = -1;                         /* this player's NET_HP_* last frame (to stand it up in front of its seat) */
static ULONGLONG g_hm_tick_t;                          /* hm_tick's last run (a pop-up over the map stops it: not walking then) */
static int g_hm_last_st, g_hm_last_side;                /* the station it sat at (side 1 / 2) or waited at (side 0) */
static int g_hm_tsit, g_hm_tside;                       /* the Tournament Room's station this player sits at (0 none), its side (1 / 2) */
/* (2026-12-16, owner: "un tele en donde se puedan ver las brackets ... y las views donde se elijen los sets y todo lo demas solo
 * sale cuando estas en el set") g_tt_tv: the Tournament screen opened from the BRACKET TV (the bracket and the players only;
 * MY SET only to sign up or check in); g_tt_from_map: opened from the map (B / - close it back to the map, not the main menu) */
static int g_tt_tv, g_tt_from_map;
static int g_hm_nag_set = -2, g_hm_nag_game = -1;       /* the set (and game) this player was last sent to its station for */
/* (2026-12-15, owner: "cada vez que se inicie una pelea se tiene que ver la animacion de el avatar caminando hacia la estacion
 * donde le toca... en torneo") the walk to the set's station by itself: through the Tournament Room's door when in the Ranked
 * Room, along a path of free tiles, then it sits (the set's screen); a direction or B: the player walks itself */
static int g_hm_auto_want, g_hm_auto;                   /* the station to walk to (asked / walking now) */
static int g_hm_apath[1024][2], g_hm_anp, g_hm_ai, g_hm_aroom = -1; static double g_hm_aat, g_hm_auntil;
static void hm_auto_stop(const char *why);
static NetTourney g_hm_t; static ULONGLONG g_hm_t_at;
/* (2026-12-14, owner: "the tournament needs an entrance, now you just appear there") going through a door: the map fades
 * out, the other room fades in with this player walking in through its door; and the map on the whole screen */
static double g_hm_door_t, g_hm_fade_in_t, g_hm_walk_in_until; static int g_hm_door_to = -1, g_hm_walk_in_dir;
/* (g_hm_full, the map on the whole screen: menu.cpp beside g_hm_view) */   /* the tournament as the map last read it (big: static) */
static struct { int kind, station, side, place; uint32_t ip; char label[96]; } g_hm_near;      /* what A does now */
static struct { uint32_t ip; float x, y; int look, av; uint32_t code; double t; int emo; double emo_t; } g_hm_show[NET_HALL_MEMBERS];      /* the others, smoothed (emo: its emote, since emo_t) */
static int g_hm_nshow;
/* (2026-12-16, owner: "no puedo ponerle animaciones a los characters como bailes y eso? ... dale con las tres") EMOTES: hold X
 * (tap X: the fighter list, as before) or E opens the wheel; 1..7 on a keyboard do one at once. The walker's avatar byte
 * carries it in its top 3 bits (the lobby passes the byte as it is; an older game shows the premade look av % 20 for the
 * seconds of an emote). The punch, the gift and the phone are the pack's (hall_pemo / hall_cemo.rgba, baked by
 * tools/hall_map/bake.py), the dance is made of the walk (turning, hopping), the bubbles are hall_bubbles.rgba. Walking
 * ends an emote; the gift puts a gift bubble over the nearest player. */
enum { HM_EMO_NONE, HM_EMO_DANCE, HM_EMO_GIFT, HM_EMO_PUNCH, HM_EMO_PHONE, HM_EMO_HEART, HM_EMO_WOW, HM_EMO_SLEEP, HM_EMOS };
static const char *const k_hm_emo_name[HM_EMOS] = {"", "Dance", "Gift", "Punch", "Phone", "Heart", "Wow!", "Sleep"};
static const float k_hm_emo_secs[HM_EMOS] = {0, 6.0f, 3.2f, 2.5f, 7.0f, 3.0f, 2.5f, 0};      /* 0: until it walks */
static int g_hm_emo, g_hm_emo_wheel, g_hm_emo_sel = HM_EMO_DANCE, g_hm_xheld, g_hm_x_tap, g_hm_sent_emo;
static double g_hm_emo_t, g_hm_xdown_t;
static int hm_x_tap_take(void) { int t = g_hm_x_tap; g_hm_x_tap = 0; return t; }
static void hm_emote(int k, const char *why) {
    if (k <= 0 || k >= HM_EMOS) return;
    g_hm_emo = k; g_hm_emo_t = ImGui::GetTime(); g_hm_emo_wheel = 0;
    printf("menu: hall map: emote %s (%s)\n", k_hm_emo_name[k], why); fflush(stdout);
}
/* (2026-12-16) CHRISTMAS: Dec 1 to Jan 6 (the PC's date; SSBU_HALL_XMAS=1 / 0 forces it): the rooms' Christmas pictures
 * (<room>_xlo / _xhi: trees, gifts, wreaths), snow in Smash Town */
static int hm_xmas(void) {
    static int env = -2;
    if (env == -2) { const char *e = getenv("SSBU_HALL_XMAS"); env = e && e[0] ? e[0] == '1' : -1; }
    if (env >= 0) return env;
    time_t t = time(NULL); struct tm *lt = localtime(&t);
    return lt && ((lt->tm_mon == 11) || (lt->tm_mon == 0 && lt->tm_mday <= 6));
}
static uint32_t g_hm_chat_from;                         /* chat lines above this number are shown as bubbles */
static struct { uint32_t seq; double t; char name[33]; char text[256]; } g_hm_bub[12];
/* (2026-12-15, owner: "los mensajes cuando uno habla salen cortados si es muy largo encima del avatar no deberia de salir
 * cortado") a bubble's text in lines no wider than maxw: broken at spaces, a word wider than a line broken inside (never
 * inside a UTF-8 character). -> the number of lines; each is line[i] (NUL-ended), the widest in *wide. */
enum { HM_BUB_LINES = 12 };
static int hm_bub_wrap(ImFont *f, float size, float maxw, const char *text, char line[HM_BUB_LINES][260], float *wide) {
    int n = 0; *wide = 0;
    const char *p = text;
    while (*p && n < HM_BUB_LINES) {
        while (*p == ' ') p++;
        if (!*p) break;
        const char *end = p, *fit = NULL;               /* fit: the last space-break that fits */
        for (;;) {
            const char *q = end;
            while (*q && *q != ' ') q++;                /* one more word */
            if (f->CalcTextSizeA(size, FLT_MAX, 0.0f, p, q).x <= maxw || n == HM_BUB_LINES - 1) { fit = q; end = q; while (*end == ' ') end++; if (!*end) break; continue; }
            break;
        }
        const char *stop = fit;
        if (!stop) {                                    /* the first word alone is too wide: as many characters as fit */
            stop = p;
            for (;;) { const char *q = stop + 1; while ((*q & 0xC0) == 0x80) q++; if (f->CalcTextSizeA(size, FLT_MAX, 0.0f, p, q).x > maxw && stop > p) break; stop = q; if (!*stop) break; }
        }
        int len = (int)(stop - p); if (len > 259) len = 259;
        memcpy(line[n], p, (size_t)len); line[n][len] = 0;
        float w = f->CalcTextSizeA(size, FLT_MAX, 0.0f, line[n], NULL).x; if (w > *wide) *wide = w;
        n++; p = stop;
    }
    return n;
}
/* the mirror: the look being made (sel: index in each kind's list; acc -1 none), ready-made or pieces, its row */
static int g_hm_cz_row, g_hm_cz_own, g_hm_cz_av, g_hm_cz_sel[HP_KINDS];

static const char *hm_dir_file(char *out, size_t n, const char *name, const char *up) {      /* <exe folder><up><name> (as hall_art.c / rr_flag_path) */
    char exe[MAX_PATH]; DWORD k = GetModuleFileNameA(NULL, exe, MAX_PATH);
    while (k && exe[k - 1] != '\\' && exe[k - 1] != '/') k--;
    exe[k] = 0;
    if (up[0]) { char tmp[MAX_PATH + 96]; snprintf(tmp, sizeof tmp, "%s%s%s", exe, up, name); if (!_fullpath(out, tmp, (int)n)) snprintf(out, n, "%s", tmp); }
    else snprintf(out, n, "%s%s", exe, name);
    return out;
}
static void hm_config_save(void) {
    char p[MAX_PATH + 64]; hm_dir_file(p, sizeof p, "hall_map.txt", "..\\config\\");
    FILE *f = fopen(p, "w");
    if (!f) return;
    fprintf(f, "view=%s\navatar=%d\nintro=%d\ncode=%u\ntvvol=%d\ntvlights=%d\nzoom=%d\njkvol=%d\njkoff=%d\njkfight=%d\nytvol=%d\nvoicemic=%d\nvoicehear=%d\nvoicevol=%d\nvoicedev=%s\ntownintro=%d\n", g_hm_view == 1 ? "map" : "list", g_hm_avatar, g_hm_intro_seen, (unsigned)g_hm_code, (int)(g_tv_vol * 100 + 0.5f), g_tv_lights, g_hm_zoom, (int)(g_jk_vol * 100 + 0.5f), g_jk_off, g_jk_fight, g_yt_vol, g_vc_mic, g_vc_hear, g_vc_vol, g_vc_dev, g_tw_intro_seen);
    fclose(f);
}
static void hm_config_load(void) {
    if (g_hm_view >= 0) return;
    g_hm_view = 0;
    char p[MAX_PATH + 64], line[128]; hm_dir_file(p, sizeof p, "hall_map.txt", "..\\config\\");
    FILE *f = fopen(p, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        if (!strncmp(line, "view=map", 8)) g_hm_view = 1;
        else if (!strncmp(line, "avatar=", 7)) g_hm_avatar = atoi(line + 7);
        else if (!strncmp(line, "intro=", 6)) g_hm_intro_seen = atoi(line + 6);
        else if (!strncmp(line, "code=", 5)) g_hm_code = (uint32_t)strtoul(line + 5, NULL, 10);
        else if (!strncmp(line, "tvvol=", 6)) { int v = atoi(line + 6); g_tv_vol = (v < 0 ? 0 : v > 100 ? 100 : v) / 100.0f; }
        else if (!strncmp(line, "tvlights=", 9)) g_tv_lights = atoi(line + 9) != 0;
        else if (!strncmp(line, "jkvol=", 6)) { int v = atoi(line + 6); g_jk_vol = (v < 0 ? 0 : v > 100 ? 100 : v) / 100.0f; }
        else if (!strncmp(line, "jkoff=", 6)) g_jk_off = atoi(line + 6) != 0;
        else if (!strncmp(line, "jkfight=", 8)) g_jk_fight = atoi(line + 8) != 0;
        else if (!strncmp(line, "voicemic=", 9)) { int v = atoi(line + 9); g_vc_mic = v < 0 ? -1 : v ? 1 : 0; }      /* (2026-12-16) the voice chat */
        else if (!strncmp(line, "voicehear=", 10)) g_vc_hear = atoi(line + 10) != 0;
        else if (!strncmp(line, "voicedev=", 9)) { snprintf(g_vc_dev, sizeof g_vc_dev, "%s", line + 9); g_vc_dev[strcspn(g_vc_dev, "\r\n")] = 0; }      /* (2026-12-16) the microphone chosen */
        else if (!strncmp(line, "voicevol=", 9)) { int v = atoi(line + 9); g_vc_vol = v < 0 ? 0 : v > 100 ? 100 : v; }
        else if (!strncmp(line, "ytvol=", 6)) { int v = atoi(line + 6); g_yt_vol = v < 0 ? 0 : v > 100 ? 100 : v; }
        else if (!strncmp(line, "townintro=", 10)) g_tw_intro_seen = atoi(line + 10);      /* (2026-12-22) Smash Town's first-time card */
        else if (!strncmp(line, "zoom=", 5)) { int v = atoi(line + 5); g_hm_zoom = v < 0 ? 0 : v > 6 ? 6 : v; }
    }
    fclose(f);
}
static int hm_load(int room) {                          /* a room's .map and pictures beside the exe: 1 = all there */
    char p[MAX_PATH + 64], nm[48];
    const char *base = k_hm_base[room];
    snprintf(nm, sizeof nm, "%s_lo.rgba", base); { FILE *t = fopen(hm_dir_file(p, sizeof p, nm, ""), "rb"); if (!t) return 0; fclose(t); }
    snprintf(nm, sizeof nm, "%s_hi.rgba", base); { FILE *t = fopen(hm_dir_file(p, sizeof p, nm, ""), "rb"); if (!t) return 0; fclose(t); }
    { FILE *t = fopen(hm_dir_file(p, sizeof p, "hall_chars.rgba", ""), "rb"); if (!t) return 0; fclose(t); }
    snprintf(nm, sizeof nm, "%s.map", base);
    FILE *f = fopen(hm_dir_file(p, sizeof p, nm, ""), "r");
    if (!f) return 0;
    HmRoom &R = g_hmr[room];
    ULONGLONG keep_t = R.try_t;
    memset(&R, 0, sizeof R); R.try_t = keep_t;
    if (room == 0) memset(&g_hp, 0, sizeof g_hp);
    char line[512]; int row = 0, good = 0;
    while (fgets(line, sizeof line, f)) {
        int a[11]; char kd[16];
        if (!strncmp(line, "hallmap 1", 9)) good = 1;
        else if (sscanf(line, "size %d %d %d", &a[0], &a[1], &a[2]) == 3) { R.w = a[0]; R.h = a[1]; R.ts = a[2]; }
        else if (sscanf(line, "chars %d", &a[0]) == 1) R.chars = a[0];
        else if (!strncmp(line, "row ", 4) && R.w > 0 && R.w <= 128 && row < R.h && row < 128) {
            for (int x = 0; x < R.w; x++) R.solid[row * R.w + x] = line[4 + x] != '.';
            row++;
        }
        else if (sscanf(line, "station %d %d %d %d %d %d %d %d %d %d %d", &a[0], &a[1], &a[2], &a[3], &a[4], &a[5], &a[6], &a[7], &a[8], &a[9], &a[10]) == 11 && a[0] >= 1 && a[0] <= HM_STATIONS) {
            R.st[a[0]].on = 1; R.st[a[0]].tvx = a[1]; R.st[a[0]].tvy = a[2]; R.st[a[0]].s1x = a[3]; R.st[a[0]].s1y = a[4];
            R.st[a[0]].s2x = a[5]; R.st[a[0]].s2y = a[6]; R.st[a[0]].bx = a[7]; R.st[a[0]].by = a[8]; R.st[a[0]].bx0 = a[9]; R.st[a[0]].bx1 = a[10];
        }
        else if (!strncmp(line, "place ", 6) && R.npl < HM_PLACES) {
            char pn[16];
            if (sscanf(line + 6, "%15s %d %d", pn, &a[0], &a[1]) == 3) { snprintf(R.pl[R.npl].name, sizeof R.pl[0].name, "%s", pn); R.pl[R.npl].x = a[0]; R.pl[R.npl].y = a[1]; R.npl++; }
        }
        else if (sscanf(line, "arcade %d %d %d", &a[0], &a[1], &a[2]) == 3 && a[0] >= 1 && a[0] <= 9 && R.npl < HM_PLACES) {      /* (2026-12-15) a machine: older games skip the line */
            snprintf(R.pl[R.npl].name, sizeof R.pl[0].name, "arcade%d", a[0]); R.pl[R.npl].x = a[1]; R.pl[R.npl].y = a[2]; R.npl++;
        }
        else if (sscanf(line, "entry %d %d", &a[0], &a[1]) == 2) { R.ex = a[0]; R.ey = a[1]; }
        else if (sscanf(line, "stage %d %d %d %d", &a[0], &a[1], &a[2], &a[3]) == 4) { memcpy(R.stg, a, sizeof R.stg); R.has_stg = 1; }
        else if (sscanf(line, "bigscreen %d %d %d %d", &a[0], &a[1], &a[2], &a[3]) == 4 && a[2] > a[0] && a[3] > a[1]) { memcpy(R.big, a, sizeof R.big); R.has_big = 1; }
        else if (sscanf(line, "ring %d %d %d %d", &a[0], &a[1], &a[2], &a[3]) == 4 && a[2] > a[0] && a[3] > a[1]) { memcpy(R.ring, a, sizeof R.ring); R.has_ring = 1; }
        else if (sscanf(line, "court %d %d %d %d", &a[0], &a[1], &a[2], &a[3]) == 4 && a[2] > a[0] && a[3] > a[1]) { memcpy(R.court, a, sizeof R.court); R.has_court = 1; }      /* (2026-12-22) */
        else if (sscanf(line, "statue %d %d %d", &a[0], &a[1], &a[2]) == 3 && a[0] >= 1 && a[0] <= 4) { R.statue[a[0]][0] = a[1]; R.statue[a[0]][1] = a[2]; }
        else if (sscanf(line, "lot %d %d %d %d %d", &a[0], &a[1], &a[2], &a[3], &a[4]) == 5 && a[0] >= 1 && a[0] <= HM_LOTS && a[3] > a[1] && a[4] > a[2]) {      /* (2026-12-22) a lot of the neighbourhood: its building, and its door as a place */
            memcpy(R.lot[a[0]], a + 1, sizeof R.lot[0]);
            if (R.npl < HM_PLACES) { snprintf(R.pl[R.npl].name, sizeof R.pl[0].name, "lot%d", a[0]); R.pl[R.npl].x = (a[1] + a[3]) / 2; R.pl[R.npl].y = a[4] + 11; R.npl++; }
        }
        else if (sscanf(line, "door %d %d %d %d %d %d", &a[0], &a[1], &a[2], &a[3], &a[4], &a[5]) == 6 && R.ndr < 4 && a[0] >= 0 && a[0] < HM_ROOMS && a[0] != room) {
            R.dr[R.ndr].to = a[0]; R.dr[R.ndr].x0 = a[1]; R.dr[R.ndr].y0 = a[2]; R.dr[R.ndr].x1 = a[3]; R.dr[R.ndr].y1 = a[4]; R.dr[R.ndr].dir = a[5] & 3; R.ndr++;
        }
        else if (room == 0 && sscanf(line, "parts %d %d %d %d", &a[0], &a[1], &a[2], &a[3]) == 4) { g_hp.n = a[0]; g_hp.sw = a[1]; g_hp.sh = a[2]; g_hp.row = a[3]; }
        else if (room == 0 && sscanf(line, "part %15s %d %d %d", kd, &a[0], &a[1], &a[2]) == 4) {
            static const char *const kn[HP_KINDS] = {"body", "eyes", "outfit", "hair", "acc"};
            for (int k = 0; k < HP_KINDS; k++) if (!strcmp(kd, kn[k]) && g_hp.nk[k] < 256) {
                g_hp.k[k][g_hp.nk[k]].style = (short)a[0]; g_hp.k[k][g_hp.nk[k]].colour = (short)a[1]; g_hp.k[k][g_hp.nk[k]].strip = (short)a[2]; g_hp.nk[k]++;
            }
        }
    }
    fclose(f);
    int stations = 0; for (int i = 1; i <= HM_STATIONS; i++) stations += R.st[i].on;
    R.ok = good && R.w > 0 && R.w <= 128 && R.h > 0 && R.h <= 128 && row == R.h && R.ts > 0 && R.chars > 0 && (stations > 0 || room >= HM_TOWN) && R.ex > 0;
    if (room == 0 && (g_hp.n <= 0 || g_hp.sw <= 0 || g_hp.row <= 0 || !g_hp.nk[HP_BODY] || !g_hp.nk[HP_EYES] || !g_hp.nk[HP_OUTFIT] || !g_hp.nk[HP_HAIR])) g_hp.n = 0;
    printf("menu: hall map: %s %s (%dx%d tiles, %d stations, %d places, %d looks, %d pieces)\n", k_hm_name[room],
           R.ok ? "ready" : "its file is not right", R.w, R.h, stations, R.npl, R.chars, room ? 0 : g_hp.n); fflush(stdout);
    return R.ok;
}
static int hm_room_ready(int room) {
    if (g_hmr[room].ok) return 1;
    ULONGLONG now = GetTickCount64();
    if (g_hmr[room].try_t && now - g_hmr[room].try_t < 3000) return 0;      /* (run.py fetches them in the background: looked for again every 3 s) */
    g_hmr[room].try_t = now;
    return hm_load(room);
}
static int hm_ready(void) { hm_config_load(); return hm_room_ready(0); }
static int hm_troom_ready(void) { return hm_ready() && hm_room_ready(1); }
static int hm_room_can(int room) { return room == 0 ? hm_ready() : hm_ready() && hm_room_ready(room); }
static const NetTourney *hm_tour(void) {                /* the tournament, read again at most 4 times a second */
    ULONGLONG now = GetTickCount64();
    if (!g_hm_t_at || now - g_hm_t_at > 250) { if (g_hm_room == 1 && g_hm_view == 1) net_tourney_get(&g_hm_t); else net_tourney_peek(&g_hm_t); g_hm_t_at = now; }      /* (in the Tournament Room: asked every second, the giant screen and the stage) */
    return &g_hm_t;
}
/* this player's set's station when the Tournament Room is the way to it (0: the old way, the Tournament screen by itself) */
static int hm_tflow(void) {
    if (!net_hall_member() || !hm_troom_ready()) return 0;
    const NetTourney *t = hm_tour();
    if (!t->known || t->set < 0 || t->station < 1 || t->station > HM_STATIONS || !g_hmr[1].st[t->station].on) return 0;
    if (!strncmp(t->own_name, "Moneymatch:", 11) || !strncmp(t->own_name, "Coliseo:", 8)) return 0;      /* (a moneymatch, the Coliseo's set: its own screen, no station) */
    return t->station;
}
static int hm_solid(float x, float y) {
    if (x < 0 || y < 0) return 1;
    int tx = (int)(x / g_hm.ts), ty = (int)(y / g_hm.ts);
    if (tx >= g_hm.w || ty >= g_hm.h) return 1;
    return g_hm.solid[ty * g_hm.w + tx] || (g_hm_room >= HM_HOUSE && ho_solid(tx, ty));      /* (2026-12-22: a house's furniture) */
}
static int hm_blocked(float x, float y) {               /* the feet: 10 px wide, 6 px deep */
    return hm_solid(x - 5, y - 1) || hm_solid(x + 5, y - 1) || hm_solid(x - 5, y - 6) || hm_solid(x + 5, y - 6);
}
static void hm_place_free(float x, float y) {          /* this player at (x, y), or the nearest free spot around it */
    for (int r = 0; r < 6; r++)
        for (int k = 0; k < 8 * (r ? r : 1); k++) {
            float a = k * 6.2831853f / (8 * (r ? r : 1)), px = x + cosf(a) * r * 10.0f, py = y + sinf(a) * r * 10.0f;
            if (!hm_blocked(px, py)) { g_hm_x = px; g_hm_y = py; return; }
        }
    g_hm_x = (float)g_hm.ex; g_hm_y = (float)g_hm.ey;
}
static int hm_avatar_of(uint32_t ip) { return g_hmr[0].chars > 0 ? (int)((ip * 2654435761u) >> 16) % g_hmr[0].chars : 0; }
static float hm_seg_dist(float px, float py, float x0, float x1, float y) {      /* from a point to the segment x0..x1 at height y */
    float cx = px < x0 ? x0 : px > x1 ? x1 : px;
    return sqrtf((px - cx) * (px - cx) + (py - y) * (py - y));
}
/* where a station's seat / bench is, in front of it (where this player stands up) */
static void hm_front_of(int n, int side, float *x, float *y) {
    if (side == 1) { *x = (float)g_hm.st[n].s1x - 14; *y = (float)g_hm.st[n].s1y + 6; }
    else if (side == 2) { *x = (float)g_hm.st[n].s2x + 14; *y = (float)g_hm.st[n].s2y + 6; }
    else { *x = (float)g_hm.st[n].bx; *y = (float)g_hm.st[n].by + 18; }
}
static const char *hm_place_label(const char *name) {
    if (!strcmp(name, "shop")) return "Open the SHOP";
    if (!strcmp(name, "ranking")) return "See the live RANKING";
    if (!strncmp(name, "arcade", 6)) return "Play at the ARCADE";
    if (!strcmp(name, "tourney")) return g_hmr[1].ok ? "Go to the TOURNAMENT ROOM" : "TOURNAMENTS";
    if (!strcmp(name, "replays")) return "Watch your REPLAYS";
    if (!strcmp(name, "youtube")) return "Sit down and watch the TV (YouTube)";
    if (!strcmp(name, "mirror")) return "Make your character";
    if (!strcmp(name, "bracket")) return "Watch the BRACKET (and sign up)";
    if (!strcmp(name, "signup")) return "Sign up for the TOURNAMENT";      /* (2026-12-16) the Ranked Room's sign-up desk */
    if (!strcmp(name, "exit")) return "Back to the Ranked Room";
    if (!strcmp(name, "stage")) return hm_tour()->tv_sid[0] ? "Watch the STREAM full screen" : "THE STAGE: the stream shows here";
    if (!strcmp(name, "stream")) return hm_tour()->tv_sid[0] ? "Watch the tournament's STREAM bigger" : "THE TOURNAMENT'S STREAM shows on this screen";
    if (!strcmp(name, "jukebox")) return "Choose a SONG at the ROCOLA";
    if (!strcmp(name, "town")) return g_hm_room == HM_COLI ? "Out to SMASH TOWN" : g_hmr[HM_TOWN].ok ? "Go out to SMASH TOWN" : "SMASH TOWN (close and open the game to get it)";
    if (!strcmp(name, "house")) return "Into the SMASH HOUSE (the Ranked Room)";
    if (!strcmp(name, "soon1")) return cl_es() ? "MUEBLERIA: muebles para tu casa" : "FURNITURE SHOP: furniture for your house";      /* (2026-12-22) */
    if (!strncmp(name, "lot", 3)) return ho_lot_hint(atoi(name + 3));      /* ... a lot of the neighbourhood: its house, or free */
    if (!strncmp(name, "cuarto", 6)) { static char b_[80]; const char *w_ = ho_room_of(atoi(name + 6)); if (!w_[0]) return cl_es() ? "Cuarto libre" : "A free room"; snprintf(b_, sizeof b_, cl_es() ? "Entrar al cuarto de %s" : "Into %s's room", w_); return b_; }
    if (!strcmp(name, "casa")) return cl_es() ? "Volver a la sala de la casa" : "Back to the house";
    if (!strcmp(name, "coliseo")) return g_hmr[HM_COLI].ok ? "Into EL PALENQUE" : "EL PALENQUE (close and open the game to get it)";
    if (!strcmp(name, "board")) return cl_es() ? "Ver las MISIONES de la semana" : "See this week's MISSIONS";      /* (2026-12-22) the board is the missions' now */
    if (!strcmp(name, "fountain")) return cl_es() ? "Tirar una moneda a la FUENTE" : "Throw a coin into the FOUNTAIN";
    if (!strcmp(name, "wanted")) return cl_es() ? "Ver a quien SE BUSCA" : "See who is WANTED";
    if (!strcmp(name, "soon2") && tw_has_shop()) return cl_es() ? "Entrar a la TIENDA (ropa y mascotas)" : "Into the SHOP (clothes and pets)";
    if (!strcmp(name, "colidesk")) return "Set up a fight at the BETTING TABLE";
    if (!strcmp(name, "bar")) return "Buy a DRINK at the BAR";      /* (2026-12-21) EL PALENQUE's bar */
    if (!strcmp(name, "ring")) return cl_fight_on() ? "The fight: bet on it, watch it" : "The pit: nobody fights now";
    if (!strncmp(name, "soon", 4)) return "Coming soon";
    return name;
}
static const char *hm_place_title(const char *name) {
    if (!strcmp(name, "shop")) return "SHOP";
    if (!strcmp(name, "ranking")) return "RANKING";
    if (!strncmp(name, "arcade", 6)) return "ARCADE";
    if (!strcmp(name, "tourney")) return g_hmr[1].ok ? "TOURNAMENT ROOM" : "TOURNAMENTS";
    if (!strcmp(name, "replays")) return "REPLAYS";
    if (!strcmp(name, "youtube")) return "TV";
    if (!strcmp(name, "mirror")) return "MIRROR";
    if (!strcmp(name, "bracket")) return "BRACKET";
    if (!strcmp(name, "signup")) return "TOURNAMENT SIGN-UP";
    if (!strcmp(name, "exit")) return "RANKED ROOM";
    if (!strcmp(name, "stage")) return "STAGE";
    if (!strcmp(name, "stream")) return "STREAM";
    if (!strcmp(name, "jukebox")) return "ROCOLA";
    if (!strcmp(name, "town")) return "SMASH TOWN";
    if (!strcmp(name, "house")) return "SMASH HOUSE";
    if (!strcmp(name, "coliseo")) return "EL PALENQUE";
    if (!strcmp(name, "board")) return cl_es() ? "MISIONES" : "MISSIONS";
    if (!strcmp(name, "fountain")) return cl_es() ? "FUENTE" : "FOUNTAIN";
    if (!strcmp(name, "wanted")) return cl_es() ? "SE BUSCA" : "WANTED";
    if (!strcmp(name, "soon2") && tw_has_shop()) return cl_es() ? "TIENDA" : "SHOP";
    if (!strcmp(name, "soon1")) return cl_es() ? "MUEBLERIA" : "FURNITURE";
    if (!strncmp(name, "lot", 3)) return ho_lot_name(atoi(name + 3));
    if (!strncmp(name, "cuarto", 6)) { static char b_[40]; const char *w_ = ho_room_of(atoi(name + 6)); snprintf(b_, sizeof b_, "%s", w_[0] ? w_ : "-"); return b_; }
    if (!strcmp(name, "casa")) return cl_es() ? "SALA" : "HOUSE";
    if (!strcmp(name, "colidesk")) return "APUESTAS";
    if (!strcmp(name, "bar")) return "BARRA";
    if (!strcmp(name, "ring")) return "REDONDEL";
    if (!strncmp(name, "soon", 4)) return "COMING SOON";
    return name;
}
static void hm_station_label(const NetHall *h, int n, char *out, size_t sz) {      /* the A of a station's seat or bench */
    const NetHallStation *st = hall_slot(h, n);
    if (st && (st->p1 == h->me || st->p2 == h->me)) { snprintf(out, sz, "Your station (%d)", n); return; }
    if (!(st && st->p2)) { snprintf(out, sz, "Sit at station %d", n); return; }
    const char *aw = st->wa_known ? "line / watch" : "get in line";
    for (int k = 0; k < st->nq; k++) if (st->q[k] == h->me) aw = st->wmask >> k & 1 ? "line to play" : "leave the line";
    if (hall_me_in_line(h, st) && hall_watcher(h, h->me)) aw = "line to play";
    snprintf(out, sz, "Station %d: %s", n, aw);
}
static const NetTourneySet *hm_tset_at(int n) {        /* the set the lobby put at the Tournament Room's station n (the tournament looked at) */
    const NetTourney *t = hm_tour();
    for (int k = 0; k < t->nsets && k < NET_T_SETS; k++) if (t->sets[k].station == n && (!strcmp(t->sets[k].state, "ready") || !strcmp(t->sets[k].state, "playing") || t->sets[k].live)) return &t->sets[k];
    return NULL;
}
/* (2026-12-18, lobby 3.18, owner: "todos se deberian de ver ahi y quienes estan jugando") the set at station n as the lobby
 * tells everyone in the room ("ts"): who plays whom, the score, the step; NULL: none (or an older lobby) */
static const auto *hm_ts_at(int n) {
    const NetTourney *t = hm_tour();
    for (int k = 0; k < t->nts; k++) if (t->ts[k].station == n) return &t->ts[k];
    return (decltype(&t->ts[0]))NULL;
}
static const char *hm_ts_step(const char *ph) {
    return !strcmp(ph, "playing") ? "PLAYING" : !strcmp(ph, "strike") || !strcmp(ph, "ban") || !strcmp(ph, "pick") ? "BANNING STAGES"
         : !strcmp(ph, "chars") ? "PICKING FIGHTERS" : !strcmp(ph, "go") ? "STARTING" : !strcmp(ph, "cut") || !strcmp(ph, "review") ? "PAUSED" : "GETTING READY";
}
static void hm_ts_vs(const char *names, char *out, size_t sz) {      /* "A|B" -> "A vs B" */
    const char *bar = strchr(names, '|');
    if (bar) snprintf(out, sz, "%.*s vs %s", (int)(bar - names), names, bar + 1); else snprintf(out, sz, "%s", names);
}
static void hm_tstation_label(int n, char *out, size_t sz) {
    int mine = hm_tflow();
    if (mine == n) { snprintf(out, sz, g_hm_tsit == n ? "Your set: the stage bans" : "Sit here: YOUR SET (station %d)", n); return; }
    const NetTourneySet *s = hm_tset_at(n);
    if (const auto *x = hm_ts_at(n)) { char vs[80]; hm_ts_vs(x->names, vs, sizeof vs); snprintf(out, sz, "Station %d: %s (%d-%d) - watch this set", n, vs, x->a, x->b); return; }
    if (s && s->live) { snprintf(out, sz, "Station %d: watch this set", n); return; }
    snprintf(out, sz, s ? "Station %d: a set about to start" : "Station %d: free", n);
}
static const NetHallMember *hm_member(const NetHall *h, uint32_t ip) {
    for (int i = 0; i < h->nmembers; i++) if (h->members[i].ip == ip) return &h->members[i];
    return NULL;
}
static void hm_send(const NetHall *h, int force) {     /* this player's walker, at most 8 times a second (once a second still) */
    (void)h;
    ULONGLONG now = GetTickCount64();
    int look = (g_hm_dir & 3) | (g_hm_walking ? 4 : 0) | hm_room_bits(g_hm_room) | (g_hm_tsit ? 16 : 0), x = (int)g_hm_x, y = (int)g_hm_y;
    if (g_hm_tsit && hm_tour()->ready_me > 0) look |= 32;      /* (2026-12-15, lobby 3.7) seated and ready (pressed +): READY over it */
    if (g_hm_emo && k_hm_emo_secs[g_hm_emo] > 0 && ImGui::GetTime() - g_hm_emo_t > k_hm_emo_secs[g_hm_emo]) g_hm_emo = 0;      /* (2026-12-16) the emote is over */
    if (g_hm_tsit || g_hm_walking) g_hm_emo = 0;
    int emo = g_hm_emo & 7;
    static int sent_where = -1; const int where = hm_where();
    net_hall_walk_where(where);                         /* (lobby 3.21) which team house, which room of it */
    if (where != sent_where) { sent_where = where; force = 1; }
    int changed = x != g_hm_sent_x || y != g_hm_sent_y || look != g_hm_sent_look || g_hm_avatar != g_hm_sent_av || g_hm_code != g_hm_sent_code || emo != g_hm_sent_emo;
    if (!force && !(changed && now - g_hm_sent_t >= 125) && now - g_hm_sent_t < 1000) return;
    net_hall_walk_send(x, y, look, (g_hm_avatar < 0 ? 0 : g_hm_avatar & 31) | emo << 5, g_hm_code);
    g_hm_sent_t = now; g_hm_sent_x = x; g_hm_sent_y = y; g_hm_sent_look = look; g_hm_sent_av = g_hm_avatar; g_hm_sent_code = g_hm_code; g_hm_sent_emo = emo;
}
static void hm_off_map(void) {                          /* off the others' maps (the list is shown) */
    if (g_hm_sent_look != 0xFF) { net_hall_walk_send(0, 0, 0xFF, 0, 0); g_hm_sent_look = 0xFF; }
}
/* into a room: at (x, y) or, with x < 0, at its entrance */
static void hm_enter_room(int room, float x, float y, const char *why) {
    if (room < 0 || room >= HM_ROOMS || !hm_room_can(room)) return;
    if (room != g_hm_room) { g_hm_room = room; g_hm_nshow = 0; g_hm_last_st = 0; g_hm_was_state = -1; }
    if (x < 0) { x = (float)g_hm.ex; y = (float)g_hm.ey; }
    hm_place_free(x, y);
    g_hm_dir = room ? 1 : 3;
    hm_send(NULL, 1);
    printf("menu: hall map: in %s (%s)\n", k_hm_name[room], why); fflush(stdout);
    if (room == HM_TOWN && ImGui::GetCurrentContext()) hs_toast(cl_fight_on() ? "SMASH TOWN: a fight is on at EL PALENQUE (the shed with the tin roof)" : "SMASH TOWN: EL PALENQUE is the shed with the tin roof; the Smash House is behind you", IM_COL32(255, 196, 60, 255));
    if (room == HM_COLI && ImGui::GetCurrentContext()) { net_coli_op(NET_COLI_LOOK, 0, 0, 0); hs_toast(cl_es() ? "EL PALENQUE: una pelea a la vez. La mesa de APUESTAS la arma, el REDONDEL la muestra, la BARRA vende bebidas" : "EL PALENQUE: one fight at a time. The BETTING TABLE sets it up, the PIT shows it, the BAR sells drinks", IM_COL32(255, 196, 60, 255)); }
    if (room >= HM_HOUSE) ho_entered();                 /* (2026-12-22) a team house: its furniture, who lives there */
    if (room == 1 && ImGui::GetCurrentContext()) {
        const NetTourney *t = hm_tour();
        if (!t->focus && t->own_id) net_tourney_look(t->own_id);      /* (the stations' sets: of this player's tournament) */
        hs_toast(hm_tflow() ? "TOURNAMENT ROOM: your set's station is the gold one" : "TOURNAMENT ROOM: the BRACKET TV shows the bracket (and signs you up); your set gives you a station", IM_COL32(255, 196, 60, 255));
    }
}
/* through a door to room `to`: out of this one now, into the other one in 0.3 s (hm_door_step) */
static void hm_door_go(int to, const char *why) {
    if (g_hm_door_to >= 0 || to < 0 || to >= HM_ROOMS) return;
    if (!hm_room_can(to)) { if (to >= HM_TOWN && ImGui::GetCurrentContext()) hs_toast("That place is still downloading: close the game and open it again with Play SSBU", IM_COL32(255, 200, 90, 255)); return; }
    g_hm_door_to = to; g_hm_door_t = ImGui::GetTime();
    printf("menu: hall map: through the door to %s (%s)\n", k_hm_name[to], why); fflush(stdout);
}
static void hm_door_step(void) {
    if (g_hm_door_to < 0 || ImGui::GetTime() - g_hm_door_t < 0.3) return;
    int to = g_hm_door_to, from = g_hm_room; g_hm_door_to = -1;
    const HmRoom &R = g_hmr[to];
    float x = -1, y = -1; int dir = to ? 1 : 3;
    for (int i = 0; i < R.ndr; i++) if (R.dr[i].to == from) {      /* (its door back: just inside it, walking in) */
        dir = R.dr[i].dir;
        x = (R.dr[i].x0 + R.dr[i].x1) * 0.5f; y = (R.dr[i].y0 + R.dr[i].y1) * 0.5f + 6;
        if (dir == 0) x = (float)R.dr[i].x1 + 8; else if (dir == 2) x = (float)R.dr[i].x0 - 8; else if (dir == 1) y = (float)R.dr[i].y0 - 4; else y = (float)R.dr[i].y1 + 22;
    }
    if (from >= HM_HOUSE && x < 0) {                    /* (2026-12-22) out of a house: at the houses' door in the town; out of a member's room: at its door in the house */
        char want[16]; snprintf(want, sizeof want, from == HM_HOUSE ? "lot%d" : "cuarto%d", from == HM_HOUSE ? ho_lot_of(g_hm_house) : g_hm_hroom);      /* (out of a house: at its own door in the neighbourhood) */
        for (int i = 0; i < R.npl; i++) if (!strcmp(R.pl[i].name, want)) { x = (float)R.pl[i].x; y = (float)R.pl[i].y + 4; dir = 3; }
        if (x < 0 && from == HM_HOUSE) for (int i = 0; i < R.npl; i++) if (!strcmp(R.pl[i].name, "soon1")) { x = (float)R.pl[i].x; y = (float)R.pl[i].y + 4; dir = 3; }
    }
    hm_enter_room(to, x, y, "the door");
    if (x >= 0) { g_hm_dir = dir; g_hm_walk_in_dir = dir; g_hm_walk_in_until = ImGui::GetTime() + 0.55; }
    g_hm_fade_in_t = ImGui::GetTime();
}
static float hm_fade(void) {                            /* the black over the map now (0 none .. 1 all) */
    double now = ImGui::GetTime();
    if (g_hm_door_to >= 0) { double k = (now - g_hm_door_t) / 0.3; return (float)(k > 1 ? 1 : k); }
    if (g_hm_fade_in_t > 0 && now - g_hm_fade_in_t < 0.35) return (float)(1 - (now - g_hm_fade_in_t) / 0.35);
    return 0;
}
static void hm_tstand(const char *why) {               /* up from the Tournament Room's station, in front of it */
    if (!g_hm_tsit) return;
    int n = g_hm_tsit, side = g_hm_tside;
    g_hm_tsit = 0;
    if (g_hm_room == 1 && g_hmr[1].st[n].on) { float fx = g_hm_x, fy = g_hm_y; hm_front_of(n, side, &fx, &fy); hm_place_free(fx, fy); }
    hm_send(NULL, 1);
    printf("menu: hall map: up from tournament station %d (%s)\n", n, why); fflush(stdout);
}
static void hm_set_view(int map, const char *why) {
    if (map && !hm_ready()) return;
    g_hm_view = map ? 1 : 0;
    if (!map) { hm_auto_stop("the list"); if (g_hm_tsit) hm_tstand("the list"); if (g_hm_room) g_hm_room = 0, g_hm_x = -1; hm_off_map(); g_hm_full = 0; g_hm_door_to = -1; }
    if (map && !g_hm_intro_seen) g_hm_intro = 1;
    hm_config_save();
    printf("menu: hall screen: %s view (%s)\n", map ? "map" : "list", why); fflush(stdout);
}
/* (2026-12-14) this player's set has a station: the room's screen opens on the map, in the Tournament Room (once a set / game) */
static int hm_go_station(const char *why) {
    if (!ImGui::GetCurrentContext()) return 0;          /* (hs_toast: ImGui's clock) */
    int n = hm_tflow();
    if (!n || g_hm_tsit == n) return 0;
    const NetTourney *t = hm_tour();
    if (t->set == g_hm_nag_set && t->game == g_hm_nag_game) return 0;
    g_hm_nag_set = t->set; g_hm_nag_game = t->game;
    if (!g_hall_open) hall_screen_show(1, "this player's tournament set has a station");
    if (g_hm_view != 1) hm_set_view(1, "a tournament station");
    g_hm_auto_want = n;                                 /* (hm_tick: the walk there by itself) */
    char m[120]; snprintf(m, sizeof m, "YOUR SET IS READY: walking to station %d", n);
    hs_toast(m, IM_COL32(255, 196, 60, 255));
    printf("menu: hall map: sent to tournament station %d (%s)\n", n, why); fflush(stdout);
    return 1;
}
/* the Tournament screen closed with B while this player sits at its station: back to the seat on the map */
static void hm_tback(void) {
    if (!g_hm_tsit || !net_hall_member() || !hm_troom_ready()) return;
    if (g_hm_view != 1) hm_set_view(1, "back to the station");
    if (g_hm_room != 1) { g_hm_room = 1; g_hm_nshow = 0; }
    hall_screen_show(1, "back to the tournament station");
}
/* (2026-12-16, owner: "si apretas f3 cuando regresas no te regresa al torneo si no al main menu") the room's screen on the map
 * in the Tournament Room: seated at this player's station while its set goes on, else in front of the BRACKET TV */
static int hm_troom_go(const char *why) {
    if (!net_hall_member() || !hm_troom_ready()) return 0;
    if (g_hm_tsit) { hm_tback(); return 1; }
    if (g_hm_view != 1) hm_set_view(1, why);
    g_hm_door_to = -1;
    if (g_hm_room != 1) {
        float x = -1, y = -1;
        for (int i = 0; i < g_hmr[1].npl; i++) if (!strcmp(g_hmr[1].pl[i].name, "bracket")) { x = (float)g_hmr[1].pl[i].x; y = (float)g_hmr[1].pl[i].y + 46; }
        hm_enter_room(1, x, y, why);
    }
    hall_screen_show(1, why);
    return 1;
}
/* the Tournament screen opened from the map closed (B, -): back to the map where this player was */
static void hm_map_back(const char *why) {
    if (!net_hall_member() || !hm_ready()) return;
    if (g_hm_tsit) { hm_tback(); return; }
    if (g_hm_view != 1) hm_set_view(1, why);
    hall_screen_show(1, why);
}
/* every frame (tourney_screen_tick): a seated player stays on the others' maps while its Tournament screen or its fight is
 * shown; its set over (or moved): up */
static void hm_tsit_keep(void) {
    /* (2026-12-16, owner: "como los saca de el room no se quedan en el tele") the Tournament screen opened from the map (the
     * BRACKET TV, the poster): this player stays where it stood on the others' maps, facing it, until it is back */
    if (!g_hm_tsit) { if (g_tt_from_map && g_t_open && !g_hall_open && g_hm_view == 1 && g_hm_x >= 0) { g_hm_walking = 0; g_hm_dir = 1; hm_send(NULL, 0); } return; }
    const NetTourney *t = hm_tour();
    if (t->known && (t->set < 0 || t->station != g_hm_tsit)) { hm_tstand("the set is over"); if (!g_hall_open) hm_off_map(); return; }
    if (!g_hall_open) hm_send(NULL, 0);
}
static void hm_tseat_a(int n) {                         /* A at a Tournament Room station */
    int mine = hm_tflow();
    const NetTourney *t = hm_tour();
    if (mine == n) {
        g_hm_tsit = n; g_hm_tside = t->side == 1 ? 2 : 1;
        g_hm_x = (float)(g_hm_tside == 2 ? g_hm.st[n].s2x : g_hm.st[n].s1x); g_hm_y = (float)(g_hm_tside == 2 ? g_hm.st[n].s2y : g_hm.st[n].s1y); g_hm_dir = 1;
        hm_send(NULL, 1);
        printf("menu: hall map: sat at tournament station %d (P%d): the set's screen\n", n, g_hm_tside); fflush(stdout);
        menu_tourney_open();                            /* (tourney_screen_tick closes the room's screen) */
        return;
    }
    char m[120];
    if (mine) { snprintf(m, sizeof m, "Your set is at station %d (the gold one)", mine); hs_toast(m, IM_COL32(255, 196, 60, 255)); return; }
    const NetTourneySet *s = hm_tset_at(n);
    if (s) {                                            /* (2026-12-16, owner: "el espectar tiene que ser exactamente lo mismo que ranks") between its games too */
        if (t->set >= 0) { hs_toast("You have a set to play: watch the others after it", IM_COL32(255, 200, 90, 255)); return; }
        net_tourney_watch(t->focus, s->id);
        hs_toast(s->live ? "Watching this set: your game joins it now, then every game of it by itself" : "Watching this set: your game goes to each of its games by itself", IM_COL32(110, 200, 255, 255));
        printf("menu: hall map: watch tournament set %d at station %d\n", s->id, n); fflush(stdout);
        return;
    }
    if (const auto *x = hm_ts_at(n)) {                  /* (2026-12-18) known from the room's list: no bracket read needed */
        if (t->set >= 0) { hs_toast("You have a set to play: watch the others after it", IM_COL32(255, 200, 90, 255)); return; }
        net_tourney_watch(x->tid, x->set);
        hs_toast(!strcmp(x->phase, "playing") ? "Watching this set: your game joins it now, then every game of it by itself" : "Watching this set: your game goes to each of its games by itself", IM_COL32(110, 200, 255, 255));
        printf("menu: hall map: watch tournament set %d (tournament %d) at station %d\n", x->set, x->tid, n); fflush(stdout);
        return;
    }
    hs_toast("A free station: when your set is ready the lobby gives you one", IM_COL32(200, 210, 240, 255));
}
/* a path of free tiles from (x, y) to the tile of (tx, ty) in this room (px): its tile centres, the last one (tx, ty); 0 none */
static int hm_path(float x, float y, float tx, float ty) {
    const int W = g_hm.w, H = g_hm.h, ts = g_hm.ts > 0 ? g_hm.ts : 16;
    if (W <= 0 || H <= 0 || W > 128 || H > 128) return 0;
    static short prev[128 * 128]; static int q[128 * 128];
    int sx = (int)(x / ts), sy = (int)(y / ts), gx = (int)(tx / ts), gy = (int)(ty / ts);
    if (sx < 0 || sy < 0 || sx >= W || sy >= H || gx < 0 || gy < 0 || gx >= W || gy >= H) return 0;
    for (int i = 0; i < W * H; i++) prev[i] = -1;
    int qh = 0, qt = 0, start = sy * W + sx, goal = gy * W + gx, found = 0;
    prev[start] = (short)start; q[qt++] = start;
    while (qh < qt) {
        int c = q[qh++];
        if (c == goal) { found = 1; break; }
        int cx = c % W, cy = c / W;
        static const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
        for (int k = 0; k < 4; k++) {
            int nx = cx + dx[k], ny = cy + dy[k];
            if (nx < 0 || ny < 0 || nx >= W || ny >= H) continue;
            int ni = ny * W + nx;
            if (prev[ni] >= 0 || (g_hm.solid[ni] && ni != goal)) continue;
            prev[ni] = (short)c; q[qt++] = ni;
        }
    }
    if (!found) return 0;
    int n = 0, c = goal; static int rev[128 * 128];
    while (c != start && n < 128 * 128) { rev[n++] = c; c = prev[c]; }
    g_hm_anp = 0;
    for (int i = n - 1; i >= 0 && g_hm_anp < 1023; i--) { g_hm_apath[g_hm_anp][0] = (rev[i] % W) * ts + ts / 2; g_hm_apath[g_hm_anp][1] = (rev[i] / W) * ts + ts / 2; g_hm_anp++; }
    if (g_hm_anp > 0) g_hm_anp--;                       /* (the goal's own tile centre: the exact spot instead) */
    g_hm_apath[g_hm_anp][0] = (int)tx; g_hm_apath[g_hm_anp][1] = (int)ty; g_hm_anp++;
    g_hm_ai = 0;
    return g_hm_anp;
}
static void hm_auto_stop(const char *why) {
    if (!g_hm_auto && !g_hm_auto_want) return;
    printf("menu: hall map: the walk to %d stopped (%s)\n", g_hm_auto ? g_hm_auto : g_hm_auto_want, why); fflush(stdout);
    g_hm_auto = g_hm_auto_want = 0; g_hm_anp = 0; g_hm_aroom = -1;
}
/* one frame of the walk (1: it moved this player, nothing else moves it this frame) */
static int hm_auto_step(const NetHall *h, uint64_t b, uint64_t down) {
    if (g_hm_auto_want) {
        if (h->state != NET_HP_FREE) { g_hm_auto_want = 0; return 0; }      /* (sat / in line in the Ranked Room: the toast says where) */
        g_hm_auto = g_hm_auto_want; g_hm_auto_want = 0; g_hm_aroom = -1; g_hm_anp = 0; g_hm_auntil = 0;
        printf("menu: hall map: walking to %s by itself (%d)\n", g_hm_auto > 0 ? "the tournament station" : "the Coliseo", g_hm_auto); fflush(stdout);
    }
    if (!g_hm_auto) return 0;
    const int n = g_hm_auto, goal = n > 0 ? 1 : HM_COLI;      /* (n -1: the Coliseo's ring) */
    if (n > 0 && (hm_tflow() != n || g_hm_tsit)) { hm_auto_stop("the set moved or this player sat"); return 0; }
    /* (2026-12-18, owner: "el avatar tiene que caminar solo hacia el set ... sin que el jugador pueda controlarlo, asi
     * llegan todos de un solo") the walk to a tournament station is not the player's to stop; the Coliseo's still is */
    if (n > 0 && (down & BIT(B_B))) return 1;
    if (n < 0 && (down & BIT(B_B))) { hm_auto_stop("B"); return 1; }      /* (B only stops the walk: not out of the room too) */
    if (n < 0 && (b & (BIT(B_LEFT) | BIT(B_RIGHT) | BIT(B_UP) | BIT(B_DOWN)))) { hm_auto_stop("the player walks itself"); return 0; }
    if (g_hm_aroom != g_hm_room) {                      /* (a path in this room: to the door, or to the seat) */
        g_hm_aroom = g_hm_room; g_hm_anp = 0;
        float tx, ty;
        if (g_hm_room == goal && n > 0) {
            const NetTourney *t = hm_tour(); int side = t->side == 1 ? 2 : 1;
            tx = (float)(side == 2 ? g_hm.st[n].s2x : g_hm.st[n].s1x); ty = (float)(side == 2 ? g_hm.st[n].s2y : g_hm.st[n].s1y);
        } else if (g_hm_room == goal) {
            int at = -1; for (int i = 0; i < g_hm.npl; i++) if (!strcmp(g_hm.pl[i].name, "ring")) at = i;
            if (at < 0) { hm_auto_stop("the Coliseo has no ring"); return 0; }
            tx = (float)g_hm.pl[at].x; ty = (float)g_hm.pl[at].y;
        } else {
            const int next = hm_next_room(g_hm_room, goal);
            int d = -1; for (int i = 0; i < g_hm.ndr; i++) if (g_hm.dr[i].to == next) d = i;
            if (d < 0 || !hm_room_can(next)) { hm_auto_stop("no door that way"); return 0; }
            tx = (g_hm.dr[d].x0 + g_hm.dr[d].x1) * 0.5f; ty = (g_hm.dr[d].y0 + g_hm.dr[d].y1) * 0.5f;
        }
        if (!hm_path(g_hm_x, g_hm_y, tx, ty)) { hm_auto_stop("no path"); return 0; }
        g_hm_aat = ImGui::GetTime();
    }
    if (g_hm_ai >= g_hm_anp) {                          /* (there) */
        if (g_hm_room != goal) { hm_door_go(hm_next_room(g_hm_room, goal), "walking there by itself"); g_hm_aroom = -1; return 1; }
        if (n < 0) { g_hm_auto = 0; g_hm_anp = 0; g_hm_aroom = -1; g_hm_dir = 1; hm_send(h, 1); cl_open(0, "walked to the ring"); return 1; }
        double now = ImGui::GetTime();
        if (!g_hm_auntil) { g_hm_auntil = now + 0.35; g_hm_dir = 1; }      /* (a moment facing the station, then down on the chair) */
        if (now < g_hm_auntil) { hm_send(h, 0); return 1; }
        g_hm_auto = 0; g_hm_anp = 0; g_hm_aroom = -1;
        hm_tseat_a(n);
        return 1;
    }
    float dt = ImGui::GetIO().DeltaTime; if (dt > 0.1f) dt = 0.1f; if (dt <= 0) dt = 1.0f / 60;
    float step = 100.0f * dt;
    while (step > 0 && g_hm_ai < g_hm_anp) {
        float dx = g_hm_apath[g_hm_ai][0] - g_hm_x, dy = g_hm_apath[g_hm_ai][1] - g_hm_y, d = sqrtf(dx * dx + dy * dy);
        if (d > 0.01f) g_hm_dir = fabsf(dx) > fabsf(dy) ? (dx > 0 ? 0 : 2) : (dy < 0 ? 1 : 3);
        if (d <= step) { g_hm_x = (float)g_hm_apath[g_hm_ai][0]; g_hm_y = (float)g_hm_apath[g_hm_ai][1]; g_hm_ai++; step -= d; }
        else { g_hm_x += dx / d * step; g_hm_y += dy / d * step; step = 0; }
    }
    g_hm_walking = 1;
    hm_send(h, 0);
    return 1;
}
static int hm_a_not_play(void) { return g_hm_view == 1 && g_hmr[0].ok && (g_hm_room == 1 || g_hm_near.kind == HM_NONE || g_hm_near.kind == HM_PLACE); }
/* the map's keys: called by hall_screen_tick instead of the list's (after every pop-up, before Y / X / R / L / - / B);
 * the buttons it used are given back (the list's meaning is not theirs then) */
static uint64_t hm_tick(const NetHall *h, uint64_t b, uint64_t down, int can) {
    if (g_hm_avatar < 0 || g_hm_avatar >= g_hmr[0].chars) { g_hm_avatar = hm_avatar_of(h->me); hm_config_save(); }
    if (g_hm_room && !hm_room_can(g_hm_room)) g_hm_room = 0, g_hm_x = -1;
    if (g_hm_x < 0) hm_place_free((float)g_hm.ex, (float)g_hm.ey);
    if (g_hm_room != 0 && h->state != NET_HP_FREE && h->state != NET_HP_PLAYING) hm_enter_room(0, -1, -1, "sat in the Ranked Room");      /* (the list sat it there) */
    {   static int troom_test = -1;                     /* (test only) SSBU_HALL_TROOM_TEST=1: straight into the Tournament Room, before its TV */
        if (troom_test < 0) { const char *e = getenv("SSBU_HALL_TROOM_TEST"); troom_test = e && e[0] == '1'; }
        if (troom_test == 1 && hm_troom_ready()) { troom_test = 0; hm_troom_go("test"); g_hm_full = 1; } }
    {   /* TEST ONLY (2026-12-16): SSBU_HALL_EMO_TEST=1 does every emote in turn (4 s each); SSBU_HALL_ROOM_TEST=<room> walks into that room */
        static int et = -1, rt = -2; static double ent;
        if (et < 0) { const char *e = getenv("SSBU_HALL_EMO_TEST"); et = e && e[0] == '1' ? 1 : 0; }
        if (rt == -2) { const char *e = getenv("SSBU_HALL_ROOM_TEST"); rt = e && e[0] ? atoi(e) : -1; }
        if (rt >= 0 && hm_room_can(rt) && g_hm_x >= 0) { hm_enter_room(rt, -1, -1, "test"); g_hm_full = 1; rt = -1; }
        if (et == 1 && g_hm_x >= 0 && ImGui::GetTime() - ent > 4.0) { static int k; ent = ImGui::GetTime(); hm_emote(k % (HM_EMOS - 1) + 1, "test"); k++; }
    }
    hm_go_station("the set is ready");
    if (g_hm_tsit) { const NetTourney *t = hm_tour(); if (t->known && (t->set < 0 || t->station != g_hm_tsit)) hm_tstand("the set is over"); }
    int sitting = h->state != NET_HP_FREE || g_hm_tsit;
    if (h->state != NET_HP_FREE && g_hm_room == 0) {   /* (where: to stand up in front of it) */
        for (int s = 0; s < h->nstations; s++) {
            const NetHallStation *st = &h->stations[s];
            if (st->p1 == h->me || st->p2 == h->me) { g_hm_last_st = st->number; g_hm_last_side = st->p1 == h->me ? 1 : 2; }
            else if (hall_me_in_line(h, st)) { g_hm_last_st = st->number; g_hm_last_side = 0; }
        }
    }
    if (g_hm_room == 0 && g_hm_was_state >= 0 && g_hm_was_state != NET_HP_FREE && h->state == NET_HP_FREE && g_hm_last_st >= 1 && g_hm_last_st <= HM_STATIONS && g_hm.st[g_hm_last_st].on) {
        float fx = g_hm_x, fy = g_hm_y;                 /* (stood up: in front of where it was) */
        hm_front_of(g_hm_last_st, g_hm_last_side, &fx, &fy);
        hm_place_free(fx, fy);
    }
    g_hm_was_state = h->state;
    g_hm_walking = 0; g_hm_tick_t = GetTickCount64();
    uint64_t used = 0;
    hm_door_step();
    if (down & BIT(B_RS)) { hm_zoom_step(1, "R stick"); used |= BIT(B_RS); }      /* (2026-12-15) the zoom */
    if (down & BIT(B_LS)) { hm_zoom_step(-1, "L stick"); used |= BIT(B_LS); }
    if (g_hm_door_to >= 0) return down & (BIT(B_A) | BIT(B_B));      /* (going through a door: nothing else) */
    if (ImGui::GetTime() < g_hm_walk_in_until && !sitting) {      /* (just through a door: a few steps in) */
        float dt = ImGui::GetIO().DeltaTime; if (dt > 0.1f) dt = 0.1f;
        static const float ddx[4] = {1, 0, -1, 0}, ddy[4] = {0, -1, 0, 1};
        float sp = 84.0f * dt, nx = g_hm_x + ddx[g_hm_walk_in_dir] * sp, ny = g_hm_y + ddy[g_hm_walk_in_dir] * sp;
        if (!hm_blocked(nx, ny)) { g_hm_x = nx; g_hm_y = ny; }
        g_hm_dir = g_hm_walk_in_dir; g_hm_walking = 1; hm_send(h, 0);
        return down & (BIT(B_A) | BIT(B_B));
    }
    if (!sitting && hm_auto_step(h, b, down)) { g_hm_near.kind = HM_NONE; g_hm_near.label[0] = 0; return down & (BIT(B_A) | BIT(B_B)); }      /* (2026-12-15) walking to the set's station by itself */
    if (g_hm_tsit && (down & BIT(B_B))) { hm_tstand("B"); return BIT(B_B); }
    if (g_hm_tsit) {                                    /* (seated at its tournament station: A opens the set's screen again) */
        g_hm_near.kind = HM_SEAT; g_hm_near.station = g_hm_tsit; snprintf(g_hm_near.label, sizeof g_hm_near.label, "%s", "Your set: the stage bans");
        hm_send(h, 0);
        if (down & BIT(B_A)) { hm_tseat_a(g_hm_tsit); return BIT(B_A); }
        return 0;
    }
    if (g_hm_room != 0 && !g_hm_tsit && (down & BIT(B_B))) { hm_door_go(g_hm_room == HM_BROOM ? HM_HOUSE : g_hm_room == HM_COLI || g_hm_room == HM_HOUSE ? HM_TOWN : 0, "B"); return BIT(B_B); }
    if (g_hm_room >= HM_HOUSE && (down & BIT(B_Y))) { ho_decor("Y"); return used | BIT(B_Y); }      /* (2026-12-22) a team house: the room's furniture */
    /* (2026-12-15) a Coliseo fight is announced or on, and this player is free somewhere else: Y walks it there */
    if ((down & BIT(B_Y)) && !sitting && g_hm_room != HM_COLI && cl_fight_on() && hm_room_can(HM_TOWN) && hm_room_can(HM_COLI)) {
        g_hm_auto_want = -1; hs_toast("Walking to EL PALENQUE (a direction or B: walk yourself)", IM_COL32(255, 196, 60, 255)); return used | BIT(B_Y);
    }
    /* (2026-12-16) the emotes: hold X (tap X: the fighter list, as before), E: the wheel; 1..7: one at once */
    if (!sitting) {
        double tnow = ImGui::GetTime();
        int kb = !g_menu_kb_typing();
        if (down & BIT(B_X)) { g_hm_xheld = 1; g_hm_xdown_t = tnow; }
        if (g_hm_xheld && (b & BIT(B_X)) && !g_hm_emo_wheel && tnow - g_hm_xdown_t >= 0.35) { g_hm_emo_wheel = 2; if (g_hm_emo_sel <= 0) g_hm_emo_sel = HM_EMO_DANCE; }
        if (g_hm_xheld && !(b & BIT(B_X))) {
            g_hm_xheld = 0;
            if (g_hm_emo_wheel == 2) hm_emote(g_hm_emo_sel, "X let go");
            else if (!g_hm_emo_wheel) g_hm_x_tap = 1;  /* (a tap: the hall screen's fighter list) */
        }
        if (hs_covered()) kb = 0;                       /* (2026-12-16) F1 over the rooms: its keys are F1's */
        if (kb && ImGui::IsKeyPressed(ImGuiKey_E, false)) { g_hm_emo_wheel = g_hm_emo_wheel ? 0 : 1; if (g_hm_emo_sel <= 0) g_hm_emo_sel = HM_EMO_DANCE; }
        for (int k = 1; k < HM_EMOS && kb; k++) if (ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_1 + k - 1), false)) hm_emote(k, "key");
        used |= BIT(B_X);
        if (g_hm_emo_wheel) {
            if (down & BIT(B_LEFT)) g_hm_emo_sel = g_hm_emo_sel <= 1 ? HM_EMOS - 1 : g_hm_emo_sel - 1;
            if (down & BIT(B_RIGHT)) g_hm_emo_sel = g_hm_emo_sel >= HM_EMOS - 1 ? 1 : g_hm_emo_sel + 1;
            if (down & BIT(B_A)) hm_emote(g_hm_emo_sel, "A");
            else if (down & BIT(B_B)) g_hm_emo_wheel = 0;
            hm_send(h, 0);
            return used | (down & (BIT(B_A) | BIT(B_B) | BIT(B_Y) | BIT(B_LEFT) | BIT(B_RIGHT) | BIT(B_UP) | BIT(B_DOWN)));
        }
    } else { g_hm_emo_wheel = 0; g_hm_xheld = 0; }
    if (!sitting) {
        float dx = 0, dy = 0;
        if (b & BIT(B_LEFT)) dx -= 1;
        if (b & BIT(B_RIGHT)) dx += 1;
        if (b & BIT(B_UP)) dy -= 1;
        if (b & BIT(B_DOWN)) dy += 1;
        if (dx || dy) {
            float dt = ImGui::GetIO().DeltaTime; if (dt > 0.1f) dt = 0.1f; if (dt <= 0) dt = 1.0f / 60;
            float sp = 84.0f * dt * (dx && dy ? 0.7071f : 1.0f);
            if (dx && !hm_blocked(g_hm_x + dx * sp, g_hm_y)) g_hm_x += dx * sp;
            if (dy && !hm_blocked(g_hm_x, g_hm_y + dy * sp)) g_hm_y += dy * sp;
            g_hm_dir = dx > 0 ? 0 : dx < 0 ? 2 : dy < 0 ? 1 : 3;
            if (dx && dy) g_hm_dir = dy < 0 ? 1 : 3;
            g_hm_walking = 1;
            for (int i = 0; i < g_hm.ndr; i++)          /* (walking into a door: through it) */
                if (g_hm_x >= g_hm.dr[i].x0 && g_hm_x <= g_hm.dr[i].x1 && g_hm_y >= g_hm.dr[i].y0 && g_hm_y <= g_hm.dr[i].y1 + 6) {
                    if (g_hm.dr[i].to != 0 && h->state != NET_HP_FREE) break;
                    hm_door_go(g_hm.dr[i].to, "walked in"); break;
                }
        }
    }
    hm_send(h, 0);
    /* what is near: the closest of the stations' seats and benches, the places, the free players */
    g_hm_near.kind = HM_NONE; g_hm_near.label[0] = 0;
    float best = 28.0f;
    if (!sitting) {
        for (int n = 1; n <= HM_STATIONS; n++) {
            if (!g_hm.st[n].on) continue;
            float d1 = sqrtf((g_hm_x - g_hm.st[n].s1x) * (g_hm_x - g_hm.st[n].s1x) + (g_hm_y - g_hm.st[n].s1y) * (g_hm_y - g_hm.st[n].s1y));
            float d2 = sqrtf((g_hm_x - g_hm.st[n].s2x) * (g_hm_x - g_hm.st[n].s2x) + (g_hm_y - g_hm.st[n].s2y) * (g_hm_y - g_hm.st[n].s2y));
            float d3 = hm_seg_dist(g_hm_x, g_hm_y, (float)g_hm.st[n].bx0, (float)g_hm.st[n].bx1, (float)g_hm.st[n].by);
            if (d1 < best) { best = d1; g_hm_near.kind = HM_SEAT; g_hm_near.station = n; g_hm_near.side = 1; }
            if (d2 < best) { best = d2; g_hm_near.kind = HM_SEAT; g_hm_near.station = n; g_hm_near.side = 2; }
            if (d3 < best) { best = d3; g_hm_near.kind = HM_BENCH; g_hm_near.station = n; g_hm_near.side = 0; }
        }
        for (int i = 0; i < g_hm.npl; i++) {
            float d = sqrtf((g_hm_x - g_hm.pl[i].x) * (g_hm_x - g_hm.pl[i].x) + (g_hm_y - g_hm.pl[i].y) * (g_hm_y - g_hm.pl[i].y));
            if (d < best + 6) { best = d; g_hm_near.kind = HM_PLACE; g_hm_near.place = i; }
        }
        for (int i = 0; i < g_hm_nshow && g_hm_room == 0; i++) {
            const NetHallMember *m = hm_member(h, g_hm_show[i].ip);
            if (!m || m->ip == h->me || m->state != NET_HP_FREE) continue;
            float d = sqrtf((g_hm_x - g_hm_show[i].x) * (g_hm_x - g_hm_show[i].x) + (g_hm_y - g_hm_show[i].y) * (g_hm_y - g_hm_show[i].y));
            if (d < 22.0f && d < best + 8) { best = d; g_hm_near.kind = HM_PLAYER; g_hm_near.ip = m->ip; }
        }
    }
    if (g_hm_near.kind == HM_SEAT || g_hm_near.kind == HM_BENCH) {
        if (g_hm_room == 1) hm_tstation_label(g_hm_near.station, g_hm_near.label, sizeof g_hm_near.label);
        else hm_station_label(h, g_hm_near.station, g_hm_near.label, sizeof g_hm_near.label);
    }
    else if (g_hm_near.kind == HM_PLACE) snprintf(g_hm_near.label, sizeof g_hm_near.label, "%s", hm_place_label(g_hm.pl[g_hm_near.place].name));
    else if (g_hm_near.kind == HM_PLAYER) {
        const NetHallMember *m = hm_member(h, g_hm_near.ip);
        if (h->to == g_hm_near.ip || (h->mm_known && h->mm_mine.who == g_hm_near.ip)) snprintf(g_hm_near.label, sizeof g_hm_near.label, "Take back the challenge");
        else snprintf(g_hm_near.label, sizeof g_hm_near.label, "Challenge %.32s", m ? m->name : "?");
    }
    if (!(down & BIT(B_A))) return used;
    if (h->state == NET_HP_MATCHED && !net_hall_ready()) return used;      /* (A is the rematch there: hall_screen_tick) */
    switch (g_hm_near.kind) {
    case HM_SEAT: case HM_BENCH: if (g_hm_room == 1) hm_tseat_a(g_hm_near.station); else hs_station_a(h, g_hm_near.station, can); break;
    case HM_PLAYER: { const NetHallMember *m = hm_member(h, g_hm_near.ip); if (m) hs_member_a(h, m, can); break; }
    case HM_PLACE: {
        const char *nm = g_hm.pl[g_hm_near.place].name;
        printf("menu: hall map: A at the %s\n", nm); fflush(stdout);
        if (!strcmp(nm, "mirror")) {
            g_hm_av_open = 1; g_hm_cz_row = 0; g_hm_cz_av = g_hm_avatar; g_hm_cz_own = (g_hm_code >> 31) && g_hp.n > 0;
            if (g_hm_cz_own) { g_hm_cz_sel[HP_BODY] = g_hm_code & 15; g_hm_cz_sel[HP_EYES] = g_hm_code >> 4 & 7; g_hm_cz_sel[HP_OUTFIT] = g_hm_code >> 7 & 255; g_hm_cz_sel[HP_HAIR] = g_hm_code >> 15 & 255; g_hm_cz_sel[HP_ACC] = (int)(g_hm_code >> 23 & 255) - 1; }
            else { g_hm_cz_sel[HP_BODY] = g_hm_cz_sel[HP_EYES] = g_hm_cz_sel[HP_OUTFIT] = g_hm_cz_sel[HP_HAIR] = 0; g_hm_cz_sel[HP_ACC] = -1; }
            for (int k = 0; k < HP_KINDS; k++) if (g_hm_cz_sel[k] >= g_hp.nk[k]) g_hm_cz_sel[k] = k == HP_ACC ? -1 : 0;
        }
        else if (!strcmp(nm, "shop")) menu_shop_open();
        else if (!strcmp(nm, "tourney")) {
            if (!hm_troom_ready()) menu_tourney_open();
            else if (h->state != NET_HP_FREE) hs_toast("Leave your station or line first (B), then the Tournament Room", IM_COL32(255, 200, 90, 255));
            else hm_door_go(1, "A at its door");
        }
        else if (!strcmp(nm, "bracket")) { g_tt_tv = 1; g_tt_from_map = 1; menu_tourney_open(); }      /* (2026-12-16) the BRACKET TV */
        /* (2026-12-16, owner: "un espacio para meterse al torneo para que vayas y te podas inscribir") the sign-up desk by the
           arcades: the Tournament screen on the announced tournament (A there signs up); B comes back to the map */
        else if (!strcmp(nm, "signup")) { printf("menu: hall map: A at the tournament sign-up desk%c", 10); fflush(stdout); g_tt_tv = 0; g_tt_from_map = 1; menu_tourney_open(); }
        else if (!strcmp(nm, "exit")) hm_door_go(0, "A at the door");
        else if (!strcmp(nm, "stream")) tv_mid_open("A in front of the screen");      /* (2026-12-17) */
        else if (!strcmp(nm, "stage")) tv_screen_open("A in front of the stage");      /* (2026-12-15) tv_screen.inc */
        else if (!strcmp(nm, "jukebox")) jk_open("A at the jukebox");      /* (2026-12-15) juke_screen.inc */
        else if (!strcmp(nm, "youtube")) yt_open(h, "A at the TV");      /* (2026-12-16) yt_screen.inc */
        else if (!strcmp(nm, "town")) {                 /* (2026-12-15) Smash Town: from the Smash House or from the Coliseo */
            if (h->state != NET_HP_FREE) hs_toast("Leave your station or line first (B), then Smash Town", IM_COL32(255, 200, 90, 255));
            else hm_door_go(HM_TOWN, "A at the door");
        }
        else if (!strcmp(nm, "house")) hm_door_go(0, "A at the Smash House's door");
        else if (!strcmp(nm, "coliseo")) hm_door_go(HM_COLI, "A at the Coliseo's door");
        else if (!strcmp(nm, "ring")) cl_open(0, nm);      /* coli_screen.inc */
        else if (!strcmp(nm, "board")) tw_open(TW_P_MISSIONS, nm);      /* (2026-12-22) town_screen.inc: the week's missions (X there: the Palenque's fight) */
        else if (!strcmp(nm, "fountain")) tw_open(TW_P_FOUNTAIN, nm);
        else if (!strcmp(nm, "wanted")) tw_open(TW_P_WANTED, nm);
        else if (!strcmp(nm, "soon2") && tw_has_shop()) tw_open(TW_P_SHOP, nm);
        else if (!strcmp(nm, "colidesk")) cl_open(1, nm);
        else if (!strcmp(nm, "bar")) cl_open(2, nm);      /* (2026-12-21) EL PALENQUE's bar: the drinks */
        else if (!strcmp(nm, "soon1")) ho_shop_open("A at the furniture shop");      /* (2026-12-22) the FURNITURE SHOP of the team houses (house_screen.inc) */
        else if (!strncmp(nm, "lot", 3)) ho_lot_a(atoi(nm + 3));      /* ... a lot: into its house, or a house founded there */
        else if (!strncmp(nm, "cuarto", 6)) {           /* a member's room of the house this player is in */
            const int slot = atoi(nm + 6);
            if (!ho_room_of(slot)[0]) hs_toast(cl_es() ? "Ese cuarto todavía no es de nadie" : "That room is nobody's yet", IM_COL32(200, 210, 240, 255));
            else { g_hm_hroom = slot; hm_door_go(HM_BROOM, "A at a member's door"); }
        }
        else if (!strcmp(nm, "casa")) hm_door_go(HM_HOUSE, "A at the room's door");
        else if (!strncmp(nm, "soon", 4)) hs_toast("Coming soon: more places for Smash Town", IM_COL32(200, 210, 240, 255));
        else if (!strcmp(nm, "replays")) {
            if (h->state == NET_HP_FREE) rs_open(0, "the map's replays");
            else hs_toast("Leave your station or line first (B), then the replays", IM_COL32(255, 200, 90, 255));
        }
        else if (!strcmp(nm, "ranking")) lr_open("the map's RANKING");
        else if (!strncmp(nm, "arcade", 6)) ac_open_cab(h, atoi(nm + 6));      /* (2026-12-15) arcade_screen.inc */      /* (2026-12-15: inside the game, no browser) */
        break; }
    default: break;
    }
    return used | BIT(B_A);
}
/* ---- the mirror: a ready-made look or one made of pieces */
static int hm_cz_rows(void) { return g_hp.n > 0 ? (g_hm_cz_own ? 9 : 2) : 1; }      /* (without the pieces: the ready-made looks only) */
static uint32_t hm_cz_code(void) {
    if (!g_hm_cz_own || g_hp.n <= 0) return 0;
    return 0x80000000u | (uint32_t)(g_hm_cz_sel[HP_BODY] & 15) | (uint32_t)(g_hm_cz_sel[HP_EYES] & 7) << 4 | (uint32_t)(g_hm_cz_sel[HP_OUTFIT] & 255) << 7
         | (uint32_t)(g_hm_cz_sel[HP_HAIR] & 255) << 15 | (uint32_t)((g_hm_cz_sel[HP_ACC] + 1) & 255) << 23;
}
static void hm_cz_style1(int kind, int dir);
static void hm_cz_style(int kind, int dir) {           /* (2026-12-22) ... passing over the pieces of the town's shop that this player has not bought */
    for (int tries = 0; tries < 80; tries++) { hm_cz_style1(kind, dir); if (g_hm_cz_sel[kind] < 0 || tw_piece_ok(kind, g_hm_cz_sel[kind])) return; }
}
static void hm_cz_style1(int kind, int dir) {          /* the next / previous style of a kind (its first colour); the accessory: "none" too */
    int n = g_hp.nk[kind], at = g_hm_cz_sel[kind];
    if (n <= 0) return;
    if (kind == HP_ACC && at < 0) { if (dir > 0) g_hm_cz_sel[kind] = 0; else { int s = g_hp.k[kind][n - 1].style, i = n - 1; while (i > 0 && g_hp.k[kind][i - 1].style == s) i--; g_hm_cz_sel[kind] = i; } return; }
    int s = g_hp.k[kind][at].style, i = at;
    if (dir > 0) { while (i < n && g_hp.k[kind][i].style == s) i++; if (i >= n) { g_hm_cz_sel[kind] = kind == HP_ACC ? -1 : 0; return; } }
    else {
        while (i > 0 && g_hp.k[kind][i - 1].style == s) i--;
        if (i == 0) { if (kind == HP_ACC) { g_hm_cz_sel[kind] = -1; return; } i = n; }
        int s2 = g_hp.k[kind][i - 1].style; i--; while (i > 0 && g_hp.k[kind][i - 1].style == s2) i--;
    }
    g_hm_cz_sel[kind] = i;
}
static void hm_cz_colour(int kind, int dir) {          /* the next / previous colour of the same style */
    int n = g_hp.nk[kind], at = g_hm_cz_sel[kind];
    if (n <= 0 || at < 0) return;
    int s = g_hp.k[kind][at].style, a = at, z = at;
    while (a > 0 && g_hp.k[kind][a - 1].style == s) a--;
    while (z + 1 < n && g_hp.k[kind][z + 1].style == s) z++;
    int c = at + dir; if (c > z) c = a; if (c < a) c = z;
    g_hm_cz_sel[kind] = c;
}
static void hm_cz_step(int row, int dir) {
    int nav = g_hmr[0].chars > 0 ? g_hmr[0].chars : 1;
    if (row == 0) { if (g_hp.n > 0) { g_hm_cz_own = !g_hm_cz_own; g_hm_cz_row = 0; } return; }
    if (!g_hm_cz_own) { g_hm_cz_av = ((g_hm_cz_av + dir) % nav + nav) % nav; return; }
    switch (row) {
    case 1: g_hm_cz_sel[HP_BODY] = ((g_hm_cz_sel[HP_BODY] + dir) % g_hp.nk[HP_BODY] + g_hp.nk[HP_BODY]) % g_hp.nk[HP_BODY]; break;
    case 2: g_hm_cz_sel[HP_EYES] = ((g_hm_cz_sel[HP_EYES] + dir) % g_hp.nk[HP_EYES] + g_hp.nk[HP_EYES]) % g_hp.nk[HP_EYES]; break;
    case 3: hm_cz_style(HP_OUTFIT, dir); break;
    case 4: hm_cz_colour(HP_OUTFIT, dir); break;
    case 5: hm_cz_style(HP_HAIR, dir); break;
    case 6: hm_cz_colour(HP_HAIR, dir); break;
    case 7: hm_cz_style(HP_ACC, dir); break;
    case 8: hm_cz_colour(HP_ACC, dir); break;
    }
}
/* the look picker and the first-time explanation: their own keys (1 = taken) */
static int hm_popup_keys(const NetHall *h, uint64_t down) {
    if (cl_keys(down)) return 1;                        /* (2026-12-15) the Coliseo's screen (coli_screen.inc) */
    if (tw_keys(h, down)) return 1;                     /* (2026-12-22) Smash Town's panels (town_screen.inc) */
    if (yt_keys(down)) return 1;                        /* (2026-12-16) the YouTube TV (yt_screen.inc) */
    if (jk_keys(down)) return 1;                        /* (2026-12-15) the jukebox (juke_screen.inc; J opens it) */
    if (lr_keys(h, down)) return 1;                     /* (2026-12-15) the Ranking screen */
    if (tv_keys(down)) return 1;                        /* (2026-12-15) the stream on the whole screen (tv_screen.inc) */
    if (g_hm_intro) {
        if (down & (BIT(B_A) | BIT(B_B) | BIT(B_PLUS))) { g_hm_intro = 0; g_hm_intro_seen = 1; hm_config_save(); }
        return 1;
    }
    if (vc_card_keys(down)) return 1;                   /* (2026-12-21) the voice chat's first-time card: A on, B not now */
    if (!g_hm_av_open) return 0;
    int rows = hm_cz_rows();
    if (down & BIT(B_UP)) g_hm_cz_row = (g_hm_cz_row + rows - 1) % rows;
    if (down & BIT(B_DOWN)) g_hm_cz_row = (g_hm_cz_row + 1) % rows;
    if (g_hm_cz_row >= rows) g_hm_cz_row = rows - 1;
    if (down & (BIT(B_LEFT) | BIT(B_RIGHT))) hm_cz_step(g_hm_cz_row, (down & BIT(B_RIGHT)) ? 1 : -1);
    if (down & BIT(B_A)) {
        g_hm_code = hm_cz_code(); if (!g_hm_code) g_hm_avatar = g_hm_cz_av;
        g_hm_av_open = 0; hm_config_save(); hm_send(h, 1);
        printf("menu: hall map: look %s (%d, %08x)\n", g_hm_code ? "of pieces" : "ready-made", g_hm_avatar, (unsigned)g_hm_code); fflush(stdout);
    }
    else if (down & BIT(B_B)) g_hm_av_open = 0;
    return 1;
}
/* one look's frame: dir 0 right, 1 up, 2 left, 3 down; walk; frame 0..5; part = the top `rows` px (32: all); a code of
 * pieces (bit 31) draws them, one over the other, when hall_parts is loaded (else the premade av) */
static void hm_sprite(ImDrawList *dl, int tex, int tw, int th, int av, int dir, int walk, int frame, ImVec2 feet, float z, int rows, ImU32 tint = IM_COL32(255, 255, 255, 255), uint32_t code = 0) {
    ImVec2 p0(feet.x - 8 * z, feet.y - 31 * z), p1(p0.x + 16 * z, p0.y + rows * z);
    if ((code >> 31) && g_hp.n > 0 && g_hp_tex.tex && g_hp_tex.w > 0 && g_hp_tex.h > 0) {
        int sel[HP_KINDS] = {(int)(code & 15), (int)(code >> 4 & 7), (int)(code >> 7 & 255), (int)(code >> 15 & 255), (int)(code >> 23 & 255) - 1};
        int col = walk ? 4 + (dir & 3) * 6 + frame % 6 : (dir & 3);
        for (int k = 0; k < HP_KINDS; k++) {
            if (sel[k] < 0 || sel[k] >= g_hp.nk[k]) continue;
            int s = g_hp.k[k][sel[k]].strip;
            float x = (float)((s % g_hp.row) * g_hp.sw + col * 16), y = (float)((s / g_hp.row) * g_hp.sh);
            dl->AddImage((ImTextureID)(intptr_t)g_hp_tex.tex, p0, p1, ImVec2(x / g_hp_tex.w, y / g_hp_tex.h), ImVec2((x + 16) / g_hp_tex.w, (y + rows) / g_hp_tex.h), tint);
        }
        return;
    }
    if (!tex || tw <= 0 || th <= 0) return;
    float u0 = (float)((dir & 3) * 6 + frame % 6) * 16 / tw, u1 = u0 + 16.0f / tw;
    float v0 = (float)(av * 64 + (walk ? 32 : 0)) / th, v1 = v0 + (float)rows / th;
    dl->AddImage((ImTextureID)(intptr_t)tex, p0, p1, ImVec2(u0, v0), ImVec2(u1, v1), tint);
}
struct HmEnt { float x, y; int av, dir, walk, sit, rdy, emo; uint32_t ip, code, chara; double emo_t; };      /* (2026-12-15) rdy: READY over it; chara: its fighter's stock icon */
static void tw_pets_draw(ImDrawList *dl, const HmEnt *ents, int nents, ImVec2 o, float z, double now, float dt, int room);      /* (2026-12-22) town_screen.inc */
/* (2026-12-16) an emote's frame: the dance from the walk (turning every third of a second, hopping), the punch / the gift /
 * the phone from hall_pemo (pieces) or hall_cemo (premade looks), all looking down; the others: standing, looking down */
static void hm_emo_draw(ImDrawList *dl, int tex, int tw, int th, const struct HmEnt &e, ImVec2 feet, float z, double now) {
    double t = now - e.emo_t; if (t < 0) t = 0;
    if (e.emo == HM_EMO_DANCE) {
        static const int turn[4] = {3, 0, 1, 2};
        ImVec2 f2(feet.x, feet.y - 3.0f * z * fabsf(sinf((float)t * 9.42f)));
        hm_sprite(dl, tex, tw, th, e.av, turn[(int)(t * 3) % 4], 1, (int)(t * 12) % 6, f2, z, 32, IM_COL32(255, 255, 255, 255), e.code);
        return;
    }
    int col = -1;
    if (e.emo == HM_EMO_PUNCH) col = (int)(t * 12) % 6;
    else if (e.emo == HM_EMO_GIFT) { int k = (int)(t * 6); col = 6 + (k > 9 ? 9 : k); }
    else if (e.emo == HM_EMO_PHONE) { int k = (int)(t * 6); col = 16 + (k < 3 ? k : 3 + (k - 3) % 6); }
    if (col >= 0) {
        int pc = (e.code >> 31) && g_hp.n > 0;
        int ew = 0, eh = 0, et = hall_art(ART_OURS, pc ? "hall_pemo" : "hall_cemo", &ew, &eh);
        if (et && ew > 0 && eh > 0 && (!pc || (g_hp_tex.w == ew && g_hp_tex.h == eh))) {
            ImVec2 p0(feet.x - 8 * z, feet.y - 31 * z), p1(p0.x + 16 * z, p0.y + 32 * z);
            if (pc) {
                int sel[HP_KINDS] = {(int)(e.code & 15), (int)(e.code >> 4 & 7), (int)(e.code >> 7 & 255), (int)(e.code >> 15 & 255), (int)(e.code >> 23 & 255) - 1};
                for (int k = 0; k < HP_KINDS; k++) {
                    if (sel[k] < 0 || sel[k] >= g_hp.nk[k]) continue;
                    int s = g_hp.k[k][sel[k]].strip;
                    float x = (float)((s % g_hp.row) * g_hp.sw + col * 16), y = (float)((s / g_hp.row) * g_hp.sh);
                    dl->AddImage((ImTextureID)(intptr_t)et, p0, p1, ImVec2(x / ew, y / eh), ImVec2((x + 16) / ew, (y + 32) / eh));
                }
            } else {
                float x = (float)(col * 16), y = (float)(e.av * 32);
                dl->AddImage((ImTextureID)(intptr_t)et, p0, p1, ImVec2(x / ew, y / eh), ImVec2((x + 16) / ew, (y + 32) / eh));
            }
            return;
        }
    }
    hm_sprite(dl, tex, tw, th, e.av, 3, 0, 0, feet, z, 32, IM_COL32(255, 255, 255, 255), e.code);
}
/* a bubble over the head at feet: 0 heart, 1 notes, 2 !, 3 Z, 4 a gift (hall_bubbles.rgba: 16 x 32, 2 frames each) */
static void hm_bubble(ImDrawList *dl, int k, ImVec2 feet, float z, double t) {
    int bw = 0, bh = 0, bt = hall_art(ART_OURS, "hall_bubbles", &bw, &bh);
    if (!bt || bw < 16 * 2 * (k + 1) || bh < 32 || t < 0) return;
    float pop = t < 0.15 ? (float)(t / 0.15) : 1.0f, bob = 1.2f * z * sinf((float)t * 4.0f);
    int f = (int)(t * 3) % 2;
    float w = 16 * z * pop, hh = 32 * z * pop;
    ImVec2 p0(feet.x + 2 * z - w * 0.5f + 6 * z, feet.y - 31 * z - hh + 10 * z + bob);
    float u = (float)((k * 2 + f) * 16) / bw;
    dl->AddImage((ImTextureID)(intptr_t)bt, p0, ImVec2(p0.x + w, p0.y + hh), ImVec2(u, 0), ImVec2(u + 16.0f / bw, 32.0f / bh));
}
static void hm_parts_tex(void) { g_hp_tex.tex = g_hp.n > 0 ? hall_art(ART_OURS, "hall_parts", &g_hp_tex.w, &g_hp_tex.h) : 0; }
static void hm_draw_intro(ImDrawList *dl, ImFont *f, ImFont *F, float W, float H);
static void hm_draw_picker(ImDrawList *dl, ImFont *f, ImFont *F, float W, float H, int ctex, int cw, int ch);
/* the map in the rectangle v0..v1 of the hall's screen */
static void draw_hall_map(ImDrawList *dl, ImFont *f, ImFont *F, const NetHall &h, ImVec2 v0, ImVec2 v1, float H) {
    const ImU32 white = IM_COL32(245, 245, 250, 255), gold = IM_COL32(255, 191, 64, 255);
    if (g_hm_room && !g_hmr[g_hm_room].ok) g_hm_room = 0;
    const int room = g_hm_room;
    char id_lo[24], id_hi[24]; snprintf(id_lo, sizeof id_lo, "%s_lo", k_hm_base[room]); snprintf(id_hi, sizeof id_hi, "%s_hi", k_hm_base[room]);
    int lw = 0, lh = 0, hw = 0, hh = 0, cw = 0, ch = 0;
    int lo = 0, hi = 0;
    if (hm_xmas()) {                                    /* (2026-12-16) Christmas: its own pictures when the server has them (else the room's) */
        char xl[24], xh[24]; snprintf(xl, sizeof xl, "%s_xlo", k_hm_base[room]); snprintf(xh, sizeof xh, "%s_xhi", k_hm_base[room]);
        int xlw = 0, xlh = 0, xhw = 0, xhh = 0, a = hall_art(ART_OURS, xl, &xlw, &xlh), b2 = hall_art(ART_OURS, xh, &xhw, &xhh);
        if (a && b2) { lo = a; hi = b2; lw = xlw; lh = xlh; hw = xhw; hh = xhh; }
    }
    if (!lo) { lo = hall_art(ART_OURS, id_lo, &lw, &lh); hi = hall_art(ART_OURS, id_hi, &hw, &hh); }
    int ct = hall_art(ART_OURS, "hall_chars", &cw, &ch);
    hm_parts_tex();
    dl->AddRectFilled(v0, v1, IM_COL32(24, 20, 38, 255), H * 0.01f);
    if (!lo || !ct) {
        hs_spinner(dl, ImVec2((v0.x + v1.x) * 0.5f, (v0.y + v1.y) * 0.5f), H * 0.03f, white);
        const char *t = "Loading the map...";
        dl->AddText(f, H * 0.024f, ImVec2((v0.x + v1.x - hs_w(f, H * 0.024f, t)) * 0.5f, (v0.y + v1.y) * 0.5f + H * 0.05f), white, t);
        return;
    }
    if (g_hm_x < 0) hm_place_free((float)g_hm.ex, (float)g_hm.ey);
    if (GetTickCount64() - g_hm_tick_t > 100) g_hm_walking = 0;
    if (h.state == NET_HP_FREE) hm_send(&h, 0);         /* (still there for the others while a pop-up covers the map: at least once a second) */
    const float vw = v1.x - v0.x, vh = v1.y - v0.y;
    float z = floorf(vh / (16.0f * 20.0f) * 2.0f) * 0.5f; if (z < 1.5f) z = 1.5f;      /* (about 20 tiles high, in half steps: most of the room) */
    {   /* (2026-12-15) the player's zoom: level 0 the whole room in view, the others a share of the usual size (quarter steps) */
        float fit = lw > 0 && lh > 0 ? fminf(vw / (float)lw, vh / (float)lh) : z;
        float zz = g_hm_zoom <= 0 ? fit : floorf(z * k_hm_zoom[g_hm_zoom] * 4.0f + 0.5f) * 0.25f;
        if (zz < fit) zz = fit;                         /* (smaller than the whole room: nothing more to see) */
        if (zz < 0.25f) zz = 0.25f;
        z = zz;
        ImGuiIO &io_ = ImGui::GetIO(); ImVec2 mp_ = io_.MousePos;      /* the wheel over the map */
        if (io_.MouseWheel != 0.0f && !g_hall_bg && !g_lr_open && !g_tv_open && !g_jk_open && !g_cl_open && !g_tw_open && mp_.x >= v0.x && mp_.x <= v1.x && mp_.y >= v0.y && mp_.y <= v1.y) hm_zoom_step(io_.MouseWheel > 0 ? 1 : -1, "the wheel");
        if (!hs_covered() && !g_menu_kb_typing() && !g_lr_open && !g_tv_open && !g_jk_open && !g_cl_open && !g_tw_open) {      /* (owner: "siempre ... con teclado": whenever the map is drawn, whatever is open on it) */
            if (ImGui::IsKeyPressed(ImGuiKey_Equal, true) || ImGui::IsKeyPressed(ImGuiKey_KeypadAdd, true)) hm_zoom_step(1, "+");
            if (ImGui::IsKeyPressed(ImGuiKey_Minus, true) || ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract, true)) hm_zoom_step(-1, "-");
        }
    }
    const float mw = (float)lw * z, mh = (float)lh * z;
    /* this player's place this frame: its seat / bench when the lobby says so, else where it walks */
    static HmEnt ents[NET_HALL_MEMBERS]; int nents = 0;
    float meX = g_hm_x, meY = g_hm_y;
    double now = ImGui::GetTime();
    float dt = ImGui::GetIO().DeltaTime; if (dt > 0.1f) dt = 0.1f;
    static NetHallWalker wk[NET_HALL_MEMBERS];
    int nwk = net_hall_walk_get(wk, NET_HALL_MEMBERS);
    {   /* the others' shown places move toward what the lobby says (snap when far); only the ones in this room */
        for (int i = 0; i < nwk; i++) {
            if (wk[i].ip == h.me || wk[i].look == 0xFF || !hm_walk_here(&wk[i])) continue;
            int at = -1; for (int j = 0; j < g_hm_nshow; j++) if (g_hm_show[j].ip == wk[i].ip) at = j;
            float tx = (float)wk[i].x, ty = (float)wk[i].y;
            if (at < 0) { at = g_hm_nshow < NET_HALL_MEMBERS ? g_hm_nshow++ : 0; g_hm_show[at].ip = wk[i].ip; g_hm_show[at].x = tx; g_hm_show[at].y = ty; }
            float dx = tx - g_hm_show[at].x, dy = ty - g_hm_show[at].y, d = sqrtf(dx * dx + dy * dy), step = (110.0f + d * 4.0f) * dt;
            if (d > 80.0f || d <= step) { g_hm_show[at].x = tx; g_hm_show[at].y = ty; } else { g_hm_show[at].x += dx / d * step; g_hm_show[at].y += dy / d * step; }
            g_hm_show[at].look = wk[i].look; g_hm_show[at].av = wk[i].avatar; g_hm_show[at].code = wk[i].code; g_hm_show[at].t = now;
            { int em = (wk[i].avatar >> 5) & 7; if (em != g_hm_show[at].emo) { g_hm_show[at].emo = em; g_hm_show[at].emo_t = now; } }      /* (2026-12-16) */
        }
        for (int j = 0; j < g_hm_nshow; ) if (now - g_hm_show[j].t > 1.0) g_hm_show[j] = g_hm_show[--g_hm_nshow]; else j++;      /* (no longer walking here) */
    }
    int crowd = 0;
    for (int i = 0; i < h.nmembers; i++) {
        const NetHallMember *m = &h.members[i];
        HmEnt e; memset(&e, 0, sizeof e); e.ip = m->ip; e.dir = 3; e.chara = m->chara;
        e.av = m->ip == h.me ? g_hm_avatar : hm_avatar_of(m->ip);
        if (m->ip == h.me) e.code = g_hm_code;
        int placed = 0, elsewhere = 0;
        if (m->ip != h.me) for (int j = 0; j < nwk; j++) if (wk[j].ip == m->ip && wk[j].look != 0xFF && !hm_walk_here(&wk[j])) elsewhere = 1;      /* (walking in the other room) */
        for (int s = 0; s < h.nstations && !placed && room == 0; s++) {
            const NetHallStation *st = &h.stations[s];
            if (st->number < 1 || st->number > HM_STATIONS || !g_hm.st[st->number].on) continue;
            const auto &ms = g_hm.st[st->number];
            if (st->p1 == m->ip) { e.x = (float)ms.s1x; e.y = (float)ms.s1y; e.sit = 1; e.dir = 1; placed = 1; e.rdy = st->fl_known && (st->fl[0] & 1) && !st->playing; if (!e.chara) e.chara = st->ch[0]; }
            else if (st->p2 == m->ip) { e.x = (float)ms.s2x; e.y = (float)ms.s2y; e.sit = 1; e.dir = 1; placed = 1; e.rdy = st->fl_known && (st->fl[1] & 1) && !st->playing; if (!e.chara) e.chara = st->ch[1]; }
            else for (int k = 0; k < st->nq && k < 6; k++) if (st->q[k] == m->ip) {      /* the bench: 4 seats, the rest stand behind it */
                /* (2026-12-17, owner: "los dos espectadores estan en un solo sillon, tienen que estar en sillones separados")
                 * the bench is two sofas: the first on the left one, the second on the right one, then their other seats */
                if (k < 4) { const float half = (float)(ms.bx1 - ms.bx0) * 0.5f; e.x = (float)ms.bx0 + (k & 1 ? half : 0.0f) + 8 + 16 * (k >> 1); e.y = (float)ms.by - 1; e.sit = 1; e.dir = 1; }
                else { e.x = (float)ms.bx0 + 16 + 24 * (k - 4); e.y = (float)ms.by + 22; e.dir = 1; }
                placed = 1;
            }
        }
        if (!placed && room == 0 && (m->state == NET_HP_QUEUED) && h.sp_known && m->ip == h.me && h.sp_station >= 1 && h.sp_station <= HM_STATIONS && g_hm.st[h.sp_station].on) {
            const auto &ms = g_hm.st[h.sp_station]; e.x = (float)ms.bx1 + 10; e.y = (float)ms.by + 22; e.dir = 1; placed = 1;      /* (past the 6 the line lists) */
        }
        if (!placed && m->ip == h.me) { e.x = g_hm_x; e.y = g_hm_y; e.dir = g_hm_tsit ? 1 : g_hm_dir; e.walk = g_hm_walking; e.sit = g_hm_tsit != 0; placed = 1; if (g_hm_tsit && hm_tour()->ready_me > 0) e.rdy = 1; e.emo = g_hm_emo; e.emo_t = g_hm_emo_t; }
        if (!placed) for (int j = 0; j < g_hm_nshow; j++) if (g_hm_show[j].ip == m->ip) {
            e.x = g_hm_show[j].x; e.y = g_hm_show[j].y; e.dir = g_hm_show[j].look & 3; e.walk = (g_hm_show[j].look & 4) != 0; e.av = g_hm_show[j].av & 31; e.code = g_hm_show[j].code;
            e.emo = e.walk ? 0 : g_hm_show[j].emo; e.emo_t = g_hm_show[j].emo_t;
            if (g_hm_show[j].look & 16) { e.sit = 1; e.dir = 1; e.walk = 0; if (g_hm_show[j].look & 32) e.rdy = 1; }
            placed = 1; }
        if (room == HM_COLI && cl_fighter(m->ip)) continue;      /* (the Coliseo's two fighters during their set: in the ring, cl_ring_draw) */
        if (!placed && (room != 0 || elsewhere)) continue;      /* (the other rooms: only who walks in them) */
        if (!placed) {                                  /* (the list, an older game, a game with its screen closed): at the door */
            e.x = (float)g_hm.ex + ((crowd % 7) - 3) * 18.0f; e.y = (float)g_hm.ey - 22.0f - (crowd / 7) * 18.0f; e.dir = 1; crowd++;
        }
        if (g_hmr[0].chars > 0) e.av = ((e.av % g_hmr[0].chars) + g_hmr[0].chars) % g_hmr[0].chars;
        if (m->ip == h.me) { meX = e.x; meY = e.y; }
        if (nents < NET_HALL_MEMBERS) ents[nents++] = e;
    }
    /* (2026-12-18, owner: "se desaparecen cuando entran a la sala de torneos y estan baneando o estan jugando") a set's two
     * players at their station's seats, from the lobby's "ts" list: a game in a fight (or with the Tournament screen open
     * and not seated) is no member here and sends no walker. Not where somebody already sits (the player itself, seated) */
    if (room == 1) {
        const NetTourney *tt = hm_tour();
        for (int k = 0; k < tt->nts; k++) {
            int n = tt->ts[k].station; if (n < 1 || n > HM_STATIONS || !g_hm.st[n].on) continue;
            for (int side = 0; side < 2; side++) {
                float sx = (float)(side ? g_hm.st[n].s2x : g_hm.st[n].s1x), sy = (float)(side ? g_hm.st[n].s2y : g_hm.st[n].s1y); int taken = 0;
                for (int j = 0; j < nents; j++) if (fabsf(ents[j].x - sx) < 8 && fabsf(ents[j].y - sy) < 8) taken = 1;
                {   /* (this player is in the room itself, walking or seated elsewhere: no second figure of it; the list's names are cut to 14) */
                    const char *bar = strchr(tt->ts[k].names, '|'); char nm[16];
                    if (side == 0) snprintf(nm, sizeof nm, "%.*s", bar ? (int)(bar - tt->ts[k].names > 14 ? 14 : bar - tt->ts[k].names) : 14, tt->ts[k].names);
                    else snprintf(nm, sizeof nm, "%.14s", bar ? bar + 1 : "");
                    for (int j = 0; j < nents && nm[0]; j++) { const NetHallMember *m = hm_member(&h, ents[j].ip); if (m && !strncmp(m->name, nm, 14) && strlen(nm) == (strlen(m->name) > 14 ? 14 : strlen(m->name))) taken = 1; }
                }
                if (taken || nents >= NET_HALL_MEMBERS) continue;
                HmEnt e; memset(&e, 0, sizeof e); e.x = sx; e.y = sy; e.sit = 1; e.dir = 1;
                e.av = tt->ts[k].av[side] == 255 ? 0 : (tt->ts[k].av[side] & 31); e.code = tt->ts[k].look[side]; e.rdy = !strcmp(tt->ts[k].phase, "go");
                if (g_hmr[0].chars > 0) e.av = ((e.av % g_hmr[0].chars) + g_hmr[0].chars) % g_hmr[0].chars;
                ents[nents++] = e;
            }
        }
    }
    /* the camera: on this player, inside the map */
    float camx = meX * z - vw * 0.5f, camy = (meY - 12) * z - vh * 0.5f;
    if (g_hall_bg && room_panel_any()) camx = meX * z - vw * 0.095f;      /* (2026-12-18) the Tournament panel covers the right of the map: this player at the left of it, in sight */
    if (mw <= vw) camx = (mw - vw) * 0.5f; else { if (camx < 0) camx = 0; if (camx > mw - vw) camx = mw - vw; }
    if (mh <= vh) camy = (mh - vh) * 0.5f; else { if (camy < 0) camy = 0; if (camy > mh - vh) camy = mh - vh; }
    camx = floorf(camx); camy = floorf(camy);
    const ImVec2 o(v0.x - camx, v0.y - camy);
    auto S = [&](float x, float y) { return ImVec2(o.x + x * z, o.y + y * z); };
    dl->PushClipRect(v0, v1, true);
    dl->AddImage((ImTextureID)(intptr_t)lo, o, ImVec2(o.x + mw, o.y + mh));
    if (room >= HM_HOUSE) ho_furn_draw(dl, o, z, 0, 0, 0);      /* (2026-12-22) a team house's rugs and posters, under everyone */
    if (room == 1 || room == 0) hm_stage_draw(dl, f, F, o, z, H, meX, meY, 1, room);      /* (2026-12-15) the giant screen and the stage's lights, under the players */
    /* the stations' state over their TVs: the number on a pill (red: a battle, amber: about to play, blue: one waiting) */
    const int my_t = room == 1 ? hm_tflow() : 0;
    for (int n = 1; n <= HM_STATIONS; n++) {
        if (!g_hm.st[n].on) continue;
        ImU32 c; int live = 0, mine = 0;
        const NetHallStation *st = room == 0 ? hall_slot(&h, n) : NULL;
        if (room == 0) { c = !st ? IM_COL32(70, 72, 100, 230) : st->playing ? IM_COL32(220, 50, 60, 240) : st->p2 ? IM_COL32(230, 150, 30, 240) : IM_COL32(50, 130, 230, 240); live = st && st->playing; mine = st && (st->p1 == h.me || st->p2 == h.me); }
        else { const NetTourneySet *ts = hm_tset_at(n); const auto *tx = hm_ts_at(n); live = (ts && ts->live) || (tx && !strcmp(tx->phase, "playing")); mine = my_t == n; c = mine ? IM_COL32(230, 160, 20, 250) : live ? IM_COL32(220, 50, 60, 240) : (ts || tx) ? IM_COL32(230, 150, 30, 240) : IM_COL32(70, 72, 100, 230); }
        char t[16]; snprintf(t, sizeof t, "%d", n);
        ImVec2 p = S((float)g_hm.st[n].tvx, (float)g_hm.st[n].tvy - 15);
        float s = 5.0f * z, w = hs_w(F, s, t) + s * 0.9f;
        if (live || (mine && room == 1)) { float g = hs_pulse(5); dl->AddRectFilled(ImVec2(p.x - w * 0.5f - 3 * g, p.y - s * 0.62f - 3 * g), ImVec2(p.x + w * 0.5f + 3 * g, p.y + s * 0.62f + 3 * g), hs_alpha(c, 0.35f), s); }
        dl->AddRectFilled(ImVec2(p.x - w * 0.5f, p.y - s * 0.62f), ImVec2(p.x + w * 0.5f, p.y + s * 0.62f), c, s * 0.62f);
        dl->AddText(F, s, ImVec2(p.x - hs_w(F, s, t) * 0.5f, p.y - s * 0.52f), white, t);
        if (mine) dl->AddRect(ImVec2(p.x - w * 0.5f - 2, p.y - s * 0.62f - 2), ImVec2(p.x + w * 0.5f + 2, p.y + s * 0.62f + 2), gold, s * 0.62f, 0, 2.0f);
        if (room == 0 && live) {                        /* (2026-12-15, owner: "un indicador de que estan peleando actualmente y el espectador espectando") */
            char lt[32]; if (st->wn_known && st->nwatch > 0) snprintf(lt, sizeof lt, "LIVE  %d watching", st->nwatch); else snprintf(lt, sizeof lt, "LIVE");
            float ls = 3.2f * z; if (ls < H * 0.015f) ls = H * 0.015f;
            float lw = hs_w(F, ls, lt) + ls, lx = p.x + w * 0.5f + ls * 0.3f;
            dl->AddRectFilled(ImVec2(lx, p.y - ls * 0.62f), ImVec2(lx + lw, p.y + ls * 0.62f), IM_COL32(20, 8, 12, 225), ls * 0.62f);
            dl->AddCircleFilled(ImVec2(lx + ls * 0.55f, p.y), ls * 0.22f, hs_alpha(IM_COL32(255, 60, 70, 255), 0.5f + 0.5f * hs_pulse(2)), 10);
            dl->AddText(F, ls, ImVec2(lx + ls * 0.9f, p.y - ls * 0.52f), IM_COL32(255, 220, 225, 255), lt);
        }
        if (room == 1) {                                /* (the Tournament Room: YOUR SET over this player's station, bobbing) */
            if (mine && g_hm_tsit != n) {
                const char *ys = "YOUR SET"; float ss = 3.6f * z, yw = hs_w(F, ss, ys) + ss, yy = p.y - s * 1.9f - 2 * z * hs_pulse(3);
                dl->AddRectFilled(ImVec2(p.x - yw * 0.5f, yy - ss * 0.65f), ImVec2(p.x + yw * 0.5f, yy + ss * 0.65f), IM_COL32(255, 196, 60, 245), ss * 0.65f);
                dl->AddText(F, ss, ImVec2(p.x - hs_w(F, ss, ys) * 0.5f, yy - ss * 0.55f), IM_COL32(40, 20, 0, 255), ys);
                dl->AddTriangleFilled(ImVec2(p.x - ss * 0.4f, yy + ss * 0.65f), ImVec2(p.x + ss * 0.4f, yy + ss * 0.65f), ImVec2(p.x, yy + ss * 1.1f), IM_COL32(255, 196, 60, 245));
            }
            if (const auto *tx = hm_ts_at(n)) {         /* (2026-12-18) who plays whom, the set's score, what they are doing */
                char vs[80], l1[112]; hm_ts_vs(tx->names, vs, sizeof vs); snprintf(l1, sizeof l1, "%s   %d - %d", vs, tx->a, tx->b);
                const char *l2 = hm_ts_step(tx->phase); const int playing = !strcmp(tx->phase, "playing");
                float ls = 3.0f * z; if (ls < H * 0.014f) ls = H * 0.014f;
                char fit[112]; hs_fit(fit, sizeof fit, F, ls, 92 * z, l1);
                float w1 = hs_w(F, ls, fit) + ls, w2 = hs_w(F, ls * 0.85f, l2) + ls * 1.6f, by = p.y + s * 0.62f + ls * 0.9f;
                dl->AddRectFilled(ImVec2(p.x - w1 * 0.5f, by - ls * 0.62f), ImVec2(p.x + w1 * 0.5f, by + ls * 0.62f), IM_COL32(14, 16, 30, 225), ls * 0.4f);
                dl->AddText(F, ls, ImVec2(p.x - hs_w(F, ls, fit) * 0.5f, by - ls * 0.52f), white, fit);
                float by2 = by + ls * 1.3f;
                dl->AddRectFilled(ImVec2(p.x - w2 * 0.5f, by2 - ls * 0.55f), ImVec2(p.x + w2 * 0.5f, by2 + ls * 0.55f), playing ? IM_COL32(60, 10, 16, 230) : IM_COL32(40, 32, 8, 230), ls * 0.55f);
                if (playing) dl->AddCircleFilled(ImVec2(p.x - w2 * 0.5f + ls * 0.55f, by2), ls * 0.2f, hs_alpha(IM_COL32(255, 60, 70, 255), 0.5f + 0.5f * hs_pulse(2)), 10);
                dl->AddText(F, ls * 0.85f, ImVec2(p.x - w2 * 0.5f + ls * 1.0f, by2 - ls * 0.45f), playing ? IM_COL32(255, 220, 225, 255) : IM_COL32(255, 226, 150, 255), l2);
            }
            continue;
        }
        /* empty seats: P1 / P2 over the stool, faint */
        for (int k = 0; k < 2; k++) {
            uint32_t who = st ? (k ? st->p2 : st->p1) : 0;
            if (who) continue;
            ImVec2 q = S(k ? (float)g_hm.st[n].s2x : (float)g_hm.st[n].s1x, (k ? (float)g_hm.st[n].s2y : (float)g_hm.st[n].s1y) - 14);
            const char *pt = k ? "P2" : "P1"; float ps = 3.6f * z;
            hs_text_outline(dl, F, ps, ImVec2(q.x - hs_w(F, ps, pt) * 0.5f, q.y - ps * 0.5f), k ? IM_COL32(110, 175, 255, 210) : IM_COL32(255, 110, 110, 210), IM_COL32(0, 0, 0, 160), pt);
        }
    }
    /* the players, the farthest first */
    for (int i = 1; i < nents; i++) { HmEnt e = ents[i]; int j = i - 1; while (j >= 0 && ents[j].y > e.y) { ents[j + 1] = ents[j]; j--; } ents[j + 1] = e; }
    const int fr_idle = (int)(now * 6) % 6, fr_walk = (int)(now * 10) % 6;
    if (room == HM_TOWN) { ho_lots_draw(dl, f, o, z); tw_statues_draw(dl, f, o, z, H, ct, cw, ch); tw_ball_draw(dl, f, F, o, z, H, now); }      /* (2026-12-22) town_screen.inc */
    tw_pets_draw(dl, ents, nents, o, z, now, dt, room);     /* ... the pets, in every room, under their owners */
    float furn_y = -1.0f;                               /* (2026-12-22) a house's furniture, in order with the players: what stands behind each one first */
    for (int ei = 0; ei <= nents; ei++) {
        if (room >= HM_HOUSE) { const float upto = ei < nents ? ents[ei].y : 1e9f; ho_furn_draw(dl, o, z, 1, furn_y, upto); furn_y = upto; }
        if (ei == nents) break;
        const HmEnt &e = ents[ei];
        ImVec2 feet = S(e.x, e.y);
        if (!e.sit) dl->AddCircleFilled(ImVec2(feet.x, feet.y - z), 5 * z, IM_COL32(0, 0, 0, 60), 12);      /* (its shadow) */
        if (e.sit) hm_sprite(dl, ct, cw, ch, e.av, 1, 0, 0, ImVec2(feet.x, feet.y + 7 * z), z, 23, IM_COL32(255, 255, 255, 255), e.code);      /* (seated: the top 23 px, its bottom on the seat) */
        else if (e.emo) hm_emo_draw(dl, ct, cw, ch, e, feet, z, now);
        else hm_sprite(dl, ct, cw, ch, e.av, e.dir, e.walk, e.walk ? fr_walk : fr_idle, feet, z, 32, IM_COL32(255, 255, 255, 255), e.code);
    }
    if (room >= HM_TOWN) for (int ei = 0; ei < nents; ei++) if (!ents[ei].sit) cl_drink_draw(dl, ents[ei].ip, S(ents[ei].x + 6.5f, ents[ei].y - 9.0f), z);      /* (2026-12-21) the bar's drinks */
    for (int ei = 0; ei < nents; ei++) {                /* (2026-12-16) the emotes' bubbles, over everyone; a gift: over the nearest player too */
        const HmEnt &e = ents[ei];
        if (e.sit || !e.emo) continue;
        double t = now - e.emo_t;
        static const int bub[HM_EMOS] = {-1, 1, -1, -1, -1, 0, 2, 3};
        if (bub[e.emo] >= 0) hm_bubble(dl, bub[e.emo], S(e.x, e.y - (e.emo == HM_EMO_DANCE ? 3.0f * fabsf(sinf((float)t * 9.42f)) : 0)), z, t);
        if (e.emo == HM_EMO_GIFT && t > 1.4) {
            int to = -1; float bd = 56.0f;
            for (int k = 0; k < nents; k++) if (k != ei) { float d = sqrtf((ents[k].x - e.x) * (ents[k].x - e.x) + (ents[k].y - e.y) * (ents[k].y - e.y)); if (d < bd) { bd = d; to = k; } }
            if (to >= 0) hm_bubble(dl, 4, S(ents[to].x, ents[to].y + (ents[to].sit ? 7.0f : 0)), z, t - 1.4);
            else hm_bubble(dl, 4, S(e.x, e.y), z, t - 1.4);
        }
    }
    if (room == HM_COLI) cl_ring_draw(dl, f, F, o, z, H, ct, cw, ch);      /* (2026-12-15) the fighters in the ring, the board over it */
    if (hi) dl->AddImage((ImTextureID)(intptr_t)hi, o, ImVec2(o.x + mw, o.y + mh));
    if (room >= HM_HOUSE) ho_map_draw(dl, f, o, z, H);  /* (2026-12-22) the piece being placed */
    if (hm_xmas() && room == HM_TOWN) {                 /* (2026-12-16) Christmas: snow falling on Smash Town */
        for (int i = 0; i < 140; i++) {
            float sp = 10.0f + (float)(i % 7) * 3.0f, x0 = (float)((i * 7919) % 997) / 997.0f * (float)lw;
            float y = fmodf((float)((i * 4513) % 991) / 991.0f * (float)lh + (float)now * sp, (float)lh);
            float x = x0 + 6.0f * sinf((float)now * 0.9f + (float)i);
            float r = (i % 3 == 0 ? 1.1f : 0.7f) * z;
            dl->AddCircleFilled(S(x, y), r, IM_COL32(255, 255, 255, i % 3 == 0 ? 230 : 170), 6);
        }
    }
    if (room == 1 || room == 0) hm_stage_draw(dl, f, F, o, z, H, meX, meY, 0, room);      /* (the beams, EN VIVO, the VS and the score: over them) */
    /* the places' names */
    {   float ax = 0; int an = 0, ay = 0;               /* (2026-12-15) the arcade machines: one name under all of them */
        for (int i = 0; i < g_hm.npl; i++) if (!strncmp(g_hm.pl[i].name, "arcade", 6)) { ax += (float)g_hm.pl[i].x; ay = g_hm.pl[i].y; an++; }
        float s = 4.0f * z; if (s < H * 0.022f) s = H * 0.022f;
        for (int i = 0; i < g_hm.npl; i++) {
            const char *nm_ = g_hm.pl[i].name;
            if (!strncmp(nm_, "arcade", 6)) {             /* (a machine in use: a small tag over it) */
                const char *u = ac_cab_title(atoi(nm_ + 6));
                if (u) { ImVec2 q = S((float)g_hm.pl[i].x - 8, (float)g_hm.pl[i].y - 44); hs_pill(dl, f, s * 0.7f, q.x, q.y, u, IM_COL32(40, 10, 50, 220), IM_COL32(255, 120, 220, 255), 1); }
                continue;
            }
            if (room == 1 && !strcmp(nm_, "bracket")) hm_bracket_tv(dl, f, F, o, z, H, now, g_hm.pl[i].x, g_hm.pl[i].y);      /* (2026-12-16) */
            ImVec2 p = S((float)g_hm.pl[i].x, (float)g_hm.pl[i].y + 12);
            if (!strncmp(nm_, "lot", 3)) {               /* (2026-12-22) a house of the neighbourhood: its name under its door (a free lot has its own sign) */
                if (ho_lot_at(atoi(nm_ + 3)) >= 0) hs_pill(dl, f, s * 0.8f, p.x, p.y - 4 * z, hm_place_title(nm_), IM_COL32(20, 18, 40, 200), IM_COL32(245, 245, 250, 255), 1);
                continue;
            }
            hs_pill(dl, f, s, p.x, p.y, hm_place_title(nm_), IM_COL32(20, 18, 40, 200), IM_COL32(255, 220, 140, 255), 1);
            if (room == 0 && !strcmp(nm_, "youtube") && g_yt_on_now[0]) {      /* (2026-12-16) what the TV plays, and how many watch it */
                ImVec2 q = S((float)g_hm.pl[i].x, (float)g_hm.pl[i].y - 66);
                hs_pill(dl, f, s * 0.75f, q.x, q.y, g_yt_on_now, IM_COL32(60, 8, 12, 225), IM_COL32(255, 235, 235, 255), 1);
            }
        }
        if (an) { ImVec2 p = S(ax / an - 8, (float)ay + 12); hs_pill(dl, f, s, p.x, p.y, "ARCADE", IM_COL32(20, 18, 40, 200), IM_COL32(255, 220, 140, 255), 1); }
    }
    /* (2026-12-15, owner: "el torneo tiene que estar promocionado en la sala ... como un asset tampoco tan invasivo pero que
       este ahi") THE NEXT TOURNAMENT'S POSTER: a small sign on its easel beside the Tournament Room's door, made from the
       lobby's tournament banner (the one with a tournament and a time: tools/net/tournament.py tourney_ad, while its
       sign-ups are open): its name, its day and hour in this PC's own time, and how long until then, or that the player is
       in. Its frame glows softly; a click opens the Tournament screen on it. Nothing when no tournament is scheduled. */
    /* (2026-12-22, owner: "Se busca (recompensas)"; then "que sea del campeon de el ultimo torneo o el #1 de el ranking
       ambos ... retarlo a una batalla en el palenque") THE WANTED POSTER beside Smash Town's board (town_screen.inc
       tw_poster_draw): the #1 and the champion (taken at the Palenque) and, under them, the room's longest ranked win
       streaks (taken in ranked). Nothing when nobody is wanted. */
    if (room == HM_TOWN) {
        int brd = -1, wpl = -1;
        for (int i = 0; i < g_hm.npl; i++) { if (!strcmp(g_hm.pl[i].name, "board")) brd = i; if (!strcmp(g_hm.pl[i].name, "wanted")) wpl = i; }
        if (wpl >= 0) tw_poster_draw(dl, f, F, h, S((float)g_hm.pl[wpl].x - 1, (float)g_hm.pl[wpl].y - 11), H);
        else if (brd >= 0) tw_poster_draw(dl, f, F, h, S((float)g_hm.pl[brd].x + 58, (float)g_hm.pl[brd].y - 6), H);
    }
    if (room == 0) {
        const NetTourney *tt = hm_tour();
        const NetAd *ad = NULL;
        for (int i = 0; i < tt->nads && i < NET_ADS; i++) if (tt->ads[i].tid && tt->ads[i].when) { ad = &tt->ads[i]; break; }
        static NetAd fake; static int fake_on = -1;      /* (test only) SSBU_HALL_POSTER_TEST=1: a tournament in 2 days when none */
        if (fake_on < 0) { const char *e = getenv("SSBU_HALL_POSTER_TEST"); fake_on = e && e[0] == '1'; fake.tid = 1; fake.when = (long long)time(NULL) + 2 * 86400 + 3 * 3600; snprintf(fake.title, sizeof fake.title, "Torneo: Weekly"); }
        if (!ad && fake_on) ad = &fake;
        int door = -1;
        for (int i = 0; i < g_hm.npl; i++) if (!strcmp(g_hm.pl[i].name, "tourney")) door = i;
        if (ad && door >= 0) {
            char big[96], brief[64], left[48], cut[120];
            ad_when(ad->when, big, sizeof big, brief, sizeof brief, left, sizeof left);
            for (char *c = brief; *c; c++) if (*c >= 'a' && *c <= 'z') *c = (char)(*c - 32);      /* ("JUE 17 DIC, 8 PM") */
            float ts = H * 0.017f, pw = H * 0.23f, ph = ts * 4.6f;
            ImVec2 foot = S((float)g_hm.pl[door].x - 118, (float)g_hm.pl[door].y + 2);      /* (left of the door, on the corridor) */
            ImVec2 a(foot.x - pw * 0.5f, foot.y - ph - ts * 0.9f), b(foot.x + pw * 0.5f, foot.y - ts * 0.9f);
            const ImU32 wood = IM_COL32(120, 78, 40, 255), gold_ = IM_COL32(255, 200, 70, 255);
            dl->AddLine(ImVec2(foot.x - pw * 0.28f, b.y - ts * 0.2f), ImVec2(foot.x - pw * 0.36f, foot.y), wood, ts * 0.22f);      /* the easel's legs */
            dl->AddLine(ImVec2(foot.x + pw * 0.28f, b.y - ts * 0.2f), ImVec2(foot.x + pw * 0.36f, foot.y), wood, ts * 0.22f);
            dl->AddRectFilled(ImVec2(a.x + ts * 0.25f, a.y + ts * 0.3f), ImVec2(b.x + ts * 0.25f, b.y + ts * 0.3f), IM_COL32(0, 0, 0, 90), ts * 0.3f);      /* (its shadow) */
            dl->AddRectFilledMultiColor(a, b, IM_COL32(120, 22, 34, 245), IM_COL32(120, 22, 34, 245), IM_COL32(44, 8, 16, 245), IM_COL32(44, 8, 16, 245));
            ImVec2 mp_ = ImGui::GetIO().MousePos;
            int over = mp_.x >= a.x && mp_.x <= b.x && mp_.y >= a.y && mp_.y <= b.y;
            float glow = 0.55f + 0.45f * (0.5f + 0.5f * sinf((float)now * 1.6f));      /* (slow: there, not blinking) */
            dl->AddRect(a, b, hs_alpha(gold_, over ? 1.0f : glow), ts * 0.3f, 0, ts * (over ? 0.22f : 0.15f));
            {   ImVec2 c(a.x + ts * 1.05f, a.y + ts * 1.15f); float r = ts * 0.62f; ImVec2 q[10];      /* a small star */
                for (int k = 0; k < 10; k++) { float an_ = -1.5707963f + k * 0.6283185f, rr = k % 2 ? r * 0.45f : r; q[k] = ImVec2(c.x + cosf(an_) * rr, c.y + sinf(an_) * rr); }
                for (int k = 0; k < 10; k += 2) dl->AddTriangleFilled(q[(k + 9) % 10], q[k], q[(k + 1) % 10], gold_);
                for (int k = 1; k < 10; k += 2) dl->AddTriangleFilled(c, q[k], q[(k + 2) % 10], gold_); }
            float tx = a.x + ts * 2.0f, tw = b.x - tx - ts * 0.5f;
            hs_fit(cut, sizeof cut, F, ts * 1.05f, tw, ad->title);
            hs_text_outline(dl, F, ts * 1.05f, ImVec2(tx, a.y + ts * 0.55f), IM_COL32(255, 255, 255, 255), IM_COL32(60, 0, 10, 255), cut);
            hs_fit(cut, sizeof cut, f, ts, b.x - a.x - ts, brief);
            dl->AddText(f, ts, ImVec2((a.x + b.x - hs_w(f, ts, cut)) * 0.5f, a.y + ts * 1.95f), gold_, cut);
            const char *l3 = ad->signed_up ? "YA ESTAS INSCRITO" : fmodf((float)now, 8.0f) < 4.0f ? left : "CLIC: INSCRIBETE";
            dl->AddText(f, ts * 0.85f, ImVec2((a.x + b.x - hs_w(f, ts * 0.85f, l3)) * 0.5f, a.y + ts * 3.25f), ad->signed_up ? IM_COL32(110, 235, 130, 255) : IM_COL32(230, 225, 240, 255), l3);
            if (over && hm_clicked() && !g_lr_open && !g_tv_open && !g_jk_open) { printf("menu: hall map: the tournament poster clicked (tournament %d)\n", ad->tid); fflush(stdout); g_tt_from_map = 1; menu_tourney_open_now(); }
        }
        /* (2026-12-16) THE SIGN-UP DESK'S SIGN (the place "signup", below the arcades): always there, so the desk says what it
           is for: the announced tournament, its day and hour, how many are in, and whether this player is; with none
           announced, that there is none. A click opens what A at the desk opens. */
        int desk = -1;
        for (int i = 0; i < g_hm.npl; i++) if (!strcmp(g_hm.pl[i].name, "signup")) desk = i;
        if (desk >= 0) {
            char big[96], brief[64] = "", left[48], cut[120], l2[120];
            int players = -1;
            if (ad) {
                ad_when(ad->when, big, sizeof big, brief, sizeof brief, left, sizeof left);
                for (char *c = brief; *c; c++) if (*c >= 'a' && *c <= 'z') *c = (char)(*c - 32);
                for (int i = 0; i < tt->n; i++) if (tt->list[i].id == ad->tid) players = tt->list[i].players;
            }
            float ts = H * 0.015f, pw = H * 0.25f, ph = ts * 4.5f;
            ImVec2 foot = S((float)g_hm.pl[desk].x, (float)g_hm.pl[desk].y - 56);      /* (over the desk's screen, under the arcades' standing places) */
            ImVec2 a(foot.x - pw * 0.5f, foot.y - ph), b(foot.x + pw * 0.5f, foot.y);
            const ImU32 gold_ = IM_COL32(255, 200, 70, 255), green = IM_COL32(110, 235, 130, 255);
            ImVec2 mp_ = ImGui::GetIO().MousePos;
            int over = mp_.x >= a.x && mp_.x <= b.x && mp_.y >= a.y && mp_.y <= b.y;
            dl->AddRectFilled(ImVec2(a.x + ts * 0.25f, a.y + ts * 0.3f), ImVec2(b.x + ts * 0.25f, b.y + ts * 0.3f), IM_COL32(0, 0, 0, 90), ts * 0.3f);
            dl->AddRectFilledMultiColor(a, b, IM_COL32(26, 22, 58, 240), IM_COL32(26, 22, 58, 240), IM_COL32(12, 10, 30, 240), IM_COL32(12, 10, 30, 240));
            dl->AddRect(a, b, hs_alpha(gold_, over ? 1.0f : ad ? 0.55f + 0.45f * (0.5f + 0.5f * sinf((float)now * 1.6f)) : 0.45f), ts * 0.3f, 0, ts * (over ? 0.22f : 0.15f));
            const char *hd = "INSCRIPCIONES AL TORNEO";
            hs_fit(cut, sizeof cut, F, ts * 0.95f, pw - ts, hd);
            hs_text_outline(dl, F, ts * 0.95f, ImVec2((a.x + b.x - hs_w(F, ts * 0.95f, cut)) * 0.5f, a.y + ts * 0.4f), gold_, IM_COL32(40, 20, 0, 255), cut);
            if (ad) {
                hs_fit(cut, sizeof cut, f, ts, pw - ts, ad->title);
                dl->AddText(f, ts, ImVec2((a.x + b.x - hs_w(f, ts, cut)) * 0.5f, a.y + ts * 1.6f), IM_COL32(255, 255, 255, 255), cut);
                if (players >= 0) snprintf(l2, sizeof l2, "%s  -  %d inscritos", brief, players); else snprintf(l2, sizeof l2, "%s", brief);
                hs_fit(cut, sizeof cut, f, ts * 0.85f, pw - ts, l2);
                dl->AddText(f, ts * 0.85f, ImVec2((a.x + b.x - hs_w(f, ts * 0.85f, cut)) * 0.5f, a.y + ts * 2.65f), IM_COL32(200, 205, 230, 255), cut);
                const char *l3 = ad->signed_up ? "YA ESTAS INSCRITO" : "A: INSCRIBETE";
                dl->AddText(f, ts * 0.85f, ImVec2((a.x + b.x - hs_w(f, ts * 0.85f, l3)) * 0.5f, a.y + ts * 3.55f), green, l3);
            } else {
                const char *n1 = "No hay torneo anunciado", *n2 = "A: ver los torneos";
                dl->AddText(f, ts * 0.9f, ImVec2((a.x + b.x - hs_w(f, ts * 0.9f, n1)) * 0.5f, a.y + ts * 1.9f), IM_COL32(200, 205, 230, 255), n1);
                dl->AddText(f, ts * 0.8f, ImVec2((a.x + b.x - hs_w(f, ts * 0.8f, n2)) * 0.5f, a.y + ts * 3.2f), IM_COL32(150, 155, 185, 255), n2);
            }
            if (over && hm_clicked() && !g_lr_open && !g_tv_open && !g_jk_open) { printf("menu: hall map: the sign-up desk's sign clicked%c", 10); fflush(stdout); g_tt_tv = 0; g_tt_from_map = 1; menu_tourney_open_now(); }
        }
    }
    {   static int shot = -2; static double t0;          /* (test only) SSBU_HALL_SHOT=<s>: a picture of the map <s> s after it is drawn */
        if (shot == -2) { const char *e = getenv("SSBU_HALL_SHOT"); shot = e && e[0] ? atoi(e) : -1; t0 = now; }
        if (shot >= 0 && now - t0 >= shot) { test_shot("hall"); shot = -1; }
    }
    /* the chat's newest lines as bubbles over their writers (6 s) */
    {   static NetChatLine cl[NET_CHAT_KEEP];
        int n = net_hall_chat_get(cl, NET_CHAT_KEEP);
        static int primed; static double last_draw;
        if (!primed || now - last_draw > 1.0) { primed = 1; g_hm_chat_from = 0; for (int i = 0; i < n; i++) if (cl[i].seq > g_hm_chat_from) g_hm_chat_from = cl[i].seq; }      /* (the map just opened: old lines are no bubbles) */
        last_draw = now;
        for (int i = 0; i < n; i++) {
            if (cl[i].kind != 0 || !cl[i].seq || cl[i].seq <= g_hm_chat_from) continue;
            g_hm_chat_from = cl[i].seq;
            for (int k = 0; k < 12; k++) if (g_hm_bub[k].seq && !strcmp(g_hm_bub[k].name, cl[i].name)) g_hm_bub[k].seq = 0, g_hm_bub[k].t = 0;      /* (its newer line takes the place of the one before) */
            int slot = 0; for (int k = 1; k < 12; k++) if (g_hm_bub[k].t < g_hm_bub[slot].t) slot = k;
            g_hm_bub[slot].seq = cl[i].seq; g_hm_bub[slot].t = now;
            snprintf(g_hm_bub[slot].name, sizeof g_hm_bub[slot].name, "%s", cl[i].name);
            snprintf(g_hm_bub[slot].text, sizeof g_hm_bub[slot].text, "%s", cl[i].text);
        }
    }
    /* (2026-12-17, owner: "sus nombres no tienen que traslapar") players side by side (a station's two fighters, its
     * watchers on the sofas): a name that would cover one already placed goes one row up, and the pills (FIGHTING,
     * WATCHING, READY) go over the highest name under them, one pill for the neighbours that would show the same one */
    struct HmTag { float x0, x1, top, top0; int ok; };
    static HmTag tg[NET_HALL_MEMBERS];
    struct HmPill { float x0, x1, y; const char *t; };
    if (!g_hall_bg) vc_range(dl, f, S(meX, meY), z);    /* (2026-12-21) the microphone just turned on: the circle of who hears */
    static HmPill pills[NET_HALL_MEMBERS * 2]; int npills = 0;
    float tag_ns = 2.9f * z; if (tag_ns < H * 0.019f) tag_ns = H * 0.019f;
    for (int ei = 0; ei < nents && ei < NET_HALL_MEMBERS; ei++) {
        const HmEnt &e = ents[ei];
        const NetHallMember *m = hm_member(&h, e.ip);
        tg[ei].ok = 0;
        if (!m) continue;
        const float ns = tag_ns; ImVec2 feet = S(e.x, e.y);
        char nm[48]; hs_fit(nm, sizeof nm, f, ns, 60 * z, m->name);
        const char *fid = m->ip == h.me ? net_hall_pick() : hs_fighter_of_crc(e.chara);
        int sw_ = 0, sh_ = 0; const int stex = fid && fid[0] ? hall_art(ART_STOCK, fid, &sw_, &sh_) : 0;
        const float wide = hs_w(f, ns, nm) + (m->rank > NET_RANK_NONE ? ns * 1.25f : 0) + (stex ? ns * 1.6f : 0);
        float top = feet.y - (e.sit ? 25 : 33) * z;
        tg[ei].x0 = feet.x - wide * 0.5f - ns * 0.4f; tg[ei].x1 = feet.x + wide * 0.5f + ns * 0.4f; tg[ei].top0 = top;
        for (int tries = 0; tries < 5; tries++) {
            int hit = 0;
            for (int j = 0; j < ei && !hit; j++) hit = tg[j].ok && tg[j].x0 < tg[ei].x1 && tg[ei].x0 < tg[j].x1 && fabsf(tg[j].top - top) < ns * 1.25f;
            if (!hit) break;
            top -= ns * 1.3f;
        }
        tg[ei].top = top; tg[ei].ok = 1;
    }
    /* the pill's height over the tag ei (half width hw): over every name it would cover; 0: a neighbour shows the same one */
    auto pill_at = [&](int ei, float cx, float hw, const char *t, float rs, float *ry) -> int {
        float ptop = tg[ei].top;
        for (int j = 0; j < nents && j < NET_HALL_MEMBERS; j++)
            if (tg[j].ok && tg[j].x0 < cx + hw && cx - hw < tg[j].x1 && fabsf(tg[j].top0 - tg[ei].top0) < tag_ns * 4.0f && tg[j].top < ptop) ptop = tg[j].top;
        *ry = ptop - tag_ns * 1.75f - rs * 0.65f;
        for (int k = 0; k < npills; k++) if (!strcmp(pills[k].t, t) && pills[k].x0 < cx + hw && cx - hw < pills[k].x1 && fabsf(pills[k].y - *ry) < rs * 1.4f) return 0;
        if (npills < (int)(sizeof pills / sizeof pills[0])) { pills[npills].x0 = cx - hw; pills[npills].x1 = cx + hw; pills[npills].y = *ry; pills[npills].t = t; npills++; }
        return 1;
    };
    /* over each player: the medal and the name; a gold arrow over this player; a bubble when it just wrote */
    for (int ei = 0; ei < nents; ei++) {
        const HmEnt &e = ents[ei];
        const NetHallMember *m = hm_member(&h, e.ip);
        if (!m) continue;
        ImVec2 feet = S(e.x, e.y);
        float top = ei < NET_HALL_MEMBERS && tg[ei].ok ? tg[ei].top : feet.y - (e.sit ? 25 : 33) * z, ns = tag_ns;
        char nm[48]; hs_fit(nm, sizeof nm, f, ns, 60 * z, m->name);
        /* (2026-12-15, owner: "nobody knows which fighter someone uses: the small stock icon beside the name") */
        const char *fid = m->ip == h.me ? net_hall_pick() : hs_fighter_of_crc(e.chara);
        int sw_ = 0, sh_ = 0, stex = fid && fid[0] ? hall_art(ART_STOCK, fid, &sw_, &sh_) : 0;
        float is = stex ? ns * 1.35f : 0, ig = stex ? ns * 0.25f : 0;
        float nw = hs_w(f, ns, nm), es = m->rank > NET_RANK_NONE ? ns * 1.25f : 0;
        float x0 = feet.x - (nw + es + is + ig) * 0.5f;
        dl->AddRectFilled(ImVec2(x0 - ns * 0.3f, top - ns * 1.1f), ImVec2(x0 + nw + es + is + ig + ns * 0.3f, top + ns * 0.1f), m->wanted ? IM_COL32(110, 10, 16, 200) : IM_COL32(0, 0, 0, 120), ns * 0.4f);
        tw_flame_draw(dl, f, m->ip, x0 - ns * 0.3f, top - ns * 0.5f, ns);      /* (2026-12-22) its streak at the fountain: a flame at the tag's left */
        if (m->wanted) {                                /* (2026-12-22) SE BUSCA: a red tag, and the word on it */
            dl->AddRect(ImVec2(x0 - ns * 0.3f, top - ns * 1.1f), ImVec2(x0 + nw + es + is + ig + ns * 0.3f, top + ns * 0.1f), IM_COL32(255, 70, 60, 255), ns * 0.4f, 0, ns * 0.12f);
            char wt_[40]; snprintf(wt_, sizeof wt_, cl_es() ? "SE BUSCA  x%d" : "WANTED  x%d", m->wanted);
            const float ws_ = ns * 0.62f, ww_ = hs_w(f, ws_, wt_);
            dl->AddRectFilled(ImVec2(feet.x - ww_ * 0.5f - ws_ * 0.4f, top + ns * 0.12f), ImVec2(feet.x + ww_ * 0.5f + ws_ * 0.4f, top + ns * 0.12f + ws_ * 1.25f), IM_COL32(200, 30, 30, 240), ws_ * 0.4f);
            dl->AddText(f, ws_, ImVec2(feet.x - ww_ * 0.5f, top + ns * 0.12f + ws_ * 0.1f), IM_COL32(255, 255, 255, 255), wt_);
        }
        if (stex) dl->AddImage((ImTextureID)(intptr_t)stex, ImVec2(x0, top - ns * 0.5f - is * 0.5f), ImVec2(x0 + is, top - ns * 0.5f + is * 0.5f));
        x0 += is + ig;
        if (es > 0) draw_emblem(dl, ImVec2(x0 + es * 0.45f, top - ns * 0.5f), es, m->rank);
        dl->AddText(f, ns, ImVec2(x0 + es, top - ns * 1.05f), m->ip == h.me ? gold : white, nm);
        vc_speaking(dl, m->ip, m->ip == h.me, ImVec2(x0 + es + nw + ns * 0.95f, top - ns * 0.5f), ns * 0.38f);      /* (2026-12-16) its voice is heard now */
        if (room == 0 && !e.rdy) {                      /* (2026-12-15, owner) FIGHTING over the two of a match being played, WATCHING over its spectators */
            const NetHallStation *ps = m->station >= 1 ? hall_slot(&h, m->station) : NULL;
            int fighting = 0, watching = 0;
            for (int s_ = 0; s_ < h.nstations; s_++) {
                const NetHallStation *st = &h.stations[s_];
                if (!st->playing) continue;
                if (st->p1 == m->ip || st->p2 == m->ip) fighting = 1;
                else for (int k = 0; k < st->nq && k < 6; k++) if (st->q[k] == m->ip) watching = 1;
            }
            if (!fighting && !watching && ps && ps->playing && m->state == NET_HP_QUEUED) watching = 1;      /* (past the 6 the line lists) */
            const int tv_ = !fighting && !watching && yt_seat_ip(m->ip);      /* (2026-12-16) seated at the YouTube TV */
            if (fighting || watching || tv_) {
                const char *tt_ = fighting ? "FIGHTING" : tv_ ? "WATCHING TV" : "WATCHING"; float rs = ns * 0.95f, rw = hs_w(F, rs, tt_) + rs, ry = top - ns * 1.75f - rs * 0.65f;
                ImU32 bg = fighting ? IM_COL32(210, 40, 55, 240) : IM_COL32(40, 110, 210, 235);
                const int show_ = ei >= NET_HALL_MEMBERS || pill_at(ei, feet.x, rw * 0.5f, tt_, rs, &ry);
                if (fighting) ry -= z * hs_pulse(3);
                if (show_) dl->AddRectFilled(ImVec2(feet.x - rw * 0.5f, ry - rs * 0.65f), ImVec2(feet.x + rw * 0.5f, ry + rs * 0.65f), bg, rs * 0.65f);
                if (show_) dl->AddText(F, rs, ImVec2(feet.x - hs_w(F, rs, tt_) * 0.5f, ry - rs * 0.55f), IM_COL32(255, 255, 255, 255), tt_);
            }
        }
        if (e.rdy) {                                    /* (2026-12-15, owner: "seated people must show Ready when they press start") */
            const char *rt = "READY"; float rs = ns * 1.1f, rw = hs_w(F, rs, rt) + rs, ry = top - ns * 1.75f - rs * 0.65f;
            if (ei < NET_HALL_MEMBERS) { float py_ = ry; if (hs_w(F, rs, rt) > 0 && tg[ei].ok) { for (int j = 0; j < nents && j < NET_HALL_MEMBERS; j++) if (tg[j].ok && tg[j].x0 < feet.x + rw * 0.5f && feet.x - rw * 0.5f < tg[j].x1 && fabsf(tg[j].top0 - tg[ei].top0) < tag_ns * 4.0f && tg[j].top - ns * 1.75f - rs * 0.65f < py_) py_ = tg[j].top - ns * 1.75f - rs * 0.65f; } ry = py_; }      /* (over the names beside it) */
            ry -= z * hs_pulse(3);
            dl->AddRectFilled(ImVec2(feet.x - rw * 0.5f, ry - rs * 0.65f), ImVec2(feet.x + rw * 0.5f, ry + rs * 0.65f), IM_COL32(40, 200, 90, 245), rs * 0.65f);
            dl->AddRect(ImVec2(feet.x - rw * 0.5f, ry - rs * 0.65f), ImVec2(feet.x + rw * 0.5f, ry + rs * 0.65f), IM_COL32(220, 255, 230, 255), rs * 0.65f, 0, 1.5f);
            dl->AddText(F, rs, ImVec2(feet.x - hs_w(F, rs, rt) * 0.5f, ry - rs * 0.55f), white, rt);
        }
        if (m->ip == h.me && !e.sit) {
            float a = top - ns * 1.6f - 2 * z * hs_pulse(4);
            dl->AddTriangleFilled(ImVec2(feet.x - 3 * z, a - 3 * z), ImVec2(feet.x + 3 * z, a - 3 * z), ImVec2(feet.x, a), gold);
        }
        for (int k = 0; k < 12; k++) {
            if (!g_hm_bub[k].seq || strcmp(g_hm_bub[k].name, m->name)) continue;
            const double keep = 6.0 + 0.05 * (double)strlen(g_hm_bub[k].text), age = now - g_hm_bub[k].t;      /* (a long line stays longer: up to ~19 s) */
            if (age > keep) continue;
            float bs = ns * 1.05f, al = (float)(age > keep - 0.5 ? (keep - age) / 0.5 : 1.0);
            static char bl[HM_BUB_LINES][260]; float tw = 0;      /* (2026-12-15) the whole line, in as many rows as it needs: never cut */
            float maxw = 150 * z, scr = ImGui::GetIO().DisplaySize.x; if (maxw < scr * 0.16f) maxw = scr * 0.16f;
            int nl = hm_bub_wrap(f, bs, maxw, g_hm_bub[k].text, bl, &tw);
            if (nl <= 0) continue;
            float lh = bs * 1.12f, bw = tw + bs, bh = lh * nl + bs * 0.35f, by = top - ns * 2.0f - bh;
            float bxm = feet.x; if (bxm - bw * 0.5f < 4) bxm = 4 + bw * 0.5f; if (bxm + bw * 0.5f > scr - 4) bxm = scr - 4 - bw * 0.5f;      /* (kept on the screen) */
            if (by < 4) by = 4;
            ImVec2 b0(bxm - bw * 0.5f, by), b1(bxm + bw * 0.5f, by + bh);
            dl->AddRectFilled(b0, b1, hs_alpha(IM_COL32(250, 250, 255, 240), al), bs * 0.5f);
            dl->AddTriangleFilled(ImVec2(feet.x - bs * 0.4f, b1.y), ImVec2(feet.x + bs * 0.4f, b1.y), ImVec2(feet.x, b1.y + bs * 0.5f), hs_alpha(IM_COL32(250, 250, 255, 240), al));
            for (int li = 0; li < nl; li++) dl->AddText(f, bs, ImVec2(bxm - hs_w(f, bs, bl[li]) * 0.5f, b0.y + bs * 0.18f + lh * li), hs_alpha(IM_COL32(20, 20, 40, 255), al), bl[li]);
        }
    }
    /* (2026-12-14) this player's set is ready and it is in the Ranked Room: YOUR SET over the Tournament Room's door */
    if (room == 0 && hm_tflow()) for (int i = 0; i < g_hm.ndr; i++) if (g_hm.dr[i].to == 1) {
        ImVec2 p = S((g_hm.dr[i].x0 + g_hm.dr[i].x1) * 0.5f - 22, (float)g_hm.dr[i].y0 - 10);
        const char *ys = "YOUR SET: THIS WAY"; float ss = 3.4f * z, yw = hs_w(F, ss, ys) + ss, bob = 2 * z * hs_pulse(3);
        dl->AddRectFilled(ImVec2(p.x - yw, p.y - ss * 0.65f - bob), ImVec2(p.x, p.y + ss * 0.65f - bob), IM_COL32(255, 196, 60, 245), ss * 0.65f);
        dl->AddText(F, ss, ImVec2(p.x - yw + ss * 0.5f, p.y - ss * 0.55f - bob), IM_COL32(40, 20, 0, 255), ys);
        dl->AddTriangleFilled(ImVec2(p.x, p.y - ss * 0.5f - bob), ImVec2(p.x, p.y + ss * 0.5f - bob), ImVec2(p.x + ss * 0.6f, p.y - bob), IM_COL32(255, 196, 60, 245));
    }
    if (g_hm_emo_wheel) {                               /* (2026-12-16) the emotes' wheel: a row of 7 over the bottom of the map */
        float s = H * 0.024f, cwid = s * 5.6f, tot = cwid * (HM_EMOS - 1), x0 = (v0.x + v1.x - tot) * 0.5f, y0 = v1.y - H * 0.16f;
        dl->AddRectFilled(ImVec2(x0 - s, y0 - s * 2.2f), ImVec2(x0 + tot + s, y0 + s * 3.4f), IM_COL32(12, 10, 28, 230), s);
        dl->AddRect(ImVec2(x0 - s, y0 - s * 2.2f), ImVec2(x0 + tot + s, y0 + s * 3.4f), IM_COL32(255, 191, 64, 220), s, 0, H * 0.002f);
        const char *tt = g_hm_emo_wheel == 2 ? "EMOTES: left / right, let go of X" : "EMOTES: left / right, A (or the keys 1-7)  -  B: close";
        dl->AddText(f, s * 0.8f, ImVec2((v0.x + v1.x - hs_w(f, s * 0.8f, tt)) * 0.5f, y0 - s * 1.8f), IM_COL32(255, 220, 140, 255), tt);
        for (int k = 1; k < HM_EMOS; k++) {
            int on = k == g_hm_emo_sel; ImVec2 a(x0 + cwid * (k - 1) + s * 0.2f, y0), b2(x0 + cwid * k - s * 0.2f, y0 + s * 2.6f);
            dl->AddRectFilled(a, b2, on ? IM_COL32(120, 70, 215, 255) : IM_COL32(40, 44, 90, 235), s * 0.5f);
            if (on) dl->AddRect(a, b2, IM_COL32(255, 255, 255, 255), s * 0.5f, 0, H * 0.003f);
            char lb[24]; snprintf(lb, sizeof lb, "%d %s", k, k_hm_emo_name[k]);
            dl->AddText(f, s * 0.85f, ImVec2((a.x + b2.x - hs_w(f, s * 0.85f, lb)) * 0.5f, (a.y + b2.y) * 0.5f - s * 0.45f), on ? IM_COL32(255, 255, 255, 255) : IM_COL32(200, 205, 230, 255), lb);
        }
    }
    {   float fa = hm_fade(); if (fa > 0) dl->AddRectFilled(v0, v1, IM_COL32(8, 6, 18, (int)(255 * fa))); }
    dl->PopClipRect();
    /* (2026-12-14, owner: "the map needs a full screen button") its button, top right: a click, ZL or the keyboard's F */
    {   const char *ft = g_hm_full ? "EXIT FULL SCREEN  (ZL)" : "FULL SCREEN  (ZL)"; float fs = H * 0.02f, fw = hs_w(f, fs, ft) + fs * 1.4f;
        ImVec2 b0(v1.x - fw - fs * 0.6f, v0.y + fs * 0.5f), b1(v1.x - fs * 0.6f, v0.y + fs * 2.1f);
        ImVec2 mp = ImGui::GetIO().MousePos; int over = mp.x >= b0.x && mp.x <= b1.x && mp.y >= b0.y && mp.y <= b1.y;
        dl->AddRectFilled(b0, b1, over ? IM_COL32(120, 70, 215, 240) : IM_COL32(15, 12, 30, 215), fs * 0.8f);
        dl->AddRect(b0, b1, IM_COL32(190, 180, 255, 200), fs * 0.8f, 0, H * 0.002f);
        dl->AddText(f, fs, ImVec2(b0.x + fs * 0.7f, (b0.y + b1.y) * 0.5f - fs * 0.5f), IM_COL32(235, 238, 248, 255), ft);
        if (over && !g_lr_open && hm_clicked()) { g_hm_full = !g_hm_full; printf("menu: hall map: full screen %s (click)\n", g_hm_full ? "on" : "off"); fflush(stdout); }
    }
    /* (2026-12-15) the zoom, under it: - and + (clicked, or the stick clicks / the wheel / the keyboard's - +), its level as dots */
    {   float zs = H * 0.019f, y0 = v0.y + H * 0.02f * 2.6f, bw = zs * 1.9f;
        const char *lab = "ZOOM"; float lw_ = hs_w(f, zs, lab), dots = 7 * zs * 0.55f;
        float x1 = v1.x - H * 0.012f, x0 = x1 - (lw_ + bw * 2 + dots + zs * 2.4f);
        ImVec2 p0(x0, y0), p1(x1, y0 + zs * 1.7f);
        dl->AddRectFilled(p0, p1, IM_COL32(15, 12, 30, 215), zs * 0.8f);
        dl->AddText(f, zs, ImVec2(x0 + zs * 0.6f, y0 + zs * 0.35f), IM_COL32(200, 200, 230, 255), lab);
        ImVec2 mp = ImGui::GetIO().MousePos;
        float bx = x0 + zs * 0.6f + lw_ + zs * 0.5f;
        for (int k = 0; k < 2; k++) {                   /* (-, then the dots, then +) */
            ImVec2 b0(bx, y0 + zs * 0.15f), b1(bx + bw, y0 + zs * 1.55f);
            int over = mp.x >= b0.x && mp.x <= b1.x && mp.y >= b0.y && mp.y <= b1.y;
            dl->AddRectFilled(b0, b1, over ? IM_COL32(120, 70, 215, 240) : IM_COL32(40, 34, 70, 240), zs * 0.4f);
            const char *t = k ? "+" : "-";
            dl->AddText(f, zs * 1.1f, ImVec2((b0.x + b1.x - hs_w(f, zs * 1.1f, t)) * 0.5f, y0 + zs * 0.25f), IM_COL32(255, 255, 255, 255), t);
            if (over && !g_lr_open && !g_tv_open && hm_clicked()) hm_zoom_step(k ? 1 : -1, "a click");
            bx = b1.x + zs * 0.4f;
            if (!k) {
                for (int i = 0; i < 7; i++) dl->AddCircleFilled(ImVec2(bx + zs * 0.25f + i * zs * 0.55f, y0 + zs * 0.85f), zs * (i == g_hm_zoom ? 0.24f : 0.14f), i == g_hm_zoom ? gold : IM_COL32(150, 150, 190, 200), 10);
                bx += dots + zs * 0.3f;
            }
        }
        if (ImGui::GetTime() - g_hm_zoom_t < 2.5) {      /* (just changed: how, under it) */
            const char *h_ = g_hm_zoom == 0 ? "The whole room.  Zoom: R stick click in, L stick click out (or the wheel, + -)" : "Zoom: R stick click in, L stick click out (or the wheel, + -)";
            float hs_ = zs * 0.85f; ImVec2 q(x1 - hs_w(f, hs_, h_) - zs * 0.6f, p1.y + zs * 0.3f);
            dl->AddRectFilled(ImVec2(q.x - zs * 0.4f, q.y - zs * 0.15f), ImVec2(x1, q.y + hs_ * 1.25f), IM_COL32(10, 8, 20, 200), zs * 0.4f);
            dl->AddText(f, hs_, q, IM_COL32(220, 220, 240, 255), h_);
        }
    }
    /* the frame, the room's name, and what A does now (or how to walk) */
    static const ImU32 k_frame[HM_ROOMS] = {IM_COL32(110, 96, 200, 255), IM_COL32(230, 90, 170, 255), IM_COL32(90, 190, 120, 255), IM_COL32(240, 170, 50, 255), IM_COL32(200, 150, 100, 255), IM_COL32(150, 180, 220, 255)};
    static const ImU32 k_name[HM_ROOMS] = {IM_COL32(190, 180, 255, 255), IM_COL32(255, 140, 200, 255), IM_COL32(170, 240, 190, 255), IM_COL32(255, 210, 110, 255), IM_COL32(255, 220, 170, 255), IM_COL32(200, 225, 255, 255)};
    dl->AddRect(v0, v1, k_frame[room], H * 0.01f, 0, H * 0.003f);
    {   const char *rn = k_hm_title[room]; float rs = H * 0.022f;
        hs_pill(dl, f, rs, v0.x + hs_w(f, rs, rn) * 0.5f + rs * 1.2f, v0.y + rs * 1.3f, rn, IM_COL32(15, 12, 30, 215), k_name[room], 1); }
    {   float bs = H * 0.024f, y = v1.y - H * 0.03f;
        char what[120];
        if (h.from) what[0] = 0;
        else if (g_hm_near.kind != HM_NONE) snprintf(what, sizeof what, "%s", g_hm_near.label);
        else if (g_hm_auto < 0) snprintf(what, sizeof what, "%s", "Walking to EL PALENQUE...  (a direction or B: walk yourself)");
        else if (g_hm_auto) snprintf(what, sizeof what, "Walking to your set's station %d...  (a direction or B: walk yourself)", g_hm_auto);
        else if (g_hm_tsit) snprintf(what, sizeof what, "%s", "A on the station: your set's screen. B: stand up");
        else if (h.state != NET_HP_FREE) snprintf(what, sizeof what, "%s", h.state == NET_HP_QUEUED ? "B: leave the line to walk again" : "B: stand up to walk again");
        else if (room == 1 && my_t && hm_tour()->onst_tid && hm_tour()->onst_station == my_t) snprintf(what, sizeof what, "%s", "Your set is ON THE STAGE: walk up to the stage's desk (gold) and sit down");
        else if (room == 1 && my_t) snprintf(what, sizeof what, "Your set: walk to station %d (gold) and sit down", my_t);
        else if (room != HM_COLI && cl_fight_on()) snprintf(what, sizeof what, "%s", "A FIGHT at EL PALENQUE: press Y to walk there");
        else if (room == HM_TOWN) snprintf(what, sizeof what, "%s", cl_es() ? "Smash Town: EL PALENQUE arriba, el barrio de las casas abajo; B: volver a la SMASH HOUSE" : "Smash Town: EL PALENQUE at the top, the team houses at the bottom; B: back into the SMASH HOUSE");
        else if (room == HM_HOUSE) snprintf(what, sizeof what, "%s", cl_es() ? "Casa de equipo: Y decorar  -  las puertas de arriba son los cuartos  -  B: salir al pueblo" : "Team house: Y furniture  -  the doors at the top are the members' rooms  -  B: out to the town");
        else if (room == HM_BROOM) snprintf(what, sizeof what, "%s", cl_es() ? "Cuarto: Y decorar (solo su dueño)  -  B: volver a la sala" : "Room: Y furniture (its owner only)  -  B: back to the house");
        else if (room == HM_COLI) snprintf(what, sizeof what, "%s", "El Palenque: the betting table sets up a fight, the pit shows it, the bar sells drinks (B: out)");
        else snprintf(what, sizeof what, "%s", room == 1 ? "Walk to a station, the BRACKET TV or the door (B: back)  -  hold X: emotes" : room ? "Walk to a station, the board or the door (B: back)  -  hold X: emotes" : "Walk to a stool, a bench, a player or a place  -  hold X (or E): emotes");
        if (what[0]) {
            int a_ = g_hm_near.kind != HM_NONE;
            float w = hs_w(f, bs, what) + (a_ ? bs * 3.2f : bs * 1.2f);
            ImVec2 p0((v0.x + v1.x - w) * 0.5f, y - bs * 0.95f), p1((v0.x + v1.x + w) * 0.5f, y + bs * 0.95f);
            dl->AddRectFilled(p0, p1, a_ ? IM_COL32(20, 16, 46, 235) : IM_COL32(10, 10, 20, 170), bs);
            if (a_) dl->AddRect(p0, p1, hs_alpha(gold, 0.6f + 0.4f * hs_pulse(4)), bs, 0, H * 0.003f);
            float bx = p0.x + bs * 0.6f;
            if (a_) hs_button(dl, f, bs, &bx, y, "A", what);
            else dl->AddText(f, bs, ImVec2(bx, y - bs * 0.5f), IM_COL32(220, 225, 240, 255), what);
        }
    }
    {   /* (2026-12-16, owner: "para salirse de ahi tenes que cerrarlo manualmente y tiene que estar claro como salirse") how
         * to leave, always on the map under the room's name: - (a GameCube's Z), or a click; the question comes first */
        char et[120];
        if (g_menu_kb) snprintf(et, sizeof et, cl_es() ? "%s   SALIR al menu principal" : "%s   EXIT to the main menu", hs_kb_label("-"));
        else snprintf(et, sizeof et, "%s", cl_es() ? "-   SALIR al menu principal   (GameCube: Z)" : "-   EXIT to the main menu   (GameCube: Z)");
        float es = H * 0.019f, ew = hs_w(f, es, et) + es * 1.6f;
        /* (2026-12-17, owner, with a picture: "que no tape las estaciones de el fondo") they were under the room's name,
         * over stations 1 and 2: now in the bottom corners, on the hint's line and drawn after it (EXIT left, the
         * microphone right) */
        ImVec2 e0(v0.x + es * 0.7f, v1.y - H * 0.03f - es * 0.875f), e1(e0.x + ew, e0.y + es * 1.75f);
        ImVec2 mp = ImGui::GetIO().MousePos; int over = mp.x >= e0.x && mp.x <= e1.x && mp.y >= e0.y && mp.y <= e1.y;
        dl->AddRectFilled(e0, e1, over ? IM_COL32(205, 50, 62, 245) : IM_COL32(64, 14, 24, 228), es * 0.8f);
        dl->AddRect(e0, e1, IM_COL32(255, 125, 125, 225), es * 0.8f, 0, H * 0.002f);
        dl->AddText(f, es, ImVec2(e0.x + es * 0.8f, (e0.y + e1.y) * 0.5f - es * 0.5f), IM_COL32(255, 236, 236, 255), et);
        if (over && hm_clicked() && !h.from && !g_lr_open && !g_tv_open && !g_jk_open && !g_cl_open && !g_tw_open) { g_hs_ask_leave = 1; printf("menu: hall map: the EXIT button clicked: the question%c", 10); fflush(stdout); }
        vc_pill(dl, f, -(v1.x - es * 0.7f), e0.y, H);   /* (2026-12-16) the voice chat's microphone: the bottom right corner */
    }
}
static void hm_draw_intro(ImDrawList *dl, ImFont *f, ImFont *F, float W, float H) {
    ImVec2 p0(W * 0.2f, H * 0.18f), p1(W * 0.8f, H * 0.84f);
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, 160));
    hs_slant(dl, p0, p1, H * 0.035f, IM_COL32(28, 30, 72, 252), IM_COL32(10, 10, 28, 252));
    hs_slant_edge(dl, p0, p1, H * 0.035f, IM_COL32(255, 191, 64, 255), H * 0.004f);
    hs_text_outline(dl, F, H * 0.05f, ImVec2(p0.x + W * 0.04f, p0.y + H * 0.03f), IM_COL32(245, 245, 250, 255), IM_COL32(110, 0, 10, 255), "THE RANKED ROOM'S MAP");
    static const char *const lines[] = {
        "Walk with the stick, the d-pad or the arrows.",
        "Next to a stool, press A: you sit at that station, as in the list.",
        "Next to a station's bench: A gets you in its line, or to watch.",
        "Next to a player: A challenges them (or a moneymatch).",
        "Shop, ranking, replays: walk there and press A.",
        "Tournaments: their own room (the door on the right). When your",
        "set is ready you get a station there: sit, and the bans open.",
        "The mirror: make your character.",
        "The door at the bottom: SMASH TOWN, and EL PALENQUE.",
        "ZL (keyboard: M) goes back to the list. Everything else is the same.",
    };
    float y = p0.y + H * 0.12f, s = H * 0.026f;
    for (size_t i = 0; i < sizeof lines / sizeof lines[0]; i++) { hs_text(dl, f, s, ImVec2(p0.x + W * 0.045f, y), IM_COL32(235, 238, 248, 255), lines[i]); y += s * 1.5f; }
    dl->AddText(f, H * 0.018f, ImVec2(p0.x + W * 0.045f, p1.y - H * 0.105f), IM_COL32(150, 160, 200, 230), "Pixel art: \"Modern Interiors\", \"Modern User Interface\" and \"Character Generator\" by LimeZu (limezu.itch.io)");
    float bx = p0.x + W * 0.045f; hs_button(dl, f, H * 0.026f, &bx, p1.y - H * 0.05f, "A", "Got it");
}
/* the mirror: a big turning preview on the left, the rows on the right (up / down a row, left / right its value) */
static void hm_draw_picker(ImDrawList *dl, ImFont *f, ImFont *F, float W, float H, int ctex, int cw, int ch) {
    hm_parts_tex();
    ImVec2 p0(W * 0.14f, H * 0.14f), p1(W * 0.86f, H * 0.88f);
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, 160));
    hs_slant(dl, p0, p1, H * 0.035f, IM_COL32(28, 30, 72, 252), IM_COL32(10, 10, 28, 252));
    hs_slant_edge(dl, p0, p1, H * 0.035f, IM_COL32(255, 255, 255, 150), H * 0.003f);
    hs_text_outline(dl, F, H * 0.045f, ImVec2(p0.x + W * 0.03f, p0.y + H * 0.025f), IM_COL32(245, 245, 250, 255), IM_COL32(110, 0, 10, 255), "MAKE YOUR CHARACTER");
    double now = ImGui::GetTime();
    /* the preview: it turns (down, left, up, right) and walks */
    ImVec2 c0(p0.x + W * 0.04f, p0.y + H * 0.11f), c1(p0.x + W * 0.27f, p1.y - H * 0.09f);
    dl->AddRectFilled(c0, c1, IM_COL32(40, 44, 90, 255), H * 0.015f);
    dl->AddRect(c0, c1, IM_COL32(255, 191, 64, 200), H * 0.015f, 0, H * 0.003f);
    float z = floorf((c1.y - c0.y) * 0.8f / 32.0f); if (z > (c1.x - c0.x) * 0.8f / 16.0f) z = floorf((c1.x - c0.x) * 0.8f / 16.0f); if (z < 1) z = 1;
    static const int turn[4] = {3, 2, 1, 0};
    int dir = turn[(int)(now / 1.6) % 4];
    hm_sprite(dl, ctex, cw, ch, g_hm_cz_av, dir, 1, (int)(now * 10) % 6, ImVec2((c0.x + c1.x) * 0.5f, c1.y - (c1.y - c0.y - 32 * z) * 0.5f), z, 32, IM_COL32(255, 255, 255, 255), hm_cz_code());
    /* the rows */
    static const char *const names[9] = {"Look", "Body", "Eyes", "Outfit", "Outfit colour", "Hair", "Hair colour", "Accessory", "Accessory colour"};
    int rows = hm_cz_rows();
    float rx = p0.x + W * 0.31f, ry = p0.y + H * 0.12f, rh = (p1.y - H * 0.1f - ry) / 9.0f, s = H * 0.026f;
    if (rh > s * 2.2f) rh = s * 2.2f;
    for (int r = 0; r < rows; r++) {
        char val[64];
        const char *nm = !g_hm_cz_own && r == 1 ? "Ready-made" : names[r];
        if (r == 0) snprintf(val, sizeof val, "%s", g_hp.n <= 0 ? "Ready-made" : g_hm_cz_own ? "My own (pieces)" : "Ready-made");
        else if (!g_hm_cz_own) snprintf(val, sizeof val, "%d / %d", g_hm_cz_av + 1, g_hmr[0].chars);
        else {
            int kind = r <= 2 ? r - 1 : r <= 4 ? HP_OUTFIT : r <= 6 ? HP_HAIR : HP_ACC, at = g_hm_cz_sel[kind], n = g_hp.nk[kind];
            if (at < 0) snprintf(val, sizeof val, "%s", r == 8 ? "-" : "None");
            else if (r <= 2) snprintf(val, sizeof val, "%d / %d", at + 1, n);
            else {
                int styles = 0, my = 0, a = at, z2 = at, st = g_hp.k[kind][at].style;
                for (int i = 0; i < n; i++) if (!i || g_hp.k[kind][i].style != g_hp.k[kind][i - 1].style) { styles++; if (g_hp.k[kind][i].style == st) my = styles; }
                while (a > 0 && g_hp.k[kind][a - 1].style == st) a--;
                while (z2 + 1 < n && g_hp.k[kind][z2 + 1].style == st) z2++;
                if (r == 3 || r == 5 || r == 7) snprintf(val, sizeof val, "%d / %d", my, styles);
                else snprintf(val, sizeof val, "%d / %d", at - a + 1, z2 - a + 1);
            }
        }
        int on = r == g_hm_cz_row;
        ImVec2 a0(rx, ry + rh * r), a1(p1.x - W * 0.04f, ry + rh * r + rh * 0.86f);
        dl->AddRectFilled(a0, a1, on ? IM_COL32(120, 70, 215, 255) : IM_COL32(40, 44, 90, 230), rh * 0.3f);
        if (on) dl->AddRect(a0, a1, IM_COL32(255, 255, 255, 255), rh * 0.3f, 0, H * 0.003f);
        float ty = (a0.y + a1.y) * 0.5f - s * 0.5f;
        dl->AddText(f, s, ImVec2(a0.x + s * 0.7f, ty), IM_COL32(235, 238, 248, 255), nm);
        char vv[80]; snprintf(vv, sizeof vv, on ? "<  %s  >" : "%s", val);
        dl->AddText(f, s, ImVec2(a1.x - hs_w(f, s, vv) - s * 0.7f, ty), on ? IM_COL32(255, 220, 140, 255) : IM_COL32(200, 205, 230, 255), vv);
    }
    float bx = p0.x + W * 0.04f, by = p1.y - H * 0.04f, bs = H * 0.024f;
    hs_button(dl, f, bs, &bx, by, "A", "Save"); hs_button(dl, f, bs, &bx, by, "B", "Back");
    dl->AddText(f, H * 0.018f, ImVec2(bx + bs, by - H * 0.009f), IM_COL32(150, 160, 200, 230), "Up / down: a row. Left / right: change it.");
}

/* (2026-12-16, owner: "un tele en donde se puedan ver las brackets que diga bracket") THE BRACKET TV: a screen on its stand over
 * the Tournament Room's bracket place: BRACKET at the top, then the tournament (its name and state) and its sets being played
 * now (LIVE, the score), or how many signed up; A in front of it opens the Tournament screen on the bracket (g_tt_tv) */
static void hm_bracket_tv(ImDrawList *dl, ImFont *f, ImFont *F, ImVec2 o, float z, float H, double now, int px, int py) {
    const NetTourney *t = hm_tour();
    float w = 92 * z, h = 56 * z, cx = o.x + (px - 6) * z, bot = o.y + (py - 4) * z;
    ImVec2 a(cx - w * 0.5f, bot - h), b(cx + w * 0.5f, bot);
    const ImU32 neon = IM_COL32(90, 220, 255, 255), gold_ = IM_COL32(255, 200, 70, 255), white = IM_COL32(240, 240, 250, 255), dim = IM_COL32(170, 180, 210, 255);
    dl->AddRectFilled(ImVec2(cx - 3 * z, bot), ImVec2(cx + 3 * z, bot + 5 * z), IM_COL32(40, 40, 52, 255));      /* (its stand) */
    dl->AddRectFilled(ImVec2(a.x + 2 * z, a.y + 3 * z), ImVec2(b.x + 2 * z, b.y + 3 * z), IM_COL32(0, 0, 0, 90), 2 * z);      /* (its shadow) */
    dl->AddRectFilled(ImVec2(a.x - 2.5f * z, a.y - 2.5f * z), ImVec2(b.x + 2.5f * z, b.y + 2.5f * z), IM_COL32(26, 26, 34, 255), 2.5f * z);      /* the frame */
    dl->AddRectFilledMultiColor(a, b, IM_COL32(10, 16, 44, 255), IM_COL32(10, 16, 44, 255), IM_COL32(4, 6, 20, 255), IM_COL32(4, 6, 20, 255));
    float glow = 0.6f + 0.4f * (0.5f + 0.5f * sinf((float)now * 1.4f));
    dl->AddRect(a, b, hs_alpha(neon, glow), 1.5f * z, 0, 0.8f * z);
    float ts = h * 0.2f; if (ts < H * 0.013f) ts = H * 0.013f;
    const char *bt = "BRACKET";
    hs_text_outline(dl, F, ts, ImVec2(cx - hs_w(F, ts, bt) * 0.5f, a.y + h * 0.05f), neon, IM_COL32(0, 30, 60, 255), bt);
    float ls = ts * 0.62f, y = a.y + h * 0.05f + ts * 1.15f, tw = w - ls; char line[120], cut[120];
    dl->AddLine(ImVec2(a.x + ls * 0.5f, y - ls * 0.15f), ImVec2(b.x - ls * 0.5f, y - ls * 0.15f), IM_COL32(90, 220, 255, 90), 0.6f * z);
    if (!t->known || (!t->focus && !t->n)) {
        hs_fit(cut, sizeof cut, f, ls, tw, "No tournament now");
        dl->AddText(f, ls, ImVec2(cx - hs_w(f, ls, cut) * 0.5f, y + ls * 0.4f), dim, cut);
        return;
    }
    const char *nm = t->focus ? t->name : t->list[0].name, *st = t->focus ? t->tstate : t->list[0].state;
    hs_fit(cut, sizeof cut, f, ls, tw, nm);
    dl->AddText(f, ls, ImVec2(cx - hs_w(f, ls, cut) * 0.5f, y), white, cut); y += ls * 1.15f;
    int lines = 0;
    if (t->focus && !strcmp(st, "running")) {
        for (int i = 0; i < t->nsets && lines < 2; i++) {
            const NetTourneySet *ss = &t->sets[i];
            if (!ss->live || ss->p[0] < 0 || ss->p[1] < 0 || ss->p[0] >= t->nent || ss->p[1] >= t->nent) continue;
            snprintf(line, sizeof line, "%s %d-%d %s", t->ent[ss->p[0]].name, ss->score[0], ss->score[1], t->ent[ss->p[1]].name);
            hs_fit(cut, sizeof cut, f, ls * 0.9f, tw - ls * 1.2f, line);
            float lx = cx - (hs_w(f, ls * 0.9f, cut) + ls * 1.2f) * 0.5f;
            dl->AddCircleFilled(ImVec2(lx + ls * 0.4f, y + ls * 0.45f), ls * 0.28f, hs_alpha(IM_COL32(255, 60, 70, 255), 0.5f + 0.5f * hs_pulse(2)), 10);
            dl->AddText(f, ls * 0.9f, ImVec2(lx + ls * 1.2f, y), white, cut); y += ls * 1.05f; lines++;
        }
        if (!lines) { const char *m = "In progress"; dl->AddText(f, ls * 0.9f, ImVec2(cx - hs_w(f, ls * 0.9f, m) * 0.5f, y), gold_, m); }
    } else {
        int n = t->focus ? t->nent : t->list[0].players;
        snprintf(line, sizeof line, "%s  -  %d players", !strcmp(st, "signup") ? "Sign-ups open" : !strcmp(st, "checkin") ? "Check-in open" : !strcmp(st, "done") ? "Finished" : !strcmp(st, "running") ? "In progress" : st, n);
        hs_fit(cut, sizeof cut, f, ls * 0.9f, tw, line);
        dl->AddText(f, ls * 0.9f, ImVec2(cx - hs_w(f, ls * 0.9f, cut) * 0.5f, y), !strcmp(st, "signup") || !strcmp(st, "checkin") ? IM_COL32(110, 235, 130, 255) : gold_, cut);
    }
}
