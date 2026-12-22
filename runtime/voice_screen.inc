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
static double g_vc_on_t = -100;                         /* (2026-12-21) when the microphone was turned on: the circle of who hears, for a while */
static void vc_set_mic(int on, const char *why) {
    g_vc_mic = on ? 1 : 0; hm_config_save();
    if (on) g_vc_on_t = ImGui::GetTime();
    printf("menu: voice: microphone %s (%s)%c", on ? "on" : "off", why, 10); fflush(stdout);
    const int es = cl_es();
    if (g_hall_open) hs_toast(on ? (g_vc_where == VOICE_WATCHING ? (es ? "Micrófono ENCENDIDO: te oyen los otros espectadores" : "Microphone ON: the others watching hear you")
                                                                 : (es ? "Micrófono ENCENDIDO: te oyen los jugadores dentro del círculo" : "Microphone ON: the players inside the circle hear you"))
                                 : (es ? "Micrófono APAGADO: nadie te oye" : "Microphone OFF: nobody hears you"), on ? IM_COL32(120, 230, 140, 255) : IM_COL32(200, 200, 255, 255));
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
/* (2026-12-21, owner: "es poco intuitivo el voice chat ... hacerlo mas facil para que la gente sepa que hay") the pill
 * names the voice chat, is bigger, in Spanish when the game is, with a microphone drawn (struck through while off); with
 * this microphone off and somebody heard, it says who talks and how to answer. The first time on a map: a card (below). */
static void vc_mic_icon(ImDrawList *dl, ImVec2 c, float h, ImU32 col, int off) {
    float w = h * 0.34f, th = h * 0.1f; if (th < 1.5f) th = 1.5f;
    dl->AddRectFilled(ImVec2(c.x - w * 0.5f, c.y - h * 0.5f), ImVec2(c.x + w * 0.5f, c.y + h * 0.08f), col, w * 0.5f);
    dl->PathArcTo(ImVec2(c.x, c.y - h * 0.02f), h * 0.3f, 0.0f, 3.14159265f, 12); dl->PathStroke(col, 0, th);
    dl->AddLine(ImVec2(c.x, c.y + h * 0.28f), ImVec2(c.x, c.y + h * 0.46f), col, th);
    dl->AddLine(ImVec2(c.x - h * 0.2f, c.y + h * 0.48f), ImVec2(c.x + h * 0.2f, c.y + h * 0.48f), col, th);
    if (off) dl->AddLine(ImVec2(c.x - h * 0.4f, c.y - h * 0.5f), ImVec2(c.x + h * 0.4f, c.y + h * 0.5f), IM_COL32(255, 96, 96, 255), th * 1.5f);
}
/* what the microphone's pill says; -> its colours, and whether it calls for a look (somebody talks, this microphone off) */
static const char *vc_pill_text(char *out, size_t n, ImU32 *fill, ImU32 *edge, int *call) {
    const char *key = g_vc_where == VOICE_WATCHING ? "N" : g_menu_kb ? "N" : "L + R";
    const int es = cl_es();
    *fill = IM_COL32(26, 26, 40, 228); *edge = IM_COL32(150, 150, 175, 220); *call = 0;
    static double alone_t; double now_ = ImGui::GetTime();      /* (the lobby has voice but its voice server never answers this game: a closed port) */
    if (g_vc.server != 1) alone_t = now_;
    if (now_ - alone_t > 6.0) { snprintf(out, n, "%s", es ? "CHAT DE VOZ: el servidor de voz no responde" : "VOICE CHAT: the voice server does not answer"); *fill = IM_COL32(70, 48, 10, 232); *edge = IM_COL32(255, 196, 80, 235); return out; }
    if (g_vc.admin_muted) { snprintf(out, n, "%s", es ? "CHAT DE VOZ: un admin te silenció" : "VOICE CHAT: an admin muted you"); *fill = IM_COL32(64, 14, 24, 228); *edge = IM_COL32(255, 125, 125, 225); }
    else if (g_vc_mic != 1) {
        const char *who = NULL;                         /* (somebody is heard now: its name, how to answer) */
        if (g_vc.n && g_vc_hear) { static NetHall h; net_hall_get(&h); for (int i = 0; i < g_vc.n && !who; i++) { const NetHallMember *m = hm_member(&h, g_vc.talk[i].ip); if (m && m->name[0] && !vc_muted(m->name)) who = m->name; } }
        if (who) { snprintf(out, n, es ? "%.20s está hablando     %s: contestar" : "%.20s is talking     %s: answer", who, key); *fill = IM_COL32(14, 54, 30, 236); *edge = IM_COL32(110, 230, 140, 240); *call = 1; }
        else snprintf(out, n, es ? "CHAT DE VOZ: APAGADO     %s: hablar" : "VOICE CHAT: OFF     %s: talk", key);
    }
    else if (g_vc.mic < 0) { snprintf(out, n, "%s", es ? "SIN MICRÓFONO: Windows no encontró ninguno, o no deja que el juego lo use" : "NO MICROPHONE: Windows found none, or does not let the game use it"); *fill = IM_COL32(70, 48, 10, 232); *edge = IM_COL32(255, 196, 80, 235); }
    else { snprintf(out, n, es ? "CHAT DE VOZ: ENCENDIDO     %s: apagar" : "VOICE CHAT: ON     %s: mute", key); *fill = g_vc.speaking ? IM_COL32(18, 96, 46, 240) : IM_COL32(14, 54, 30, 232); *edge = IM_COL32(110, 230, 140, 240); }
    return out;
}
static void vc_pill(ImDrawList *dl, ImFont *f, float x, float y, float H) {      /* its top left corner */
    if (!vc_usable()) return;
    char t[160]; ImU32 fill, edge; int call = 0; vc_pill_text(t, sizeof t, &fill, &edge, &call);
    const int on = g_vc_mic == 1 && g_vc.mic > 0 && !g_vc.admin_muted;
    float s = H * 0.021f, ic = s * 1.15f, bar = on ? s * 3.2f : 0, w = ic + hs_w(f, s, t) + s * 1.7f + (bar > 0 ? bar + s * 0.6f : 0), hh = s * 1.75f;
    if (x < 0) x = -x - w;                              /* (2026-12-17) a negative x: its right edge */
    y -= (hh - H * 0.019f * 1.75f) * 0.5f;              /* (centred on the line the smaller one had: EXIT's) */
    ImVec2 p0(x, y), p1(x + w, y + hh);
    ImVec2 mp = ImGui::GetIO().MousePos; int over = mp.x >= p0.x && mp.x <= p1.x && mp.y >= p0.y && mp.y <= p1.y;
    if (call) { float g = s * (0.25f + 0.3f * hs_pulse(5)); dl->AddRect(ImVec2(p0.x - g, p0.y - g), ImVec2(p1.x + g, p1.y + g), hs_alpha(edge, 0.55f), s * 0.8f + g, 0, H * 0.003f); }
    dl->AddRectFilled(p0, p1, over ? hs_alpha(edge, 0.45f) : fill, s * 0.8f);
    dl->AddRect(p0, p1, edge, s * 0.8f, 0, H * (call ? 0.003f : 0.002f));
    vc_mic_icon(dl, ImVec2(p0.x + s * 0.75f + ic * 0.25f, (p0.y + p1.y) * 0.5f), ic, on ? IM_COL32(150, 255, 175, 255) : IM_COL32(240, 244, 250, 255), !on);
    dl->AddText(f, s, ImVec2(p0.x + s * 0.8f + ic, (p0.y + p1.y) * 0.5f - s * 0.5f), IM_COL32(240, 244, 250, 255), t);
    if (bar > 0) {                                      /* (its level: the player sees its microphone hears it) */
        float bx = p1.x - s * 0.8f - bar, by = (p0.y + p1.y) * 0.5f, lv = g_vc.level / 100.0f; if (lv > 1) lv = 1;
        dl->AddLine(ImVec2(bx, by), ImVec2(bx + bar, by), IM_COL32(255, 255, 255, 50), s * 0.35f);
        dl->AddLine(ImVec2(bx, by), ImVec2(bx + bar * lv, by), g_vc.speaking ? IM_COL32(120, 255, 150, 255) : IM_COL32(170, 175, 190, 255), s * 0.35f);
    }
    if (over && ImGui::IsMouseClicked(0) && !g_vc.admin_muted && !g_hall_bg) vc_set_mic(g_vc_mic != 1, "a click");
}
/* on the map, around this player, for a while after its microphone is turned on: who is inside hears it */
static void vc_range(ImDrawList *dl, ImFont *f, ImVec2 c, float z) {
    if (g_vc_where != VOICE_ROOM || g_vc_mic != 1 || !vc_usable() || g_vc.admin_muted || g_vc.radius <= 0) return;
    const double age = ImGui::GetTime() - g_vc_on_t; if (age < 0 || age > 8.0) return;
    const float al = age > 6.5 ? (float)((8.0 - age) / 1.5) : 1.0f, r = g_vc.radius * z, H = ImGui::GetIO().DisplaySize.y;
    dl->AddCircleFilled(c, r, hs_alpha(IM_COL32(90, 235, 130, 22), al), 72);
    dl->AddCircle(c, r, hs_alpha(IM_COL32(120, 245, 155, 200), al), 72, H * 0.003f);
    if (g_vc.full > 0 && g_vc.full < g_vc.radius) dl->AddCircle(c, g_vc.full * z, hs_alpha(IM_COL32(120, 245, 155, 90), al), 48, H * 0.0015f);
    const char *t = cl_es() ? "Dentro del círculo te oyen (más lejos, más bajo)" : "Inside the circle they hear you (farther, quieter)";
    float s = H * 0.02f, tw = hs_w(f, s, t), ty = c.y - r + s * 0.8f; if (ty < H * 0.1f) ty = H * 0.1f;
    dl->AddRectFilled(ImVec2(c.x - tw * 0.5f - s * 0.6f, ty - s * 0.25f), ImVec2(c.x + tw * 0.5f + s * 0.6f, ty + s * 1.3f), hs_alpha(IM_COL32(8, 30, 16, 225), al), s * 0.7f);
    dl->AddText(f, s, ImVec2(c.x - tw * 0.5f, ty), hs_alpha(IM_COL32(190, 255, 205, 255), al), t);
}
/* the first time on a map with voice chat (the microphone never turned on or off yet): a card says there is one and asks.
 * A: the microphone on; B: not now (off). Either way it is never shown again (hall_map.txt voicemic=). */
static int vc_card_on(void) {
    return g_hall_open && g_vc_where == VOICE_ROOM && vc_usable() && g_vc_mic < 0 && !g_vc.admin_muted && !g_hall_bg && !g_hm_intro && !g_hm_av_open
        && !g_lr_open && !g_tv_open && !g_jk_open && !g_yt_open && !g_cl_open && !g_tw_open && !g_chat_panel && !g_ct_on
        && !g_hs_pick_open && !g_hs_stage_open && !g_hs_ctl_open && !g_hs_ask_watch && !g_hs_ask_unqueue && !g_hs_ask_leave && !g_hs_ask_join;
}
static int vc_card_keys(uint64_t down) {
    if (!vc_card_on()) return 0;
    if (down & BIT(B_A)) vc_set_mic(1, "the first-time card");
    else if (down & (BIT(B_B) | BIT(B_PLUS))) vc_set_mic(0, "the first-time card: not now");
    return 1;
}
static void vc_draw_card(ImDrawList *dl, ImFont *f, ImFont *F, float W, float H) {
    static int said; if (!said) { said = 1; printf("menu: voice: the first-time card is shown%c", 10); fflush(stdout); }
    const int es = cl_es();
    ImVec2 p0(W * 0.2f, H * 0.2f), p1(W * 0.8f, H * 0.8f);
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, 160));
    hs_slant(dl, p0, p1, H * 0.035f, IM_COL32(16, 52, 40, 252), IM_COL32(8, 14, 24, 252));
    hs_slant_edge(dl, p0, p1, H * 0.035f, IM_COL32(110, 230, 140, 255), H * 0.004f);
    vc_mic_icon(dl, ImVec2(p0.x + W * 0.065f, p0.y + H * 0.075f), H * 0.075f, IM_COL32(150, 255, 175, 255), 0);
    hs_text_outline(dl, F, H * 0.05f, ImVec2(p0.x + W * 0.1f, p0.y + H * 0.045f), IM_COL32(245, 245, 250, 255), IM_COL32(0, 70, 30, 255), es ? "AQUÍ HAY CHAT DE VOZ" : "THERE IS VOICE CHAT HERE");
    static const char *const l_es[] = {
        "Habla con tu voz con los jugadores que tienes CERCA en el mapa.",
        "Mientras más lejos están, más bajo se oyen.",
        "Viendo una pelea: hablas con los otros espectadores.",
        "Peleando: no oyes a nadie y nadie te oye.",
        "",
        "Tu micrófono está APAGADO hasta que tú lo enciendes.",
        "Encender o apagar cuando quieras: N en el teclado, L + R a la vez en el",
        "control, o un clic en el letrero CHAT DE VOZ (abajo a la derecha).",
        "",
        "Mejor con audífonos. Elegir micrófono, volumen o silenciar a alguien: F1 > Audio.",
    };
    static const char *const l_en[] = {
        "Talk with your voice with the players NEAR you on the map.",
        "The farther they are, the quieter they sound.",
        "Watching a fight: you talk with the others watching.",
        "Fighting: you hear nobody and nobody hears you.",
        "",
        "Your microphone is OFF until you turn it on.",
        "On or off whenever you want: N on the keyboard, L + R together on the",
        "controller, or a click on the VOICE CHAT sign (bottom right).",
        "",
        "Headphones are best. Pick a microphone, the volume or mute someone: F1 > Audio.",
    };
    const char *const *lines = es ? l_es : l_en;
    float y = p0.y + H * 0.15f, s = H * 0.025f;
    for (int i = 0; i < 10; i++) { if (lines[i][0]) hs_text(dl, f, s, ImVec2(p0.x + W * 0.045f, y), i == 5 ? IM_COL32(255, 220, 140, 255) : IM_COL32(235, 238, 248, 255), lines[i]); y += lines[i][0] ? s * 1.45f : s * 0.6f; }
    float bx = p0.x + W * 0.045f; hs_button(dl, f, H * 0.028f, &bx, p1.y - H * 0.055f, "A", es ? "Encender mi micrófono" : "Turn my microphone on");
    bx += W * 0.02f; hs_button(dl, f, H * 0.028f, &bx, p1.y - H * 0.055f, "B", es ? "Ahora no" : "Not now");
}
/* over a player on the map, right of its name: a microphone while its voice is heard (green, a halo by its level). This
 * player's own is always there (2026-12-21, owner: "tiene que ser claro desde el mapa que hay voicechat"): struck through
 * while its microphone is off, green while on, the halo while its voice goes out. */
static void vc_speaking(ImDrawList *dl, uint32_t ip, int me, ImVec2 c, float r) {
    int lv = me ? (g_vc.speaking && g_vc_where ? (g_vc.level < 20 ? 20 : g_vc.level) : 0) : vc_talk(ip);
    const int mine = me && g_vc_where == VOICE_ROOM && vc_usable() && !g_hall_bg, on = mine && g_vc_mic == 1 && g_vc.mic > 0 && !g_vc.admin_muted;
    if (!lv && !mine) return;
    float R = r * 1.55f;
    if (lv) { float k = lv / 100.0f; if (k > 1) k = 1; dl->AddCircleFilled(c, R * (1.25f + 0.8f * k), IM_COL32(90, 235, 130, 70)); }
    dl->AddCircleFilled(c, R, lv || on ? IM_COL32(16, 70, 34, 245) : IM_COL32(30, 30, 44, 235));
    dl->AddCircle(c, R, lv || on ? IM_COL32(110, 235, 145, 255) : IM_COL32(170, 170, 190, 230), 0, r * 0.22f);
    vc_mic_icon(dl, c, R * 1.35f, lv || on ? IM_COL32(150, 255, 175, 255) : IM_COL32(225, 228, 240, 255), !lv && !on);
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
    char t[200]; int o = snprintf(t, sizeof t, cl_es() ? "Hablando: " : "Talking: ");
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
