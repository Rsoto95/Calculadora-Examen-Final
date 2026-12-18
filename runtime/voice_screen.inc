/* voice_screen.inc - (2026-12-16, owner: "ponerle voice chat ... la 1 y los espectadores de la pelea tambien, los que estan
 * peleando no deberian de escuchar a nadie ... microfono abierto") the voice chat on the screens, included by menu.cpp after
 * yt_screen.inc. The voice itself is voice.c; who hears whom is the club's server (lobby 3.13, tools/net/ssbu_voice.py).
 *
 * In a room with the map: whoever is near is heard, quieter the farther. Watching a fight: its other watchers. Fighting:
 * nothing, the microphone is closed. The microphone is OFF until the player turns it on (N, or L + R on a controller, or
 * F1 > Audio); then it stays as the player left it (hall_map.txt voicemic=). A player is muted for this player alone in
 * F1 > Audio (config\voice_muted.txt, by name). */
static VoiceStatus g_vc; static int g_vc_where;
static char g_vc_muted[32][33]; static int g_vc_nmuted = -1;

static void vc_muted_load(void) {
    if (g_vc_nmuted >= 0) return;
    g_vc_nmuted = 0;
    char p[MAX_PATH + 64], line[80]; hm_dir_file(p, sizeof p, "voice_muted.txt", "..\\config\\");
    FILE *f = fopen(p, "r");
    if (!f) return;
    while (g_vc_nmuted < 32 && fgets(line, sizeof line, f)) {
        size_t k = strlen(line); while (k && (line[k - 1] == '\n' || line[k - 1] == '\r')) line[--k] = 0;
        if (k) snprintf(g_vc_muted[g_vc_nmuted++], sizeof g_vc_muted[0], "%s", line);
    }
    fclose(f);
}
static int vc_muted(const char *name) {
    vc_muted_load();
    for (int i = 0; i < g_vc_nmuted; i++) if (!strcmp(g_vc_muted[i], name)) return 1;
    return 0;
}
static void vc_mute(const char *name, int on) {
    vc_muted_load();
    int at = -1;
    for (int i = 0; i < g_vc_nmuted; i++) if (!strcmp(g_vc_muted[i], name)) at = i;
    if (on && at < 0 && g_vc_nmuted < 32) snprintf(g_vc_muted[g_vc_nmuted++], sizeof g_vc_muted[0], "%s", name);
    else if (!on && at >= 0) { memmove(g_vc_muted[at], g_vc_muted[at + 1], (size_t)(g_vc_nmuted - at - 1) * sizeof g_vc_muted[0]); g_vc_nmuted--; }
    else return;
    char p[MAX_PATH + 64]; hm_dir_file(p, sizeof p, "voice_muted.txt", "..\\config\\");
    FILE *f = fopen(p, "w");
    if (f) { for (int i = 0; i < g_vc_nmuted; i++) fprintf(f, "%s\n", g_vc_muted[i]); fclose(f); }
    printf("menu: voice: %s %s for this player%c", name, on ? "muted" : "heard again", 10); fflush(stdout);
}
static int vc_usable(void) { return g_vc.can && g_vc.server > 0; }      /* this lobby has voice and this game can */
static void vc_set_mic(int on, const char *why) {
    g_vc_mic = on ? 1 : 0; hm_config_save();
    printf("menu: voice: microphone %s (%s)%c", on ? "on" : "off", why, 10); fflush(stdout);
    if (g_hall_open) hs_toast(on ? (g_vc_where == VOICE_WATCHING ? "Microphone ON: the others watching hear you" : "Microphone ON: the players near you hear you")
                                 : "Microphone OFF: nobody hears you", on ? IM_COL32(120, 230, 140, 255) : IM_COL32(200, 200, 255, 255));
}
static int vc_talk(uint32_t ip) {                       /* that player's voice is heard now: its level 1..100, else 0 */
    for (int i = 0; i < g_vc.n; i++) if (g_vc.talk[i].ip == ip) return g_vc.talk[i].level < 1 ? 1 : g_vc.talk[i].level;
    return 0;
}
/* every frame of the menu, a fight's too (before the overlay's frame is skipped) */
static int hall_behind(void);                           /* (menu.cpp) the room behind the Tournament / Replays / Shop screen */
static void vc_frame(void) {
    hm_config_load();
    const int fighting = dm_fight_on() && !rbn_spectating();
    const int on_map = (g_hall_open || hall_behind()) && net_hall_member()      /* (2026-12-17) the room's voice goes on behind those screens */ && g_hm_sent_look >= 0 && g_hm_sent_look != 0xFF;
    const int where = fighting ? VOICE_NOWHERE : rbn_spectating() ? VOICE_WATCHING : on_map ? VOICE_ROOM : VOICE_NOWHERE;
    voice_mic_pick(g_vc_dev);
    voice_frame(where, g_vc_mic == 1, g_vc_hear, g_vc_vol);
    voice_status(&g_vc);
    if (where != g_vc_where) { printf("menu: voice: %s%c", where == VOICE_ROOM ? "in a room: the players near are heard" : where == VOICE_WATCHING ? "watching a fight: its other watchers are heard" : fighting ? "fighting: nobody is heard, the microphone is closed" : "no room, no fight watched: off", 10); fflush(stdout); }
    g_vc_where = where;
    if (InterlockedExchange(&g_vc_key_req, 0) && where && vc_usable() && !g_vc.admin_muted) vc_set_mic(g_vc_mic != 1, "N");
    if (!g_vc.n) return;
    static NetHall h; net_hall_get(&h);
    static NetHallWalker w[NET_HALL_MEMBERS]; int nw = where == VOICE_ROOM ? net_hall_walk_get(w, NET_HALL_MEMBERS) : 0;
    for (int i = 0; i < g_vc.n; i++) {
        uint32_t ip = g_vc.talk[i].ip; float g = 1.0f;
        for (int k = 0; k < nw; k++) if (w[k].ip == ip) {      /* (its distance on the map: full volume near, none at the radius) */
            float dx = (float)w[k].x - g_hm_x, dy = (float)w[k].y - g_hm_y, d = sqrtf(dx * dx + dy * dy);
            if (d > g_vc.full) { g = g_vc.radius > g_vc.full ? 1.0f - (d - g_vc.full) / (float)(g_vc.radius - g_vc.full) : 0; if (g < 0.08f) g = 0.08f; }
        }
        const NetHallMember *m = hm_member(&h, ip);
        if (m && vc_muted(m->name)) g = 0;
        voice_gain(ip, g);
    }
}
/* the room's keys: L + R together (one after the other opens its list first: closed again); 1 = taken */
static int vc_keys(uint64_t b, uint64_t down) {
    if (!g_vc_where || !vc_usable() || g_vc.admin_muted) return 0;
    if (!((b & BIT(B_L)) && (b & BIT(B_R)) && (down & (BIT(B_L) | BIT(B_R))))) return 0;
    g_hs_ctl_open = 0; g_hs_stage_open = 0;
    vc_set_mic(g_vc_mic != 1, "L + R");
    return 1;
}
/* what the microphone's pill says; -> its colours */
static const char *vc_pill_text(char *out, size_t n, ImU32 *fill, ImU32 *edge) {
    const char *key = g_vc_where == VOICE_WATCHING ? "N" : g_menu_kb ? "N" : "L + R";
    *fill = IM_COL32(26, 26, 40, 228); *edge = IM_COL32(150, 150, 175, 220);
    static double alone_t; double now_ = ImGui::GetTime();      /* (the lobby has voice but its voice server never answers this game: a closed port) */
    if (g_vc.server != 1) alone_t = now_;
    if (now_ - alone_t > 6.0) { snprintf(out, n, "VOICE CHAT: the voice server does not answer"); *fill = IM_COL32(70, 48, 10, 232); *edge = IM_COL32(255, 196, 80, 235); return out; }
    if (g_vc.admin_muted) { snprintf(out, n, "MIC: an admin muted you"); *fill = IM_COL32(64, 14, 24, 228); *edge = IM_COL32(255, 125, 125, 225); }
    else if (g_vc_mic != 1) snprintf(out, n, "MIC OFF     %s: talk to the %s", key, g_vc_where == VOICE_WATCHING ? "others watching" : "players near you");
    else if (g_vc.mic < 0) { snprintf(out, n, "NO MICROPHONE: Windows found none, or does not let the game use it"); *fill = IM_COL32(70, 48, 10, 232); *edge = IM_COL32(255, 196, 80, 235); }
    else { snprintf(out, n, "MIC ON     %s: mute", key); *fill = g_vc.speaking ? IM_COL32(18, 96, 46, 240) : IM_COL32(14, 54, 30, 232); *edge = IM_COL32(110, 230, 140, 240); }
    return out;
}
static void vc_pill(ImDrawList *dl, ImFont *f, float x, float y, float H) {      /* its top left corner */
    if (!vc_usable()) return;
    char t[120]; ImU32 fill, edge; vc_pill_text(t, sizeof t, &fill, &edge);
    const int on = g_vc_mic == 1 && g_vc.mic > 0 && !g_vc.admin_muted;
    float s = H * 0.019f, bar = on ? s * 3.2f : 0, w = hs_w(f, s, t) + s * 1.6f + (bar > 0 ? bar + s * 0.6f : 0);
    if (x < 0) x = -x - w;                              /* (2026-12-17) a negative x: its right edge */
    ImVec2 p0(x, y), p1(x + w, y + s * 1.75f);
    ImVec2 mp = ImGui::GetIO().MousePos; int over = mp.x >= p0.x && mp.x <= p1.x && mp.y >= p0.y && mp.y <= p1.y;
    dl->AddRectFilled(p0, p1, over ? hs_alpha(edge, 0.45f) : fill, s * 0.8f);
    dl->AddRect(p0, p1, edge, s * 0.8f, 0, H * 0.002f);
    dl->AddText(f, s, ImVec2(p0.x + s * 0.8f, (p0.y + p1.y) * 0.5f - s * 0.5f), IM_COL32(240, 244, 250, 255), t);
    if (bar > 0) {                                      /* (its level: the player sees its microphone hears it) */
        float bx = p1.x - s * 0.8f - bar, by = (p0.y + p1.y) * 0.5f, lv = g_vc.level / 100.0f; if (lv > 1) lv = 1;
        dl->AddLine(ImVec2(bx, by), ImVec2(bx + bar, by), IM_COL32(255, 255, 255, 50), s * 0.35f);
        dl->AddLine(ImVec2(bx, by), ImVec2(bx + bar * lv, by), g_vc.speaking ? IM_COL32(120, 255, 150, 255) : IM_COL32(170, 175, 190, 255), s * 0.35f);
    }
    if (over && ImGui::IsMouseClicked(0) && !g_vc.admin_muted) vc_set_mic(g_vc_mic != 1, "a click");
    if (g_vc_mic < 0 && !g_vc.admin_muted) {            /* (never turned on yet: what it is) */
        const char *l2 = "VOICE CHAT: the players near you on the map hear each other. Your microphone is off until you turn it on.";
        const char *l3 = "Headphones are best (speakers make an echo). Mute a player, or the voices: F1 > Audio.";
        float s2 = H * 0.0165f, w2 = hs_w(f, s2, l2), w3 = hs_w(f, s2, l3); if (w3 > w2) w2 = w3;
        ImVec2 q0(x, p1.y + s * 0.3f), q1(x + w2 + s2 * 1.6f, p1.y + s * 0.3f + s2 * 3.1f);
        dl->AddRectFilled(q0, q1, IM_COL32(12, 12, 26, 228), s2 * 0.6f);
        dl->AddText(f, s2, ImVec2(q0.x + s2 * 0.8f, q0.y + s2 * 0.35f), IM_COL32(225, 228, 240, 255), l2);
        dl->AddText(f, s2, ImVec2(q0.x + s2 * 0.8f, q0.y + s2 * 1.65f), IM_COL32(170, 175, 195, 255), l3);
    }
}
/* over a player on the map, right of its name: its voice is heard now (this player: its own goes out) */
static void vc_speaking(ImDrawList *dl, uint32_t ip, int me, ImVec2 c, float r) {
    int lv = me ? (g_vc.speaking && g_vc_where ? (g_vc.level < 20 ? 20 : g_vc.level) : 0) : vc_talk(ip);
    if (!lv) return;
    float k = lv / 100.0f; if (k > 1) k = 1;
    dl->AddCircleFilled(c, r * (1.25f + 0.9f * k), IM_COL32(90, 235, 130, 70));
    dl->AddCircleFilled(c, r, IM_COL32(90, 235, 130, 255));
    dl->AddCircle(c, r, IM_COL32(10, 40, 20, 255), 0, r * 0.25f);
}
/* watching a fight: the microphone's pill and who speaks, top left (the frame is kept on for it: vc_hud_on) */
static int vc_hud_on(void) { return g_vc_where == VOICE_WATCHING && vc_usable(); }
static void vc_draw_watch(void) {
    if (!vc_hud_on() || g_hall_open || g_open) return;
    ImGuiIO &io = ImGui::GetIO();
    ImDrawList *dl = ImGui::GetForegroundDrawList();
    ImFont *f = g_font_game ? g_font_game : ImGui::GetFont();
    const float W = io.DisplaySize.x, H = io.DisplaySize.y;
    vc_pill(dl, f, W * 0.012f, H * 0.075f, H);
    if (!g_vc.n || !g_vc_hear) return;
    static NetHall h; net_hall_get(&h);
    char t[200]; int o = snprintf(t, sizeof t, "Talking: ");
    for (int i = 0; i < g_vc.n && o < (int)sizeof t - 40; i++) { const NetHallMember *m = hm_member(&h, g_vc.talk[i].ip); if (m && !vc_muted(m->name)) o += snprintf(t + o, sizeof t - (size_t)o, "%s%s", o > 9 ? ", " : "", m->name); }
    if (o <= 9) return;
    float s = H * 0.018f;
    dl->AddRectFilled(ImVec2(W * 0.012f, H * 0.075f + s * 2.1f), ImVec2(W * 0.012f + hs_w(f, s, t) + s * 1.4f, H * 0.075f + s * 3.7f), IM_COL32(12, 12, 26, 220), s * 0.7f);
    dl->AddText(f, s, ImVec2(W * 0.012f + s * 0.7f, H * 0.075f + s * 2.4f), IM_COL32(150, 245, 175, 255), t);
}
/* F1 > Audio */
static void vc_settings(void) {
    hm_config_load();
    ImGui::Separator();
    ImGui::TextUnformatted("Voice chat (the club's rooms)");
    help("In a room, the players near you on the map hear each other. Watching a fight, the others watching it. While you fight you hear nobody and your microphone is closed.");
    bool mic = g_vc_mic == 1, hear = g_vc_hear != 0;
    if (ImGui::Checkbox("My microphone is on (N, or L + R on a controller, in a room)##vcmic", &mic)) vc_set_mic(mic, "F1 > Audio");
    {   /* (2026-12-16, owner: "como elijo mi microfono? ... agrega el selector de microfono en F1 > Audio") the microphones
         * the system has, read again every 2 s while this page is shown; the one chosen is kept by name */
        static char mics[16][VOICE_MIC_NAME]; static int nmics; static double read_t = -10;
        if (ImGui::GetTime() - read_t > 2.0) { read_t = ImGui::GetTime(); nmics = voice_mics(mics, 16); }
        int there = !g_vc_dev[0];
        for (int i = 0; i < nmics; i++) if (!strcmp(mics[i], g_vc_dev)) there = 1;
        char cur[VOICE_MIC_NAME + 32];
        if (!g_vc_dev[0]) snprintf(cur, sizeof cur, "The system's default microphone"); else snprintf(cur, sizeof cur, "%s%s", g_vc_dev, there ? "" : " (not connected)");
        if (ImGui::BeginCombo("Microphone##vcdev", cur)) {
            if (ImGui::Selectable("The system's default microphone##vcdev0", !g_vc_dev[0])) { g_vc_dev[0] = 0; hm_config_save(); printf("menu: voice: microphone chosen: the default one%c", 10); fflush(stdout); }
            for (int i = 0; i < nmics; i++) {
                char lb[VOICE_MIC_NAME + 16]; snprintf(lb, sizeof lb, "%s##vcdev%d", mics[i], i + 1);
                if (ImGui::Selectable(lb, !strcmp(mics[i], g_vc_dev))) { snprintf(g_vc_dev, sizeof g_vc_dev, "%s", mics[i]); hm_config_save(); printf("menu: voice: microphone chosen: %s%c", g_vc_dev, 10); fflush(stdout); }
            }
            ImGui::EndCombo();
        }
        if (!nmics) help("No microphone found: plug one in, or let the game use it (Settings > Privacy > Microphone).");
        else if (g_vc_dev[0] && !there) help("That microphone is not connected: the default one is used until it is back.");
        char used[VOICE_MIC_NAME]; voice_mic_used(used, (int)sizeof used);
        if (g_vc.mic > 0 && used[0]) { char u[VOICE_MIC_NAME + 16]; snprintf(u, sizeof u, "In use: %s", used); help(u); }
    }
    if (ImGui::Checkbox("Hear the others' voices##vchear", &hear)) { g_vc_hear = hear ? 1 : 0; hm_config_save(); printf("menu: voice: listening %s%c", hear ? "on" : "off", 10); fflush(stdout); }
    int v = g_vc_vol;
    if (ImGui::SliderInt("Voices' volume##vcvol", &v, 0, 100, "%d %%")) g_vc_vol = v;
    if (ImGui::IsItemDeactivatedAfterEdit()) hm_config_save();
    const char *st = !g_vc.can ? "Not possible in this copy (its sound library has no encoder)." : g_vc.server == 0 ? "Not connected to a club server with voice chat (enter a room first)."
                   : g_vc.admin_muted ? "An admin muted you." : g_vc_mic != 1 ? "Your microphone is off." : g_vc.mic < 0 ? "No microphone: Windows found none, or does not let the game use it (Settings > Privacy > Microphone)."
                   : g_vc.mic > 0 ? (g_vc.speaking ? "Your microphone is open: your voice goes out now." : "Your microphone is open: it sends when you speak.") : !g_vc_where ? "Your microphone opens in a room, or watching a fight." : "Opening your microphone...";
    help(st);
    if (g_vc.mic > 0) ImGui::ProgressBar(g_vc.level / 100.0f, ImVec2(-1, 0), g_vc.speaking ? "speaking" : "");
    help("Headphones are best: with speakers the others may hear themselves through your microphone.");
    static NetHall h; net_hall_get(&h);
    if (h.nmembers > 1 && ImGui::TreeNode("Mute a player (only for you)##vcmute")) {
        for (int i = 0; i < h.nmembers; i++) {
            if (h.members[i].ip == h.me || !h.members[i].name[0]) continue;
            bool m = vc_muted(h.members[i].name) != 0; char lb[64]; snprintf(lb, sizeof lb, "%s##vcm%d", h.members[i].name, i);
            if (ImGui::Checkbox(lb, &m)) vc_mute(h.members[i].name, m);
        }
        ImGui::TreePop();
    }
}
