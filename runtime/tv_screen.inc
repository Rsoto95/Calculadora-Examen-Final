/* (2026-12-15, owner: "una tarima en donde este el set up de el stream y ahi esten los dos jugadores jugando con luces y todo
 * bien bonito y gamer"; "el stream seria un tipo de pantalla gigante") The Tournament Room's stage, drawn over its map: the
 * giant screen playing the stream of a listed streamer (lobby 3.8 "tv" line, tv_stream.c), sweeping coloured lights, a
 * blinking EN VIVO sign, the set played on the stage with its score; quiet at the back of the room, louder near the stage.
 * A in front of the stage: the stream on the whole screen (L / R or left / right: volume, X: the lights, B: back). Included
 * by menu.cpp after hall_map.inc (its helpers). */
static char g_tv_seen_sid[16];                          /* the stream the toast was last shown for */

static void tv_box_fit(float aspect, ImVec2 a, ImVec2 b, ImVec2 *p0, ImVec2 *p1) {      /* the picture of that aspect inside a..b, centred */
    float w = b.x - a.x, h = b.y - a.y;
    if (aspect < 0.5f || aspect > 3.0f) aspect = 16.0f / 9.0f;
    float pw = w, ph = w / aspect; if (ph > h) { ph = h; pw = h * aspect; }
    *p0 = ImVec2(a.x + (w - pw) * 0.5f, a.y + (h - ph) * 0.5f); *p1 = ImVec2(p0->x + pw, p0->y + ph);
}
static float tv_aspect(const TvStatus &st) { return st.src_w > 0 && st.src_h > 0 ? (float)st.src_w / (float)st.src_h : st.w > 0 && st.h > 0 ? (float)st.w / (float)st.h : 16.0f / 9.0f; }
static void tv_names(const NetTourney *t, char *a, size_t na, char *b, size_t nb) {      /* the stage set's two players ("A|B") */
    const char *bar = strchr(t->onst_names, '|');
    if (!bar) { snprintf(a, na, "%s", t->onst_names); b[0] = 0; return; }
    snprintf(a, na, "%.*s", (int)(bar - t->onst_names), t->onst_names); snprintf(b, nb, "%s", bar + 1);
}
/* the state over the picture: connecting, buffering, the stream ended */
/* (2026-12-15) the rooms' light mode (menu.cpp rooms_light): the stage lights off unless turned on with X this session */
static int g_tv_lights_touched;
static int tv_lights_on(void) { return g_tv_lights && (!rooms_light() || g_tv_lights_touched); }
static void tv_state_text(ImDrawList *dl, ImFont *f, ImVec2 c, float s, const TvStatus &st, const char *name) {
    const char *t = st.state == TV_NO_DECODER ? "This game cannot play video (no FFmpeg): update with the Launcher"
                  : st.state == TV_ENDED ? "The stream stopped: reconnecting..."
                  : st.state == TV_BUFFERING ? "Loading the stream..." : "Connecting to the stream...";
    if (st.state != TV_NO_DECODER) hs_spinner(dl, ImVec2(c.x, c.y - s * 1.6f), s * 0.9f, IM_COL32(255, 255, 255, 220));
    dl->AddText(f, s, ImVec2(c.x - hs_w(f, s, t) * 0.5f, c.y - s * 0.4f), IM_COL32(235, 235, 245, 255), t);
    if (name && name[0]) { char n[64]; snprintf(n, sizeof n, "%s", name); dl->AddText(f, s * 0.8f, ImVec2(c.x - hs_w(f, s * 0.8f, n) * 0.5f, c.y + s * 0.9f), IM_COL32(255, 150, 210, 255), n); }
}
/* the EN VIVO pill (red, its dot blinking) at p (top-left); returns its width */
static float tv_live_pill(ImDrawList *dl, ImFont *F, ImVec2 p, float s) {
    const char *t = "EN VIVO"; float w = hs_w(F, s, t) + s * 2.1f;
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + s * 1.45f), IM_COL32(220, 30, 50, 235), s * 0.35f);
    float blink = fmodf((float)ImGui::GetTime(), 1.2f) < 0.8f ? 1.0f : 0.25f;
    dl->AddCircleFilled(ImVec2(p.x + s * 0.75f, p.y + s * 0.72f), s * 0.3f, hs_alpha(IM_COL32(255, 255, 255, 255), blink), 12);
    dl->AddText(F, s, ImVec2(p.x + s * 1.3f, p.y + s * 0.2f), IM_COL32(255, 255, 255, 255), t);
    return w;
}
/* the stage set's lower third: A  [1 - 0]  B (or VS before the first game ends) */
static void tv_lower_third(ImDrawList *dl, ImFont *f, ImFont *F, const NetTourney *t, ImVec2 c, float s) {
    if (!t->onst_tid || !t->onst_names[0]) return;
    char a[40], b[40], sc[16]; tv_names(t, a, sizeof a, b, sizeof b);
    if (t->onst_a || t->onst_b) snprintf(sc, sizeof sc, "%d - %d", t->onst_a, t->onst_b); else snprintf(sc, sizeof sc, "VS");
    float wa = hs_w(f, s, a), wb = hs_w(f, s, b), ws = hs_w(F, s * 1.1f, sc) + s * 1.2f, side = (wa > wb ? wa : wb) + s * 1.2f;
    ImVec2 m0(c.x - ws * 0.5f, c.y - s * 0.85f), m1(c.x + ws * 0.5f, c.y + s * 0.85f);
    dl->AddRectFilled(ImVec2(m0.x - side, m0.y + s * 0.15f), ImVec2(m0.x, m1.y - s * 0.15f), IM_COL32(200, 40, 70, 230), s * 0.3f);      /* (P1 red, P2 blue) */
    dl->AddRectFilled(ImVec2(m1.x, m0.y + s * 0.15f), ImVec2(m1.x + side, m1.y - s * 0.15f), IM_COL32(40, 90, 210, 230), s * 0.3f);
    dl->AddRectFilled(m0, m1, IM_COL32(18, 14, 30, 245), s * 0.3f);
    dl->AddRect(m0, m1, IM_COL32(255, 196, 60, 255), s * 0.3f, 0, s * 0.12f);
    dl->AddText(F, s * 1.1f, ImVec2(c.x - hs_w(F, s * 1.1f, sc) * 0.5f, c.y - s * 0.6f), IM_COL32(255, 220, 120, 255), sc);
    dl->AddText(f, s, ImVec2(m0.x - s * 0.6f - wa, c.y - s * 0.5f), IM_COL32(255, 255, 255, 255), a);
    dl->AddText(f, s, ImVec2(m1.x + s * 0.6f, c.y - s * 0.5f), IM_COL32(255, 255, 255, 255), b);
}
/* (2026-12-17, owner: "en las ranked rooms haya una pantalla grande que se vea el stream de el torneo ... si le das click a
 * la pantalla con el mouse se hace un poco mas grande") the same screen on the Ranked Room's north wall (its "bigscreen"
 * line): g_tv_open 2 = the stream a bit bigger over the map (a click on the screen, or A in front of it; a click, B: back) */
static int g_tv_mid_frame;                              /* the frame it was opened in (its own click does not close it) */
static void tv_mid_open(const char *why) {
    const NetTourney *t = hm_tour();
    if (!t->tv_sid[0]) { hs_toast("Nobody is streaming right now: the tournament's stream shows on this screen when it starts", IM_COL32(255, 200, 90, 255)); return; }
    g_tv_open = 2; g_tv_mid_frame = ImGui::GetFrameCount();
    printf("menu: tv screen opened, a bit bigger (%s): %s\n", why, t->tv_name); fflush(stdout);
}
/* the stage over the Tournament Room's map (room 1), the wall screen of the Ranked Room (room 0): back = 1 under the players
 * (the screen, the platform's glow), 0 over them (the beams, EN VIVO, the set's score) */
static void hm_stage_draw(ImDrawList *dl, ImFont *f, ImFont *F, ImVec2 o, float z, float H, float meX, float meY, int back, int room) {
    const HmRoom &R = g_hmr[room];
    if (!R.has_big) return;
    const NetTourney *t = hm_tour();
    const int live = t->known && t->tv_sid[0];
    auto S = [&](float x, float y) { return ImVec2(o.x + x * z, o.y + y * z); };
    ImVec2 B0 = S((float)R.big[0], (float)R.big[1]), B1 = S((float)R.big[2], (float)R.big[3]);
    const float bw = B1.x - B0.x, bh = B1.y - B0.y;
    const float now = (float)ImGui::GetTime();
    const float front = R.has_stg ? (float)R.stg[3] : (float)R.big[3] + 80;
    TvStatus st; tv_status(&st);
    if (back) {
        if (live) {                                     /* the sound: by this player's distance from the stage's front */
            float cx = (R.big[0] + R.big[2]) * 0.5f, dx = meX - cx, dy = meY - front, d = sqrtf(dx * dx + dy * dy);
            float near_ = 1.0f - (d - 80.0f) / 420.0f; if (near_ > 1) near_ = 1; if (near_ < 0.12f) near_ = 0.12f;
            if (g_tv_open || room == 0) near_ = 1;         /* (the Ranked Room, owner: "sonido normal como que fuera la rocola no por cercania") */
            /* (2026-12-15, owner: "up to 100 persons") the stream is fetched only while the giant screen is in view (or 4 s after it
             * left it: walking past its edge does not start it again): every viewer is one more copy out of the club's server */
            ImVec2 c0 = dl->GetClipRectMin(), c1 = dl->GetClipRectMax();
            static double seen_at = -100;
            if (B1.x > c0.x && B0.x < c1.x && B1.y > c0.y && B0.y < c1.y) seen_at = now;
            if (g_tv_open || (!rooms_light() && (room == 0 || now - seen_at < 4.0))) tv_want(t->tv_sid, g_tv_vol * near_, g_tv_vol > 0 ? 1.0f - 0.75f * near_ : 1.0f);      /* (light mode: only when opened) */
            if (strcmp(g_tv_seen_sid, t->tv_sid)) {    /* (a new stream: once) */
                snprintf(g_tv_seen_sid, sizeof g_tv_seen_sid, "%s", t->tv_sid);
                char m[200];
                if (room == 0) snprintf(m, sizeof m, rooms_light() ? "%s is streaming the tournament: click the big screen to watch (light rooms)" : "%s is streaming the tournament: look at the big screen (click it: bigger)", t->tv_name[0] ? t->tv_name : "A club streamer");
                else snprintf(m, sizeof m, rooms_light() ? "%s is streaming: press A in front of the stage to watch (light rooms)" : "%s is streaming: look at the big screen (A in front of the stage: full screen)", t->tv_name[0] ? t->tv_name : "A club streamer");
                hs_toast(m, IM_COL32(255, 120, 200, 255));
                printf("menu: tv: %s live on the giant screen (%s)\n", t->tv_name, t->tv_sid); fflush(stdout);
            }
        } else g_tv_seen_sid[0] = 0;
        /* the screen's glow on the wall around it (pulsing with the lights while live) */
        if (live && tv_lights_on()) for (int k = 3; k >= 1; k--) {
            float g = (2.5f + 2.0f * k) * z * (0.8f + 0.2f * sinf(now * 2.2f));
            ImU32 c = k == 1 ? IM_COL32(255, 80, 200, 70) : k == 2 ? IM_COL32(150, 80, 255, 40) : IM_COL32(60, 200, 255, 22);
            dl->AddRectFilled(ImVec2(B0.x - g, B0.y - g), ImVec2(B1.x + g, B1.y + g), c, g);
        }
        dl->AddRectFilled(B0, B1, IM_COL32(6, 6, 12, 255));
        if (live && rooms_light() && !g_tv_open) {     /* (2026-12-15) light mode: nothing fetched until it is opened */
            for (float y = B0.y; y < B1.y; y += 2 * z) dl->AddLine(ImVec2(B0.x, y), ImVec2(B1.x, y), IM_COL32(40, 20, 60, 90));
            float s = bh * 0.14f, pw = tv_live_pill(dl, F, ImVec2((B0.x + B1.x) * 0.5f - bh * 0.25f, B0.y + bh * 0.16f), s); (void)pw;
            char nm[96]; snprintf(nm, sizeof nm, "%s", t->tv_name[0] ? t->tv_name : "The tournament's stream");
            float s1 = bh * 0.09f; hs_text_outline(dl, F, s1, ImVec2((B0.x + B1.x - hs_w(F, s1, nm)) * 0.5f, B0.y + bh * 0.42f), IM_COL32(255, 255, 255, 240), IM_COL32(40, 10, 60, 230), nm);
            float s2 = bh * 0.065f; const char *t2 = room == 0 ? "Click the screen (or A in front of it) to watch" : "Press A in front of the stage to watch";
            dl->AddText(f, s2, ImVec2((B0.x + B1.x - hs_w(f, s2, t2)) * 0.5f, B0.y + bh * 0.64f), IM_COL32(255, 200, 90, 240), t2);
            float s3 = bh * 0.045f; const char *t3 = "(light rooms: F1 > Graphics)";
            dl->AddText(f, s3, ImVec2((B0.x + B1.x - hs_w(f, s3, t3)) * 0.5f, B0.y + bh * 0.78f), IM_COL32(200, 190, 220, 180), t3);
        } else if (live && st.state == TV_PLAYING && st.w > 0) {
            ImVec2 p0, p1; tv_box_fit(tv_aspect(st), B0, B1, &p0, &p1);
            dl->AddImage((ImTextureID)(intptr_t)MENU_STREAM, p0, p1);
        } else if (live) {
            tv_state_text(dl, f, ImVec2((B0.x + B1.x) * 0.5f, (B0.y + B1.y) * 0.5f), bh * 0.07f, st, t->tv_name);
        } else {                                        /* OFF AIR: a dim test card with the club's colours */
            static const ImU32 bars[6] = {IM_COL32(120, 60, 200, 255), IM_COL32(220, 60, 160, 255), IM_COL32(255, 120, 80, 255),
                                          IM_COL32(40, 200, 220, 255), IM_COL32(60, 220, 120, 255), IM_COL32(230, 210, 80, 255)};
            for (int i = 0; i < 6; i++) dl->AddRectFilled(ImVec2(B0.x + bw * i / 6.0f, B0.y), ImVec2(B0.x + bw * (i + 1) / 6.0f, B0.y + bh * 0.62f), hs_alpha(bars[i], 0.22f));
            for (float y = B0.y; y < B1.y; y += 2 * z) dl->AddLine(ImVec2(B0.x, y), ImVec2(B1.x, y), IM_COL32(0, 0, 0, 60));
            float s = bh * 0.16f; const char *t1 = "OFF AIR";
            hs_text_outline(dl, F, s, ImVec2((B0.x + B1.x - hs_w(F, s, t1)) * 0.5f, B0.y + bh * 0.3f), IM_COL32(255, 255, 255, 200), IM_COL32(40, 10, 60, 220), t1);
            float s2 = bh * 0.06f; const char *t2 = "The tournament's stream shows here when it is on";
            dl->AddText(f, s2, ImVec2((B0.x + B1.x - hs_w(f, s2, t2)) * 0.5f, B0.y + bh * 0.62f), IM_COL32(220, 210, 240, 200), t2);
        }
        if (room == 0) {                                /* the Ranked Room's: a click on it = a bit bigger (the mouse over it: a white edge) */
            ImVec2 mp = ImGui::GetIO().MousePos; int over = mp.x >= B0.x && mp.x <= B1.x && mp.y >= B0.y && mp.y <= B1.y;
            int free_ = !g_lr_open && !g_tv_open && !g_jk_open && !g_cl_open && !g_tw_open && !g_hm_av_open && !g_hm_intro && !g_hall_bg;
            if (over && free_) dl->AddRect(B0, B1, IM_COL32(255, 255, 255, 200), 0, 0, z < 2 ? 1.0f : z * 0.6f);
            if (over && free_ && hm_clicked()) tv_mid_open("a click on the screen");
        }
        if (R.has_stg) {                                /* the platform's neon lip: pulsing while live, steady and dim when not */
            ImVec2 l0 = S((float)R.stg[0], (float)R.stg[3] - 6), l1 = S((float)R.stg[2], (float)R.stg[3]);
            float a = live && tv_lights_on() ? 0.55f + 0.45f * sinf(now * 3.0f) : 0.25f;
            dl->AddRectFilled(ImVec2(l0.x, l0.y - 2 * z), ImVec2(l1.x, l1.y + 6 * z), hs_alpha(IM_COL32(255, 90, 210, 90), a));
        }
        return;
    }
    /* over the players: the beams (two rigs above the screen's sides, sweeping over the stage while live) */
    if (live && tv_lights_on() && R.has_stg) {
        static const ImU32 cols[4] = {IM_COL32(170, 80, 255, 46), IM_COL32(40, 220, 255, 40), IM_COL32(255, 60, 190, 44), IM_COL32(120, 255, 160, 34)};
        const float rx[4] = {(float)R.big[0] - 36, (float)R.big[0] - 14, (float)R.big[2] + 14, (float)R.big[2] + 36};
        for (int k = 0; k < 4; k++) {
            ImVec2 a = S(rx[k], 6);
            float span = (R.stg[2] - R.stg[0]) * 0.42f, mid = (R.stg[0] + R.stg[2]) * 0.5f;
            float tx = mid + span * sinf(now * (0.55f + 0.13f * k) + k * 1.7f), w = 22.0f + 6.0f * sinf(now * 1.3f + k);
            ImVec2 b = S(tx - w, front + 10), c = S(tx + w, front + 10);
            dl->AddTriangleFilled(a, b, c, cols[k]);
            dl->AddCircleFilled(S(tx, front + 6), w * z * 0.9f, hs_alpha(cols[k], 0.9f), 20);      /* (its pool of light on the floor) */
            dl->AddCircleFilled(a, 3.0f * z, IM_COL32(255, 255, 255, 230), 10);                   /* (the lamp) */
        }
    }
    if (live) {                                         /* EN VIVO and the streamer's name over the picture's top corners */
        float s = bh * 0.07f; if (s < H * 0.016f) s = H * 0.016f;
        float w = tv_live_pill(dl, F, ImVec2(B0.x + s * 0.5f, B0.y + s * 0.5f), s);
        if (t->tv_name[0]) {
            char n[48]; hs_fit(n, sizeof n, f, s, bw - w - s * 3, t->tv_name);
            float nw = hs_w(f, s, n) + s;
            dl->AddRectFilled(ImVec2(B0.x + s * 0.5f + w + s * 0.3f, B0.y + s * 0.5f), ImVec2(B0.x + s * 0.8f + w + nw, B0.y + s * 1.95f), IM_COL32(10, 8, 20, 200), s * 0.35f);
            dl->AddText(f, s, ImVec2(B0.x + s * 1.3f + w, B0.y + s * 0.7f), IM_COL32(255, 255, 255, 255), n);
        }
    }
    {   float s = bh * 0.075f; if (s < H * 0.017f) s = H * 0.017f;      /* the stage set: its score under the screen */
        tv_lower_third(dl, f, F, t, ImVec2((B0.x + B1.x) * 0.5f, B1.y + s * 1.3f), s);
    }
}

/* ---- the stream on the whole screen */
static void tv_screen_open(const char *why) {
    const NetTourney *t = hm_tour();
    if (!t->tv_sid[0]) { hs_toast("Nobody is streaming right now: the stream shows on the big screen when it starts", IM_COL32(255, 200, 90, 255)); return; }
    g_tv_open = 1;
    printf("menu: tv screen opened (%s): %s\n", why, t->tv_name); fflush(stdout);
}
static int tv_keys(uint64_t down) {                     /* its keys while open (1 = taken) */
    if (!g_tv_open) return 0;
    float v = g_tv_vol;
    if (down & (BIT(B_L) | BIT(B_LEFT))) v -= 0.1f;
    if (down & (BIT(B_R) | BIT(B_RIGHT))) v += 0.1f;
    if (v < 0) v = 0; if (v > 1) v = 1;
    if (v != g_tv_vol) { g_tv_vol = v; hm_config_save(); }
    if ((down & BIT(B_X)) && g_tv_open == 1) {
        if (tv_lights_on()) g_tv_lights = 0; else { g_tv_lights = 1; g_tv_lights_touched = 1; }
        hm_config_save(); hs_toast(tv_lights_on() ? "The stage's lights: on" : "The stage's lights: off (lighter for slow PCs)", IM_COL32(200, 200, 255, 255));
    }
    if (down & (BIT(B_B) | BIT(B_A) | BIT(B_PLUS))) { g_tv_open = 0; printf("menu: tv screen closed\n"); fflush(stdout); }
    return 1;
}
static void tv_draw(ImDrawList *dl, ImFont *f, ImFont *F, float W, float H) {
    if (!g_tv_open) return;
    const NetTourney *t = hm_tour();
    if (!t->tv_sid[0]) { g_tv_open = 0; hs_toast("The stream ended", IM_COL32(255, 200, 90, 255)); return; }
    tv_want(t->tv_sid, g_tv_vol, g_tv_vol > 0 ? 0.25f : 1.0f);
    TvStatus st; tv_status(&st);
    if (g_tv_open == 2) {                               /* (2026-12-17) a bit bigger, over the Ranked Room's map: the same screen, its frame and glow */
        const float now = (float)ImGui::GetTime();
        dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, 150));
        float bw = W * 0.62f, bh = bw * 9.0f / 16.0f; if (bh > H * 0.70f) { bh = H * 0.70f; bw = bh * 16.0f / 9.0f; }
        ImVec2 B0((W - bw) * 0.5f, (H - bh) * 0.46f), B1(B0.x + bw, B0.y + bh), p0, p1;
        if (tv_lights_on()) for (int k = 3; k >= 1; k--) {
            float g = bh * (0.012f + 0.012f * k) * (0.8f + 0.2f * sinf(now * 2.2f));
            ImU32 c = k == 1 ? IM_COL32(255, 80, 200, 70) : k == 2 ? IM_COL32(150, 80, 255, 40) : IM_COL32(60, 200, 255, 22);
            dl->AddRectFilled(ImVec2(B0.x - g, B0.y - g), ImVec2(B1.x + g, B1.y + g), c, g);
        }
        float e = bh * 0.012f;
        dl->AddRectFilled(ImVec2(B0.x - e, B0.y - e), ImVec2(B1.x + e, B1.y + e), IM_COL32(24, 22, 34, 255), e);      /* (the frame) */
        dl->AddRectFilled(B0, B1, IM_COL32(6, 6, 12, 255));
        if (st.state == TV_PLAYING && st.w > 0) { tv_box_fit(tv_aspect(st), B0, B1, &p0, &p1); dl->AddImage((ImTextureID)(intptr_t)MENU_STREAM, p0, p1); }
        else tv_state_text(dl, f, ImVec2((B0.x + B1.x) * 0.5f, (B0.y + B1.y) * 0.5f), bh * 0.05f, st, t->tv_name);
        float s = bh * 0.045f;
        float w = tv_live_pill(dl, F, ImVec2(B0.x + s * 0.5f, B0.y + s * 0.5f), s);
        if (t->tv_name[0]) {
            char n[48]; hs_fit(n, sizeof n, f, s, bw - w - s * 3, t->tv_name);
            float nw = hs_w(f, s, n) + s;
            dl->AddRectFilled(ImVec2(B0.x + s * 0.5f + w + s * 0.3f, B0.y + s * 0.5f), ImVec2(B0.x + s * 0.8f + w + nw, B0.y + s * 1.95f), IM_COL32(10, 8, 20, 200), s * 0.35f);
            dl->AddText(f, s, ImVec2(B0.x + s * 1.3f + w, B0.y + s * 0.7f), IM_COL32(255, 255, 255, 255), n);
        }
        tv_lower_third(dl, f, F, t, ImVec2(W * 0.5f, B1.y + s * 1.6f), s * 1.1f);
        float by = H * 0.95f, bs = H * 0.024f, bx = W * 0.03f;
        char vol[40]; snprintf(vol, sizeof vol, "Volume %d%%", (int)(g_tv_vol * 100 + 0.5f));
        hs_button(dl, f, bs, &bx, by, "L/R", vol);
        hs_button(dl, f, bs, &bx, by, "B", "Back (or a click)");
        const char *d = "A few seconds behind the stream";
        dl->AddText(f, bs * 0.85f, ImVec2(W * 0.97f - hs_w(f, bs * 0.85f, d), by - bs * 0.45f), IM_COL32(140, 140, 170, 255), d);
        if (ImGui::GetFrameCount() != g_tv_mid_frame && hm_clicked()) { g_tv_open = 0; printf("menu: tv screen closed (a click)\n"); fflush(stdout); }
        return;
    }
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, 255));
    ImVec2 a(W * 0.01f, H * 0.075f), b(W * 0.99f, H * 0.905f), p0, p1;
    tv_box_fit(tv_aspect(st), a, b, &p0, &p1);
    if (st.state == TV_PLAYING && st.w > 0) dl->AddImage((ImTextureID)(intptr_t)MENU_STREAM, p0, p1);
    else tv_state_text(dl, f, ImVec2(W * 0.5f, H * 0.48f), H * 0.03f, st, t->tv_name);
    /* the top bar: EN VIVO, the streamer, the set on the stage */
    float s = H * 0.026f;
    float w = tv_live_pill(dl, F, ImVec2(W * 0.02f, H * 0.018f), s);
    char n[64]; snprintf(n, sizeof n, "%s", t->tv_name);
    dl->AddText(f, s * 1.1f, ImVec2(W * 0.02f + w + s * 0.7f, H * 0.018f + s * 0.12f), IM_COL32(255, 255, 255, 255), n);
    if (st.state == TV_PLAYING) {
        char q[80]; snprintf(q, sizeof q, "%dx%d  %.0f fps", st.src_w, st.src_h, st.fps);
        dl->AddText(f, s * 0.75f, ImVec2(W * 0.98f - hs_w(f, s * 0.75f, q), H * 0.025f), IM_COL32(140, 140, 170, 255), q);
    }
    tv_lower_third(dl, f, F, t, ImVec2(W * 0.5f, H * 0.04f), s * 0.85f);
    /* the bottom bar: the volume, the buttons */
    float by = H * 0.95f, bs = H * 0.024f, bx = W * 0.03f;
    char vol[40]; snprintf(vol, sizeof vol, "Volume %d%%", (int)(g_tv_vol * 100 + 0.5f));
    hs_button(dl, f, bs, &bx, by, "L/R", vol);
    hs_button(dl, f, bs, &bx, by, "X", tv_lights_on() ? "Stage lights: on" : "Stage lights: off");
    hs_button(dl, f, bs, &bx, by, "B", "Back to the room");
    const char *d = "A few seconds behind the stream";
    dl->AddText(f, bs * 0.85f, ImVec2(W * 0.97f - hs_w(f, bs * 0.85f, d), by - bs * 0.45f), IM_COL32(140, 140, 170, 255), d);
}
