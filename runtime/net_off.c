/* Online play is not in the Linux build yet (net_relay.c uses Winsock extensions and COM UPnP; tools/lifter/build.py
 * leaves it out there). These are the net_relay.h functions nnldn.c calls, answering as with SSBU_ONLINE unset:
 * net_online() is 0, so nnldn_register() registers nothing and the game's Local Wireless stays the offline console's. */
#include <stdint.h>
#include <string.h>
#include "net_relay.h"

int net_online(void) { return 0; }
int net_mode(void) { return 0; }
int net_log_level(void) { return 0; }
void net_start(void) {}
uint32_t net_my_ip(void) { return 0; }
int net_rb_no_destination(void) { return 0; }      /* (R3 pub1) rb_net.c's notice */
int net_rb_ready(void) { return 0; }                /* rb_net.c (rollback over the network: off without online play) */
int net_rb_send(const void *p, int n) { (void)p; (void)n; return 0; }
int net_rbg_send(uint64_t key, const void *p, int n) { (void)key; (void)p; (void)n; return 0; }      /* (2026-11-02) a Battle Arena's spectators */
int net_lobby_gone(void) { return 0; }
uint64_t net_copy_id(void) { return 0; }            /* (2026-11-09) online_menu.inc om_nsa_id: no copy id without net_relay.c */
void net_list_rooms(uint32_t seq) { (void)seq; }
void net_send(uint32_t src, uint16_t sport, uint32_t dst, uint16_t dport, const void *data, uint32_t len) {
    (void)src; (void)sport; (void)dst; (void)dport; (void)data; (void)len;
}
int net_room_refusal(uint32_t host, char *why, size_t n) { (void)host; (void)why; (void)n; return 0; }
/* the settings menu (menu.cpp: the Online pages, the stats overlay): what the online code answers when it is off */
const char *net_room_code(void) { return ""; }
const char *net_lan_code(void) { return ""; }
const char *net_upnp_result(void) { return ""; }
#include "net_stats.h"
void net_stats_get(NetStats *o) { memset(o, 0, sizeof *o); o->state = NET_OFFLINE; o->ping_ms = -1; }
int net_rooms_get(NetRoom *out, int max, int *state) { (void)out; (void)max; if (state) *state = 0; return 0; }
const char *net_build_id(void) { return ""; }
const char *net_my_name(void) { return ""; }
const char *net_rb_peer_name(void) { return ""; }      /* (2026-12-13) net_session.c's lag notes */
int net_lobby_ping_ms(void) { return -1; }
int net_lobby_pong_age_ms(void) { return -1; }
int net_hall_fighter_name(int idx, char out[33]) { (void)idx; out[0] = 0; return 0; }
const char *net_mods_text(void) { return "none"; }
uint32_t net_match_host(void) { return 0; }
void net_match_find(void) {}
void net_match_find_rb(void) {}
void net_match_cancel(void) {}
void net_match_get(NetMatch *o) { memset(o, 0, sizeof *o); o->state = MM_OFFLINE; o->players = o->searching = o->code_players = -1; }
void net_room_score_get(NetRoomScore *o) { memset(o, 0, sizeof *o); o->age_ms = 1 << 30; }
int net_account_code(char *out, int n) { if (n > 0) out[0] = 0; return 0; }      /* (2026-12-04: no account without online play) */
void net_ladder_get(NetLadder *o) { memset(o, 0, sizeof *o); o->state = NET_LADDER_OFF; o->last_outcome = -1; }   /* (ladder: off without online play) */
void net_open_arenas_get(NetOpenArenas *o) { memset(o, 0, sizeof *o); o->age_ms = 1 << 30; }      /* (2026-12-01: no lobby without online play) */
void net_ladder_result(const NetLadderResult *r) { (void)r; }
int net_left_notice_get(NetLeftNotice *o) { memset(o, 0, sizeof *o); return 0; }
void net_left_notice_seen(unsigned gid) { (void)gid; }
void net_crash_notice(int kind) { (void)kind; }
void net_arena_get(NetArena *o) { memset(o, 0, sizeof *o); }            /* (arena: nothing without online play) */
void net_arena_join(int in) { (void)in; }
int net_arena_turn(void) { return 0; }
int net_arena_queued(void) { return 0; }
void net_hall_get(NetHall *out) { memset(out, 0, sizeof *out); }
void net_hall_walk_send(int x, int y, int look, int avatar, uint32_t code) { (void)x; (void)y; (void)look; (void)avatar; (void)code; }      /* (lobby 3.6) */
int net_hall_walk_get(NetHallWalker *out, int max) { (void)out; (void)max; return 0; }
void net_tourney_get(NetTourney *o) { memset(o, 0, sizeof *o); o->me = o->set = -1; o->dcw_who = -1; }   /* (tournaments: none without online play) */
void net_tourney_peek(NetTourney *o) { net_tourney_get(o); }
void net_tourney_look(int tid) { (void)tid; }
void net_tourney_create(const char *name, int bo, int bo_top8, int bo_finals, int bans, int stocks, int noshow_min, int arena_min) { (void)arena_min; (void)name; (void)bo; (void)bo_top8; (void)bo_finals; (void)bans; (void)stocks; (void)noshow_min; }
void net_tourney_simple(int op, int tid) { (void)op; (void)tid; }
void net_tourney_seed_mode(int tid, int mode) { (void)tid; (void)mode; }
void net_tourney_move(int tid, int from, int to) { (void)tid; (void)from; (void)to; }
void net_tourney_dq(int tid, int entrant) { (void)tid; (void)entrant; }
void net_tourney_result(int tid, int set, int winner) { (void)tid; (void)set; (void)winner; }
void net_tourney_decide(int tid, int set, int side) { (void)tid; (void)set; (void)side; }
void net_tourney_hold(int tid, int set) { (void)tid; (void)set; }
void net_tourney_on_stage(int tid, int set, int on) { (void)tid; (void)set; (void)on; }
void net_tourney_problem(int reason) { (void)reason; }
void net_tourney_stage(int tid, int set, const char *stage) { (void)tid; (void)set; (void)stage; }
const char *net_tourney_stage_name(const char *stage) { return stage; }
int net_tourney_queued(void) { return 0; }
int net_tourney_turn(void) { return 0; }
void net_tourney_ready(uint64_t chara, int confirm) { (void)chara; (void)confirm; }
void net_tourney_unready(void) {}
int net_tourney_match(char *stage, int n, int *stocks) { (void)stage; (void)n; (void)stocks; return 0; }
int net_tourney_start(void) { return 0; }
int net_tourney_in_match(void) { return 0; }
long long net_tourney_over_ms(void) { return -1; }
void net_tourney_watch(int tid, int set) { (void)tid; (void)set; }
void net_tourney_watch_ready(int ready) { (void)ready; }
void net_tourney_cut(int tid, int choice) { (void)tid; (void)choice; }
int net_tourney_watch_start(void) { return 0; }
uint32_t net_tourney_late_gid(void) { return 0; }
int net_tourney_watch_pending(uint32_t *gid, int *seat) { (void)gid; (void)seat; return 0; }
int net_tourney_watch_status(char *out, int n) { if (n > 0) out[0] = 0; return -1; }
int net_tourney_spec(uint32_t *gid, int *n) { (void)gid; (void)n; return 0; }
void net_hall_op(int op, uint32_t arg, const char *code) { (void)op; (void)arg; (void)code; }
const char *net_hall_name(const NetHall *h, uint32_t ip) { (void)h; (void)ip; return ""; }
void net_hall_list(NetHallList *out) { memset(out, 0, sizeof *out); }
void net_hall_pick_set(const char *internal) { (void)internal; }
const char *net_hall_pick(void) { return ""; }
int net_pick_colour(void) { return -1; }
void net_pick_colour_set(int colour) { (void)colour; }
uint64_t net_hall_chara(void) { return 0; }
void net_hall_ctl_set(int profile, const char *name) { (void)profile; (void)name; }
int net_hall_ctl(void) { return -1; }
const char *net_hall_ctl_name(void) { return ""; }
void net_hall_stage_set(const char *internal) { (void)internal; }
const char *net_hall_stage(void) { return ""; }
uint64_t net_hall_stage_id(void) { return 0; }
uint64_t net_hall_stage_music(uint64_t stage_id) { (void)stage_id; return 0; }
int net_hall_member(void) { return 0; }
int net_hall_asked(void) { return 0; }
int net_hall_watch(uint32_t *gid, int *seat, int *nq, int *go) { (void)gid; (void)seat; (void)nq; (void)go; return 0; }
void net_hall_watch_now(void) { }
uint32_t net_hall_late_gid(void) { return 0; }
void net_hall_get_ready(void) { }
int net_hall_ready(void) { return 1; }
void net_hall_ready_set(int on) { (void)on; }
void net_hall_match_over(void) { }
void net_hall_parked(uint64_t chara, int by_pilot) { (void)chara; (void)by_pilot; }
void net_arena_create(void) {}
void net_arena_close(void) {}
void net_arena_kick(const char *name) { (void)name; }
void net_relay_prefer(uint32_t peer, int on) { (void)peer; (void)on; }      /* (2026-12-09) net_session.c: an owner's match through the relay */
int net_relay_preferred(void) { return 0; }
int net_relay_in_use(void) { return 0; }
/* (2026-12-10, lobby 3.5) SotoCoins: no shop without online play */
void net_hall_money(int op, uint32_t who, int bo, int coins) { (void)op; (void)who; (void)bo; (void)coins; }
void net_shop_get(NetShop *o) { memset(o, 0, sizeof *o); }
int net_daily_get(NetDaily *o) { memset(o, 0, sizeof *o); return 0; }
int net_shop_notes(NetShopNote *out, int max) { (void)out; (void)max; return 0; }
int net_capture_ok(void) { return 0; }
void net_shop_watch(void) {}
void net_shop_op(int op, uint32_t arg, const char *text) { (void)op; (void)arg; (void)text; }
void net_ladder_table_fetch(int force) { (void)force; }
void net_ladder_day_fetch(int force) { (void)force; }
int net_ladder_day(NetDayRow *out, int max, int *state, char *day, size_t day_len) { (void)out; (void)max; if (state) *state = -1; if (day && day_len) day[0] = 0; return 0; }
void net_arc_op(int op, int cab, uint32_t hash, uint32_t size, const char *title, const char *file) { (void)op; (void)cab; (void)hash; (void)size; (void)title; (void)file; }
int net_arc_cabs(NetArcCab *out, int max) { (void)out; (void)max; return 0; }
void net_juke_op(int op, int kind, uint64_t id, const char *title) { (void)op; (void)kind; (void)id; (void)title; }
int net_juke_state(NetJuke *out) { (void)out; return 0; }
void net_coli_op(int op, int ft, uint32_t arg, int coins) { (void)op; (void)ft; (void)arg; (void)coins; }
int net_coli_state(NetColi *out) { (void)out; return 0; }
void net_town_op(int op, uint32_t arg, uint32_t arg2) { (void)op; (void)arg; (void)arg2; }
/* (2026-12-22) the team houses */
void net_house_op(int op, uint32_t a, uint32_t b, uint32_t c, const char *text) { (void)op; (void)a; (void)b; (void)c; (void)text; }
int net_house_state(NetHouse *out) { (void)out; return 0; }
void net_house_logo_send(const unsigned char *logo, int n) { (void)logo; (void)n; }
int net_house_logo(int house, int ver, unsigned char *out, int cap) { (void)house; (void)ver; (void)out; (void)cap; return 0; }
void net_hall_walk_where(int house) { (void)house; }
int net_town_state(NetTown *out) { (void)out; return 0; }
int net_ball_state(NetBall *out) { (void)out; return 0; }
void net_tv_op(int op, int arg, const char *vid, uint32_t secs, const char *title) { (void)op; (void)arg; (void)vid; (void)secs; (void)title; }
int net_tv_state(NetTv *out) { (void)out; return 0; }
void net_voice_hello(int flags) { (void)flags; }
int net_voice_info(NetVoiceInfo *out) { (void)out; return 0; }
void net_voice_send(unsigned seq, const uint8_t *frame, int n) { (void)seq; (void)frame; (void)n; }
int net_tv_found(NetTvFound *out) { out->n = 0; return 0; }
int net_tv_url(const char *key, const char *mine, char *out, int n) { (void)key; (void)mine; (void)out; (void)n; return 0; }
int net_arc_go_take(NetArcGo *out) { (void)out; return 0; }
void net_arc_send_in(const uint8_t *body, int n) { (void)body; (void)n; }
int net_media_get(const char *name, const char *out_path, volatile long *count, uint32_t most) { (void)name; (void)out_path; (void)count; (void)most; return -1; }
int net_juke_list(const char *out_path) { (void)out_path; return -1; }
int net_juke_get(uint32_t n, const char *out_path, volatile long *count) { (void)n; (void)out_path; (void)count; return -1; }
int net_juke_up(const char *mp3_path, const char *title_utf8, uint32_t *id) { (void)mp3_path; (void)title_utf8; *id = 0; return -1; }
int net_web_fetch(const char *path, uint8_t **out, size_t *len, uint32_t most) { (void)path; (void)most; *out = NULL; *len = 0; return -1; }
int net_sha256_file(const char *path, char hex[65]) { (void)path; hex[0] = 0; return 0; }
int net_ladder_table(NetLadderRow *out, int max, int *state) { (void)out; (void)max; if (state) *state = -1; return 0; }
int net_skin_status(uint32_t id, float *done) { (void)id; if (done) *done = 0; return 0; }
void net_skin_fetch(uint32_t id, uint32_t size, const char *sha) { (void)id; (void)size; (void)sha; }
int net_skin_thumb(uint32_t id, char *path, int n) { (void)id; (void)path; (void)n; return 0; }
int net_skin_for(uint64_t ui_chara, int mine, char *dir, int n) { (void)ui_chara; (void)mine; (void)dir; (void)n; return 0; }
int net_skin_for_seat(uint64_t ui_chara, int seat, char *dir, int n) { (void)ui_chara; (void)seat; (void)dir; (void)n; return 0; }
void net_skin_failed(uint32_t id) { (void)id; }
