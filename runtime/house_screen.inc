/* house_screen.inc - (2026-12-22, owner: "hacemos tipo casas? asi como la Casa Legacy, Casa Twilight, Casa Guineos ... para
 * cada uno de los equipos y que ellos puedan decorar ... cada quien puede hacer la casa de su equipo y tener 2 o mas
 * integrantes"; "que hayan cuartos tambien para cada integrante y que el integrante pueda decorar su cuarto") THE TEAM
 * HOUSES of Smash Town, included by menu.cpp after coli_screen.inc. The lobby's part is tools/net/houses.py (HOUSE /
 * HOUSE_STATE, net_house_*); the rooms are hall_map.inc's rooms 4 (a house's common room) and 5 (a member's room), one
 * empty shell each for every team; the furniture is hall_furn.rgba + hall_furn.map (tools/hall_map/bake.py furniture,
 * tools/net/furn_catalog.py). Spanish when the game's language is Spanish, English otherwise.
 *
 *   - ho_frame (every frame of the room's screen): the lobby's state (asked again every 2 s while it matters), its
 *     messages as toasts, the tiles the room's furniture stands on;
 *   - the screen (the Palenque's flag g_cl_open, value 2). Its pages:
 *       the list     (A at LAS CASAS in the town) the invitations to this player (A: accept, X: no), its own house or
 *                    "found my house", every house; A: walk into it. Y: my house's members
 *       the name     a new house: its name typed (Enter), left / right its colour, A founds it
 *       my house     its members (the founder: X takes one out), the players in the room to invite (A), leave the house
 *       furniture    (Y inside a house, for whoever may decorate that room) every piece with its SotoCoins; A: place it
 *                    (buy it first when it is not free and none is left); "pick a piece up"
 *       placing / picking   the map itself: the piece under a tile cursor (the directions or the mouse), Y turns it, A
 *                    puts it down / takes it; B: back
 *   - ho_furn_draw / ho_map_draw / ho_solid: the room's furniture on the map (hall_map.inc calls them). */

enum { HO_LIST = 0, HO_NAME, HO_MINE, HO_FURN, HO_PLACE, HO_PICK };
static NetHouse g_ho; static int g_ho_known; static double g_ho_look_t = -100;
static int g_ho_page, g_ho_row, g_ho_top, g_ho_msg_n = -1, g_ho_colour;
static char g_ho_name[64]; static int g_ho_typing;
static int g_ho_piece, g_ho_cx, g_ho_cy, g_ho_flip;     /* placing: the piece (its index in g_hf), the cursor's tile, turned */
static double g_ho_sure_t = -100; static int g_ho_sure;  /* "press A again": what for, until when */
static uint32_t g_ho_me;
static struct { uint32_t ip; char name[33]; } g_ho_cand[24]; static int g_ho_ncand;      /* the players that may be invited */
/* the furniture's catalog (hall_furn.map) */
static struct HoPiece { int id, x, y, w, h, kind, rows, price; char es[48], en[48]; } g_hf[96];
static int g_hf_n; static ULONGLONG g_hf_try;
static unsigned char g_ho_grid[128 * 128]; static unsigned g_ho_grid_ver = 0xFFFFFFFFu; static int g_ho_grid_room = -1;
static const ImU32 k_ho_col[8] = {IM_COL32(230, 70, 70, 255), IM_COL32(70, 130, 240, 255), IM_COL32(70, 190, 110, 255), IM_COL32(240, 190, 60, 255),
                                  IM_COL32(170, 100, 230, 255), IM_COL32(240, 130, 60, 255), IM_COL32(60, 200, 210, 255), IM_COL32(240, 120, 180, 255)};

static void ho_cat_load(void) {
    ULONGLONG now = GetTickCount64();
    if (g_hf_n || (g_hf_try && now - g_hf_try < 3000)) return;
    g_hf_try = now;
    char p[MAX_PATH + 64], line[256];
    FILE *fp = fopen(hm_dir_file(p, sizeof p, "hall_furn.map", ""), "r");
    if (!fp) return;
    { FILE *t = fopen(hm_dir_file(p, sizeof p, "hall_furn.rgba", ""), "rb"); if (!t) { fclose(fp); return; } fclose(t); }      /* (hall_art never looks twice for a file) */
    while (fgets(line, sizeof line, fp) && g_hf_n < 96) {
        HoPiece q; int used = 0;
        memset(&q, 0, sizeof q);
        if (sscanf(line, "furn %d %d %d %d %d %d %d %d %n", &q.id, &q.x, &q.y, &q.w, &q.h, &q.kind, &q.rows, &q.price, &used) < 8 || !used) continue;
        char *nm = line + used, *bar = strchr(nm, '|');
        for (char *e = nm + strlen(nm); e > nm && (e[-1] == '\n' || e[-1] == '\r'); ) *--e = 0;
        if (bar) { *bar = 0; snprintf(q.en, sizeof q.en, "%s", bar + 1); }
        snprintf(q.es, sizeof q.es, "%s", nm);
        if (!q.en[0]) snprintf(q.en, sizeof q.en, "%s", q.es);
        g_hf[g_hf_n++] = q;
    }
    fclose(fp);
    printf("menu: houses: %d piece(s) of furniture in the catalog\n", g_hf_n); fflush(stdout);
}
static const HoPiece *ho_piece(int id) { for (int i = 0; i < g_hf_n; i++) if (g_hf[i].id == id) return &g_hf[i]; return NULL; }
static int ho_owned(int id) { for (int i = 0; i < g_ho.nown; i++) if (g_ho.own[i].piece == id) return g_ho.own[i].n; return 0; }
/* the state this game holds is of the room this player stands in */
static int ho_here(void) { return g_ho_known && g_hm_room >= HM_HOUSE && g_ho.v_house == g_hm_house && g_ho.v_room == (g_hm_room == HM_BROOM ? g_hm_hroom : 0); }
static void ho_look(void) {
    const int in = g_hm_view == 1 && g_hm_room >= HM_HOUSE;
    net_house_op(NET_HOUSE_LOOK, in ? (uint32_t)g_hm_house : (uint32_t)(g_ho_known ? g_ho.my_house : 0), in && g_hm_room == HM_BROOM ? (uint32_t)g_hm_hroom : 0, 0, "");
    g_ho_look_t = ImGui::GetTime();
}
static void ho_entered(void) { g_ho_grid_ver = 0xFFFFFFFFu; if (ImGui::GetCurrentContext()) ho_look(); }
static const char *ho_room_of(int slot) {
    if (g_ho_known && g_hm_room >= HM_HOUSE && g_ho.v_house == g_hm_house) for (int i = 0; i < g_ho.nmem; i++) if (g_ho.mem[i].slot == slot) return g_ho.mem[i].name;
    return "";
}
static int ho_solid(int tx, int ty) { return ho_here() && tx >= 0 && ty >= 0 && tx < 128 && ty < 128 && g_ho_grid[ty * 128 + tx]; }
static void ho_grid_build(void) {
    memset(g_ho_grid, 0, sizeof g_ho_grid);
    for (int i = 0; i < g_ho.nfurn; i++) {
        const HoPiece *q = ho_piece(g_ho.furn[i].piece);
        if (!q || q->kind != 0) continue;
        const int tw = (q->w + 15) / 16;
        for (int r = 0; r < q->rows; r++) for (int c = 0; c < tw; c++) {
            int tx = g_ho.furn[i].x + c, ty = g_ho.furn[i].y - r;
            if (tx >= 0 && ty >= 0 && tx < 128 && ty < 128) g_ho_grid[ty * 128 + tx] = 1;
        }
    }
}
static void ho_frame(const NetHall *h) {
    double now = ImGui::GetTime();
    NetHouse c;
    g_ho_known = net_house_state(&c);
    if (g_ho_known) g_ho = c;
    g_ho_me = h->me;
    ho_cat_load();
    const int in = g_hm_view == 1 && g_hm_room >= HM_HOUSE, open = g_cl_open == 2;
    if ((in || open) && now - g_ho_look_t >= 2.0) ho_look();
    else if (g_hm_view == 1 && g_hm_room == HM_TOWN && now - g_ho_look_t >= 10.0) ho_look();
    if (g_ho_known && g_ho.msg[0] && g_ho.msg_n != g_ho_msg_n) {
        if (g_ho_msg_n >= 0 || open || in) hs_toast(g_ho.msg, IM_COL32(255, 220, 160, 255));
        g_ho_msg_n = g_ho.msg_n;
        printf("menu: houses: the lobby says: %s\n", g_ho.msg); fflush(stdout);
    }
    if (ho_here() && (g_ho.ver != g_ho_grid_ver || g_ho_grid_room != g_hm_room)) {
        g_ho_grid_ver = g_ho.ver; g_ho_grid_room = g_hm_room;
        ho_grid_build();
        if (g_hm_x >= 0 && hm_blocked(g_hm_x, g_hm_y)) hm_place_free(g_hm_x, g_hm_y);      /* (a piece was put where this player stands) */
    }
    if (in && g_ho_known && !g_ho.off && now - g_ho_look_t < 1.5 && g_ho.v_house != g_hm_house && g_ho.nlist) {      /* (the house is gone: its last member left) */
        int there = 0; for (int i = 0; i < g_ho.nlist; i++) if (g_ho.list[i].id == g_hm_house) there = 1;
        if (!there) { hs_toast(CT("Esta casa ya no existe", "This house is gone"), IM_COL32(255, 200, 90, 255)); g_cl_open = 0; hm_door_go(HM_TOWN, "the house is gone"); }
    }
    g_ho_ncand = 0;                                      /* whom the founder may invite: the room's players with a rank, but the house's own */
    for (int i = 0; i < h->nmembers && g_ho_ncand < 24; i++) {
        const NetHallMember *m = &h->members[i];
        if (m->ip == h->me || m->rank <= NET_RANK_NONE) continue;
        int mine = 0; for (int k = 0; k < g_ho.nmem; k++) if (!strcmp(g_ho.mem[k].name, m->name)) mine = 1;
        if (mine) continue;
        g_ho_cand[g_ho_ncand].ip = m->ip; snprintf(g_ho_cand[g_ho_ncand].name, sizeof g_ho_cand[0].name, "%s", m->name); g_ho_ncand++;
    }
    if (g_ho_typing && !g_ct_on) { char q[sizeof g_ho_name * 2]; ct_text(q, sizeof q); snprintf(g_ho_name, sizeof g_ho_name, "%s", q); g_ho_typing = 0; }
    if ((g_ho_page == HO_PLACE || g_ho_page == HO_PICK || g_ho_page == HO_FURN) && open && !in) g_cl_open = 0;
}
static void ho_open(const char *why) {
    g_cl_open = 2; g_ho_page = HO_LIST; g_ho_row = 0; g_ho_top = 0; g_ho_sure = 0;
    ho_look();
    printf("menu: houses: the list opened (%s)\n", why); fflush(stdout);
}
static void ho_decor(const char *why) {
    if (g_hm_room < HM_HOUSE) return;
    if (!ho_here()) { ho_look(); hs_toast(CT("Un momento: la casa todavía está cargando", "One moment: the house is still loading"), IM_COL32(200, 210, 240, 255)); return; }
    if (!g_ho.v_may) {
        hs_toast(g_ho.my_house != g_hm_house ? CT("Solo los que viven en esta casa la decoran", "Only those who live in this house decorate it")
                 : g_hm_room == HM_BROOM ? CT("Este cuarto es de otro integrante: solo él lo decora", "This room is another member's: only they decorate it")
                 : CT("La casa necesita 2 integrantes para decorar la sala: invita a alguien", "The house needs 2 members to decorate this room: invite someone"), IM_COL32(255, 200, 90, 255));
        return;
    }
    if (!g_hf_n) { hs_toast(CT("Los muebles todavía se están descargando: cierra y abre el juego", "The furniture is still downloading: close the game and open it again"), IM_COL32(255, 200, 90, 255)); return; }
    g_cl_open = 2; g_ho_page = HO_FURN; g_ho_row = 0; g_ho_top = 0; g_ho_sure = 0;
    printf("menu: houses: the furniture opened (%s)\n", why); fflush(stdout);
}
/* the list's rows: the invitations, then this player's house or "found one", then every other house */
static int ho_list_rows(void) { int n = g_ho.ninv + 1; for (int i = 0; i < g_ho.nlist; i++) if (g_ho.list[i].id != g_ho.my_house) n++; return n; }
static int ho_list_house(int row) {                     /* the house of a row (0: "found my house"; -1 - k: invitation k) */
    if (row < g_ho.ninv) return -1 - row;
    if (row == g_ho.ninv) return g_ho.my_house;
    int k = row - g_ho.ninv - 1;
    for (int i = 0; i < g_ho.nlist; i++) if (g_ho.list[i].id != g_ho.my_house && k-- == 0) return g_ho.list[i].id;
    return 0;
}
static void ho_go_in(int house) {
    if (house <= 0) return;
    if (!hm_room_can(HM_HOUSE) || !hm_room_can(HM_BROOM)) { hs_toast(CT("Las casas todavía se están descargando: cierra y abre el juego con Play SSBU", "The houses are still downloading: close the game and open it again with Play SSBU"), IM_COL32(255, 200, 90, 255)); return; }
    g_hm_house = house; g_hm_hroom = 0; g_cl_open = 0;
    hm_door_go(HM_HOUSE, "into a team house");
}
static void ho_name_start(void) {
    g_ho_page = HO_NAME; g_ho_name[0] = 0; g_ho_typing = 1;
    AcquireSRWLockExclusive(&g_ct_lock); g_ct_len = 0; g_ct_buf[0] = 0; ReleaseSRWLockExclusive(&g_ct_lock);
    InterlockedExchange(&g_ct_mode, 1); InterlockedExchange(&g_ct_send, 0); InterlockedExchange(&g_ct_on, 1);
}
static int ho_sure(int what) {                          /* 1 the second time within 3 s */
    double now = ImGui::GetTime();
    if (g_ho_sure == what && now - g_ho_sure_t < 3.0) { g_ho_sure = 0; return 1; }
    g_ho_sure = what; g_ho_sure_t = now;
    return 0;
}
/* the tiles a piece would take at the cursor are free (a standing piece: its foot rows; a flat one: inside the room) */
static int ho_fits(const HoPiece *q, int cx, int cy) {
    const int tw = (q->w + 15) / 16, th = (q->h + 15) / 16;
    if (cx < 1 || cx + tw > g_hm.w - 1 || cy > g_hm.h - 2 || cy - th + 1 < 0) return 0;
    if (q->kind != 0) return 1;
    for (int r = 0; r < q->rows; r++) for (int c = 0; c < tw; c++) {
        int tx = cx + c, ty = cy - r;
        if (ty < 0 || g_hm.solid[ty * g_hm.w + tx] || ho_solid(tx, ty)) return 0;
        for (int i = 0; i < g_hm.npl; i++) if (abs(g_hm.pl[i].x / g_hm.ts - tx) <= 1 && abs(g_hm.pl[i].y / g_hm.ts - ty) <= 1) return 0;      /* (the doors stay free) */
        if (abs(g_hm.ex / g_hm.ts - tx) <= 1 && abs(g_hm.ey / g_hm.ts - ty) <= 1) return 0;
    }
    return 1;
}
static int ho_item_at(int cx, int cy) {                 /* the placed item whose picture covers that tile (the nearest foot first), -1 none */
    int best = -1;
    for (int i = 0; i < g_ho.nfurn; i++) {
        const HoPiece *q = ho_piece(g_ho.furn[i].piece);
        if (!q) continue;
        const int tw = (q->w + 15) / 16, th = (q->h + 15) / 16;
        if (cx >= g_ho.furn[i].x && cx < g_ho.furn[i].x + tw && cy <= g_ho.furn[i].y && cy > g_ho.furn[i].y - th) if (best < 0 || g_ho.furn[i].y > g_ho.furn[best].y) best = i;
    }
    return best;
}
static void ho_place_now(void) {
    const HoPiece *q = &g_hf[g_ho_piece];
    if (!ho_fits(q, g_ho_cx, g_ho_cy)) { hs_toast(CT("Ahí no cabe", "It does not fit there"), IM_COL32(255, 160, 120, 255)); return; }
    net_house_op(NET_HOUSE_PLACE, (uint32_t)q->id, (uint32_t)g_ho_cx, (uint32_t)(g_ho_cy | (g_ho_flip ? 256 : 0)), "");
    g_ho_look_t = ImGui::GetTime() - 1.4;
    if (q->price > 0 && ho_owned(q->id) <= 1) g_ho_page = HO_FURN;      /* (its last one: back to the list) */
}
static void ho_pick_now(void) {
    int i = ho_item_at(g_ho_cx, g_ho_cy);
    if (i < 0) { hs_toast(CT("Ahí no hay ningún mueble", "No furniture there"), IM_COL32(255, 200, 90, 255)); return; }
    net_house_op(NET_HOUSE_PICK, (uint32_t)g_ho.furn[i].item, 0, 0, "");
    g_ho_look_t = ImGui::GetTime() - 1.4;
}
static void ho_furn_a(void) {                           /* A on the furniture list's row */
    if (g_ho_row == 0) { g_ho_page = HO_PICK; g_ho_cx = (int)(g_hm_x / g_hm.ts); g_ho_cy = (int)(g_hm_y / g_hm.ts); return; }
    const HoPiece *q = &g_hf[g_ho_row - 1];
    if (q->price > 0 && ho_owned(q->id) <= 0) {
        if (g_ho.balance - g_ho.held < q->price) { hs_toast(CT("No te alcanzan las SotoCoins", "Not enough SotoCoins"), IM_COL32(255, 160, 120, 255)); return; }
        if (!ho_sure(100 + q->id)) { char t[120]; snprintf(t, sizeof t, CT("A otra vez: comprar %s por %d SotoCoins", "A again: buy %s for %d SotoCoins"), CT(q->es, q->en), q->price); hs_toast(t, IM_COL32(255, 220, 160, 255)); return; }
        net_house_op(NET_HOUSE_BUY, (uint32_t)q->id, 0, 0, "");
        g_ho_look_t = ImGui::GetTime() - 1.4;
        return;
    }
    g_ho_piece = g_ho_row - 1; g_ho_flip = 0; g_ho_page = HO_PLACE;
    g_ho_cx = (int)(g_hm_x / g_hm.ts); g_ho_cy = (int)(g_hm_y / g_hm.ts) + 1;
}
static int ho_mine_rows(void) { return g_ho.nmem + (g_ho.founder ? g_ho_ncand : 0) + 1; }
static int ho_keys(uint64_t down) {
    if (g_cl_open != 2) return 0;
    const int B_ = (down & BIT(B_B)) != 0, A_ = (down & BIT(B_A)) != 0;
    int dy = ((down & BIT(B_DOWN)) ? 1 : 0) - ((down & BIT(B_UP)) ? 1 : 0), dx = ((down & BIT(B_RIGHT)) ? 1 : 0) - ((down & BIT(B_LEFT)) ? 1 : 0);
    switch (g_ho_page) {
    case HO_LIST: {
        const int n = ho_list_rows();
        if (B_) { g_cl_open = 0; return 1; }
        g_ho_row = (g_ho_row + dy + n) % n;
        const int hid = ho_list_house(g_ho_row);
        if (A_) {
            if (hid < 0) net_house_op(NET_HOUSE_ACCEPT, (uint32_t)g_ho.inv[-1 - hid].house, 0, 0, "");
            else if (hid == 0) { if (g_ho.off) hs_toast(CT("El servidor todavía no tiene casas", "The server has no houses yet"), IM_COL32(255, 200, 90, 255)); else ho_name_start(); }
            else ho_go_in(hid);
        }
        if ((down & BIT(B_X)) && hid < 0) net_house_op(NET_HOUSE_DECLINE, (uint32_t)g_ho.inv[-1 - hid].house, 0, 0, "");
        if ((down & BIT(B_Y)) && g_ho.my_house) { g_ho_page = HO_MINE; g_ho_row = 0; net_house_op(NET_HOUSE_LOOK, (uint32_t)g_ho.my_house, 0, 0, ""); }
        break; }
    case HO_NAME:
        if (g_ho_typing && g_ct_on && g_ct_mode) { char q[sizeof g_ho_name * 2]; ct_text(q, sizeof q); snprintf(g_ho_name, sizeof g_ho_name, "%s", q); if (B_) { ct_stop("B (the house's name)"); g_ho_typing = 0; g_ho_page = HO_LIST; } return 1; }
        if (B_) { g_ho_page = HO_LIST; return 1; }
        g_ho_colour = (g_ho_colour + dx + 8) % 8;
        if (down & BIT(B_X)) ho_name_start();
        if (A_) {
            if (strlen(g_ho_name) < 3) hs_toast(CT("Escribe el nombre de la casa (3 letras o más): X para escribir", "Type the house's name (3 letters or more): X to type"), IM_COL32(255, 200, 90, 255));
            else { net_house_op(NET_HOUSE_FOUND, (uint32_t)g_ho_colour, 0, 0, g_ho_name); g_ho_page = HO_LIST; g_ho_row = 0; g_ho_look_t = ImGui::GetTime() - 1.4; }
        }
        break;
    case HO_MINE: {
        const int n = ho_mine_rows();
        if (B_) { g_ho_page = HO_LIST; g_ho_row = 0; return 1; }
        g_ho_row = (g_ho_row + dy + n) % n;
        if (g_ho_row < g_ho.nmem) {
            if ((down & BIT(B_X)) && g_ho.founder && g_ho.mem[g_ho_row].slot != g_ho.my_slot) {
                if (ho_sure(200 + g_ho_row)) net_house_op(NET_HOUSE_KICK, (uint32_t)g_ho.mem[g_ho_row].slot, 0, 0, "");
                else hs_toast(CT("X otra vez: sacarlo de la casa", "X again: take them out of the house"), IM_COL32(255, 200, 90, 255));
            }
        } else if (g_ho_row < n - 1) {
            if (A_) net_house_op(NET_HOUSE_INVITE, g_ho_cand[g_ho_row - g_ho.nmem].ip, 0, 0, "");
        } else if (A_) {
            if (ho_sure(300)) { net_house_op(NET_HOUSE_LEAVE, 0, 0, 0, ""); g_ho_page = HO_LIST; g_ho_row = 0; if (g_hm_room >= HM_HOUSE) { g_cl_open = 0; hm_door_go(g_hm_room == HM_BROOM ? HM_HOUSE : HM_TOWN, "left the house"); } }
            else hs_toast(CT("A otra vez: salir de la casa (te llevas tus muebles comprados)", "A again: leave the house (your bought furniture goes with you)"), IM_COL32(255, 200, 90, 255));
        }
        break; }
    case HO_FURN: {
        const int n = g_hf_n + 1;
        if (B_) { g_cl_open = 0; return 1; }
        g_ho_row = (g_ho_row + dy + n) % n;
        if (dx) g_ho_row = g_ho_row + dx * 8 < 0 ? 0 : g_ho_row + dx * 8 >= n ? n - 1 : g_ho_row + dx * 8;
        if (A_) ho_furn_a();
        if (down & BIT(B_Y)) { g_ho_page = HO_MINE; g_ho_row = 0; }
        break; }
    case HO_PLACE: case HO_PICK:
        if (B_) { g_ho_page = HO_FURN; return 1; }
        g_ho_cx += dx; g_ho_cy += dy;
        if (g_ho_cx < 1) g_ho_cx = 1; if (g_ho_cx > g_hm.w - 2) g_ho_cx = g_hm.w - 2;
        if (g_ho_cy < 1) g_ho_cy = 1; if (g_ho_cy > g_hm.h - 2) g_ho_cy = g_hm.h - 2;
        if ((down & BIT(B_Y)) && g_ho_page == HO_PLACE) g_ho_flip = !g_ho_flip;
        if (A_) { if (g_ho_page == HO_PLACE) ho_place_now(); else ho_pick_now(); }
        break;
    }
    return 1;
}
/* one piece at a tile: its picture's bottom left on the tile's bottom left */
static void ho_piece_draw(ImDrawList *dl, int tex, int aw, int ah, const HoPiece *q, ImVec2 o, float z, int tx, int ty, int flip, ImU32 tint) {
    ImVec2 a(o.x + tx * 16 * z, o.y + ((ty + 1) * 16 - q->h) * z), b(a.x + q->w * z, a.y + q->h * z);
    float u0 = (float)q->x / aw, u1 = (float)(q->x + q->w) / aw;
    dl->AddImage((ImTextureID)(intptr_t)tex, a, b, ImVec2(flip ? u1 : u0, (float)q->y / ah), ImVec2(flip ? u0 : u1, (float)(q->y + q->h) / ah), tint);
}
static void ho_furn_draw(ImDrawList *dl, ImVec2 o, float z, int pass, float y0, float y1) {
    if (!ho_here() || !g_hf_n) return;
    int aw = 0, ah = 0; const int tex = hall_art(ART_OURS, "hall_furn", &aw, &ah);
    if (!tex || aw <= 0) return;
    const int hot = g_cl_open == 2 && g_ho_page == HO_PICK ? ho_item_at(g_ho_cx, g_ho_cy) : -1;
    if (!pass) {
        for (int i = 0; i < g_ho.nfurn; i++) { const HoPiece *q = ho_piece(g_ho.furn[i].piece); if (q && q->kind != 0) ho_piece_draw(dl, tex, aw, ah, q, o, z, g_ho.furn[i].x, g_ho.furn[i].y, g_ho.furn[i].flip, i == hot ? IM_COL32(255, 230, 120, 255) : IM_COL32(255, 255, 255, 255)); }
        return;
    }
    for (int row = (int)floorf(y0 / 16.0f); row <= (int)(y1 / 16.0f) && row < 128; row++)      /* (the farthest rows first) */
        for (int i = 0; i < g_ho.nfurn; i++) {
            const HoPiece *q = ho_piece(g_ho.furn[i].piece);
            if (!q || q->kind != 0 || g_ho.furn[i].y != row) continue;
            const float foot = (float)(g_ho.furn[i].y + 1) * 16.0f - 4.0f;
            if (foot > y0 && foot <= y1) ho_piece_draw(dl, tex, aw, ah, q, o, z, g_ho.furn[i].x, g_ho.furn[i].y, g_ho.furn[i].flip, i == hot ? IM_COL32(255, 230, 120, 255) : IM_COL32(255, 255, 255, 255));
        }
}
static void ho_map_draw(ImDrawList *dl, ImFont *f, ImVec2 o, float z, float H) {
    (void)f; (void)H;
    if (g_cl_open != 2 || (g_ho_page != HO_PLACE && g_ho_page != HO_PICK)) return;
    ImGuiIO &io = ImGui::GetIO();
    if (io.MouseDelta.x != 0 || io.MouseDelta.y != 0 || ImGui::IsMouseClicked(0)) {      /* the mouse moves the cursor; a click is A */
        int tx = (int)floorf((io.MousePos.x - o.x) / (16 * z)), ty = (int)floorf((io.MousePos.y - o.y) / (16 * z));
        if (tx >= 1 && ty >= 1 && tx <= g_hm.w - 2 && ty <= g_hm.h - 2) { g_ho_cx = tx; g_ho_cy = ty; if (ImGui::IsMouseClicked(0)) { if (g_ho_page == HO_PLACE) ho_place_now(); else ho_pick_now(); } }
    }
    ImVec2 a(o.x + g_ho_cx * 16 * z, o.y + g_ho_cy * 16 * z);
    if (g_ho_page == HO_PLACE && g_ho_piece < g_hf_n) {
        const HoPiece *q = &g_hf[g_ho_piece];
        const int ok = ho_fits(q, g_ho_cx, g_ho_cy), tw = (q->w + 15) / 16;
        int aw = 0, ah = 0; const int tex = hall_art(ART_OURS, "hall_furn", &aw, &ah);
        const int rows = q->kind == 0 ? q->rows : 1;
        dl->AddRectFilled(ImVec2(a.x, a.y - (rows - 1) * 16 * z), ImVec2(a.x + tw * 16 * z, a.y + 16 * z), ok ? IM_COL32(60, 220, 110, 90) : IM_COL32(240, 60, 60, 110));
        if (tex && aw > 0) ho_piece_draw(dl, tex, aw, ah, q, o, z, g_ho_cx, g_ho_cy, g_ho_flip, ok ? IM_COL32(255, 255, 255, 215) : IM_COL32(255, 130, 130, 200));
        dl->AddRect(ImVec2(a.x, a.y - (rows - 1) * 16 * z), ImVec2(a.x + tw * 16 * z, a.y + 16 * z), ok ? IM_COL32(120, 255, 160, 255) : IM_COL32(255, 90, 90, 255), 0, 0, z);
    } else dl->AddRect(a, ImVec2(a.x + 16 * z, a.y + 16 * z), IM_COL32(255, 230, 120, 255), 0, 0, z * 1.5f);
}
static void ho_row_box(ImDrawList *dl, ImVec2 a, ImVec2 b, int on, ImU32 bar) {
    dl->AddRectFilled(a, b, on ? IM_COL32(74, 60, 120, 255) : IM_COL32(34, 30, 52, 235), (b.y - a.y) * 0.2f);
    dl->AddRectFilled(a, ImVec2(a.x + (b.y - a.y) * 0.16f, b.y), bar, (b.y - a.y) * 0.08f);
    if (on) dl->AddRect(a, b, IM_COL32(245, 245, 250, 255), (b.y - a.y) * 0.2f, 0, (b.y - a.y) * 0.05f);
}
static void ho_draw(ImDrawList *dl, ImFont *f, ImFont *F, float W, float H) {
    if (g_cl_open != 2) return;
    const ImU32 white = IM_COL32(245, 245, 250, 255), dim = IM_COL32(200, 205, 230, 255), gold = IM_COL32(255, 196, 60, 255);
    char t[240], cut[160];
    const float bs = H * 0.025f;
    if (g_ho_page == HO_PLACE || g_ho_page == HO_PICK) {  /* the map stays in sight: only the keys, at the bottom */
        float bx = W * 0.2f, by = H * 0.9f;
        dl->AddRectFilled(ImVec2(W * 0.17f, by - bs * 1.1f), ImVec2(W * 0.83f, by + bs * 1.1f), IM_COL32(10, 10, 24, 225), bs);
        if (g_ho_page == HO_PLACE) {
            snprintf(t, sizeof t, CT("Poner: %s", "Place: %s"), CT(g_hf[g_ho_piece].es, g_hf[g_ho_piece].en));
            hs_button(dl, f, bs, &bx, by, "A", t); hs_button(dl, f, bs, &bx, by, "Y", CT("Voltear", "Turn"));
        } else hs_button(dl, f, bs, &bx, by, "A", CT("Recoger este mueble", "Pick this piece up"));
        hs_button(dl, f, bs, &bx, by, "B", CT("Volver", "Back"));
        dl->AddText(f, bs * 0.85f, ImVec2(bx + bs, by - bs * 0.42f), dim, CT("Direcciones o ratón: mover", "Directions or mouse: move"));
        return;
    }
    ImVec2 p0(W * 0.16f, H * 0.1f), p1(W * 0.84f, H * 0.9f);
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, 150));
    hs_slant(dl, p0, p1, H * 0.035f, IM_COL32(52, 40, 70, 252), IM_COL32(16, 12, 26, 252));
    hs_slant_edge(dl, p0, p1, H * 0.035f, gold, H * 0.004f);
    const char *title = g_ho_page == HO_FURN ? CT("MUEBLES", "FURNITURE") : g_ho_page == HO_MINE ? CT("MI CASA", "MY HOUSE") : "LAS CASAS";
    hs_text_outline(dl, F, H * 0.05f, ImVec2(p0.x + W * 0.035f, p0.y + H * 0.025f), white, IM_COL32(50, 20, 80, 255), title);
    if (g_ho_known && !g_ho.off) { snprintf(t, sizeof t, CT("Tienes %d SotoCoins", "You have %d SotoCoins"), g_ho.balance); dl->AddText(f, H * 0.022f, ImVec2(p1.x - hs_w(f, H * 0.022f, t) - W * 0.04f, p0.y + H * 0.045f), dim, t); }
    const float x0 = p0.x + W * 0.04f, x1 = p1.x - W * 0.04f, top = p0.y + H * 0.11f, by = p1.y - H * 0.045f;
    float bx = x0;
    ImVec2 mp = ImGui::GetIO().MousePos; const int click = ImGui::IsMouseClicked(0);
    if (!g_ho_known || g_ho.off) {
        hs_text(dl, f, H * 0.03f, ImVec2(x0, top), white, g_ho_known ? CT("El servidor todavía no tiene las casas.", "The server does not have the houses yet.") : CT("Preguntando al servidor...", "Asking the server..."));
        hs_button(dl, f, bs, &bx, by, "B", CT("Cerrar", "Close"));
        return;
    }
    if (g_ho_page == HO_LIST) {
        dl->AddText(f, H * 0.022f, ImVec2(x0, top - H * 0.035f), dim, CT("Cada equipo tiene su casa: una sala para todos y un cuarto para cada integrante. Cualquiera puede visitarlas.", "Every team has its house: a room for all and a room for each member. Anyone may visit."));
        const int n = ho_list_rows(), MV = 8; const float rh = H * 0.068f;
        if (g_ho_row >= n) g_ho_row = n - 1;
        if (g_ho_row < g_ho_top) g_ho_top = g_ho_row; if (g_ho_row >= g_ho_top + MV) g_ho_top = g_ho_row - MV + 1;
        for (int v = 0; v < MV && g_ho_top + v < n; v++) {
            const int row = g_ho_top + v, hid = ho_list_house(row), on = row == g_ho_row;
            ImVec2 a(x0, top + rh * v), b(x1, top + rh * v + rh * 0.88f);
            const float s = H * 0.028f, ty = (a.y + b.y - s) * 0.5f;
            if (click && mp.x >= a.x && mp.x <= b.x && mp.y >= a.y && mp.y <= b.y) { if (on) ho_keys(BIT(B_A)); else g_ho_row = row; }
            if (hid < 0) {
                ho_row_box(dl, a, b, on, gold);
                snprintf(t, sizeof t, CT("INVITACIÓN: te invitan a vivir en %s", "INVITATION: you are invited to live in %s"), g_ho.inv[-1 - hid].name);
                dl->AddText(f, s, ImVec2(a.x + rh * 0.4f, ty), IM_COL32(255, 230, 150, 255), t);
                const char *k = CT("A: aceptar   X: no", "A: accept   X: no"); dl->AddText(f, s * 0.8f, ImVec2(b.x - hs_w(f, s * 0.8f, k) - s, ty + s * 0.1f), dim, k);
            } else if (hid == 0) {
                ho_row_box(dl, a, b, on, IM_COL32(120, 230, 150, 255));
                dl->AddText(f, s, ImVec2(a.x + rh * 0.4f, ty), IM_COL32(150, 240, 170, 255), CT("+ FUNDAR LA CASA DE MI EQUIPO", "+ FOUND MY TEAM'S HOUSE"));
            } else {
                int li = -1; for (int i = 0; i < g_ho.nlist; i++) if (g_ho.list[i].id == hid) li = i;
                if (li < 0) continue;
                ho_row_box(dl, a, b, on, k_ho_col[g_ho.list[li].colour & 7]);
                hs_fit(cut, sizeof cut, f, s, (b.x - a.x) * 0.5f, g_ho.list[li].name);
                dl->AddText(f, s, ImVec2(a.x + rh * 0.4f, ty), hid == g_ho.my_house ? gold : white, cut);
                if (hid == g_ho.my_house) dl->AddText(f, s * 0.75f, ImVec2(a.x + rh * 0.4f + hs_w(f, s, cut) + s * 0.6f, ty + s * 0.15f), gold, CT("(tu casa)", "(your house)"));
                if (g_ho.list[li].members < 2) snprintf(t, sizeof t, "%s", CT("1 integrante: le falta uno para abrir", "1 member: one more to open"));
                else snprintf(t, sizeof t, CT("%d integrantes  -  %d adentro ahora", "%d members  -  %d inside now"), g_ho.list[li].members, g_ho.list[li].inside);
                dl->AddText(f, s * 0.8f, ImVec2(b.x - hs_w(f, s * 0.8f, t) - s, ty + s * 0.1f), g_ho.list[li].inside ? IM_COL32(120, 230, 150, 255) : dim, t);
            }
        }
        const int hid = ho_list_house(g_ho_row);
        hs_button(dl, f, bs, &bx, by, "A", hid < 0 ? CT("Aceptar", "Accept") : hid == 0 ? CT("Fundar", "Found") : CT("Entrar", "Go in"));
        if (g_ho.my_house) hs_button(dl, f, bs, &bx, by, "Y", CT("Mi casa: integrantes, invitar", "My house: members, invite"));
        hs_button(dl, f, bs, &bx, by, "B", CT("Cerrar", "Close"));
    } else if (g_ho_page == HO_NAME) {
        hs_text(dl, F, H * 0.034f, ImVec2(x0, top), gold, CT("EL NOMBRE DE LA CASA", "THE HOUSE'S NAME"));
        ImVec2 a(x0, top + H * 0.07f), b(x1, top + H * 0.15f);
        dl->AddRectFilled(a, b, IM_COL32(16, 14, 30, 255), H * 0.012f); dl->AddRect(a, b, g_ho_typing ? gold : dim, H * 0.012f, 0, H * 0.003f);
        snprintf(t, sizeof t, "%s%s", g_ho_name, g_ho_typing && fmod(ImGui::GetTime(), 1.0) < 0.5 ? "_" : "");
        hs_text(dl, f, H * 0.04f, ImVec2(a.x + H * 0.02f, (a.y + b.y - H * 0.04f) * 0.5f), white, g_ho_name[0] || g_ho_typing ? t : CT("Casa ...", "House ..."));
        dl->AddText(f, H * 0.024f, ImVec2(x0, b.y + H * 0.02f), dim, g_ho_typing ? CT("Escribe con el teclado (por ejemplo: Casa Legacy) y presiona ENTER.", "Type with the keyboard (for example: Casa Legacy) and press ENTER.") : CT("X: escribir otra vez.  Izquierda / derecha: el color de la casa.", "X: type again.  Left / right: the house's colour."));
        const float cy = b.y + H * 0.1f, cs = H * 0.05f;
        for (int k = 0; k < 8; k++) {
            ImVec2 c0(x0 + k * cs * 1.35f, cy), c1(c0.x + cs, cy + cs);
            dl->AddRectFilled(c0, c1, k_ho_col[k], cs * 0.2f);
            if (k == g_ho_colour) dl->AddRect(ImVec2(c0.x - cs * 0.1f, c0.y - cs * 0.1f), ImVec2(c1.x + cs * 0.1f, c1.y + cs * 0.1f), white, cs * 0.25f, 0, cs * 0.08f);
            if (click && mp.x >= c0.x && mp.x <= c1.x && mp.y >= c0.y && mp.y <= c1.y) g_ho_colour = k;
        }
        float y = cy + cs + H * 0.05f;
        static const char *const es[] = {"La casa la fundas tú solo, pero ABRE cuando tiene 2 integrantes: invita a alguien de tu equipo.", "Máximo 8 integrantes. Cada jugador vive en una sola casa.", "Todos decoran la sala. Cada integrante decora su propio cuarto."};
        static const char *const en[] = {"You found the house alone, but it OPENS with 2 members: invite someone of your team.", "8 members at most. A player lives in one house only.", "Everyone decorates the common room. Each member decorates their own room."};
        for (int k = 0; k < 3; k++) dl->AddText(f, H * 0.023f, ImVec2(x0, y + k * H * 0.033f), white, CT(es[k], en[k]));
        if (!g_ho_typing) { hs_button(dl, f, bs, &bx, by, "A", CT("Fundar la casa", "Found the house")); hs_button(dl, f, bs, &bx, by, "X", CT("Escribir", "Type")); }
        hs_button(dl, f, bs, &bx, by, "B", CT("Cancelar", "Cancel"));
    } else if (g_ho_page == HO_MINE) {
        snprintf(t, sizeof t, "%s%s", g_ho.v_name, g_ho.v_open ? "" : CT("   (esperando al segundo integrante)", "   (waiting for a second member)"));
        hs_text(dl, F, H * 0.032f, ImVec2(x0, top - H * 0.01f), k_ho_col[g_ho.v_colour & 7], t);
        const int n = ho_mine_rows(), MV = 9; const float rh = H * 0.058f, y0 = top + H * 0.05f;
        if (g_ho_row >= n) g_ho_row = n - 1;
        if (g_ho_row < g_ho_top) g_ho_top = g_ho_row; if (g_ho_row >= g_ho_top + MV) g_ho_top = g_ho_row - MV + 1;
        for (int v = 0; v < MV && g_ho_top + v < n; v++) {
            const int row = g_ho_top + v, on = row == g_ho_row;
            ImVec2 a(x0, y0 + rh * v), b(x1, y0 + rh * v + rh * 0.88f);
            const float s = H * 0.026f, ty = (a.y + b.y - s) * 0.5f;
            if (click && mp.x >= a.x && mp.x <= b.x && mp.y >= a.y && mp.y <= b.y) { if (on) ho_keys(BIT(B_A)); else g_ho_row = row; }
            if (row < g_ho.nmem) {
                ho_row_box(dl, a, b, on, g_ho.mem[row].online ? IM_COL32(120, 230, 150, 255) : IM_COL32(110, 110, 130, 255));
                snprintf(t, sizeof t, CT("Cuarto %d   %s%s", "Room %d   %s%s"), g_ho.mem[row].slot, g_ho.mem[row].name, g_ho.mem[row].founder ? CT("   (fundador)", "   (founder)") : "");
                dl->AddText(f, s, ImVec2(a.x + rh * 0.4f, ty), g_ho.mem[row].slot == g_ho.my_slot ? gold : white, t);
                const char *k = g_ho.mem[row].online ? CT("en línea", "online") : CT("desconectado", "offline"); dl->AddText(f, s * 0.8f, ImVec2(b.x - hs_w(f, s * 0.8f, k) - s, ty + s * 0.1f), dim, k);
            } else if (row < n - 1) {
                ho_row_box(dl, a, b, on, gold);
                snprintf(t, sizeof t, CT("Invitar a %s", "Invite %s"), g_ho_cand[row - g_ho.nmem].name);
                dl->AddText(f, s, ImVec2(a.x + rh * 0.4f, ty), IM_COL32(255, 230, 150, 255), t);
            } else {
                ho_row_box(dl, a, b, on, IM_COL32(230, 80, 80, 255));
                dl->AddText(f, s, ImVec2(a.x + rh * 0.4f, ty), IM_COL32(255, 150, 150, 255), CT("Salir de la casa", "Leave the house"));
            }
        }
        if (!g_ho.founder) dl->AddText(f, H * 0.021f, ImVec2(x0, by - H * 0.05f), dim, CT("Solo el fundador invita y saca integrantes.", "Only the founder invites and takes members out."));
        else if (!g_ho_ncand) dl->AddText(f, H * 0.021f, ImVec2(x0, by - H * 0.05f), dim, CT("Para invitar: el otro jugador tiene que estar conectado en las salas, con cuenta ranked y sin casa.", "To invite: the other player must be online in the rooms, with a ranked account and no house."));
        hs_button(dl, f, bs, &bx, by, "A", g_ho_row < g_ho.nmem ? "-" : g_ho_row < n - 1 ? CT("Invitar", "Invite") : CT("Salir de la casa", "Leave the house"));
        if (g_ho.founder && g_ho_row < g_ho.nmem && g_ho.mem[g_ho_row].slot != g_ho.my_slot) hs_button(dl, f, bs, &bx, by, "X", CT("Sacarlo", "Take out"));
        hs_button(dl, f, bs, &bx, by, "B", CT("Volver", "Back"));
    } else {                                             /* HO_FURN: the catalog */
        int aw = 0, ah = 0; const int tex = hall_art(ART_OURS, "hall_furn", &aw, &ah);
        const int n = g_hf_n + 1, COLS = 2, MV = 8; const float rh = H * 0.075f, cwid = (x1 - x0) / COLS;
        if (g_ho_row >= n) g_ho_row = n - 1;
        const int page0 = (g_ho_row / (MV * COLS)) * MV * COLS;
        dl->AddText(f, H * 0.022f, ImVec2(x0, top - H * 0.035f), dim, g_hm_room == HM_BROOM ? CT("Tu cuarto: solo tú lo decoras. Lo que compras es tuyo aunque cambies de casa.", "Your room: only you decorate it. What you buy stays yours even if you change house.") : CT("La sala: la decoran todos los de la casa. Lo que compras es tuyo aunque cambies de casa.", "The common room: every member decorates it. What you buy stays yours even if you change house."));
        for (int k = 0; k < MV * COLS && page0 + k < n; k++) {
            const int row = page0 + k, on = row == g_ho_row;
            ImVec2 a(x0 + (k / MV) * cwid, top + rh * (k % MV)), b(a.x + cwid - H * 0.012f, a.y + rh * 0.9f);
            const float s = H * 0.025f, ty = (a.y + b.y - s) * 0.5f;
            if (click && mp.x >= a.x && mp.x <= b.x && mp.y >= a.y && mp.y <= b.y) { if (on) ho_keys(BIT(B_A)); else g_ho_row = row; }
            if (row == 0) { ho_row_box(dl, a, b, on, IM_COL32(230, 80, 80, 255)); dl->AddText(f, s, ImVec2(a.x + rh * 1.1f, ty), IM_COL32(255, 170, 150, 255), CT("RECOGER UN MUEBLE", "PICK A PIECE UP")); continue; }
            const HoPiece *q = &g_hf[row - 1]; const int own = ho_owned(q->id);
            ho_row_box(dl, a, b, on, q->price == 0 ? IM_COL32(120, 230, 150, 255) : own ? gold : IM_COL32(110, 110, 130, 255));
            if (tex && aw > 0) {                         /* its picture, fitted in a square */
                const float box = rh * 0.78f, k_ = box / (float)(q->w > q->h ? q->w : q->h);
                ImVec2 c(a.x + rh * 0.62f, (a.y + b.y) * 0.5f);
                dl->AddImage((ImTextureID)(intptr_t)tex, ImVec2(c.x - q->w * k_ * 0.5f, c.y - q->h * k_ * 0.5f), ImVec2(c.x + q->w * k_ * 0.5f, c.y + q->h * k_ * 0.5f), ImVec2((float)q->x / aw, (float)q->y / ah), ImVec2((float)(q->x + q->w) / aw, (float)(q->y + q->h) / ah));
            }
            if (q->price == 0) snprintf(t, sizeof t, "%s", CT("GRATIS", "FREE")); else if (own) snprintf(t, sizeof t, CT("tienes %d", "you have %d"), own); else snprintf(t, sizeof t, "%d SotoCoins", q->price);
            hs_fit(cut, sizeof cut, f, s, b.x - a.x - rh * 1.2f - hs_w(f, s * 0.8f, t) - s * 1.4f, CT(q->es, q->en));
            dl->AddText(f, s, ImVec2(a.x + rh * 1.1f, ty), white, cut);
            dl->AddText(f, s * 0.8f, ImVec2(b.x - hs_w(f, s * 0.8f, t) - s * 0.6f, ty + s * 0.1f), q->price == 0 ? IM_COL32(150, 240, 170, 255) : own ? gold : dim, t);
        }
        snprintf(t, sizeof t, CT("Página %d de %d  (izquierda / derecha)", "Page %d of %d  (left / right)"), page0 / (MV * COLS) + 1, (n + MV * COLS - 1) / (MV * COLS));
        dl->AddText(f, H * 0.02f, ImVec2(x1 - hs_w(f, H * 0.02f, t), by - H * 0.045f), dim, t);
        const HoPiece *q = g_ho_row ? &g_hf[g_ho_row - 1] : NULL;
        hs_button(dl, f, bs, &bx, by, "A", !q ? CT("Recoger", "Pick up") : q->price > 0 && ho_owned(q->id) <= 0 ? CT("Comprar", "Buy") : CT("Colocar", "Place"));
        hs_button(dl, f, bs, &bx, by, "Y", CT("Integrantes, invitar", "Members, invite"));
        hs_button(dl, f, bs, &bx, by, "B", CT("Cerrar", "Close"));
    }
}
