/* hall_map.inc - (2026-12-14, owner: "the Ranked Room as a 2D pixel-art map where everyone walks, and to play you go to a
 * station and sit, as in Gather") the Ranked Room's second view. Included by menu.cpp before draw_hall_screen.
 *
 * The map is only another view of the same room: sitting, the line, watching, ready, challenges and moneymatches are the
 * same NET_HALL_* operations as the list's (hs_station_a, hs_member_a). Only the positions are new on the network
 * (net_hall_walk_send / net_hall_walk_get, lobby 3.6 HALL_POS / HALL_WALK). Seated players and the ones in a line are drawn
 * at their station from NetHall (the lobby decides), the others where they walk, or at the entrance (a game showing the
 * list, an older game).
 *
 * Its files come from the server beside the exe (scripts/run.py fetch_server_media; tools/hall_map/bake.py makes them from
 * LimeZu's "Modern Interiors", limezu.itch.io): hall_map_lo.rgba (under the players), hall_map_hi.rgba (over them),
 * hall_chars.rgba (the looks: 64 px a row, idle and walk, 6 frames per direction: right, up, left, down) and hall_map.map
 * (text: the solid tiles and the spots). Without them the ZL button is not there and the list is all there is.
 * The choices (view, look, the explanation seen) are kept in config\hall_map.txt. */

extern "C" int menu_shop_open(void);                    /* shop_screen.inc */
extern "C" int menu_tourney_open(void);                 /* tourney_screen.inc */

enum { HM_STATIONS = 30, HM_PLACES = 8, HM_SEEN = 128 };
enum { HM_NONE = 0, HM_SEAT, HM_BENCH, HM_PLACE, HM_PLAYER };
static struct {
    int ok, w, h, ts, chars;
    char solid[128 * 128];
    struct { int on, tvx, tvy, s1x, s1y, s2x, s2y, bx, by, bx0, bx1; } st[HM_STATIONS + 1];
    struct { char name[16]; int x, y; } pl[HM_PLACES]; int npl;
    int ex, ey;
} g_hm;
static ULONGLONG g_hm_try;                              /* when the files were last looked for */
static float g_hm_x = -1, g_hm_y = -1;                  /* this player's feet on the map (px) */
static int g_hm_dir = 3, g_hm_walking, g_hm_avatar = -1, g_hm_intro_seen;
static ULONGLONG g_hm_sent_t; static int g_hm_sent_x = -1, g_hm_sent_y = -1, g_hm_sent_look = -1, g_hm_sent_av = -1;
static int g_hm_was_state = -1;                         /* this player's NET_HP_* last frame (to stand it up in front of its seat) */
static ULONGLONG g_hm_tick_t;                          /* hm_tick's last run (a pop-up over the map stops it: not walking then) */
static int g_hm_last_st, g_hm_last_side;                /* the station it sat at (side 1 / 2) or waited at (side 0) */
static struct { int kind, station, side, place; uint32_t ip; char label[96]; } g_hm_near;      /* what A does now */
static struct { uint32_t ip; float x, y; int look, av; double t; } g_hm_show[NET_HALL_MEMBERS];      /* the others, smoothed */
static int g_hm_nshow;
static uint32_t g_hm_chat_from;                         /* chat lines above this number are shown as bubbles */
static struct { uint32_t seq; double t; char name[33]; char text[100]; } g_hm_bub[12];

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
    fprintf(f, "view=%s\navatar=%d\nintro=%d\n", g_hm_view == 1 ? "map" : "list", g_hm_avatar, g_hm_intro_seen);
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
    }
    fclose(f);
}
static int hm_load(void) {                              /* hall_map.map and the three pictures beside the exe: 1 = all there */
    char p[MAX_PATH + 64];
    static const char *const need[3] = {"hall_map_lo.rgba", "hall_map_hi.rgba", "hall_chars.rgba"};
    for (int i = 0; i < 3; i++) { FILE *t = fopen(hm_dir_file(p, sizeof p, need[i], ""), "rb"); if (!t) return 0; fclose(t); }
    FILE *f = fopen(hm_dir_file(p, sizeof p, "hall_map.map", ""), "r");
    if (!f) return 0;
    memset(&g_hm, 0, sizeof g_hm);
    char line[512]; int row = 0, good = 0;
    while (fgets(line, sizeof line, f)) {
        int a[11];
        if (!strncmp(line, "hallmap 1", 9)) good = 1;
        else if (sscanf(line, "size %d %d %d", &a[0], &a[1], &a[2]) == 3) { g_hm.w = a[0]; g_hm.h = a[1]; g_hm.ts = a[2]; }
        else if (sscanf(line, "chars %d", &a[0]) == 1) g_hm.chars = a[0];
        else if (!strncmp(line, "row ", 4) && g_hm.w > 0 && g_hm.w <= 128 && row < g_hm.h && row < 128) {
            for (int x = 0; x < g_hm.w; x++) g_hm.solid[row * g_hm.w + x] = line[4 + x] != '.';
            row++;
        }
        else if (sscanf(line, "station %d %d %d %d %d %d %d %d %d %d %d", &a[0], &a[1], &a[2], &a[3], &a[4], &a[5], &a[6], &a[7], &a[8], &a[9], &a[10]) == 11 && a[0] >= 1 && a[0] <= HM_STATIONS) {
            g_hm.st[a[0]].on = 1; g_hm.st[a[0]].tvx = a[1]; g_hm.st[a[0]].tvy = a[2]; g_hm.st[a[0]].s1x = a[3]; g_hm.st[a[0]].s1y = a[4];
            g_hm.st[a[0]].s2x = a[5]; g_hm.st[a[0]].s2y = a[6]; g_hm.st[a[0]].bx = a[7]; g_hm.st[a[0]].by = a[8]; g_hm.st[a[0]].bx0 = a[9]; g_hm.st[a[0]].bx1 = a[10];
        }
        else if (!strncmp(line, "place ", 6) && g_hm.npl < HM_PLACES) {
            char nm[16];
            if (sscanf(line + 6, "%15s %d %d", nm, &a[0], &a[1]) == 3) { snprintf(g_hm.pl[g_hm.npl].name, sizeof g_hm.pl[0].name, "%s", nm); g_hm.pl[g_hm.npl].x = a[0]; g_hm.pl[g_hm.npl].y = a[1]; g_hm.npl++; }
        }
        else if (sscanf(line, "entry %d %d", &a[0], &a[1]) == 2) { g_hm.ex = a[0]; g_hm.ey = a[1]; }
    }
    fclose(f);
    int stations = 0; for (int i = 1; i <= HM_STATIONS; i++) stations += g_hm.st[i].on;
    g_hm.ok = good && g_hm.w > 0 && g_hm.w <= 128 && g_hm.h > 0 && g_hm.h <= 128 && row == g_hm.h && g_hm.ts > 0 && g_hm.chars > 0 && stations > 0 && g_hm.ex > 0;
    printf("menu: hall map: %s (%dx%d tiles, %d stations, %d places, %d looks)\n", g_hm.ok ? "ready" : "its file is not right", g_hm.w, g_hm.h, stations, g_hm.npl, g_hm.chars); fflush(stdout);
    return g_hm.ok;
}
static int hm_ready(void) {
    hm_config_load();
    if (g_hm.ok) return 1;
    ULONGLONG now = GetTickCount64();
    if (g_hm_try && now - g_hm_try < 3000) return 0;   /* (run.py fetches them in the background: looked for again every 3 s) */
    g_hm_try = now;
    return hm_load();
}
static void hm_set_view(int map, const char *why) {
    if (map && !hm_ready()) return;
    g_hm_view = map ? 1 : 0;
    if (!map && g_hm_sent_look != 0xFF) { net_hall_walk_send(0, 0, 0xFF, 0); g_hm_sent_look = 0xFF; }      /* (off the others' maps) */
    if (map && !g_hm_intro_seen) g_hm_intro = 1;
    hm_config_save();
    printf("menu: hall screen: %s view (%s)\n", map ? "map" : "list", why); fflush(stdout);
}
static int hm_solid(float x, float y) {
    if (x < 0 || y < 0) return 1;
    int tx = (int)(x / g_hm.ts), ty = (int)(y / g_hm.ts);
    if (tx >= g_hm.w || ty >= g_hm.h) return 1;
    return g_hm.solid[ty * g_hm.w + tx];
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
static int hm_avatar_of(uint32_t ip) { return g_hm.chars > 0 ? (int)((ip * 2654435761u) >> 16) % g_hm.chars : 0; }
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
    if (!strcmp(name, "ranking")) return "Live RANKING (in the browser)";
    if (!strcmp(name, "tourney")) return "TOURNAMENTS";
    if (!strcmp(name, "replays")) return "REPLAYS";
    if (!strcmp(name, "mirror")) return "Choose your look";
    return name;
}
static const char *hm_place_title(const char *name) {
    if (!strcmp(name, "shop")) return "SHOP";
    if (!strcmp(name, "ranking")) return "RANKING";
    if (!strcmp(name, "tourney")) return "TOURNAMENTS";
    if (!strcmp(name, "replays")) return "REPLAYS";
    if (!strcmp(name, "mirror")) return "MIRROR";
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
static const NetHallMember *hm_member(const NetHall *h, uint32_t ip) {
    for (int i = 0; i < h->nmembers; i++) if (h->members[i].ip == ip) return &h->members[i];
    return NULL;
}
static void hm_send(const NetHall *h, int force) {     /* this player's walker, at most 8 times a second (once a second still) */
    (void)h;
    ULONGLONG now = GetTickCount64();
    int look = (g_hm_dir & 3) | (g_hm_walking ? 4 : 0), x = (int)g_hm_x, y = (int)g_hm_y;
    int changed = x != g_hm_sent_x || y != g_hm_sent_y || look != g_hm_sent_look || g_hm_avatar != g_hm_sent_av;
    if (!force && !(changed && now - g_hm_sent_t >= 125) && now - g_hm_sent_t < 1000) return;
    net_hall_walk_send(x, y, look, g_hm_avatar);
    g_hm_sent_t = now; g_hm_sent_x = x; g_hm_sent_y = y; g_hm_sent_look = look; g_hm_sent_av = g_hm_avatar;
}
static int hm_a_not_play(void) { return g_hm_view == 1 && g_hm.ok && (g_hm_near.kind == HM_NONE || g_hm_near.kind == HM_PLACE); }
/* the map's keys: called by hall_screen_tick instead of the list's (after every pop-up, before Y / X / R / L / - / B) */
static void hm_tick(const NetHall *h, uint64_t b, uint64_t down, int can) {
    if (g_hm_avatar < 0 || g_hm_avatar >= g_hm.chars) { g_hm_avatar = hm_avatar_of(h->me); hm_config_save(); }
    if (g_hm_x < 0) hm_place_free((float)g_hm.ex, (float)g_hm.ey);
    int sitting = h->state != NET_HP_FREE;
    if (sitting) {                                      /* (where: to stand up in front of it) */
        for (int s = 0; s < h->nstations; s++) {
            const NetHallStation *st = &h->stations[s];
            if (st->p1 == h->me || st->p2 == h->me) { g_hm_last_st = st->number; g_hm_last_side = st->p1 == h->me ? 1 : 2; }
            else if (hall_me_in_line(h, st)) { g_hm_last_st = st->number; g_hm_last_side = 0; }
        }
    }
    if (g_hm_was_state >= 0 && g_hm_was_state != NET_HP_FREE && !sitting && g_hm_last_st >= 1 && g_hm_last_st <= HM_STATIONS && g_hm.st[g_hm_last_st].on) {
        float fx = g_hm_x, fy = g_hm_y;                 /* (stood up: in front of where it was) */
        hm_front_of(g_hm_last_st, g_hm_last_side, &fx, &fy);
        hm_place_free(fx, fy);
    }
    g_hm_was_state = h->state;
    g_hm_walking = 0; g_hm_tick_t = GetTickCount64();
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
        for (int i = 0; i < g_hm_nshow; i++) {
            const NetHallMember *m = hm_member(h, g_hm_show[i].ip);
            if (!m || m->ip == h->me || m->state != NET_HP_FREE) continue;
            float d = sqrtf((g_hm_x - g_hm_show[i].x) * (g_hm_x - g_hm_show[i].x) + (g_hm_y - g_hm_show[i].y) * (g_hm_y - g_hm_show[i].y));
            if (d < 22.0f && d < best + 8) { best = d; g_hm_near.kind = HM_PLAYER; g_hm_near.ip = m->ip; }
        }
    }
    if (g_hm_near.kind == HM_SEAT || g_hm_near.kind == HM_BENCH) hm_station_label(h, g_hm_near.station, g_hm_near.label, sizeof g_hm_near.label);
    else if (g_hm_near.kind == HM_PLACE) snprintf(g_hm_near.label, sizeof g_hm_near.label, "%s", hm_place_label(g_hm.pl[g_hm_near.place].name));
    else if (g_hm_near.kind == HM_PLAYER) {
        const NetHallMember *m = hm_member(h, g_hm_near.ip);
        if (h->to == g_hm_near.ip || (h->mm_known && h->mm_mine.who == g_hm_near.ip)) snprintf(g_hm_near.label, sizeof g_hm_near.label, "Take back the challenge");
        else snprintf(g_hm_near.label, sizeof g_hm_near.label, "Challenge %.32s", m ? m->name : "?");
    }
    if (!(down & BIT(B_A))) return;
    if (h->state == NET_HP_MATCHED && !net_hall_ready()) return;      /* (A is the rematch there: hall_screen_tick) */
    switch (g_hm_near.kind) {
    case HM_SEAT: case HM_BENCH: hs_station_a(h, g_hm_near.station, can); break;
    case HM_PLAYER: { const NetHallMember *m = hm_member(h, g_hm_near.ip); if (m) hs_member_a(h, m, can); break; }
    case HM_PLACE: {
        const char *nm = g_hm.pl[g_hm_near.place].name;
        printf("menu: hall map: A at the %s\n", nm); fflush(stdout);
        if (!strcmp(nm, "mirror")) { g_hm_av_open = 1; g_hm_av_at = g_hm_avatar; }
        else if (!strcmp(nm, "shop")) menu_shop_open();
        else if (!strcmp(nm, "tourney")) menu_tourney_open();
        else if (!strcmp(nm, "replays")) {
            if (h->state == NET_HP_FREE) { hall_screen_show(0, "the Replays screen"); rs_show(1, "the map's replays"); }
            else hs_toast("Leave your station or line first (B), then the replays", IM_COL32(255, 200, 90, 255));
        }
        else if (!strcmp(nm, "ranking")) {
            static const char *url = "https://sotosmashclub.com/ladder";
#ifdef _WIN32
            ShellExecuteA(NULL, "open", url, NULL, NULL, SW_SHOWNORMAL);
#else
            SDL_OpenURL(url);
#endif
            hs_toast("The live ranking opened in your browser", IM_COL32(255, 191, 64, 255));
        }
        break; }
    default: break;
    }
}
/* the look picker and the first-time explanation: their own keys (1 = taken) */
static int hm_popup_keys(const NetHall *h, uint64_t down) {
    (void)h;
    if (g_hm_intro) {
        if (down & (BIT(B_A) | BIT(B_B) | BIT(B_PLUS))) { g_hm_intro = 0; g_hm_intro_seen = 1; hm_config_save(); }
        return 1;
    }
    if (!g_hm_av_open) return 0;
    const int cols = 10, n = g_hm.chars > 0 ? g_hm.chars : 1;
    if (down & BIT(B_LEFT)) g_hm_av_at = (g_hm_av_at + n - 1) % n;
    if (down & BIT(B_RIGHT)) g_hm_av_at = (g_hm_av_at + 1) % n;
    if (down & BIT(B_UP)) g_hm_av_at = (g_hm_av_at + n - cols) % n;
    if (down & BIT(B_DOWN)) g_hm_av_at = (g_hm_av_at + cols) % n;
    if (g_hm_av_at < 0 || g_hm_av_at >= n) g_hm_av_at = 0;
    if (down & BIT(B_A)) { g_hm_avatar = g_hm_av_at; g_hm_av_open = 0; hm_config_save(); hm_send(h, 1); printf("menu: hall map: look %d\n", g_hm_avatar); fflush(stdout); }
    else if (down & BIT(B_B)) g_hm_av_open = 0;
    return 1;
}
/* one look's frame: dir 0 right, 1 up, 2 left, 3 down; walk; frame 0..5; part = the top `rows` px (32: all) */
static void hm_sprite(ImDrawList *dl, int tex, int tw, int th, int av, int dir, int walk, int frame, ImVec2 feet, float z, int rows, ImU32 tint = IM_COL32(255, 255, 255, 255)) {
    if (!tex || tw <= 0 || th <= 0) return;
    float u0 = (float)((dir & 3) * 6 + frame % 6) * 16 / tw, u1 = u0 + 16.0f / tw;
    float v0 = (float)(av * 64 + (walk ? 32 : 0)) / th, v1 = v0 + (float)rows / th;
    ImVec2 p0(feet.x - 8 * z, feet.y - 31 * z);
    dl->AddImage((ImTextureID)(intptr_t)tex, p0, ImVec2(p0.x + 16 * z, p0.y + rows * z), ImVec2(u0, v0), ImVec2(u1, v1), tint);
}
struct HmEnt { float x, y; int av, dir, walk, sit; uint32_t ip; };
static void hm_draw_intro(ImDrawList *dl, ImFont *f, ImFont *F, float W, float H);
static void hm_draw_picker(ImDrawList *dl, ImFont *f, ImFont *F, float W, float H, int ctex, int cw, int ch);
/* the map in the rectangle v0..v1 of the hall's screen */
static void draw_hall_map(ImDrawList *dl, ImFont *f, ImFont *F, const NetHall &h, ImVec2 v0, ImVec2 v1, float H) {
    const ImU32 white = IM_COL32(245, 245, 250, 255), gold = IM_COL32(255, 191, 64, 255);
    int lw = 0, lh = 0, hw = 0, hh = 0, cw = 0, ch = 0;
    int lo = hall_art(ART_OURS, "hall_map_lo", &lw, &lh), hi = hall_art(ART_OURS, "hall_map_hi", &hw, &hh), ct = hall_art(ART_OURS, "hall_chars", &cw, &ch);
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
    const float mw = (float)lw * z, mh = (float)lh * z;
    /* this player's place this frame: its seat / bench when the lobby says so, else where it walks */
    static HmEnt ents[NET_HALL_MEMBERS]; int nents = 0;
    float meX = g_hm_x, meY = g_hm_y;
    double now = ImGui::GetTime();
    float dt = ImGui::GetIO().DeltaTime; if (dt > 0.1f) dt = 0.1f;
    static NetHallWalker wk[NET_HALL_MEMBERS];
    int nwk = net_hall_walk_get(wk, NET_HALL_MEMBERS);
    {   /* the others' shown places move toward what the lobby says (snap when far) */
        int n2 = 0;
        for (int i = 0; i < nwk; i++) {
            if (wk[i].ip == h.me) continue;
            int at = -1; for (int j = 0; j < g_hm_nshow; j++) if (g_hm_show[j].ip == wk[i].ip) at = j;
            float tx = (float)wk[i].x, ty = (float)wk[i].y;
            if (at < 0) { at = g_hm_nshow < NET_HALL_MEMBERS ? g_hm_nshow++ : 0; g_hm_show[at].ip = wk[i].ip; g_hm_show[at].x = tx; g_hm_show[at].y = ty; }
            float dx = tx - g_hm_show[at].x, dy = ty - g_hm_show[at].y, d = sqrtf(dx * dx + dy * dy), step = (110.0f + d * 4.0f) * dt;
            if (d > 80.0f || d <= step) { g_hm_show[at].x = tx; g_hm_show[at].y = ty; } else { g_hm_show[at].x += dx / d * step; g_hm_show[at].y += dy / d * step; }
            g_hm_show[at].look = wk[i].look; g_hm_show[at].av = wk[i].avatar; g_hm_show[at].t = now;
            (void)n2;
        }
        for (int j = 0; j < g_hm_nshow; ) if (now - g_hm_show[j].t > 1.0) g_hm_show[j] = g_hm_show[--g_hm_nshow]; else j++;      /* (no longer walking) */
    }
    int crowd = 0;
    for (int i = 0; i < h.nmembers; i++) {
        const NetHallMember *m = &h.members[i];
        HmEnt e; memset(&e, 0, sizeof e); e.ip = m->ip; e.dir = 3;
        e.av = m->ip == h.me ? g_hm_avatar : hm_avatar_of(m->ip);
        int placed = 0;
        for (int s = 0; s < h.nstations && !placed; s++) {
            const NetHallStation *st = &h.stations[s];
            if (st->number < 1 || st->number > HM_STATIONS || !g_hm.st[st->number].on) continue;
            const auto &ms = g_hm.st[st->number];
            if (st->p1 == m->ip) { e.x = (float)ms.s1x; e.y = (float)ms.s1y; e.sit = 1; e.dir = 1; placed = 1; }
            else if (st->p2 == m->ip) { e.x = (float)ms.s2x; e.y = (float)ms.s2y; e.sit = 1; e.dir = 1; placed = 1; }
            else for (int k = 0; k < st->nq && k < 6; k++) if (st->q[k] == m->ip) {      /* the bench: 4 seats, the rest stand behind it */
                if (k < 4) { e.x = (float)ms.bx0 + 8 + 16 * k; e.y = (float)ms.by - 1; e.sit = 1; e.dir = 1; }
                else { e.x = (float)ms.bx0 + 16 + 24 * (k - 4); e.y = (float)ms.by + 22; e.dir = 1; }
                placed = 1;
            }
        }
        if (!placed && (m->state == NET_HP_QUEUED) && h.sp_known && m->ip == h.me && h.sp_station >= 1 && h.sp_station <= HM_STATIONS && g_hm.st[h.sp_station].on) {
            const auto &ms = g_hm.st[h.sp_station]; e.x = (float)ms.bx1 + 10; e.y = (float)ms.by + 22; e.dir = 1; placed = 1;      /* (past the 6 the line lists) */
        }
        if (!placed && m->ip == h.me) { e.x = g_hm_x; e.y = g_hm_y; e.dir = g_hm_dir; e.walk = g_hm_walking; placed = 1; }
        if (!placed) for (int j = 0; j < g_hm_nshow; j++) if (g_hm_show[j].ip == m->ip) {
            e.x = g_hm_show[j].x; e.y = g_hm_show[j].y; e.dir = g_hm_show[j].look & 3; e.walk = (g_hm_show[j].look & 4) != 0; e.av = g_hm_show[j].av; placed = 1; }
        if (!placed) {                                  /* (the list, an older game, a game with its screen closed): at the door */
            e.x = (float)g_hm.ex + ((crowd % 7) - 3) * 18.0f; e.y = (float)g_hm.ey - 22.0f - (crowd / 7) * 18.0f; e.dir = 1; crowd++;
        }
        if (g_hm.chars > 0) e.av = ((e.av % g_hm.chars) + g_hm.chars) % g_hm.chars;
        if (m->ip == h.me) { meX = e.x; meY = e.y; }
        if (nents < NET_HALL_MEMBERS) ents[nents++] = e;
    }
    /* the camera: on this player, inside the map */
    float camx = meX * z - vw * 0.5f, camy = (meY - 12) * z - vh * 0.5f;
    if (mw <= vw) camx = (mw - vw) * 0.5f; else { if (camx < 0) camx = 0; if (camx > mw - vw) camx = mw - vw; }
    if (mh <= vh) camy = (mh - vh) * 0.5f; else { if (camy < 0) camy = 0; if (camy > mh - vh) camy = mh - vh; }
    camx = floorf(camx); camy = floorf(camy);
    const ImVec2 o(v0.x - camx, v0.y - camy);
    auto S = [&](float x, float y) { return ImVec2(o.x + x * z, o.y + y * z); };
    dl->PushClipRect(v0, v1, true);
    dl->AddImage((ImTextureID)(intptr_t)lo, o, ImVec2(o.x + mw, o.y + mh));
    /* the stations' state over their TVs: the number on a pill (red: a battle, amber: about to play, blue: one waiting) */
    for (int n = 1; n <= HM_STATIONS; n++) {
        if (!g_hm.st[n].on) continue;
        const NetHallStation *st = hall_slot(&h, n);
        ImU32 c = !st ? IM_COL32(70, 72, 100, 230) : st->playing ? IM_COL32(220, 50, 60, 240) : st->p2 ? IM_COL32(230, 150, 30, 240) : IM_COL32(50, 130, 230, 240);
        char t[16]; snprintf(t, sizeof t, "%d", n);
        ImVec2 p = S((float)g_hm.st[n].tvx, (float)g_hm.st[n].tvy - 15);
        float s = 5.0f * z, w = hs_w(F, s, t) + s * 0.9f;
        if (st && st->playing) { float g = hs_pulse(5); dl->AddRectFilled(ImVec2(p.x - w * 0.5f - 3 * g, p.y - s * 0.62f - 3 * g), ImVec2(p.x + w * 0.5f + 3 * g, p.y + s * 0.62f + 3 * g), hs_alpha(c, 0.35f), s); }
        dl->AddRectFilled(ImVec2(p.x - w * 0.5f, p.y - s * 0.62f), ImVec2(p.x + w * 0.5f, p.y + s * 0.62f), c, s * 0.62f);
        dl->AddText(F, s, ImVec2(p.x - hs_w(F, s, t) * 0.5f, p.y - s * 0.52f), white, t);
        if (st && (st->p1 == h.me || st->p2 == h.me)) dl->AddRect(ImVec2(p.x - w * 0.5f - 2, p.y - s * 0.62f - 2), ImVec2(p.x + w * 0.5f + 2, p.y + s * 0.62f + 2), gold, s * 0.62f, 0, 2.0f);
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
    for (int ei = 0; ei < nents; ei++) {
        const HmEnt &e = ents[ei];
        ImVec2 feet = S(e.x, e.y);
        if (!e.sit) dl->AddCircleFilled(ImVec2(feet.x, feet.y - z), 5 * z, IM_COL32(0, 0, 0, 60), 12);      /* (its shadow) */
        if (e.sit) hm_sprite(dl, ct, cw, ch, e.av, 1, 0, 0, ImVec2(feet.x, feet.y + 7 * z), z, 23);      /* (seated: the top 23 px, its bottom on the seat) */
        else hm_sprite(dl, ct, cw, ch, e.av, e.dir, e.walk, e.walk ? fr_walk : fr_idle, feet, z, 32);
    }
    if (hi) dl->AddImage((ImTextureID)(intptr_t)hi, o, ImVec2(o.x + mw, o.y + mh));
    /* the places' names */
    for (int i = 0; i < g_hm.npl; i++) {
        const char *t = hm_place_title(g_hm.pl[i].name);
        ImVec2 p = S((float)g_hm.pl[i].x, (float)g_hm.pl[i].y + 12);
        float s = 4.0f * z; if (s < H * 0.022f) s = H * 0.022f;
        hs_pill(dl, f, s, p.x, p.y, t, IM_COL32(20, 18, 40, 200), IM_COL32(255, 220, 140, 255), 1);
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
            int slot = 0; for (int k = 1; k < 12; k++) if (g_hm_bub[k].t < g_hm_bub[slot].t) slot = k;
            g_hm_bub[slot].seq = cl[i].seq; g_hm_bub[slot].t = now;
            snprintf(g_hm_bub[slot].name, sizeof g_hm_bub[slot].name, "%s", cl[i].name);
            snprintf(g_hm_bub[slot].text, sizeof g_hm_bub[slot].text, "%s", cl[i].text);
        }
    }
    /* over each player: the medal and the name; a gold arrow over this player; a bubble when it just wrote */
    for (int ei = 0; ei < nents; ei++) {
        const HmEnt &e = ents[ei];
        const NetHallMember *m = hm_member(&h, e.ip);
        if (!m) continue;
        ImVec2 feet = S(e.x, e.y);
        float top = feet.y - (e.sit ? 25 : 33) * z, ns = 2.9f * z;
        if (ns < H * 0.019f) ns = H * 0.019f;
        char nm[48]; hs_fit(nm, sizeof nm, f, ns, 60 * z, m->name);
        float nw = hs_w(f, ns, nm), es = m->rank > NET_RANK_NONE ? ns * 1.25f : 0;
        float x0 = feet.x - (nw + es) * 0.5f;
        dl->AddRectFilled(ImVec2(x0 - ns * 0.3f, top - ns * 1.1f), ImVec2(x0 + nw + es + ns * 0.3f, top + ns * 0.1f), IM_COL32(0, 0, 0, 120), ns * 0.4f);
        if (es > 0) draw_emblem(dl, ImVec2(x0 + es * 0.45f, top - ns * 0.5f), es, m->rank);
        dl->AddText(f, ns, ImVec2(x0 + es, top - ns * 1.05f), m->ip == h.me ? gold : white, nm);
        if (m->ip == h.me && !e.sit) {
            float a = top - ns * 1.6f - 2 * z * hs_pulse(4);
            dl->AddTriangleFilled(ImVec2(feet.x - 3 * z, a - 3 * z), ImVec2(feet.x + 3 * z, a - 3 * z), ImVec2(feet.x, a), gold);
        }
        for (int k = 0; k < 12; k++) {
            if (!g_hm_bub[k].seq || now - g_hm_bub[k].t > 6.0 || strcmp(g_hm_bub[k].name, m->name)) continue;
            float bs = ns * 1.05f, al = (float)(now - g_hm_bub[k].t > 5.5 ? (6.0 - (now - g_hm_bub[k].t)) / 0.5 : 1.0);
            char bt[100]; hs_fit(bt, sizeof bt, f, bs, 110 * z, g_hm_bub[k].text);
            float bw = hs_w(f, bs, bt) + bs, by = top - ns * 2.0f - bs * 1.4f;
            ImVec2 b0(feet.x - bw * 0.5f, by), b1(feet.x + bw * 0.5f, by + bs * 1.4f);
            dl->AddRectFilled(b0, b1, hs_alpha(IM_COL32(250, 250, 255, 240), al), bs * 0.5f);
            dl->AddTriangleFilled(ImVec2(feet.x - bs * 0.4f, b1.y), ImVec2(feet.x + bs * 0.4f, b1.y), ImVec2(feet.x, b1.y + bs * 0.5f), hs_alpha(IM_COL32(250, 250, 255, 240), al));
            dl->AddText(f, bs, ImVec2(b0.x + bs * 0.5f, b0.y + bs * 0.2f), hs_alpha(IM_COL32(20, 20, 40, 255), al), bt);
        }
    }
    dl->PopClipRect();
    /* the frame, and what A does now (or how to walk) */
    dl->AddRect(v0, v1, IM_COL32(110, 96, 200, 255), H * 0.01f, 0, H * 0.003f);
    {   float bs = H * 0.024f, y = v1.y - H * 0.03f;
        char what[120];
        if (h.from) what[0] = 0;
        else if (g_hm_near.kind != HM_NONE) snprintf(what, sizeof what, "%s", g_hm_near.label);
        else if (h.state != NET_HP_FREE) snprintf(what, sizeof what, "%s", h.state == NET_HP_QUEUED ? "B: leave the line to walk again" : "B: stand up to walk again");
        else snprintf(what, sizeof what, "%s", "Walk to a stool, a bench, a player or a place");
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
}
static void hm_draw_intro(ImDrawList *dl, ImFont *f, ImFont *F, float W, float H) {
    ImVec2 p0(W * 0.2f, H * 0.2f), p1(W * 0.8f, H * 0.8f);
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, 160));
    hs_slant(dl, p0, p1, H * 0.035f, IM_COL32(28, 30, 72, 252), IM_COL32(10, 10, 28, 252));
    hs_slant_edge(dl, p0, p1, H * 0.035f, IM_COL32(255, 191, 64, 255), H * 0.004f);
    hs_text_outline(dl, F, H * 0.05f, ImVec2(p0.x + W * 0.04f, p0.y + H * 0.03f), IM_COL32(245, 245, 250, 255), IM_COL32(110, 0, 10, 255), "THE RANKED ROOM'S MAP");
    static const char *const lines[] = {
        "Walk with the stick, the d-pad or the arrows.",
        "Next to a stool, press A: you sit at that station, as in the list.",
        "Next to a station's bench: A gets you in its line, or to watch.",
        "Next to a player: A challenges them (or a moneymatch).",
        "Shop, ranking, tournaments, replays: walk there and press A.",
        "The mirror: choose how you look on the map.",
        "ZL (keyboard: M) goes back to the list. Everything else is the same.",
    };
    float y = p0.y + H * 0.12f, s = H * 0.027f;
    for (size_t i = 0; i < sizeof lines / sizeof lines[0]; i++) { hs_text(dl, f, s, ImVec2(p0.x + W * 0.045f, y), IM_COL32(235, 238, 248, 255), lines[i]); y += s * 1.55f; }
    dl->AddText(f, H * 0.018f, ImVec2(p0.x + W * 0.045f, p1.y - H * 0.105f), IM_COL32(150, 160, 200, 230), "Pixel art: \"Modern Interiors\" by LimeZu (limezu.itch.io)");
    float bx = p0.x + W * 0.045f; hs_button(dl, f, H * 0.026f, &bx, p1.y - H * 0.05f, "A", "Got it");
}
static void hm_draw_picker(ImDrawList *dl, ImFont *f, ImFont *F, float W, float H, int ctex, int cw, int ch) {
    ImVec2 p0(W * 0.12f, H * 0.16f), p1(W * 0.88f, H * 0.86f);
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, 160));
    hs_slant(dl, p0, p1, H * 0.035f, IM_COL32(28, 30, 72, 252), IM_COL32(10, 10, 28, 252));
    hs_slant_edge(dl, p0, p1, H * 0.035f, IM_COL32(255, 255, 255, 150), H * 0.003f);
    hs_text_outline(dl, F, H * 0.045f, ImVec2(p0.x + W * 0.03f, p0.y + H * 0.025f), IM_COL32(245, 245, 250, 255), IM_COL32(110, 0, 10, 255), "CHOOSE YOUR LOOK");
    const int cols = 10, n = g_hm.chars > 0 ? g_hm.chars : 1, rows = (n + cols - 1) / cols;
    float gx = p0.x + W * 0.04f, gy = p0.y + H * 0.11f, gw = (p1.x - p0.x - W * 0.08f) / cols, gh = (p1.y - gy - H * 0.09f) / (rows ? rows : 1);
    double now = ImGui::GetTime();
    for (int i = 0; i < n; i++) {
        float cx = gx + gw * (i % cols), cy = gy + gh * (i / cols);
        int on = i == g_hm_av_at, mine = i == g_hm_avatar;
        ImVec2 c0(cx + gw * 0.06f, cy + gh * 0.05f), c1(cx + gw * 0.94f, cy + gh * 0.95f);
        dl->AddRectFilled(c0, c1, on ? IM_COL32(120, 70, 215, 255) : IM_COL32(40, 44, 90, 255), H * 0.01f);
        dl->AddRect(c0, c1, on ? IM_COL32(255, 255, 255, 255) : mine ? IM_COL32(255, 191, 64, 255) : IM_COL32(255, 255, 255, 50), H * 0.01f, 0, on ? H * 0.004f : H * 0.002f);
        float z = floorf((c1.y - c0.y) * 0.9f / 32.0f); if (z < 1) z = 1;
        hm_sprite(dl, ctex, cw, ch, i, 3, on, on ? (int)(now * 10) % 6 : (int)(now * 6) % 6, ImVec2((c0.x + c1.x) * 0.5f, c1.y - (c1.y - c0.y - 32 * z) * 0.5f), z, 32);
    }
    float bx = p0.x + W * 0.04f, by = p1.y - H * 0.04f, bs = H * 0.024f;
    hs_button(dl, f, bs, &bx, by, "A", "Choose"); hs_button(dl, f, bs, &bx, by, "B", "Back");
}
