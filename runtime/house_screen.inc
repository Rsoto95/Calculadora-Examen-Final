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

enum { HO_LIST = 0, HO_NAME, HO_RENAME, HO_MINE, HO_FURN, HO_PLACE, HO_PICK, HO_LOGO };
static NetHouse g_ho; static int g_ho_known; static double g_ho_look_t = -100;
static int g_ho_page, g_ho_row, g_ho_top, g_ho_msg_n = -1, g_ho_colour;
static double g_ho_rename_until;
static int g_ho_rename_msg;
static char g_ho_name[64]; static int g_ho_typing;
static int g_ho_piece, g_ho_cx, g_ho_cy, g_ho_flip;     /* placing: the piece (its index in g_hf), the cursor's tile, turned */
static double g_ho_sure_t = -100; static int g_ho_sure;  /* "press A again": what for, until when */
static uint32_t g_ho_me;
/* (2026-12-22, owner: "pense que literalmente iban a hacer casas separadas y que vos entraras con tu avatar ... tiene que
 * haber una tienda de decoracion ... a las casas les debes de poder poner logo") the houses stand on the lots of Smash
 * Town's neighbourhood (hall_town.map "lot" lines; the lobby's "lt" lines): A at a house's door goes in, A at a free lot
 * founds a house there; the furniture is bought at the FURNITURE SHOP too (g_ho_shop: the furniture page without placing);
 * the founder puts the house's logo from a picture file of its PC (HO_LOGO: the picture made 32 x 32, at most 32 colours). */
static int g_ho_shop, g_ho_lot, g_ho_inv_seen;
static int g_ho_logo_wait, g_ho_logo_n, g_ho_logo_prev; static unsigned char g_ho_logo[NET_LOGO_MOST];
static struct { uint32_t ip; char name[33]; } g_ho_cand[24]; static int g_ho_ncand;      /* the players that may be invited */
/* the furniture's catalog (hall_furn.map) */
static struct HoPiece { int id, x, y, w, h, kind, rows, price; char es[48], en[48]; } g_hf[200];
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
    while (fgets(line, sizeof line, fp) && g_hf_n < 200) {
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
static int ho_lot_of(int house) { if (g_ho_known) for (int i = 0; i < g_ho.nlot; i++) if (g_ho.lot[i].house == house) return g_ho.lot[i].lot; return 0; }
static int ho_lot_at(int lot) { if (g_ho_known) for (int i = 0; i < g_ho.nlot; i++) if (g_ho.lot[i].lot == lot) return i; return -1; }      /* its index in g_ho.lot, -1: free */
static int ho_list_at(int house) { for (int i = 0; i < g_ho.nlist; i++) if (g_ho.list[i].id == house) return i; return -1; }
static const char *ho_lot_name(int lot) {
    const int k = ho_lot_at(lot), li = k >= 0 ? ho_list_at(g_ho.lot[k].house) : -1;
    if (li >= 0) return g_ho.list[li].name;
    return !g_ho_known || g_ho.off ? "..." : CT("LOTE LIBRE", "FREE LOT");
}
static const char *ho_lot_hint(int lot) {
    static char b_[120];
    const int k = ho_lot_at(lot), li = k >= 0 ? ho_list_at(g_ho.lot[k].house) : -1;
    if (li >= 0) snprintf(b_, sizeof b_, CT("Entrar a %s", "Into %s"), g_ho.list[li].name);
    else if (g_ho_known && g_ho.my_house) snprintf(b_, sizeof b_, "%s", CT("Lote libre (tu equipo ya tiene casa)", "A free lot (your team has a house already)"));
    else snprintf(b_, sizeof b_, "%s", CT("LOTE LIBRE: fundar aquí la casa de tu equipo", "FREE LOT: found your team's house here"));
    return b_;
}
/* a logo's bytes -> <exe folder>/<id>.rgba, the file hall_art reads (ART_OURS) */
static int ho_logo_file(const char *id, const unsigned char *logo, int n) {
    const int nc = n > 0 ? logo[0] : 0;
    if (nc < 1 || nc > 32 || n != 1 + 3 * nc + NET_LOGO_PX * NET_LOGO_PX) return 0;
    char nm[48], p[MAX_PATH + 64]; snprintf(nm, sizeof nm, "%s.rgba", id);
    FILE *fp = fopen(hm_dir_file(p, sizeof p, nm, ""), "wb");
    if (!fp) return 0;
    const uint32_t wh = NET_LOGO_PX;
    static unsigned char px[NET_LOGO_PX * NET_LOGO_PX * 4];
    for (int i = 0; i < NET_LOGO_PX * NET_LOGO_PX; i++) {
        const int v = logo[1 + 3 * nc + i];
        if (v >= nc) { px[i * 4] = px[i * 4 + 1] = px[i * 4 + 2] = px[i * 4 + 3] = 0; }
        else { px[i * 4] = logo[1 + 3 * v]; px[i * 4 + 1] = logo[2 + 3 * v]; px[i * 4 + 2] = logo[3 + 3 * v]; px[i * 4 + 3] = 255; }
    }
    int ok = fwrite("RGBA", 1, 4, fp) == 4 && fwrite(&wh, 4, 1, fp) == 1 && fwrite(&wh, 4, 1, fp) == 1 && fwrite(px, 1, sizeof px, fp) == sizeof px;
    fclose(fp);
    return ok;
}
/* the texture of a house's logo (0: none yet): its bytes come from the lobby once, then live in a file beside the exe */
static int ho_logo_tex(int house, int ver) {
    static struct { int house, ver, ok; } seen[16];
    if (house <= 0 || ver <= 0) return 0;
    int k = -1;
    for (int i = 0; i < 16; i++) if (seen[i].house == house) k = i;
    if (k < 0) { for (int i = 0; i < 16; i++) if (!seen[i].house) { k = i; break; } if (k < 0) k = house & 15; seen[k].house = house; seen[k].ver = 0; seen[k].ok = 0; }
    char id[24]; snprintf(id, sizeof id, "hall_logo_%d_%d", house % 100000, ver % 100000);
    if (seen[k].ver != ver || !seen[k].ok) {
        unsigned char b[NET_LOGO_MOST];
        const int n = net_house_logo(house, ver, b, sizeof b);
        if (!n || !ho_logo_file(id, b, n)) return 0;
        seen[k].ver = ver; seen[k].ok = 1;
    }
    int w = 0, h = 0;
    return hall_art(ART_OURS, id, &w, &h);
}
/* a picture file of the player's -> the logo's bytes in g_ho_logo: the whole picture fitted in 32 x 32 (each pixel the
 * average of its part), a plain background taken out (the four corners alike), at most 32 colours (median cut) */
static int g_ho_q_ch; static float (*g_ho_q_px)[4];
static int ho_q_cmp(const void *a, const void *b) { const float x = g_ho_q_px[*(const int *)a][g_ho_q_ch], y = g_ho_q_px[*(const int *)b][g_ho_q_ch]; return x < y ? -1 : x > y; }
static int ho_logo_make(const char *path) {
    int w = 0, h = 0;
    unsigned char *px = hall_art_decode_file(path, &w, &h);
    if (!px || w < 1 || h < 1) { free(px); return 0; }
    enum { N = NET_LOGO_PX };
    static float cell[N * N][4];
    const int side = w > h ? w : h, ox = (w - side) / 2, oy = (h - side) / 2, step = side > 1024 ? side / 512 : 1;
    for (int cy = 0; cy < N; cy++) for (int cx = 0; cx < N; cx++) {
        const int x0 = ox + cx * side / N, y0 = oy + cy * side / N;
        int x1 = ox + (cx + 1) * side / N, y1 = oy + (cy + 1) * side / N;
        if (x1 <= x0) x1 = x0 + 1;
        if (y1 <= y0) y1 = y0 + 1;
        double r = 0, g = 0, b = 0, a = 0; int cnt = 0;
        for (int y = y0; y < y1; y += step) for (int x = x0; x < x1; x += step) {
            cnt++;
            if (x < 0 || y < 0 || x >= w || y >= h) continue;      /* (beside a picture that is not square: nothing) */
            const unsigned char *q = px + ((size_t)y * w + x) * 4;
            r += q[0] * q[3]; g += q[1] * q[3]; b += q[2] * q[3]; a += q[3];
        }
        float *c = cell[cy * N + cx];
        c[3] = cnt ? (float)(a / cnt) : 0;
        if (a > 0) { c[0] = (float)(r / a); c[1] = (float)(g / a); c[2] = (float)(b / a); } else c[0] = c[1] = c[2] = 0;
    }
    free(px);
    static unsigned char out_[N * N];                    /* 1: a pixel of the logo */
    for (int i = 0; i < N * N; i++) out_[i] = cell[i][3] >= 110;
    {   /* a plain background: the corners alike and solid -> everything like them that touches the border goes */
        const int cn[4] = {0, N - 1, N * (N - 1), N * N - 1};
        float bg[3] = {0, 0, 0}; int same = 1;
        for (int k = 0; k < 4; k++) { if (cell[cn[k]][3] < 200) same = 0; for (int j = 0; j < 3; j++) bg[j] += cell[cn[k]][j] * 0.25f; }
        for (int k = 0; k < 4 && same; k++) { float d = 0; for (int j = 0; j < 3; j++) d += fabsf(cell[cn[k]][j] - bg[j]); if (d > 36) same = 0; }
        if (same) {
            static short st[N * N]; int sp = 0; static unsigned char seen[N * N]; memset(seen, 0, sizeof seen);
            for (int i = 0; i < N; i++) { const int e[4] = {i, N * (N - 1) + i, i * N, i * N + N - 1}; for (int k = 0; k < 4; k++) if (!seen[e[k]]) { seen[e[k]] = 1; st[sp++] = (short)e[k]; } }
            while (sp) {
                const int i = st[--sp]; float d = 0;
                for (int j = 0; j < 3; j++) d += fabsf(cell[i][j] - bg[j]);
                if (!out_[i] || d > 60) continue;
                out_[i] = 0;
                const int x = i % N, y = i / N, nb[4] = {x > 0 ? i - 1 : -1, x < N - 1 ? i + 1 : -1, y > 0 ? i - N : -1, y < N - 1 ? i + N : -1};
                for (int k = 0; k < 4; k++) if (nb[k] >= 0 && !seen[nb[k]]) { seen[nb[k]] = 1; st[sp++] = (short)nb[k]; }
            }
        }
    }
    static int ord[N * N]; int n = 0;
    for (int i = 0; i < N * N; i++) if (out_[i]) ord[n++] = i;
    if (n < 8) return 0;                                 /* (nothing to see) */
    struct { int a, n; } box[32]; int nb = 1; box[0].a = 0; box[0].n = n;
    g_ho_q_px = cell;
    while (nb < 32) {
        int best = -1, bch = 0; float brange = 4.0f;     /* (boxes of one colour are not cut) */
        for (int k = 0; k < nb; k++) {
            if (box[k].n < 2) continue;
            for (int ch = 0; ch < 3; ch++) {
                float lo = 1e9f, hi = -1e9f;
                for (int i = 0; i < box[k].n; i++) { const float v = cell[ord[box[k].a + i]][ch]; if (v < lo) lo = v; if (v > hi) hi = v; }
                if (hi - lo > brange) { brange = hi - lo; best = k; bch = ch; }
            }
        }
        if (best < 0) break;
        g_ho_q_ch = bch;
        qsort(ord + box[best].a, (size_t)box[best].n, sizeof ord[0], ho_q_cmp);
        const int half = box[best].n / 2;
        box[nb].a = box[best].a + half; box[nb].n = box[best].n - half; box[best].n = half; nb++;
    }
    unsigned char *o = g_ho_logo;
    o[0] = (unsigned char)nb;
    memset(o + 1 + 3 * nb, 255, N * N);
    for (int k = 0; k < nb; k++) {
        double c[3] = {0, 0, 0};
        for (int i = 0; i < box[k].n; i++) { const int id = ord[box[k].a + i]; for (int j = 0; j < 3; j++) c[j] += cell[id][j]; o[1 + 3 * nb + id] = (unsigned char)k; }
        for (int j = 0; j < 3; j++) { int v = box[k].n ? (int)(c[j] / box[k].n + 0.5) : 0; o[1 + 3 * k + j] = (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v); }
    }
    g_ho_logo_n = 1 + 3 * nb + N * N;
    char id[24]; snprintf(id, sizeof id, "hall_logo_p%d", ++g_ho_logo_prev);
    ho_logo_file(id, g_ho_logo, g_ho_logo_n);
    printf("menu: houses: a logo made from a picture: %d colours, %d of %d pixels\n", nb, n, N * N); fflush(stdout);
    return 1;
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
    if (g_ho_rename_until) {
        if (!open || g_ho_page != HO_RENAME) g_ho_rename_until = 0;
        else if (g_ho_known && g_ho.msg_n != g_ho_rename_msg && g_ho.msg[0]) {
            g_ho_rename_until = 0;
            if (!strcmp(g_ho.msg, "Nombre de la casa actualizado.")) g_ho_page = HO_MINE;
        } else if (now >= g_ho_rename_until) {
            g_ho_rename_until = 0;
            hs_toast(CT("El servidor no confirmó el cambio. Reintenta o pide que actualicen el servidor.",
                        "Rename unconfirmed. Retry or ask the lobby admin to update the server."), IM_COL32(255, 200, 90, 255));
        }
    }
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
    if ((g_ho_page == HO_PLACE || g_ho_page == HO_PICK || (g_ho_page == HO_FURN && !g_ho_shop)) && open && !in) g_cl_open = 0;
    /* an invitation that just came, in the town: the list opens by itself, once for each */
    if (g_ho_known && g_ho.ninv && g_ho.inv[0].house != g_ho_inv_seen && g_hm_view == 1 && g_hm_room == HM_TOWN && !g_cl_open && g_hm_door_to < 0) {
        g_ho_inv_seen = g_ho.inv[0].house;
        g_cl_open = 2; g_ho_page = HO_LIST; g_ho_row = 0; g_ho_top = 0; g_ho_shop = 0;
    }
    if (g_ho_logo_wait) {                                /* the picture's file, from the system's window */
        char path[1024];
        const int r = menu_pick_take(path, sizeof path);
        if (r) {
            g_ho_logo_wait = 0;
            if (r > 0 && ho_logo_make(path)) { g_cl_open = 2; g_ho_page = HO_LOGO; }
            else if (r > 0) hs_toast(CT("Esa imagen no se pudo leer. Prueba con un PNG o JPG (en Linux: BMP).", "That picture could not be read. Try a PNG or JPG (on Linux: BMP)."), IM_COL32(255, 160, 120, 255));
        }
    }
}
static void ho_open(const char *why) {
    g_cl_open = 2; g_ho_page = HO_LIST; g_ho_row = 0; g_ho_top = 0; g_ho_sure = 0; g_ho_shop = 0;
    ho_look();
    printf("menu: houses: the list opened (%s)\n", why); fflush(stdout);
}
static void ho_shop_open(const char *why) {             /* the FURNITURE SHOP: the furniture's list, to buy */
    ho_look();
    if (!g_hf_n) { hs_toast(CT("Los muebles todavía se están descargando: cierra y abre el juego", "The furniture is still downloading: close the game and open it again"), IM_COL32(255, 200, 90, 255)); return; }
    g_cl_open = 2; g_ho_page = HO_FURN; g_ho_row = 1; g_ho_top = 0; g_ho_sure = 0; g_ho_shop = 1;
    printf("menu: houses: the furniture shop opened (%s)\n", why); fflush(stdout);
}
static void ho_decor(const char *why) {
    if (g_hm_room < HM_HOUSE) return;
    if (!ho_here()) { ho_look(); hs_toast(CT("Un momento: la casa todavía está cargando", "One moment: the house is still loading"), IM_COL32(200, 210, 240, 255)); return; }
    if (!g_ho.v_may && g_ho.my_house == g_hm_house && g_hm_room == HM_HOUSE) {      /* (its own house, one member yet: "My house", to invite) */
        hs_toast(CT("La casa necesita 2 integrantes para decorar la sala: invita a alguien aquí", "The house needs 2 members to decorate this room: invite someone here"), IM_COL32(255, 200, 90, 255));
        g_cl_open = 2; g_ho_page = HO_MINE; g_ho_row = 0; g_ho_top = 0; g_ho_sure = 0; g_ho_shop = 0;
        return;
    }
    if (!g_ho.v_may) {
        hs_toast(g_ho.my_house != g_hm_house ? CT("Solo los que viven en esta casa la decoran", "Only those who live in this house decorate it")
                 : g_hm_room == HM_BROOM ? CT("Este cuarto es de otro integrante: solo él lo decora", "This room is another member's: only they decorate it")
                 : CT("La casa necesita 2 integrantes para decorar la sala: invita a alguien", "The house needs 2 members to decorate this room: invite someone"), IM_COL32(255, 200, 90, 255));
        return;
    }
    if (!g_hf_n) { hs_toast(CT("Los muebles todavía se están descargando: cierra y abre el juego", "The furniture is still downloading: close the game and open it again"), IM_COL32(255, 200, 90, 255)); return; }
    g_cl_open = 2; g_ho_page = HO_FURN; g_ho_row = 0; g_ho_top = 0; g_ho_sure = 0; g_ho_shop = 0;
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
static void ho_name_start(int page = HO_NAME);
static void ho_lot_a(int lot) {                         /* A at a lot's door */
    const int k = ho_lot_at(lot);
    if (!g_ho_known || g_ho.off) { ho_look(); hs_toast(g_ho_known ? CT("El servidor todavía no tiene casas", "The server has no houses yet") : CT("Preguntando al servidor...", "Asking the server..."), IM_COL32(255, 200, 90, 255)); return; }
    if (k >= 0) { ho_go_in(g_ho.lot[k].house); return; }
    if (g_ho.my_house) { hs_toast(CT("Tu equipo ya tiene casa. Para mudarte, sal primero de ella (Mi casa).", "Your team has a house already. To move, leave it first (My house)."), IM_COL32(255, 200, 90, 255)); return; }
    g_ho_lot = lot; g_ho_shop = 0; g_cl_open = 2; g_ho_sure = 0;
    ho_name_start();
    printf("menu: houses: founding a house on lot %d\n", lot); fflush(stdout);
}
static void ho_name_start(int page) {
    g_ho_page = page; g_ho_name[0] = 0; g_ho_typing = 1;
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
    if (g_ho_row == 0 && g_ho_shop) { g_ho_page = HO_LIST; g_ho_row = 0; g_ho_top = 0; return; }      /* (the shop's first row: the houses' list) */
    if (g_ho_row == 0) { g_ho_page = HO_PICK; g_ho_cx = (int)(g_hm_x / g_hm.ts); g_ho_cy = (int)(g_hm_y / g_hm.ts); return; }
    const HoPiece *q = &g_hf[g_ho_row - 1];
    if (g_ho_shop && q->price == 0) { hs_toast(CT("Ese mueble es gratis: colócalo dentro de tu casa con Y", "That piece is free: place it inside your house with Y"), IM_COL32(200, 230, 255, 255)); return; }
    if (g_ho_shop && ho_owned(q->id) > 0 && !ho_sure(500 + q->id)) { hs_toast(CT("Ya tienes uno. A otra vez para comprar otro.", "You have one already. A again to buy another."), IM_COL32(255, 220, 160, 255)); return; }
    if (q->price > 0 && (g_ho_shop || ho_owned(q->id) <= 0)) {
        if (g_ho.balance - g_ho.held < q->price) { hs_toast(CT("No te alcanzan las SotoCoins", "Not enough SotoCoins"), IM_COL32(255, 160, 120, 255)); return; }
        if (!ho_sure(100 + q->id)) { char t[120]; snprintf(t, sizeof t, CT("A otra vez: comprar %s por %d SotoCoins", "A again: buy %s for %d SotoCoins"), CT(q->es, q->en), q->price); hs_toast(t, IM_COL32(255, 220, 160, 255)); return; }
        net_house_op(NET_HOUSE_BUY, (uint32_t)q->id, 0, 0, "");
        g_ho_look_t = ImGui::GetTime() - 1.4;
        return;
    }
    g_ho_piece = g_ho_row - 1; g_ho_flip = 0; g_ho_page = HO_PLACE;
    g_ho_cx = (int)(g_hm_x / g_hm.ts); g_ho_cy = (int)(g_hm_y / g_hm.ts) + 1;
}
static int ho_mine_rows(void) { return g_ho.nmem + (g_ho.founder ? g_ho_ncand + 1 : 0) + 1; }      /* members, (founder) whom to invite, (founder) the logo, leave */
static int ho_mine_logo_row(void) { return g_ho.founder ? g_ho.nmem + g_ho_ncand : -1; }
static void ho_logo_pick(void) {
    g_ho_logo_wait = 1; menu_pick_file();
    hs_toast(CT("Elige la imagen del logo en la ventana que se abrió", "Choose the logo's picture in the window that opened"), IM_COL32(200, 230, 255, 255));
}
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
            else if (hid == 0) { if (g_ho.off) hs_toast(CT("El servidor todavía no tiene casas", "The server has no houses yet"), IM_COL32(255, 200, 90, 255)); else { g_ho_lot = 0; ho_name_start(); } }
            else ho_go_in(hid);
        }
        if ((down & BIT(B_X)) && hid < 0) net_house_op(NET_HOUSE_DECLINE, (uint32_t)g_ho.inv[-1 - hid].house, 0, 0, "");
        if ((down & BIT(B_Y)) && g_ho.my_house) { g_ho_page = HO_MINE; g_ho_row = 0; net_house_op(NET_HOUSE_LOOK, (uint32_t)g_ho.my_house, 0, 0, ""); }
        break; }
    case HO_RENAME:
    case HO_NAME:
        if (g_ho_typing && g_ct_on && g_ct_mode) { char q[sizeof g_ho_name * 2]; ct_text(q, sizeof q); snprintf(g_ho_name, sizeof g_ho_name, "%s", q); if (B_) { ct_stop("B (the house's name)"); g_ho_typing = 0; if (g_ho_page == HO_RENAME) g_ho_page = HO_MINE; else if (g_ho_lot) g_cl_open = 0; else g_ho_page = HO_LIST; } return 1; }
        if (B_) { if (g_ho_page == HO_RENAME) g_ho_page = HO_MINE; else if (g_ho_lot) g_cl_open = 0; else g_ho_page = HO_LIST; return 1; }
        if (g_ho_rename_until) return 1;
        if (g_ho_page == HO_NAME) g_ho_colour = (g_ho_colour + dx + 8) % 8;
        if (down & BIT(B_X)) ho_name_start(g_ho_page);
        if (A_) {
            if (strlen(g_ho_name) < 3) hs_toast(CT("Escribe el nombre de la casa (3 letras o más): X para escribir", "Type the house's name (3 letters or more): X to type"), IM_COL32(255, 200, 90, 255));
            else if (g_ho_page == HO_RENAME) {
                net_house_op(NET_HOUSE_RENAME, g_ho.my_house, 0, 0, g_ho_name);
                g_ho_rename_msg = g_ho.msg_n;
                g_ho_rename_until = ImGui::GetTime() + 5.0;
            }
            else { net_house_op(NET_HOUSE_FOUND, (uint32_t)g_ho_colour, (uint32_t)g_ho_lot, 0, g_ho_name); g_ho_page = HO_LIST; g_ho_row = 0; if (g_ho_lot) g_cl_open = 0; g_ho_lot = 0; g_ho_look_t = ImGui::GetTime() - 1.4; }
        }
        break;
    case HO_MINE: {
        if (g_ho.founder && (down & BIT(B_Y))) { ho_name_start(HO_RENAME); return 1; }
        const int n = ho_mine_rows();
        if (B_) { g_ho_page = HO_LIST; g_ho_row = 0; return 1; }
        g_ho_row = (g_ho_row + dy + n) % n;
        if (g_ho_row < g_ho.nmem) {
            if ((down & BIT(B_X)) && g_ho.founder && g_ho.mem[g_ho_row].slot != g_ho.my_slot) {
                if (ho_sure(200 + g_ho_row)) net_house_op(NET_HOUSE_KICK, (uint32_t)g_ho.mem[g_ho_row].slot, 0, 0, "");
                else hs_toast(CT("X otra vez: sacarlo de la casa", "X again: take them out of the house"), IM_COL32(255, 200, 90, 255));
            }
        } else if (g_ho_row == ho_mine_logo_row()) {
            if (A_) ho_logo_pick();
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
        if ((down & BIT(B_Y)) && g_ho.my_house) { g_ho_page = HO_MINE; g_ho_row = 0; net_house_op(NET_HOUSE_LOOK, (uint32_t)g_ho.my_house, 0, 0, ""); }
        break; }
    case HO_LOGO:
        if (B_) { g_ho_page = HO_MINE; g_ho_row = 0; return 1; }
        if (down & BIT(B_X)) ho_logo_pick();
        if (A_ && g_ho_logo_n) { net_house_logo_send(g_ho_logo, g_ho_logo_n); g_ho_page = HO_MINE; g_ho_row = 0; g_ho_look_t = ImGui::GetTime() - 1.4; }
        break;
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
static ImU32 ho_mix(ImU32 c, int r, int g, int b, float t) {      /* c towards (r, g, b) */
    const int cr = (int)(c & 255), cg = (int)(c >> 8 & 255), cb = (int)(c >> 16 & 255);
    return IM_COL32((int)(cr + (r - cr) * t), (int)(cg + (g - cg) * t), (int)(cb + (b - cb) * t), 255);
}
/* one house front in a rectangle of the screen (a lot of the town, or the logo page's sample): the team's colour on its
 * roof, its logo (or its first letter) on a plaque over the door */
static void ho_house_draw(ImDrawList *dl, ImFont *f, ImVec2 a, ImVec2 b, int colour, const char *name, int logo_tex, int open_) {
    const float u = (b.x - a.x) / 112.0f, cx = (a.x + b.x) * 0.5f;
    const ImU32 c = k_ho_col[colour & 7], wall = ho_mix(c, 250, 244, 230, 0.72f), roof = ho_mix(c, 20, 16, 30, 0.25f), dark = ho_mix(c, 20, 16, 30, 0.72f);
    dl->AddRectFilled(ImVec2(a.x + 4 * u, a.y + 30 * u), ImVec2(b.x - 4 * u, b.y), wall);
    for (int k = 1; k < 5; k++) dl->AddLine(ImVec2(a.x + 4 * u, a.y + (30 + k * 10) * u), ImVec2(b.x - 4 * u, a.y + (30 + k * 10) * u), ho_mix(wall, 0, 0, 0, 0.08f), u);
    dl->AddRect(ImVec2(a.x + 4 * u, a.y + 30 * u), ImVec2(b.x - 4 * u, b.y), dark, 0, 0, u);
    const ImVec2 rf[4] = {ImVec2(a.x - 1 * u, a.y + 32 * u), ImVec2(a.x + 14 * u, a.y + 4 * u), ImVec2(b.x - 14 * u, a.y + 4 * u), ImVec2(b.x + 1 * u, a.y + 32 * u)};
    dl->AddConvexPolyFilled(rf, 4, roof);
    for (int k = 1; k < 4; k++) dl->AddLine(ImVec2(a.x + (14 - k * 3.75f) * u, a.y + (4 + k * 7) * u), ImVec2(b.x - (14 - k * 3.75f) * u, a.y + (4 + k * 7) * u), ho_mix(roof, 0, 0, 0, 0.25f), u);
    dl->AddPolyline(rf, 4, dark, ImDrawFlags_Closed, u);
    for (int k = 0; k < 2; k++) {                        /* the windows: lit when the house is open (2 members) */
        ImVec2 w0(k ? b.x - 34 * u : a.x + 14 * u, b.y - 36 * u), w1(w0.x + 20 * u, w0.y + 20 * u);
        dl->AddRectFilled(w0, w1, open_ ? IM_COL32(255, 222, 130, 255) : IM_COL32(70, 80, 104, 255));
        dl->AddLine(ImVec2((w0.x + w1.x) * 0.5f, w0.y), ImVec2((w0.x + w1.x) * 0.5f, w1.y), dark, u); dl->AddLine(ImVec2(w0.x, (w0.y + w1.y) * 0.5f), ImVec2(w1.x, (w0.y + w1.y) * 0.5f), dark, u);
        dl->AddRect(w0, w1, dark, 0, 0, u);
    }
    dl->AddRectFilled(ImVec2(cx - 9 * u, b.y - 26 * u), ImVec2(cx + 9 * u, b.y), IM_COL32(110, 70, 40, 255));      /* the door */
    dl->AddRect(ImVec2(cx - 9 * u, b.y - 26 * u), ImVec2(cx + 9 * u, b.y), dark, 0, 0, u);
    dl->AddCircleFilled(ImVec2(cx + 5 * u, b.y - 12 * u), 1.6f * u, IM_COL32(240, 210, 90, 255));
    ImVec2 p0(cx - 18 * u, a.y + 8 * u), p1(cx + 18 * u, a.y + 44 * u);      /* the plaque: the logo */
    dl->AddRectFilled(p0, p1, IM_COL32(250, 246, 236, 255), 2 * u);
    dl->AddRect(p0, p1, dark, 2 * u, 0, u);
    if (logo_tex) dl->AddImage((ImTextureID)(intptr_t)logo_tex, ImVec2(cx - 16 * u, a.y + 10 * u), ImVec2(cx + 16 * u, a.y + 42 * u));
    else {
        char l[8] = {0}; int n = 0;                      /* (no logo yet: the name's first letter) */
        while (name && name[n] && n < 4) { l[n] = name[n]; n++; if (((unsigned char)name[n] & 0xC0) != 0x80) break; }
        const float s = 24 * u; dl->AddText(f, s, ImVec2(cx - hs_w(f, s, l) * 0.5f, a.y + 26 * u - s * 0.5f), c, l);
    }
}
static void ho_lots_draw(ImDrawList *dl, ImFont *f, ImVec2 o, float z) {
    const HmRoom &R = g_hmr[HM_TOWN];
    for (int lot = 1; lot <= HM_LOTS; lot++) {
        if (R.lot[lot][2] <= R.lot[lot][0]) continue;
        ImVec2 a(o.x + R.lot[lot][0] * z, o.y + R.lot[lot][1] * z), b(o.x + R.lot[lot][2] * z, o.y + R.lot[lot][3] * z);
        const int k = ho_lot_at(lot), li = k >= 0 ? ho_list_at(g_ho.lot[k].house) : -1;
        if (li >= 0) { ho_house_draw(dl, f, a, b, g_ho.list[li].colour, g_ho.list[li].name, ho_logo_tex(g_ho.lot[k].house, g_ho.lot[k].logo), g_ho.list[li].members >= 2); continue; }
        if (!g_ho_known || g_ho.off) continue;
        const float cx = (a.x + b.x) * 0.5f, cy = (a.y + b.y) * 0.5f, u = z;      /* a free lot: its sign */
        const char *t = CT("LOTE LIBRE", "FREE LOT"); const float s = 9 * u, tw = hs_w(f, s, t);
        dl->AddLine(ImVec2(cx, cy), ImVec2(cx, cy + 16 * u), IM_COL32(110, 76, 44, 255), 2 * u);
        dl->AddRectFilled(ImVec2(cx - tw * 0.5f - 3 * u, cy - 8 * u), ImVec2(cx + tw * 0.5f + 3 * u, cy + 5 * u), IM_COL32(250, 240, 214, 255), u);
        dl->AddRect(ImVec2(cx - tw * 0.5f - 3 * u, cy - 8 * u), ImVec2(cx + tw * 0.5f + 3 * u, cy + 5 * u), IM_COL32(110, 76, 44, 255), u, 0, u);
        dl->AddText(f, s, ImVec2(cx - tw * 0.5f, cy - 6.5f * u), IM_COL32(40, 120, 60, 255), t);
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
    const char *title = g_ho_page == HO_FURN ? (g_ho_shop ? CT("MUEBLERÍA", "FURNITURE SHOP") : CT("MUEBLES", "FURNITURE")) : g_ho_page == HO_MINE ? CT("MI CASA", "MY HOUSE") : g_ho_page == HO_LOGO ? CT("EL LOGO DE LA CASA", "THE HOUSE'S LOGO") : g_ho_page == HO_NAME && g_ho_lot ? CT("FUNDAR UNA CASA", "FOUND A HOUSE") : "LAS CASAS";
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
        dl->AddText(f, H * 0.022f, ImVec2(x0, top - H * 0.035f), dim, CT("Las casas están en el barrio de abajo: camina a su puerta y presiona A. Un lote con LOTE LIBRE: A para fundar ahí.", "The houses stand in the neighbourhood below: walk to a door and press A. A lot that says FREE LOT: A founds one there."));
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
        if (g_ho.my_house) hs_button(dl, f, bs, &bx, by, "Y", CT("Mi casa: integrantes, invitar, logo", "My house: members, invite, logo"));
        hs_button(dl, f, bs, &bx, by, "B", CT("Cerrar", "Close"));
    } else if (g_ho_page == HO_NAME || g_ho_page == HO_RENAME) {
        hs_text(dl, F, H * 0.034f, ImVec2(x0, top), gold, CT("EL NOMBRE DE LA CASA", "THE HOUSE'S NAME"));
        ImVec2 a(x0, top + H * 0.07f), b(x1, top + H * 0.15f);
        dl->AddRectFilled(a, b, IM_COL32(16, 14, 30, 255), H * 0.012f); dl->AddRect(a, b, g_ho_typing ? gold : dim, H * 0.012f, 0, H * 0.003f);
        snprintf(t, sizeof t, "%s%s", g_ho_name, g_ho_typing && fmod(ImGui::GetTime(), 1.0) < 0.5 ? "_" : "");
        hs_text(dl, f, H * 0.04f, ImVec2(a.x + H * 0.02f, (a.y + b.y - H * 0.04f) * 0.5f), white, g_ho_name[0] || g_ho_typing ? t : CT("Casa ...", "House ..."));
        dl->AddText(f, H * 0.024f, ImVec2(x0, b.y + H * 0.02f), dim, g_ho_typing ? CT("Escribe con el teclado (por ejemplo: Casa Legacy) y presiona ENTER.", "Type with the keyboard (for example: Casa Legacy) and press ENTER.") : g_ho_page == HO_RENAME ? CT("X para volver a escribir", "Press X to type again") : CT("X: escribir otra vez.  Izquierda / derecha: el color de la casa.", "X: type again.  Left / right: the house's colour."));
        if (g_ho_page == HO_RENAME) {
            if (g_ho_rename_until) {
                hs_text(dl, f, H * 0.026f, ImVec2(x0, b.y + H * 0.09f), gold, CT("Guardando...", "Saving..."));
            } else if (!g_ho_typing) {
                hs_button(dl, f, bs, &bx, by, "A", CT("Guardar", "Save"));
                hs_button(dl, f, bs, &bx, by, "X", CT("Escribir", "Type"));
            }
            hs_button(dl, f, bs, &bx, by, "B", CT("Cancelar", "Cancel"));
            return;
        }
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
            } else if (row == ho_mine_logo_row()) {
                ho_row_box(dl, a, b, on, IM_COL32(120, 200, 255, 255));
                dl->AddText(f, s, ImVec2(a.x + rh * 0.4f, ty), IM_COL32(170, 220, 255, 255), CT("PONER EL LOGO DE LA CASA (una imagen de tu PC)", "PUT THE HOUSE'S LOGO (a picture of your PC)"));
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
        hs_button(dl, f, bs, &bx, by, "A", g_ho_row < g_ho.nmem ? "-" : g_ho_row == ho_mine_logo_row() ? CT("Elegir la imagen", "Choose the picture") : g_ho_row < n - 1 ? CT("Invitar", "Invite") : CT("Salir de la casa", "Leave the house"));
        if (g_ho.founder) hs_button(dl, f, bs, &bx, by, "Y", CT("Cambiar nombre", "Rename"));
        if (g_ho.founder && g_ho_row < g_ho.nmem && g_ho.mem[g_ho_row].slot != g_ho.my_slot) hs_button(dl, f, bs, &bx, by, "X", CT("Sacarlo", "Take out"));
        hs_button(dl, f, bs, &bx, by, "B", CT("Volver", "Back"));
    } else if (g_ho_page == HO_LOGO) {                    /* the logo made from the picture: as it is, and on the house */
        char id[24]; snprintf(id, sizeof id, "hall_logo_p%d", g_ho_logo_prev);
        int lw = 0, lh = 0; const int tex = hall_art(ART_OURS, id, &lw, &lh);
        hs_text(dl, f, H * 0.024f, ImVec2(x0, top - H * 0.02f), dim, CT("Así queda tu imagen como logo (32 x 32 puntos, hasta 32 colores). Si no te gusta, prueba con otra.", "This is your picture as a logo (32 x 32 dots, up to 32 colours). Not happy? Try another one."));
        const float bx_ = H * 0.36f; ImVec2 a(x0, top + H * 0.05f), b(a.x + bx_, a.y + bx_);
        for (int yy = 0; yy < 8; yy++) for (int xx = 0; xx < 8; xx++) dl->AddRectFilled(ImVec2(a.x + xx * bx_ / 8, a.y + yy * bx_ / 8), ImVec2(a.x + (xx + 1) * bx_ / 8, a.y + (yy + 1) * bx_ / 8), (xx + yy) & 1 ? IM_COL32(60, 60, 76, 255) : IM_COL32(78, 78, 96, 255));
        if (tex) dl->AddImage((ImTextureID)(intptr_t)tex, a, b);
        dl->AddRect(a, b, gold, 0, 0, H * 0.003f);
        const float hw = H * 0.42f; ImVec2 ha(x1 - hw, top + H * 0.08f), hb(x1, top + H * 0.08f + hw * 80.0f / 112.0f);
        dl->AddRectFilled(ImVec2(ha.x - H * 0.02f, ha.y - H * 0.03f), ImVec2(hb.x + H * 0.02f, hb.y + H * 0.02f), IM_COL32(74, 150, 86, 255), H * 0.01f);
        ho_house_draw(dl, f, ha, hb, g_ho.v_colour, g_ho.v_name, tex, 1);
        hs_text(dl, f, H * 0.022f, ImVec2(x0, b.y + H * 0.03f), white, CT("Consejo: un logo sencillo, cuadrado y con fondo liso se ve mejor.", "Tip: a simple, square logo on a plain background looks best."));
        hs_button(dl, f, bs, &bx, by, "A", CT("Usar este logo", "Use this logo")); hs_button(dl, f, bs, &bx, by, "X", CT("Otra imagen", "Another picture")); hs_button(dl, f, bs, &bx, by, "B", CT("Cancelar", "Cancel"));
    } else {                                             /* HO_FURN: the catalog */
        int aw = 0, ah = 0; const int tex = hall_art(ART_OURS, "hall_furn", &aw, &ah);
        const int n = g_hf_n + 1, COLS = 2, MV = 8; const float rh = H * 0.075f, cwid = (x1 - x0) / COLS;
        if (g_ho_row >= n) g_ho_row = n - 1;
        const int page0 = (g_ho_row / (MV * COLS)) * MV * COLS;
        dl->AddText(f, H * 0.022f, ImVec2(x0, top - H * 0.035f), dim, g_ho_shop ? CT("Aquí compras muebles. Para ponerlos: entra a tu casa y presiona Y. Lo que compras es tuyo aunque cambies de casa.", "Buy furniture here. To place it: go into your house and press Y. What you buy stays yours even if you change house.") : g_hm_room == HM_BROOM ? CT("Tu cuarto: solo tú lo decoras. Lo que compras es tuyo aunque cambies de casa.", "Your room: only you decorate it. What you buy stays yours even if you change house.") : CT("La sala: la decoran todos los de la casa. Lo que compras es tuyo aunque cambies de casa.", "The common room: every member decorates it. What you buy stays yours even if you change house."));
        for (int k = 0; k < MV * COLS && page0 + k < n; k++) {
            const int row = page0 + k, on = row == g_ho_row;
            ImVec2 a(x0 + (k / MV) * cwid, top + rh * (k % MV)), b(a.x + cwid - H * 0.012f, a.y + rh * 0.9f);
            const float s = H * 0.025f, ty = (a.y + b.y - s) * 0.5f;
            if (click && mp.x >= a.x && mp.x <= b.x && mp.y >= a.y && mp.y <= b.y) { if (on) ho_keys(BIT(B_A)); else g_ho_row = row; }
            if (row == 0 && g_ho_shop) { ho_row_box(dl, a, b, on, IM_COL32(120, 200, 255, 255)); dl->AddText(f, s, ImVec2(a.x + rh * 1.1f, ty), IM_COL32(170, 220, 255, 255), CT("LAS CASAS: lista e invitaciones", "THE HOUSES: list and invitations")); continue; }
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
        hs_button(dl, f, bs, &bx, by, "A", !q ? (g_ho_shop ? CT("Ver las casas", "See the houses") : CT("Recoger", "Pick up")) : q->price > 0 && (g_ho_shop || ho_owned(q->id) <= 0) ? CT("Comprar", "Buy") : g_ho_shop ? CT("Gratis", "Free") : CT("Colocar", "Place"));
        if (g_ho.my_house) hs_button(dl, f, bs, &bx, by, "Y", CT("Mi casa: integrantes, invitar, logo", "My house: members, invite, logo"));
        hs_button(dl, f, bs, &bx, by, "B", CT("Cerrar", "Close"));
    }
}
