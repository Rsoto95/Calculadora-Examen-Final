/* U1: what the stats overlay of the settings menu shows about online play (menu.cpp, F2; plan\phases\U1_settings_menu.md).
 *
 * The overlay calls net_stats_get() once per drawn frame on the render thread. menu.cpp has a default that answers
 * "Offline" (net_stats_get_default, bound with /alternatename): the online code defines net_stats_get() itself and
 * the linker takes that one instead, with no change here. It must be cheap and must not block (read a few ints).
 *
 * Who fills which field:
 *   state, players, ping_ms       the online layer (nnldn.c / net_relay.c, track N3): connection state, players in the
 *                                 session (this PC included), round-trip time to the other side in ms (-1 = unknown)
 *   delay                         the rollback code (rb_*.c, track N1/R2): input delay in frames used now
 *   rollback_last, rollback_max   the rollback code: frames rolled back at the last rollback, the most this session
 * Run-ahead is not here: the overlay reads it itself (graphics.ini runahead / SSBU_RUNAHEAD, r1_state.c r1_ra_phase). */
#ifndef NET_STATS_H
#define NET_STATS_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { NET_OFFLINE = 0, NET_CONNECTING = 1, NET_CONNECTED = 2, NET_DISCONNECTED = 3 };
typedef struct { int state; int players; int ping_ms; int delay; int rollback_last, rollback_max; } NetStats;
void net_stats_get(NetStats *out);          /* fills every field; the default: state NET_OFFLINE, ping -1, the rest 0 */

/* O1 (plan\phases\O1_room_browser.md): the room browser of the settings menu (F1 > Online rooms), net_relay.c.
 * Every room of this lobby code, any game version or mod set; joinable = same build id as this game, otherwise why
 * says the cause in one or more lines ("Different version: this room is 13.0.4, you have 13.0.5", "MISSING: a, b"). */
typedef struct {
    uint32_t host;                          /* the host's virtual address */
    char name[33], build[41], version[24];  /* host name, build id, game version taken from it */
    int players, most, open, mine, joinable, mods_known, nmods;
    char mods[256];                         /* the room's mods, comma separated ("" = none) */
    char why[256];                          /* joinable == 0: the cause */
} NetRoom;
/* the rooms (at most max) and the browser's state: 0 online off, 1 waiting for the lobby, 2 the lobby does not answer
 * (an older lobby), 3 listed. Calling it keeps the list fresh (asked every 2 s while called). Never blocks long. */
int net_rooms_get(NetRoom *out, int max, int *state);
const char *net_build_id(void);             /* this game's build id ("ssbu-recomp-ldn1-13.0.5[+m<hash>]") */
const char *net_mods_text(void);            /* this game's mods ("none" or "name (hash), ...") */

/* O2 (plan\phases\O2_matchmaking.md): "Find an opponent" (F1 > Online), net_relay.c. The lobby pairs two searching players
 * of the same build id and lobby code and says who hosts; the host creates the Local Wireless room, the other finds it
 * first in the game's Rooms List. */
enum { MM_IDLE = 0, MM_SEARCHING, MM_MATCHED, MM_TIMEOUT, MM_PEER_LEFT, MM_TOGETHER, MM_EXPIRED,   /* (the lobby's states) */
       MM_ASKING, MM_OLD_LOBBY, MM_OFFLINE };                               /* asked, no answer yet; an older lobby; online off / not joined */
enum { MM_ROLE_HOST = 1, MM_ROLE_JOIN = 2 };
typedef struct {
    int state, role, room_open;             /* MM_*, MM_ROLE_* (MATCHED / TOGETHER), the host's room is open (listed) */
    uint32_t peer;                          /* the opponent's virtual address */
    char peer_name[33];
    int waited_s;                           /* seconds searching, or since the match */
    int players, searching, code_players;   /* lobby counts: players of this build and code, of them searching, players of
                                               every build of this code; -1 = not known (an older lobby / not joined yet) */
    int kind;                               /* (R3 net3) 1 = a Local Wireless search (F1 > Online), 2 = a rollback-match search (rb_net.c) */
} NetMatch;
void net_match_find(void);                  /* start searching (again) */
void net_match_cancel(void);                /* stop searching, or leave the match (the other player is told) */
void net_match_get(NetMatch *out);          /* never blocks */
/* (R3 net3, lobby 1.4) a search for a ROLLBACK match (rb_net.c: Smash versus with rollback on, in lobby / LAN mode, outside
 * a Local Wireless room): paired only with another such search; MM_MATCHED / MM_TOGETHER = the opponent is known, its
 * address is where the rollback messages go (net_rb_send) until the next search. */
void net_match_find_rb(void);
void net_match_find_rb_key(uint64_t key);    /* (2026-11-02) the same, paired only with a search of the same key (a Battle Arena: its gathering id) */

/* Ranked ladder (lobby 1.5, tools/net/ladder.py): this player's standing as the lobby last said it (WELCOME, RESULT_ACK;
 * F1 > Online), and the result of a rollback match that ladder_report.c hands over at its end (sent until acknowledged). */
enum { NET_LADDER_OFF = 0, NET_LADDER_UNKNOWN, NET_LADDER_UNRANKED, NET_LADDER_RANKED };
typedef struct {
    int state;                              /* NET_LADDER_*: off (SSBU_LADDER=0 / online off), not told yet (an older lobby says nothing) */
    int rating, rd, wins, losses, place;    /* (ranked) Glicko-2 rating and deviation, sets won and lost, place in the table */
    char text[33];                          /* the ladder name (ranked) or why not ranked */
    int last_outcome;                       /* the last match's result: -1 none, 0 waiting for the other game, 1 counted, 2 draw,
                                               3 disputed, 4 not ranked */
    int set_mine, set_theirs;               /* the set's games won by each, after that result */
    /* (2026-11-07, lobby 1.8) the score shown over an online fight: wins / losses of each fighter of this match, counted by
     * the lobby per player (its ladder id or name) over the session; score_on = told for the opponent of this match */
    int score_on;
    int score_w[2], score_l[2];             /* [0] this player, [1] the opponent */
    char score_name[2][33];                 /* their names: the ladder name, else the lobby name */
    /* (2026-12-01) ranks (tools/net/ladder.py; the 'R''K' block of WELCOME and RESULT_ACK): NET_RANK_* codes */
    int rank, rating_rank;                  /* this player's rank (Leyenda included), the rank its rating alone is worth */
    int placed, placement;                  /* counted games this season, games the placement needs (10) */
    int beaten, beaten_need;                /* distinct opponents beaten this season, the distinct wins the next locked rank needs (0: none) */
    int score_rank[2];                      /* the ranks of the two fighters of this match (SCORE) */
    /* the last settled game (RESULT_ACK's 'G''M' block): game_seq goes up by one each time one comes in */
    int game_seq, game_rank_before, game_rank, game_delta, game_weight, game_why;
    char game_opp[33];
} NetLadder;
/* (2026-12-01, finding a rival without a group chat) the open Battle Arenas the lobby knows (PONG's "OA" block, lobby 2.0):
 * where a host waits alone for a rival (the longest waiting first, never this player's own), how many are being played,
 * and whether this player is in a Battle Arena now (as the lobby saw it). The public Arena ID "RIVAL" (nex_server.py)
 * sends a player to the first of them. known = 0: an older lobby (no block). */
typedef struct { unsigned gid; char code[6]; int rank, waited_s; char name[33]; } NetOpenArena;
typedef struct { int known, in_arena, waiting, playing, n, age_ms; NetOpenArena a[4]; } NetOpenArenas;
void net_open_arenas_get(NetOpenArenas *o);
/* (2026-12-01) 21 Gran Maestro came in between; Leyenda moved from 21 to 22 (no season had ended: nothing stored with 21) */
enum { NET_RANK_NONE = 0, NET_RANK_PLACEMENT = 1, NET_RANK_FIRST = 2, NET_RANK_LAST_DIV = 19, NET_RANK_MAESTRO = 20, NET_RANK_GRAN_MAESTRO = 21,
       NET_RANK_LEYENDA = 22 };
/* why a game counted the way it did (ladder.py WHY_*) */
enum { NET_WHY_COUNTED = 0, NET_WHY_SAME_NET, NET_WHY_PAIR_CAP, NET_WHY_REVIEW, NET_WHY_DISPUTED, NET_WHY_DRAW, NET_WHY_UNRANKED,
       NET_WHY_OPP_LEFT, NET_WHY_YOU_LEFT, NET_WHY_REDUCED, NET_WHY_VOID, NET_WHY_PLACEMENT_OPP /* (2026-12-01) */ };
void net_ladder_get(NetLadder *out);        /* never blocks */
/* (2026-12-09, owner: "que quiten 40 pts esos casos y que salga un warning grande al jugador ... dandole la razon") a ranked
 * game this player lost by leaving it (tools/net/ladder.py LEAVE_PENALTY): the lobby sends it (LEFT_NOTICE) until the game
 * says it showed it (net_left_notice_seen). kind: 1 quit from the pause on the last stock, 2 the game / internet dropped on
 * the last stock, 3 closed the game after losing, 4 left the match (disconnected) in the fight, 0 other */
typedef struct { unsigned gid; int kind, delta, rating; long long at; char opp[33]; } NetLeftNotice;
int net_left_notice_get(NetLeftNotice *out);   /* 1 = one waiting to be shown */
void net_left_notice_seen(unsigned gid);
/* (2026-12-09) this game is ending in an error (a crash; kind 2: an online fight left because a game error could not be
 * repaired): the lobby is told at once (CRASHED), so the game it does not report is not counted as left. Any thread, from
 * a crash handler too: no locks, no allocation. */
void net_crash_notice(int kind);
/* (2026-12-04) this game's account code ("SSBU-" + base32 of graphics.ini ladder_id / ladder_key with a check), to log in on
 * the lobby's web pages; 0 without an identity (online play or the ladder off). n >= 96. */
int net_account_code(char *out, int n);
/* (2026-12-18) F1 > Online > Link account: a web account (a user name and a password made on the rankings page) becomes
 * part of this game account (net_shop.inc). net_link_ask: is it linked already? (when the menu opens); net_link_web: link
 * it; net_link_get -> NET_LINK_*, the linked user name, the lobby's refusal code. */
enum { NET_LINK_UNKNOWN, NET_LINK_BUSY, NET_LINK_NONE, NET_LINK_LINKED, NET_LINK_FAILED };
void net_link_ask(void);
void net_link_web(const char *user, const char *pass);
int net_link_get(char *user, int un, char *err, int en);
/* (2026-11-22) a Battle Arena's table as the lobby last said it (ROOM_SCORE, every 2 s while this player is of the room):
 * every player of the room, most wins first. n = 0 or age_ms large: none to show. */
typedef struct { int n, age_ms; unsigned gid; struct { char name[33]; int w, l, me, rank, rating; } row[16]; } NetRoomScore;   /* rank: NET_RANK_* (2026-12-01) */
void net_room_score_get(NetRoomScore *out); /* never blocks */
enum { NET_LADDER_F_ABANDON = 1, NET_LADDER_F_DISCONNECT = 2, NET_LADDER_F_STOCKS_FALLS = 4,
       NET_LADDER_F_PAD_LOST = 8,           /* (2026-12-06, lobby 2.9) a controller of this PC was unplugged during the fight */
       NET_LADDER_F_PEER_STALLED = 16,
       NET_LADDER_F_PAUSED_P1 = 32, NET_LADDER_F_PAUSED_P2 = 64 };     /* (2026-12-09) an abandoned game: the player whose pause was open (his + in the final pads) */    /* (2026-12-06) the other game stopped sending its moves for 10 s (this one left the match) */   /* 4 (2026-11-07): stocks left = the rule's stocks less the falls */
typedef struct {
    uint64_t seed;                          /* the match handshake's seed: the same on both games */
    int slot;                               /* this game's player: 0 = player 1 */
    int rule_kind, stock;                   /* the agreed rules (1 = stock, stocks each) */
    int flags;                              /* NET_LADDER_F_* */
    uint32_t stage;                         /* the stage played (match block + 0x420) */
    uint64_t chara[2];                      /* the agreed ui_chara ids of player 1 and 2 */
    int stocks[2], dmg10[2];                /* stocks left, damage in tenths of a percent, at the last final frame */
    uint32_t frames, desyncs;               /* fight frames to that frame; checksum mismatches seen in the match */
} NetLadderResult;
void net_ladder_result(const NetLadderResult *r);

/* Arena (lobby 1.6, F1 > Arena, net_relay.c): a queue of players of this build and lobby code taking turns at 1-on-1
 * rollback matches (Smash versus); the winner stays. During this player's turn a Smash (versus) match searches the lobby
 * for the opponent of the turn by itself (net_session.c rbn_handshake). */
enum { NET_ARENA_OUT = 0, NET_ARENA_WAITING, NET_ARENA_TURN, NET_ARENA_PLAYING };
typedef struct { char name[33]; int streak; } NetArenaEntry;
typedef struct {
    int known;                              /* the lobby answered (0: not joined yet, or an older lobby without the arena) */
    int in;                                 /* this player asked to be in the queue */
    int status, place, streak, streak_limit, secs;   /* NET_ARENA_*, place in the queue (1 = next), wins in a row, the lobby's
                                               limit (0 none), seconds in this status */
    char opponent[33];                      /* (turn / playing) */
    int has_match, match_state;             /* the match of the arena now: NET_ARENA_TURN (not started yet) or NET_ARENA_PLAYING */
    NetArenaEntry match[2];
    int nqueue;
    NetArenaEntry queue[16];
    /* (room, 2026-10-30) a player makes the room and is its host (the lobby in its game in LAN mode); one room at a time */
    int has_room, is_host, room_players;    /* a room is open, this player is its host, players in it (queue + match) */
    char host[33];                          /* the host's name */
    int why;                                /* why this player was last taken out: 0 none, 1 removed by the host, 2 the room closed, 3 turn not started */
    int making;                             /* this game is making a room (becoming the network's lobby first) */
} NetArena;
void net_arena_get(NetArena *out);          /* never blocks; while it is called the state is asked for every second */
void net_arena_join(int in);                /* 1 = into the queue, 0 = out of the arena */
int net_arena_turn(void);                   /* 1 = this player's turn (or match) in the arena now */
int net_arena_queued(void);                 /* 1 = in the room's queue, its turn or its match (a Smash match then waits for the turn) */
void net_arena_create(void);                /* make a room and be its host (and in its queue) */
void net_arena_close(void);                 /* the host closes its room */
void net_arena_kick(const char *name);      /* the host removes a player from its room */

/* (2026-12-05, owner) TOURNAMENTS inside the game (lobby 2.6, tools/net/tournament.py; the main menu's "Tournament"):
 * double elimination, best of 3 (top 8 and the finals best of 5), 3 stocks, the 8 legal stages. What the lobby last said
 * (TOURNEY_STATE: the list and this player's set; TOURNEY_DOC: the bracket of the tournament looked at) and the requests
 * (each sent until the lobby acknowledges it). The rollback search (net_session.c) holds a tournament player at the
 * set-up until both players of its set are ready (net_tourney_turn). Ported from the feature/torneos-ladder branch. */
#define NET_T_LIST 8
#define NET_T_MAX 128
#define NET_T_SETS 256
#define NET_T_GAMES 640
#define NET_T_STAGES 12
#define NET_T_FLAGS 6
typedef struct { int id, players, signed_up, organizer; char state[12]; char name[33]; } NetTourneyItem;
typedef struct { int dq, rating; char name[33]; } NetTourneyEntrant;          /* rating -1: none yet */
typedef struct { int id, round, p[2], winner, score[2], bo; char br; char state[10];   /* br W / L / G; p: entrant, -1 a bye, -2 not known yet */
                 int live, live_game, flag; char live_phase[8], live_stage[24]; int station; } NetTourneySet;   /* station: (lobby 3.6) its Tournament Room station, 0 none */   /* live: being played now (its game, phase, stage); flag: waits for the organizer */
typedef struct { int set, game, winner; char stage[24]; uint64_t chara[2]; } NetTourneyGame;   /* a game played: winner side, its stage, the fighters (0 unknown) */
typedef struct { int tid, set, review; char text[160]; } NetTourneyFlag;       /* a set waiting for this organizer (review 1: its game is held) */
/* (2026-12-08, owner: "a big banner in the game to sign up for Thursday's tournament"; "reusable for other announcements") a
 * main-menu banner ("an" lines; tools/net/tournament.py ads_for): the organizers write them on the web page, a tournament with a
 * start time makes its own. tid: the tournament it invites to (0 none; signed_up: this player is in it); when: a time shown in
 * this PC's own time with a countdown (0 none); style gold / red / blue / green / purple; art "stage:<id>" / "fighter:<id>" ("") */
#define NET_ADS 3
typedef struct { int id, tid, signed_up; long long when; char style[12], art[44], title[100], sub[192]; int nchips; char chips[3][64]; } NetAd;
typedef struct {
    int known, off, account, can_create, pending;  /* off: the lobby has none; pending: a request not acknowledged yet */
    char err[160];                                 /* the lobby's answer to the last request ("" = done) */
    int n; NetTourneyItem list[NET_T_LIST];
    int focus, version;                            /* the tournament looked at (0 none), its bracket's version here (0: not here yet) */
    char tstate[12], seed_mode[10], organizer[33], name[33];
    int bo, bo_top8, bo_finals, bans, stocks;
    int nstarters, ncps; char starters[NET_T_STAGES][24], cps[NET_T_STAGES][24];
    int nent; NetTourneyEntrant ent[NET_T_MAX];
    int nsets; NetTourneySet sets[NET_T_SETS];
    int ngames; NetTourneyGame games[NET_T_GAMES];
    int nplaces; int places[NET_T_MAX][2];         /* place, entrant */
    /* this player in the tournament looked at */
    int me, set, side, host;                       /* entrant (-1: not in it), its set now (-1: none), its side, it hosts the match */
    int station;                                   /* (lobby 3.6) its set's station in the Tournament Room (0: none) */
    char status[8]; int place;                     /* without a set now: "wait", "out", "dq" or "done" (place) */
    char opp[33]; int mine, theirs, need, game, rule_stocks;
    char phase[8]; int my_turn, left; char stage[24];   /* phase strike / ban / pick / chars / go / playing / review; my_turn: a stage step is ours */
    int npool, nstruck; char pool[NET_T_STAGES][24], struck[NET_T_STAGES][24];
    int first;                                     /* the fighter order: 0 both blind (game 1), 1 this player first, 2 the other first */
    int ready_me, ready_them; uint64_t their_chara; char their_chara_name[33];   /* (their fighter: when they chose first) */
    int go;                                        /* both ready: the match may start */
    int own_id, own_in; char own_state[12], own_name[33];   /* the player's own tournament, whatever the list looks at ("mt"); own_in: checked in */
    char br; int round, set_bo, turn_secs;         /* its set: W / L / G, round, best of; seconds left of a stage step (-1 none) */
    char next_br; int next_round; char next_who[80];   /* without a set: the next one (next_br 0: none known) */
    /* (lobby 2.6) failures and disputes */
    int dcw_who, dcw_secs;                         /* a disconnected player's clock: -1 none, 0 this player, 1 the other one; seconds left */
    char review[120];                              /* the set's game waits for the organizer ("" no): why */
    int nlog; char log[3][160];                    /* the set's last history lines */
    int nflags; NetTourneyFlag flags[NET_T_FLAGS]; /* the organizer: sets waiting for a decision */
    /* (2026-12-05) */
    long long start_at;                            /* the tournament starts by itself then (epoch s, UTC; 0: the organizer starts it) */
    int ns_secs, ns_me;                            /* the set waits for a player to show up: seconds left (-1: no clock); ns_me 1: this player is the one awaited */
    /* (2026-12-05, lobby 2.7) a set watched from the bracket ("wt"; w_tid 0: none): its game's group, go (both its players
     * ready: the game starts now), the game's number, on (that game is being played), this game's seat among the watchers
     * (2.., 255: not waited for), "A vs B"; this player's own set: its watchers' group and how many to wait for ("sp") */
    int w_tid, w_set, w_go, w_game, w_on, w_seat; uint32_t w_gid; char w_names[80];
    /* (2026-12-16, lobby 3.11) what the watched set waits for ("wn"; wn_code -1: not told, an older lobby): 0 nothing, 1 a
     * player never came, 2 the game was cut, 3 a player lost the connection, 4 the organizer's review, 5 the set-up, 6 a
     * fighter's game left the lobby during a game; the seconds left of its clock when it came (-1 none; wn_at: this
     * game's tick then), the side (0 / 1, 2 both, 9 nobody), the sides whose game is not on the lobby (bits) */
    int wn_code, wn_left, wn_side, wn_off; unsigned long long wn_at;
    uint32_t sp_gid; int sp_n;
    /* (2026-12-06, lobby 2.9) a game cut by a disconnection or a desync ("cut"; cut_secs -1: none): seconds left to choose,
     * who cut it (0 unknown, 1 this player, 2 the other), the stocks left (-1 unknown), the choices (0 none, 1 Play again,
     * 2 Dispute), why; the watchers of this player's set the game still waits for ("spw"; spw_n 0: none), seconds left */
    int cut_secs, cut_culprit, cut_mine, cut_theirs, cut_cmine, cut_ctheirs; char cut_why[80];
    /* (2026-12-18, lobby 3.19, owner: the two players decide alone) the choices are now 1 play it again, 2 call a mod, 3 the
     * game is mine, 4 it is the other's: the two the same = done. "cutk": cut_last 1 = it is about the game that just ENDED
     * (a player reported it), cut_was its winner (1 me, 2 the other). The set's chat ("TOURNEY_CHAT", kept between states):
     * its last lines (set, number, name, text); the organizer and the mods get those of the sets in review */
    int cut_last, cut_was;
    int nch; struct { int set, n; char name[16], text[84]; } ch[12];
    int spw_n, spw_secs;
    /* (2026-12-08) the main menu's banners (every game of the build, account or not), and the prizes of the tournament looked
     * at (rating points of the 1st, 2nd, 3rd places; nprizes 0: none) */
    int nads; NetAd ads[NET_ADS];
    int nprizes, prizes[3];
    /* (2026-12-12, owner: an arena, the chess clubs' tournament by time; tools/net/tournament.py kind "arena") the list's
     * arenas ("ar" lines; l_arena 1: the item is one): seconds left (-1 not started), this player in it (0 no, 1 in, 2
     * paused), its points and place, the players in. The arena looked at (the doc's AT / A / AM lines; is_arena): its end
     * (epoch s) and duration, its table in order (entrant, place, sets won / lost, streak, state 0 free / 1 playing /
     * 2 paused / 3 not in the game, the entrant it plays or -1) and its last sets. leave_secs: this player's one-set
     * match (Ranked, moneymatch, an arena's) can be cancelled in that many seconds ("lv"; 0 now, -1 it cannot) */
    int l_arena[NET_T_LIST], l_left[NET_T_LIST], l_me[NET_T_LIST], l_points[NET_T_LIST], l_place[NET_T_LIST], l_in[NET_T_LIST];
    int is_arena, ar_dur; long long ar_end;
    int nar; struct { int ent, place, won, lost, streak, state, vs; } ar[NET_T_MAX];
    int narm; struct { int a, b, winner, sa, sb; } arm[12];
    int leave_secs;
    /* (2026-12-15, lobby 3.8) the Tournament Room's STAGE and giant screen: the listed streamer live on the club's server
     * ("tv": tv_sid[0] 0: nobody) and the set played on the stage ("onst"; onst_tid 0: none): its station (16 once it is
     * there), its score, "A|B" */
    char tv_sid[16], tv_name[33];
    int onst_tid, onst_set, onst_station, onst_a, onst_b; char onst_names[80];
    /* (2026-12-18, lobby 3.18) "ts": every set at a station of the Tournament Room, for everyone in it: who plays whom, the
     * set's score, the step of its next game (strike / ban / pick / chars / go / playing / cut / review; "-" none yet) and the
     * two players' figures (avatar 255: never seen on the map). The fighters' games are no members of the room meanwhile */
    int nts; struct { int station, tid, set, a, b, av[2]; uint32_t look[2]; char phase[8], names[80]; } ts[16];
    int can_stage;                                 /* ("stg 1") this player may choose the set on the stage of the tournament looked at */
} NetTourney;
void net_tourney_get(NetTourney *out);           /* never blocks; while the Tournament screen asks, the lobby is asked every second. (big: keep it static) */
void net_tourney_peek(NetTourney *out);          /* the same, without asking the lobby more often */
void net_tourney_look(int tid);
void net_tourney_create(const char *name, int bo, int bo_top8, int bo_finals, int bans, int stocks, int noshow_min, int arena_min);   /* noshow_min: 0 = never; arena_min: 0 a bracket, else an arena of that many minutes */
enum { NET_T_SIGNUP = 1, NET_T_WITHDRAW = 2, NET_T_START = 4, NET_T_CANCEL = 5, NET_T_CHECKIN = 13, NET_T_OPEN_CHECKIN = 14,
       NET_T_LEAVE_SET = 23 };     /* (2026-12-12) cancel this player's one-set match before its first game */
void net_tourney_simple(int op, int tid);        /* NET_T_* */
void net_tourney_seed_mode(int tid, int mode);   /* 0 rating, 1 random, 2 manual */
void net_tourney_move(int tid, int from, int to);
void net_tourney_dq(int tid, int entrant);
void net_tourney_result(int tid, int set, int winner);   /* the organizer's: the set to side 0 / 1, -1 clears it */
void net_tourney_decide(int tid, int set, int side);     /* (2.6) the organizer on a set's game: side 0 / 1 wins it, -1 played again */
void net_tourney_hold(int tid, int set);                 /* (2.6) the organizer stops a set (until a decision) */
void net_tourney_on_stage(int tid, int set, int on);     /* (lobby 3.8) the organizer, a mod or a streamer: this set plays on the stage */
void net_tourney_cut(int tid, int choice);               /* (2.9) a cut game of this player's set: 1 Play again, 2 Dispute */
enum { NET_T_PROBLEM_LAG = 0, NET_T_PROBLEM_RULES, NET_T_PROBLEM_CHEAT, NET_T_PROBLEM_OTHER };
void net_tourney_problem(int reason);                    /* (2.6) this player reports a problem with its set (NET_T_PROBLEM_*) */
void net_tourney_agree(int reason);                      /* (3.19) between two games: the two players agree on the game that just ended */
void net_tourney_chat(const char *text);                 /* (3.19) a line of this player's set's chat (80 bytes at most) */
int net_tourney_staff_note(char *out, size_t n, int take);   /* (3.19) a set waits for a mod: its text (0: none); take 1: shown, forget it */
void net_tourney_stage(int tid, int set, const char *stage);
const char *net_tourney_stage_name(const char *stage);   /* "battle_field" -> "Battlefield" */
int net_tourney_queued(void);                    /* (net_session.c) this player has a set to play now */
int net_tourney_turn(void);                      /* ... and both players are ready: the match may start */
void net_tourney_ready(uint64_t chara, int confirm);     /* at the set-up with that fighter (sent until acknowledged) */
void net_tourney_unready(void);
int net_tourney_match(char *stage, int n, int *stocks);  /* the set's stage (internal name) and stocks for the host's proposal; 0: none */
int net_tourney_start(void);                     /* (2026-12-05, the Tournament screen) both ready: the fight from the main menu now (1: asked for) */
int net_tourney_in_match(void);                  /* a tournament game started here is on */
long long net_tourney_over_ms(void);             /* ms since the last tournament game here ended (-1: none) */
void net_tourney_watch(int tid, int set);        /* (lobby 2.7) watch that set of that tournament from its next game on (set -1: stop) */
void net_tourney_watch_ready(int ready);         /* (lobby 2.9) the Tournament screen's frame: a watcher able to go to the watched set's next game (sent when it changes) */
int net_tourney_watch_start(void);               /* (the Tournament screen) the watched set's game starts: the fight from the main menu, to watch it (1: asked for) */
int net_tourney_watch_status(char *out, int n);  /* (2026-12-16) the watched set's situation in words for its watcher (the game's language): its code (wn_code), -1 not watching */
int net_tourney_watch_pending(uint32_t *gid, int *seat);  /* (net_session.c) this game's fight is a watched set's game: its group, this game's seat */
int net_tourney_spec(uint32_t *gid, int *n);     /* (net_session.c) this player's set: its watchers' group, how many to wait for (0: no set) */

/* (2026-11-21, lobby 1.9) A HALL: a room where several pairs play rollback matches at the same time (Smash versus). It
 * has a code of 5 characters and stations of two players, who play each other until one stands up. A player sits at a
 * station (and waits there for a rival) or challenges a free player; when the other accepts both sit at a new station.
 * While this player sits at a station a Smash (versus) match waits for the rival and searches the lobby for it by itself
 * (net_session.c rbn_handshake, through net_arena_queued / net_arena_turn). */
enum { NET_HALL_OUT = 0, NET_HALL_IN, NET_HALL_NONE, NET_HALL_FULL };                 /* status */
enum { NET_HP_FREE = 0, NET_HP_SEATED, NET_HP_MATCHED, NET_HP_PLAYING, NET_HP_QUEUED /* (lobby 2.2) in a station's line: watches its matches */ };              /* a player's state */
enum { NET_HALL_LEAVE = 0, NET_HALL_ENTER = 1, NET_HALL_LOOK = 2 /* (2.1) the open halls: net_hall_list */, NET_HALL_MAKE = 3, NET_HALL_CHALLENGE, NET_HALL_ACCEPT, NET_HALL_DECLINE, NET_HALL_SIT, NET_HALL_STAND, NET_HALL_CANCEL,
       NET_HALL_READY, NET_HALL_NOT_READY /* (2026-12-04, lobby 2.1) + in the hall's screen: the match starts when both players are */,
       NET_HALL_QUEUE, NET_HALL_UNQUEUE /* (2026-12-04, lobby 2.2) in line at the station `argument` / out of the line */,
       NET_HALL_BACK /* (2026-12-04, lobby 2.3) this game is back in the hall after its match (its results over): the station's next match waits for everyone */ };
#define NET_HALL_STATIONS 30                    /* (2026-12-05, owner, lobby 2.4) stations of the one Custom Room */
typedef struct { uint32_t ip; char name[33]; int state, station; int rank, rating; uint32_t chara; int wanted /* (lobby 3.20, SE BUSCA) its ranked wins in a row while it is wanted, else 0 */; } NetHallMember;      /* (lobby 3.7) chara: its fighter, CRC-32 of "ui_chara_<id>" (0 not known) */      /* (lobby 2.5) rank: NET_RANK_* (0 none), rating (0 none) */
#define NET_HALL_MEMBERS 100                    /* (2026-12-05, lobby 2.5) the whole room (HALL_ROSTER) */
typedef struct { int number, playing; uint32_t p1, p2; int w1, w2; int nq; uint32_t q[6];
                 int fl[2]; uint8_t qf[6]; int fl_known, left; uint32_t ch[2]; int wmask, wa_known, nwatch, wn_known; } NetHallStation;      /* (lobby 3.1) nwatch: all its watchers (q holds the first 6 of the line only) */      /* (lobby 3.0) wmask: bit k = q[k] only watches; wa_known: the lobby sends it */
#define NET_HALL_LINE_MOST 2                    /* (2026-12-08, owner, lobby 3.0) players in a line to play / watchers of a station */
#define NET_HALL_WATCH_MOST 4
#define NET_HALL_WATCH_MANY 100                 /* (lobby 3.1, owner: "4 to play, but more spectators") with NET_HALL_MANY_WATCHERS: past the first 4 */
#define NET_HALL_MANY_WATCHERS 0x200
#define NET_HALL_AS_WATCHER 0x100               /* (lobby 3.0) NET_HALL_QUEUE's argument: station | this = only watch */      /* (2.2) nq, q: its line; (2.3) fl: its players' flags (1 ready, 2 its game at the match start), qf: its line's (2 here to watch); (2.8) ch: its players' fighters (CRC-32 of "ui_chara_<name>", 0 unknown) */
typedef struct {
    int known;                              /* the lobby answered lately (0: not yet, or an older lobby without halls) */
    int asked;                              /* this game asks to be in a hall */
    int status;                             /* NET_HALL_* */
    char code[6];
    uint32_t me;                            /* this player's lobby address */
    int state, station, secs;               /* NET_HP_*, its station (0 none), seconds in that state */
    uint32_t opp; char opp_name[33];        /* the other player of its station */
    uint32_t from; char from_name[33];      /* who challenges this player (0 nobody) */
    uint32_t to;                            /* whom this player challenges (0 nobody) */
    int nmembers; NetHallMember members[NET_HALL_MEMBERS];      /* (lobby 2.5: everyone, with rank and rating, from HALL_ROSTER) */
    int total;                              /* (lobby 2.4) everyone in the hall (members[] holds the ones that matter to this player first) */
    int wt_min, wt_c0, wt_step, wt_cap;     /* (lobby 3.20, SE BUSCA) the reward's rule: wins from which one is wanted, SotoCoins then, more a win, at most (0: an older lobby) */
    int nstations; NetHallStation stations[NET_HALL_STATIONS];
    int ready_me, ready_opp;                /* (lobby 2.1) this player / the other one of its station ready to start; -1: an older lobby (+ starts at once) */
    int sp_watch;                           /* (2.2) this player was in line before that match started: it watches it (a match already on: the next one) */
    int sp_known; uint32_t sp_gid; int sp_seat, sp_station, sp_playing, sp_both, sp_nq;      /* (lobby 2.2) this player's station or line: its match id, the seat (0 / 1 fighters, 2 + place in line, 255 none), playing, both ready, line length */
    /* (2026-12-10, lobby 3.5) moneymatches: SotoCoins, offers to this player (who, BO3/5, coins, seconds left), its own offer
     * (to whom), the lobby's last word to it (mm_msg_n changes with each), the moneymatch it plays (rival 0: none) */
    int mm_known, mm_balance, mm_held, mm_n;
    struct { uint32_t who; int bo, coins, secs; } mm_off[4], mm_mine;
    int mm_msg_n; char mm_msg[128];
    uint32_t mm_rival; int mm_bo, mm_coins;
} NetHall;
void net_hall_get(NetHall *out);            /* never blocks */
enum { NET_HALL_MONEY = 15, NET_HALL_MONEY_ACCEPT, NET_HALL_MONEY_DECLINE, NET_HALL_MONEY_CANCEL };      /* (lobby 3.5) moneymatch ops */
void net_hall_money(int op, uint32_t who, int bo, int coins);      /* challenge who (BO3/5, coins) / accept / decline its offer / withdraw mine */

/* (2026-12-10, lobby 3.5) the SotoCoins shop (net_shop.inc, tools/net/shop.py) */
enum { NET_SH_LOOK = 0, NET_SH_BUY, NET_SH_EQUIP, NET_SH_REPORT, NET_SH_WANT, NET_SH_INVITE };      /* NET_SH_INVITE (2026-12-10): a new invitation link */
#define NET_SHOP_ITEMS 480                     /* (2026-12-10: a period shows one skin per fighter used: ~50, + what this player owns) */
typedef struct { uint32_t id; int price; char rarity[12]; int owned; uint32_t size; char sha[65]; char fighter[24]; int slot, on_server, in_week;
                 char name[48], author[40], link[128]; } NetShopItem;
typedef struct { char fighter[24]; uint32_t id, size; char sha[65]; int on_server; int seat; } NetSkinRef;      /* seat: (a spectator, "sw") the watched fight's player 0/1; -1: the rival's */
typedef struct {
    int known; char off[96];                    /* off: why there is no shop (another server, no ranked account) */
    int balance, held; char week[16]; int week_left; int gift_left;      /* gift_left: (2026-12-10) s to the next 1000 coins (0: unknown) */
    int n; NetShopItem items[NET_SHOP_ITEMS];   /* this week's (in_week), then the rest of what this player owns */
    int neq; NetSkinRef eq[96];                 /* this player's skins on, by fighter */
    int nrv; NetSkinRef rv[96];                 /* (at a station / in a set) the rival's; (2026-12-10, watching a fight) both its players' (seat 0/1) */
    char msg[128];                              /* the lobby's answer to the last request */
    uint32_t ver; int pending;
    /* (2026-12-10, owner: the club grows by invitation) inv_known: the lobby said; inv_can: this member may make a link (else
     * inv_why); the progress to it; the member's links (state 0 waiting, 1 the friend joined, 2 both got the coins, 3 expired,
     * 4 no coins: the same home); welcome: this player came with a link and got its coins from welcome_from */
    int inv_known, inv_can, inv_games, inv_games_need, inv_age, inv_age_need, inv_days, inv_days_need; char inv_why[128];
    int ninv; struct { int state; long long expires; char link[200]; char guest[33]; } inv[12];
    int welcome; char welcome_from[33];
} NetShop;
typedef struct { int kind, coins; char name[33]; } NetShopNote;      /* kind 1: my friend joined the club; 2: they played 10 ranked (coins) */
int net_web_fetch(const char *path, uint8_t **out, size_t *len, uint32_t most);   /* (2026-12-15) GET /hls/... of the club's web server into memory (tv_stream.c) */
int net_capture_ok(void);                 /* (2026-12-10) the owner lets this player stream: display.c capture guard */
/* (2026-12-14) the daily (lobby "dly" line): the day (its key), this player's counted games of it, how many pay, the coins,
 * paid already, seconds to the next day, the balance. net_daily_get: 1 known (a lobby with dailies, joined). */
typedef struct { int known; char day[12]; int games, need, coins, paid, left_s, balance; } NetDaily;
int net_daily_get(NetDaily *out);
int net_shop_notes(NetShopNote *out, int max);  /* (2026-12-10) the lobby's one-time news, taken (never blocks)  */
void net_shop_get(NetShop *out);
void net_shop_watch(void);                      /* the Shop / Locker screen is open: it looks every 2 s */
void net_shop_op(int op, uint32_t arg, const char *text);      /* NET_SH_BUY <item>, NET_SH_EQUIP <item> "<fighter>" (0: normal colours) */
/* (2026-12-15, owner: "the ranking inside the game, it must not take you outside") the server's ranking table (lobby 3.7
 * /ladder.tsv), in its order: net_ladder_table_fetch asks for it again on a thread of its own (at most every 20 s unless forced);
 * net_ladder_table copies it: -> rows; *state 0 never asked, 1 on its way, 2 here, -1 failed (an older server, no server) */
typedef struct { char name[33]; int rating, rank, wins, losses, placed, placement; char rank_name[24]; char f[3][24]; } NetLadderRow;
#define NET_LADDER_MAX 400
void net_ladder_table_fetch(int force);
/* (2026-12-17, owner: "en el ranking, a la par, un day leaders ... y cuando le des tap se despliegue contra quienes ha jugado y
 * su marcador con ellos"; lobby 3.15 /ladder_day.tsv) the day's leaders, most wins first, each with its rivals of the day.
 * Same use as the table: net_ladder_day_fetch asks again (at most every 20 s unless forced), net_ladder_day copies the rows
 * (*state as above; day: "YYYY-MM-DD", the day changes at 06:00 UTC) */
typedef struct { char name[33]; int w, l, rank, nvs; struct { char name[33]; int w, l; } vs[16]; } NetDayRow;
#define NET_DAY_MAX 120
void net_ladder_day_fetch(int force);
int net_ladder_day(NetDayRow *out, int max, int *state, char *day, size_t day_len);
/* (2026-12-15, lobby 3.8) the Ranked Room's arcade machines (arcade.c): their state for everyone, a game's ops, the start of a
 * game online (both players get it once: net_arc_go_take) and the inputs (net_arc_send_in, arcade.c) */
#define NET_ARC_CABS 4
enum { NET_ARC_FREE = 0, NET_ARC_WAITING, NET_ARC_PLAYING, NET_ARC_ALONE };
enum { NET_ARC_HOST = 1, NET_ARC_JOIN, NET_ARC_LEAVE, NET_ARC_SOLO };
typedef struct { int cab, state; uint32_t p1, p2, hash, session; char title[41], file[65]; } NetArcCab;
typedef struct { uint32_t session, rival, hash; int cab, side; char rival_name[33], file[65]; } NetArcGo;
void net_arc_op(int op, int cab, uint32_t hash, uint32_t size, const char *title, const char *file);
int net_arc_cabs(NetArcCab *out, int max);      /* -> how many known (0: an older lobby, or not in the room) */
int net_arc_go_take(NetArcGo *out);             /* 1: a game online starts now */
/* (2026-12-15, lobby 3.9) the Ranked Room's jukebox (tools/net/juke.py): JUKE ops to the lobby, JUKE_STATE from it */
enum { NET_JUKE_QUEUE = 1, NET_JUKE_UNQUEUE, NET_JUKE_SKIP, NET_JUKE_LOOK, NET_JUKE_REMOVE };
typedef struct { int kind; uint64_t id; uint32_t ms; char who[21], title[61]; } NetJukeRow;      /* kind 0 a Smash song, 1 a club song */
typedef struct {
    int playing;                    /* a song plays (now) */
    int voted, admin, mine_now, broke;      /* I voted to skip it; I may skip at once; it is my song; (2026-12-15) my last song: no SotoCoin for it */
    int votes, need, my_place, qlen, nrows;
    NetJukeRow now; uint32_t elapsed_ms; double rx_s;      /* rx_s: when it came (juke_now_s's clock): the song began rx_s - elapsed */
    NetJukeRow rows[10];            /* the first ones of the queue */
} NetJuke;
void net_juke_op(int op, int kind, uint64_t id, const char *title);
int net_juke_state(NetJuke *out);   /* 1: the lobby's latest (at most 15 s old); 0: none (an older lobby, not in the room) */
/* (2026-12-16, lobby 3.12) the Rocola in this game's fights, on / off: the song does not wait while this player fights */
enum { NET_JUKE_FIGHT_ON = 6, NET_JUKE_FIGHT_OFF = 7 };
/* (2026-12-16, lobby 3.12) the Ranked Room's YouTube TV (tools/net/tv.py): TV ops to the lobby, TV_STATE from it. The video
 * is YouTube's own player in a browser window (tv_yt.cpp) on the page net_tv_url gives; the lobby keeps the room's clock. */
enum { NET_TV_QUEUE = 1, NET_TV_UNQUEUE, NET_TV_SKIP, NET_TV_LOOK, NET_TV_PAUSE, NET_TV_MOVE, NET_TV_SIT, NET_TV_STAND, NET_TV_SEARCH, NET_TV_VOLUME };
typedef struct { char vid[12]; uint32_t s; char who[32], title[128]; } NetTvRow;      /* who: who queued it (a search result: its channel) */
typedef struct {
    int playing, paused;            /* a video is on; someone paused it */
    int voted, admin, mine_now, seated_me;      /* I voted to skip; I may pause / move / skip; it is my video; the lobby has me seated */
    int seated, votes, need, my_place, qlen, nrows;
    uint32_t elapsed_ms, len_ms; double rx_s;   /* rx_s: when it came (juke_now_s's clock); len_ms 0: not known yet */
    char key[16], mine[16];         /* the room's TV and this game's own word: the page's address (net_tv_url) */
    NetTvRow now, rows[6];
    uint32_t seats[32]; int nseats; /* who is seated (their lobby addresses) */
    int msg_n; char msg[104];       /* a message for this game, shown when msg_n changes */
} NetTv;
typedef struct { int n; char text[64]; int nrows; NetTvRow rows[8]; } NetTvFound;      /* n: counts this game's searches (0: none yet) */
void net_tv_op(int op, int arg, const char *vid, uint32_t secs, const char *title);
/* (2026-12-16, lobby 3.13) voice chat (voice.c): the voice goes through the club's voice server (tools/net/ssbu_voice.py),
 * a UDP port of its own beside the lobby. flags of net_voice_hello: 1 this game's microphone is on, 2 it listens. */
typedef struct { int port, radius, full, flags; } NetVoiceInfo;       /* flags: 1 an admin muted this player, 2 the voice server is up */
void net_voice_hello(int flags);                /* "this game has voice" to the lobby (every few seconds): its answer is net_voice_info */
int net_voice_info(NetVoiceInfo *out);          /* 1: the lobby's latest answer (at most 15 s old); 0: none (an older lobby, not joined) */
void net_voice_send(unsigned seq, const uint8_t *frame, int n);      /* one encoded frame to the voice server (n 0: "I am here") */
int net_tv_state(NetTv *out);       /* 1: the lobby's latest (at most 15 s old); 0: none (an older lobby, not in the room) */
int net_tv_found(NetTvFound *out);  /* the last search's results; -> its n */
int net_tv_url(const char *key, const char *mine, char *out, int n);      /* the page of the room's TV on the club's server; 0: no server */
/* (2026-12-15, lobby 3.10) the Coliseo of Smash Town (tools/net/coliseo.py): ONE big moneymatch at a time, first to 3 / 5 /
 * 7 / 10, announced to the whole club; the public puts SotoCoins in a pool. COLI ops to the lobby, COLI_STATE from it (to
 * every game on the lobby, in a room or not). */
enum { NET_COLI_OFFER = 1, NET_COLI_ACCEPT, NET_COLI_DECLINE, NET_COLI_CANCEL, NET_COLI_START, NET_COLI_PUT, NET_COLI_LOOK, NET_COLI_DRINK /* (2026-12-21) the bar: arg = the drink 1.. */ };
#define NET_COLI_DRINKS 4
#define NET_COLI_DRINKERS 16
enum { NET_COLI_IDLE = 0, NET_COLI_OFFERED, NET_COLI_AGREED, NET_COLI_COUNTDOWN, NET_COLI_SET };
typedef struct {
    int off, busy;                  /* the lobby has no Coliseo; two others are setting up a fight */
    int state, fight, ft, coins, left, tid, notice;      /* left: seconds of the step left, counted down here since it came */
    uint32_t ip[2]; int rank[2]; char name[2][33];       /* the two fighters (A, B) */
    int score[2], open;             /* games won; the pool takes coins now */
    int pool[2], people[2], mult[2];        /* mult: what 100 coins put now would become, x100 (0: closed) */
    int role, side, put, would, pressed[2]; /* role 0 public, 1 fighter A, 2 fighter B; my side (0 none, 1 A, 2 B), my coins, what they would become */
    int rs_fight, rs_winner, rs_delta, rs_score[2]; char rs_name[2][33];      /* the last fight (rs_fight 0: none): winner 0 none / 1 / 2, my coins won or lost */
    int msg_n; char msg[200];       /* the lobby's last message for this game (shown when msg_n changes) */
    /* (2026-12-21) EL PALENQUE's bar: the drinks' prices (0: a lobby without a bar), this player's drink (0 none) and its
     * seconds left, who carries one now */
    int drink_price[NET_COLI_DRINKS], my_drink, my_drink_left, ndrink; struct { uint32_t ip; int kind; } drink[NET_COLI_DRINKERS];
} NetColi;
void net_coli_op(int op, int ft, uint32_t arg, int coins);
int net_coli_state(NetColi *out);   /* 1: the lobby's latest (0: never heard of it: an older lobby, offline) */
/* (2026-12-22, lobby 3.21) SMASH TOWN's own things (tools/net/town.py): the fountain's coin of the day and its streak, the
 * week's missions, SE BUSCA's kings (the ranking's #1 and the last champion), the shop's clothes and pets, the statues, the
 * square's ball. TOWN ops to the lobby, TOWN_STATE (text lines in parts) and BALL from it. */
enum { NET_TW_LOOK = 0, NET_TW_TOSS, NET_TW_WEAR /* arg: kind 2 outfit / 3 hair / 4 accessory, arg2: its index */, NET_TW_PET, NET_TW_PET_SET, NET_TW_KICK /* arg: x i16 << 16 | y i16 */ };
#define NET_TW_MISSIONS 3
#define NET_TW_WEAR_MOST 48
#define NET_TW_PETS 32
#define NET_TW_FOLK 64
typedef struct {
    int off;                        /* the lobby has no town.py */
    int fn_known, fn_thrown, fn_streak, fn_prize, fn_left;       /* the fountain: today's coin thrown, days in a row, today's prize, seconds to the next day */
    int mi_left, nmis, mb_coins, mb_paid;                        /* the missions: seconds left in the week; the three done: its coins, paid */
    struct { int have, need, coins, paid; char es[72], en[72]; } mis[NET_TW_MISSIONS];
    int nwt; struct { int kind /* 1 the #1, 2 the champion */; uint32_t ip /* 0: not in this room */; int coins, defenses, claimed, av; uint32_t code; char name[33], by[33]; } wt[2];
    int nsx; struct { int place /* 1..3 the week's, 4 the champion */, av; uint32_t code; char name[33]; } sx[4];
    int ncs; struct { int kind, index, price, owned; char name[41]; } cs[NET_TW_WEAR_MOST];      /* the clothes on sale this week */
    uint8_t lock[3][32], own[3][32];                             /* bit sets by piece index, kinds outfit / hair / accessory: the shop's pieces, this player's */
    int npt, my_pet; struct { int id, price, owned; char name[41]; } pt[NET_TW_PETS];
    int npr; struct { uint32_t ip; int pet; } pr[NET_TW_FOLK];   /* the room's pets */
    int nsk; struct { uint32_t ip; int days; } sk[NET_TW_FOLK];  /* the room's fountain streaks (3 days and more) */
    int msg_n; char msg[200];
} NetTown;
typedef struct { float x, y, vx, vy, age; int score[2], seq, goal; char last[33]; } NetBall;      /* the run's start (px, px / s) and its age (s) now */
void net_town_op(int op, uint32_t arg, uint32_t arg2);
int net_town_state(NetTown *out);   /* 1: the lobby's latest (0: never heard of it: an older lobby, offline) */
int net_ball_state(NetBall *out);   /* 1: the ball, heard of in the last 5 s */
int net_ladder_table(NetLadderRow *out, int max, int *state);
int net_skin_status(uint32_t id, float *done);  /* 0 not on this PC, 1 downloading (done 0..1), 2 here, -1 failed */
void net_skin_fetch(uint32_t id, uint32_t size, const char *sha);
int net_skin_thumb(uint32_t id, char *path, int n);      /* 1: its picture (jpg) is at path; 0: asked for */
int net_skin_for(uint64_t ui_chara, int mine, char *dir, int n);      /* the folder of the skin this fighter wears (mine, or the rival's); its id, 0 none */
int net_skin_for_seat(uint64_t ui_chara, int seat, char *dir, int n);      /* (2026-12-10) a spectator: the skin player seat (0/1) of the watched fight wears */
void net_skin_failed(uint32_t id);              /* it did not load: its folder redone, the server told */
void net_hall_op(int op, uint32_t arg, const char *code);    /* NET_HALL_*: arg = a player's address or a station number; code for ENTER */
const char *net_hall_name(const NetHall *h, uint32_t ip);    /* a member's name ("" unknown) */
/* (2026-12-08, lobby 3.4, owner: "a chat in the Ranked Room") the room's chat: the last NET_CHAT_KEEP lines, oldest first.
 * kind 0: a player's (name), 1: the room's, 2: to this player only (too fast, muted). Texts are UTF-8, bad words already
 * **** (the lobby filters them). */
#define NET_CHAT_KEEP 40
#define NET_CHAT_MOST 100                   /* characters in one message */
typedef struct { uint32_t seq; int kind; char name[33]; char text[256]; } NetChatLine;
int net_hall_chat_get(NetChatLine *out, int max);            /* never blocks; -> lines copied (the newest ones) */
long net_hall_chat_version(void);                            /* changes with every new line */
/* (2026-12-14, lobby 3.6) the Ranked Room's map: the other players walking on it (seated and in-line players are drawn at
 * their station from NetHall instead). x, y: the walker's feet in the map's pixels; look: bits 0-1 the direction (0 right,
 * 1 up, 2 left, 3 down), bit 2 walking; avatar: its look (hall_chars.rgba row); seen: (net_hall_walk_get) ms since heard of */
typedef struct { uint32_t ip; int x, y, look, avatar; uint32_t code; unsigned long long seen; int house /* (lobby 3.21) the team house it walks in * 16 + its room (0: in no house) */; } NetHallWalker;   /* look bit 3: in the Tournament Room, bit 4: seated; code: its character of parts (0: the premade avatar) */
void net_hall_walk_send(int x, int y, int look, int avatar, uint32_t code);      /* this game's walker (look 0xFF: off the map, the list is shown) */
int net_hall_walk_get(NetHallWalker *out, int max);
void net_hall_walk_where(int house);                             /* (lobby 3.21) where this game's walker is: team house * 16 + room, 0 in no house (sent with every position) */
/* (2026-12-22, lobby 3.21, owner: "casas ... para cada uno de los equipos y que ellos puedan decorar"; "cuartos tambien para
 * cada integrante") the team houses of Smash Town (tools/net/houses.py; HOUSE / HOUSE_STATE). */
enum { NET_HOUSE_LOOK = 1, NET_HOUSE_FOUND, NET_HOUSE_INVITE, NET_HOUSE_ACCEPT, NET_HOUSE_DECLINE, NET_HOUSE_LEAVE, NET_HOUSE_KICK, NET_HOUSE_BUY, NET_HOUSE_PLACE, NET_HOUSE_PICK, NET_HOUSE_LOGO_SET, NET_HOUSE_LOGO_GET, NET_HOUSE_RENAME };
#define NET_HOUSE_LIST 60
#define NET_HOUSE_MEMBERS 8
#define NET_HOUSE_FURN 64
typedef struct {
    int off;                                /* the lobby has no houses */
    int my_house, my_slot, founder, balance, held;      /* this player's house (0 none), its room there, whether it founded it; its SotoCoins */
    int nlist; struct { int id, colour, members, inside; char name[64]; } list[NET_HOUSE_LIST];
    int ninv; struct { int house; char name[64]; } inv[4];      /* invitations to this player */
    int v_house, v_room, v_open, v_may, v_colour; char v_name[64];      /* the house and room looked at: open (2 members or more), this player may decorate that room */
    int nmem; struct { int slot, founder, online; char name[33]; } mem[NET_HOUSE_MEMBERS];
    int nfurn; struct { int item, piece, x, y, flip, slot; } furn[NET_HOUSE_FURN];      /* that room's furniture: the piece (hall_furn.map), its bottom left tile */
    int nown; struct { int piece, n; } own[200];      /* this player's bought pieces not placed */
    int msg_n; char msg[200];
    int nlot; struct { int house, lot, logo; } lot[8];      /* (lobby 3.22) the lot each house stands on in Smash Town; its logo's version (0: none) */
    unsigned ver;                           /* changes with each state */
} NetHouse;
/* (lobby 3.22, owner: "a las casas les debes de poder poner logo") a house's logo: NET_LOGO_PX x NET_LOGO_PX pixels of a
 * palette: byte n (1..32 colours), n x RGB, then a pixel a byte (255: nothing there). */
#define NET_LOGO_PX 32
#define NET_LOGO_MOST (1 + 3 * 32 + NET_LOGO_PX * NET_LOGO_PX)
void net_house_logo_send(const unsigned char *logo, int n);      /* this player's house (its founder): its logo to the lobby */
int net_house_logo(int house, int ver, unsigned char *out, int cap);      /* that version's bytes -> their count; 0: asked for (never blocks) */
void net_house_op(int op, uint32_t a, uint32_t b, uint32_t c, const char *text);
int net_house_state(NetHouse *out);         /* 1: the lobby's latest (0: never heard of it) */              /* never blocks; -> walkers copied */
int net_hall_chat_say(const char *utf8);                     /* 1: on its way; 0: not in the room */
/* (2026-12-04, lobby 2.1) every hall is public: net_hall_op(NET_HALL_LOOK) asks the lobby for the open halls of this
 * build and lobby code (the Custom Room page's "Join a room"); the answer, the fullest first: */
typedef struct { char code[6]; int members, playing; char owner[33]; } NetHallListEntry;
typedef struct { int known; unsigned long long age_ms; int n; NetHallListEntry halls[20]; } NetHallList;      /* known 0: no answer yet (an older lobby) */
void net_hall_list(NetHallList *out);       /* never blocks */
/* the fighter chosen in the hall's screen (its internal name, as in ui_chara_<name>; "" = the one of the game's own
 * character select): used for this player's side of a hall's match (debug_mode.c hs_apply, net_session.c) */
void net_hall_pick_set(const char *internal);
const char *net_hall_pick(void);
int net_pick_colour(void);                       /* (2026-12-05, owner) the colour chosen in the Custom Room / Tournament fighter grid: 0..7, -1 none */
void net_pick_colour_set(int colour);
/* (2026-12-04) the stage chosen in the hall's screen (its internal name, as in ui_stage_<name>, one of the legal ones;
 * "" = none): this player's stage pick for the hall's matches (debug_mode.c hs_apply; the handshake draws one of the two
 * players' picks), hazards off */
/* (2026-12-04) the name-tag profile (controls) chosen in the hall's screen for this player's matches: its index in the save,
 * -1 = none (the game's default controls) */
void net_hall_ctl_set(int profile, const char *name);
int net_hall_ctl(void);
const char *net_hall_ctl_name(void);
void net_hall_stage_set(const char *internal);
const char *net_hall_stage(void);
uint64_t net_hall_stage_id(void);
uint64_t net_hall_stage_music(uint64_t stage_id);      /* (2026-12-04) a music track of that legal stage, as its Stage screen sets it (0: unknown) */          /* its ui_stage value, 0 = none (not in a hall, halls off, nothing chosen) */
uint64_t net_hall_chara(void);              /* its ui_chara value, 0 = none (not in a hall, halls off, nothing chosen) */
/* (2026-11-22) matches started from the hall's screen. net_hall_member: in a hall (halls on). net_hall_get_ready: the port
 * plays the game's screens itself until the game waits for the hall's matches (nnhid.c: the hall's pilot). After a match the
 * two of a station play again only when each has said so (net_hall_ready_set(1): "Rematch"); a new rival needs no word. */
int net_hall_member(void);
/* (2026-12-04, lobby 2.2) the match of this player's station or line: 1 = known (gid its id, seat 0 / 1 a fighter, >= 2 in its
 * line: a spectator; nq the line's length; go: it is being played or both players are ready) */
int net_hall_watch(uint32_t *gid, int *seat, int *nq, int *go);
/* (2026-12-04, owner) in line at a station whose match is already on: watch that one now (from its start, faster until the
 * view catches up) instead of the next one */
void net_hall_watch_now(void);
void net_hall_get_ready(void);
int net_hall_ready(void);
void net_hall_ready_set(int on);
void net_hall_match_over(void);             /* rollback_controller.c: a rollback match ended */
void net_hall_parked(uint64_t chara, int by_pilot);      /* net_session.c: the game waits in a hall match's handshake; its own fighter there */
int nnhid_pilot_on(void);                   /* nnhid.c: 0 off, 1 pressing through the results, 2 through the menus */
void nnhid_pilot(int mode);
#ifdef __cplusplus
}
#endif
#endif
