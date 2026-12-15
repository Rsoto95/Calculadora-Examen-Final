/* (2026-12-15, owner: "en las arcade que estan en la esquina de abajo a la derecha queria poner jueguitos de arcade";
 * "pon un emulador ... con varios juegos para 2 players en esos arcades"; "en el proyecto de cada quien hay una carpeta
 * que se llama arcade y ahi estarian los juegos") The Ranked Room's arcade machines: a libretro frontend (FBNeo for the
 * arcade sets, Snes9x for Super Nintendo), its picture handed to the menu as a streamed texture, its sound mixed into the
 * game's output, and two players online with rollback (inputs through the lobby, lobby 3.8 ARC / ARC_IN).
 * Nothing of any game is shipped: each player puts its own files in the project's "arcade" folder. The emulators (the
 * libretro cores) come from the club's server the first time a machine is used (arc_core_fetch, SHA-256 pinned). */
#ifndef ARCADE_H
#define ARCADE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { ARC_FBNEO = 0, ARC_SNES = 1, ARC_NCORES };
typedef struct { char file[80]; char title[48]; int core; uint32_t hash, size; } ArcGame;
typedef struct {
    int on;                 /* a game is running (or starting) */
    int side;               /* 0: player 1, 1: player 2; -1 alone */
    int frame, rollbacks, ping_ms, stalled, desyncs, delay;
    int ended;              /* the session ended by itself (msg says why); arc_stop clears it */
    uint32_t session;
    char rival[33], msg[240], title[48];
} ArcStatus;
const char *arc_dir(void);                      /* <project>\arcade (made when missing) */
int arc_games(ArcGame *out, int max);           /* the games in it (read again at most every 2 s) */
int arc_core_status(int core, float *mb);       /* 0 not on this PC, 1 downloading (mb: so far), 2 here, -1 failed */
void arc_core_fetch(int core);
int arc_start(const ArcGame *g, int side, uint32_t session, const char *rival);     /* side -1: alone */
void arc_stop(const char *why);
void arc_status(ArcStatus *o);
void arc_pad(uint32_t mask);                    /* this player's buttons now: bit k = RETRO_DEVICE_ID_JOYPAD_k */
int arc_frame(unsigned char **rgba, int *w, int *h, unsigned *gen);      /* the newest picture when gen changed: a malloc'd copy (1), else 0 */
float arc_aspect(void);                         /* the game's own width / height */
void arc_mix(int16_t *out, int frames, int rate);       /* (nnaudio) add its sound to a stereo buffer; *out's own sound is lowered while it plays */
void arc_net_rx(const uint8_t *p, int n);       /* (the lobby's client thread) an ARC_IN body */
int arc_running(void);
#ifdef __cplusplus
}
#endif
#endif
