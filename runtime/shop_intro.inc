/* (2026-12-10, owner: "the first time a player opens the update it must guide them to the shop and explain how it works:
 * an onboarding of the new feature" + "and a guide on how to do the moneymatches") Two guides of a few pages each, once per
 * PC (config\guide_<name>.txt: -1 read to the end, else how many times "later"; after 2 "later" it stops coming):
 *   SHOP        over the main menu (2 s on it, online, after the Ranked Room's own welcome): SotoCoins, the shop, packs,
 *               wearing a skin; its last A opens the shop.
 *   MONEYMATCH  the first time in the Ranked Room's screen (no question or panel open): step by step.
 * Right / A next, Left back, B later. F1 > Online shows either again. Included by menu.cpp after replay_screen.inc
 * (menu_shop_open, look_shop). SSBU_SHOP_INTRO=0: never by themselves. */
enum { GD_SHOP = 0, GD_MM, GD_N };
static int g_gd_open = -1, g_gd_page;
static volatile LONG g_gd_req = -1;
struct GdPage { const char *title; const char *lines[8]; const char *en; int hot; };     /* hot: the line in orange (-1 none) */
static const GdPage k_gd_shop[] = {
    {"SOTOCOINS: LAS MONEDAS DEL CLUB",
     {"No se compran con dinero y no valen dinero: son para skins y para moneymatches (sin dinero).",
      "Cada 2 semanas (lunes) recibes 1000 SotoCoins si jugaste",
      "al menos 3 partidas ranked en esas dos semanas.",
      "¿Quieres más? Gánaselas a alguien en un moneymatch.", NULL},
     "SotoCoins: the club's coins. 1000 every 2 weeks (3 ranked games). Not real money.", -1},
    {"LA TIENDA",
     {"Ábrela así: en el menú principal presiona ZR (teclado: S),",
      "baja hasta \"Shop\" y presiona A (teclado: Z).",
      "Cambia cada lunes: 2 skins de cada personaje que todos juegan,",
      "y TUS personajes salen primero. Escoge un personaje (X busca) y A.",
      "Precio por rareza: Común 300 · Rara 600 · Épica 1000 · Legendaria 1500.",
      "Y abre la página del autor (todos son de GameBanana, con su permiso).", NULL},
     "The shop: ZR > Shop. New skins every Monday, 2 per fighter; pick a fighter (X searches), A. Y: the author's page.", 0},
    {"OJO CON LOS PAQUETES",
     {"Algunos skins vienen de un paquete con varios colores.",
      "Si dice  PACK: ONLY COLOUR 3  compras SOLO ese color (un traje),",
      "aunque el dibujo muestre todos los trajes del paquete.",
      "Lo que compras es tuyo para siempre.", NULL},
     "Packs: \"PACK: ONLY COLOUR 3\" = you buy only that colour, not the whole pack.", 1},
    {"PONERTE UN SKIN",
     {"Al escoger peleador (Ranked Room o torneo), L / R (teclado: Q / E)",
      "pasa por los 8 colores y después por TUS skins de ese personaje.",
      "Te quedas en un skin = puesto. Vuelves a un color = quitado.",
      "Tu rival también ve tu skin (y tú el suyo).",
      "¿No te gustan los skins? F1 > Online > Show skins: apágalo",
      "y en TU juego todos salen con los colores normales.", NULL},
     "Wearing one: L / R in the fighter picker. Rivals see it. F1 > Online > Show skins turns them off.", 0},
    {"¡LISTO!",
     {"Para jugar un moneymatch (sin dinero): entra a la Ranked Room,",
      "la primera vez te explicamos el MONEYMATCH paso a paso.",
      "Estas guías se vuelven a ver en F1 > Online.", "",
      "A: ¡vamos a la tienda!", NULL},
     "Done! A: open the shop. The moneymatch guide shows in the Ranked Room. F1 > Online shows both again.", 4}};
static const GdPage k_gd_mm[] = {
    {"MONEYMATCH: SOTOCOINS EN JUEGO (SIN DINERO)",
     {"Un moneymatch es un set (Best of 3 o Best of 5) con SotoCoins en juego.",
      "Cada uno pone las mismas monedas y el GANADOR SE LLEVA TODO.",
      "Ejemplo: 200 cada uno, el que gana el set recibe 400.",
      "Necesitas 10 partidas ranked y las SotoCoins que pones.", NULL},
     "A moneymatch: a Bo3 / Bo5 set, both put the same coins, the winner takes all. 10 ranked games needed.", 1},
    {"1. RETAR A ALGUIEN",
     {"Los dos tienen que estar LIBRES: sin sentarse en una estación ni en fila",
      "(si estás en fila, Y para salirte).",
      "Con Derecha pasa a la lista de jugadores, elige a tu rival y presiona A.",
      "Se abre el cuadro CHALLENGE con 3 filas:",
      "   A normal match (sin monedas) · Best of 3 / 5 · SotoCoins (50 a 1000)",
      "Izquierda / Derecha cambia el set y las monedas. A en la fila 2 o 3: enviar.", NULL},
     "1. Both free. Right: the players list, A on your rival, choose Bo3/Bo5 and coins, A sends it.", -1},
    {"2. ACEPTAR (O NO)",
     {"A tu rival le sale:  \"MONEYMATCH BO3 for 200 SotoCoins!\"",
      "Tiene 60 segundos: A acepta, B rechaza.",
      "Mientras espera, A otra vez sobre él cancela tu oferta.",
      "Al aceptar, las monedas de los dos quedan apartadas (no se pueden gastar).", NULL},
     "2. Your rival has 60 s: A accepts, B declines. Once accepted both stakes are held.", 0},
    {"3. JUGAR EL SET",
     {"Se abre la pantalla del set (como en torneo): strikes de escenario, listos y a pelear.",
      "Gana el set el que llegue primero a 2 (Bo3) o a 3 (Bo5).",
      "Al terminar, el ganador recibe las monedas de los dos.",
      "Las peleas también cuentan para tu ranking.", NULL},
     "3. The set screen opens: stage strikes, ready, fight. The winner gets both stakes.", 2},
    {"REGLAS IMPORTANTES",
     {"Si alguien sale ANTES del game 1: se cancela y cada uno recupera lo suyo.",
      "Salir DESPUÉS del game 1 = PIERDES el set y las monedas.",
      "Si el set no termina en 2 horas, cada uno recupera sus monedas.",
      "No se puede contra cuentas de tu misma casa o PC.",
      "Entre las mismas dos personas: máximo 2000 SotoCoins ganadas por día.", NULL},
     "Leaving after game 1 loses. Not finished in 2 h: coins back. Not against your own home. 2000 a day per pair.", 1}};
static const GdPage *gd_pages(int g, int *n) {
    if (g == GD_MM) { *n = (int)(sizeof k_gd_mm / sizeof k_gd_mm[0]); return k_gd_mm; }
    *n = (int)(sizeof k_gd_shop / sizeof k_gd_shop[0]); return k_gd_shop;
}
static const char *gd_flag_path(int g) {
    static char path[GD_N][MAX_PATH + 64];
    if (!path[g][0]) { char exe[MAX_PATH], tmp[MAX_PATH + 48]; GetModuleFileNameA(NULL, exe, MAX_PATH); char *sl = strrchr(exe, '\\'); if (sl) *sl = 0;
        snprintf(tmp, sizeof tmp, "%s\\..\\config\\guide_%s.txt", exe, g == GD_MM ? "moneymatch" : "shop"); if (!_fullpath(path[g], tmp, MAX_PATH)) snprintf(path[g], sizeof path[g], "%s", tmp); }
    return path[g];
}
static int gd_skips(int g) { FILE *f = fopen(gd_flag_path(g), "r"); if (!f) return 0; int n = 0; if (fscanf(f, "%d", &n) != 1) n = -1; fclose(f); return n; }
static void gd_mark(int g, int n) { FILE *f = fopen(gd_flag_path(g), "w"); if (f) { fprintf(f, "%d\n", n); fclose(f); } }
static void gd_show(int g, const char *why) {
    if (g == g_gd_open) return;
    printf("menu: guide %s %s (%s)\n", (g >= 0 ? g : g_gd_open) == GD_MM ? "moneymatch" : "shop", g >= 0 ? "shown" : "closed", why); fflush(stdout);
    g_gd_open = g; g_gd_page = 0; if (g >= 0) net_shop_watch();
}
extern "C" void menu_guide_open(int g) { if (g >= 0 && g < GD_N) InterlockedExchange(&g_gd_req, g); }
static int gd_due(int g, int *asked) {                  /* this guide has not been read (and not put off twice) */
    const char *e = getenv("SSBU_SHOP_INTRO");
    if (*asked || (e && e[0] == '0')) return 0;
    int k = gd_skips(g); return k >= 0 && k < 2;
}
static int shop_intro_tick(uint64_t down) {              /* 1: a guide took the input */
    LONG r = InterlockedExchange(&g_gd_req, -1);
    if (r >= 0) gd_show((int)r, "F1 > Online");
    if (g_gd_open < 0) {
        static int asked[GD_N]; static ULONGLONG since[GD_N];
        {   static int tested; const char *t = getenv("SSBU_GUIDE_TEST");          /* (tests offline: "shop" / "mm" on the main menu) */
            if (t && !tested && match_start_on_main_menu() && !g_open) { tested = 1; gd_show(!strcmp(t, "mm") ? GD_MM : GD_SHOP, "SSBU_GUIDE_TEST"); return 1; } }
        ULONGLONG now = GetTickCount64();
        int base = !g_open && !osk_active() && !popup_on() && !dm_fight_on() && net_online() > 0;
        int ok[GD_N];
        ok[GD_SHOP] = base && gd_due(GD_SHOP, &asked[GD_SHOP]) && rr_joined_before() && !g_room_open && !g_hall_open && !g_t_open && !g_rs_open && match_start_on_main_menu();
        ok[GD_MM] = base && gd_due(GD_MM, &asked[GD_MM]) && g_hall_open && !g_hs_pick_open && !g_hs_stage_open && !g_hs_ctl_open && !g_hs_mm_to && !g_chat_panel
                    && !g_hs_ask_watch && !g_hs_ask_unqueue && !g_hs_ask_leave && !g_hs_ask_join;
        for (int g = 0; g < GD_N; g++) {
            if (!ok[g]) since[g] = 0;
            else if (!since[g]) since[g] = now;
            else if (now - since[g] >= 2000) { asked[g] = 1; gd_show(g, "first time on this PC"); return 1; }
        }
        return 0;
    }
    if (g_open || dm_fight_on() || (g_gd_open == GD_MM && !g_hall_open)) { gd_show(-1, "F1, a fight or the room's screen closed"); return 0; }
    int n; gd_pages(g_gd_open, &n);
    if (down & (BIT(B_RIGHT) | BIT(B_A))) {
        if (g_gd_page < n - 1) g_gd_page++;
        else { int g = g_gd_open; gd_mark(g, -1); gd_show(-1, "read to the end"); if (g == GD_SHOP) menu_shop_open(); }
    } else if ((down & BIT(B_LEFT)) && g_gd_page > 0) g_gd_page--;
    else if (down & BIT(B_B)) { int g = g_gd_open, k = gd_skips(g); gd_mark(g, g_gd_page == n - 1 || k < 0 ? -1 : k + 1); gd_show(-1, "B: later"); }
    return 1;
}
static void draw_shop_intro(void) {
    if (g_gd_open < 0) return;
    ImGuiIO &io = ImGui::GetIO();
    ImDrawList *dl = ImGui::GetForegroundDrawList();
    ImFont *f = ImGui::GetFont(), *g = g_font_game ? g_font_game : f;
    const float W = io.DisplaySize.x, H = io.DisplaySize.y;
    const ImU32 white = IM_COL32(245, 245, 250, 255), dim = IM_COL32(170, 175, 195, 255), gold = IM_COL32(255, 205, 60, 255),
                orange = IM_COL32(255, 160, 40, 255), green = IM_COL32(120, 240, 150, 255);
    int n; const GdPage *pages = gd_pages(g_gd_open, &n), *p = &pages[g_gd_page];
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(8, 7, 20, 238));
    for (int i = -6; i < 30; i++) dl->AddLine(ImVec2(W * 0.05f * i, H), ImVec2(W * 0.05f * i + H * 0.55f, 0), IM_COL32(255, 190, 60, 12), H * 0.012f);
    const char *top = g_gd_open == GD_MM ? "CÓMO HACER UN MONEYMATCH" : "¡NUEVO!  SOTOCOINS Y TIENDA DE SKINS";
    hs_text(dl, g, H * 0.05f, ImVec2((W - hs_w(g, H * 0.05f, top)) * 0.5f, H * 0.07f), gold, top);
    char pg[32]; snprintf(pg, sizeof pg, "%d / %d", g_gd_page + 1, n);
    hs_text(dl, f, H * 0.024f, ImVec2((W - hs_w(f, H * 0.024f, pg)) * 0.5f, H * 0.14f), dim, pg);
    float pw = W * 0.74f, px = (W - pw) * 0.5f, py = H * 0.19f, ph = H * 0.6f;
    hs_slant(dl, ImVec2(px, py), ImVec2(px + pw, py + ph), H * 0.016f, IM_COL32(40, 30, 90, 245), IM_COL32(20, 14, 50, 245));
    hs_slant_edge(dl, ImVec2(px, py), ImVec2(px + pw, py + ph), H * 0.016f, gold, H * 0.003f);
    float y = py + H * 0.04f, ts = H * 0.045f;
    hs_text(dl, g, ts, ImVec2((W - hs_w(g, ts, p->title)) * 0.5f, y), green, p->title);
    y += ts * 1.8f;
    float ls = H * 0.03f;
    for (int i = 0; i < 8 && p->lines[i]; i++) {
        const char *l = p->lines[i];
        if (!l[0]) { y += ls * 0.6f; continue; }
        char fit[200]; hs_fit(fit, sizeof fit, g, ls, pw * 0.88f, l);
        dl->AddCircleFilled(ImVec2(px + pw * 0.05f, y + ls * 0.55f), ls * 0.16f, gold);
        hs_text(dl, g, ls, ImVec2(px + pw * 0.075f, y), i == p->hot ? orange : white, fit);
        y += ls * 1.55f;
    }
    if (g_gd_page == 0) {                                /* the coins now */
        const NetShop *s = look_shop(); char bal[96] = "";
        if (s->known && !s->off[0]) snprintf(bal, sizeof bal, "Ahora tienes %d SotoCoins.", s->balance);
        if (bal[0]) hs_text(dl, g, H * 0.034f, ImVec2((W - hs_w(g, H * 0.034f, bal)) * 0.5f, py + ph - H * 0.11f), gold, bal);
    }
    char en[200]; hs_fit(en, sizeof en, f, H * 0.021f, pw * 0.95f, p->en);
    hs_text(dl, f, H * 0.021f, ImVec2((W - hs_w(f, H * 0.021f, en)) * 0.5f, py + ph - H * 0.05f), dim, en);
    for (int i = 0; i < n; i++)                          /* the dots */
        dl->AddCircleFilled(ImVec2(W * 0.5f + (i - (n - 1) * 0.5f) * H * 0.035f, py + ph + H * 0.035f), H * (i == g_gd_page ? 0.009f : 0.006f), i == g_gd_page ? gold : dim);
    float x = px, by = H * 0.93f, bs = H * 0.03f;
    if (g_gd_page < n - 1) hs_button(dl, f, bs, &x, by, "A", "Siguiente / Next");
    else hs_button(dl, f, bs, &x, by, "A", g_gd_open == GD_SHOP ? "Ir a la tienda / Open the shop" : "¡Entendido! / Got it");
    if (g_gd_page > 0) hs_button(dl, f, bs, &x, by, "<", "Atrás / Back");
    hs_button(dl, f, bs, &x, by, "B", "Después / Later");
}
