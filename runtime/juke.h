/* juke.h - (2026-12-15, owner: "una rockola que podas elegir la cancion de los ranked rooms y tenes que poder poner rolas en
 * cola y saber quien puso la rola"; "each one of the persons can upload their songs") the Ranked Room's jukebox, the game's
 * side: plays the song the lobby says plays now (lobby 3.9 JUKE_STATE, tools/net/juke.py), at the same moment as everyone
 * in the room. A Smash song is read from the player's own data.arc (its stream file: the game's Opus) and decoded with the
 * game's libopus (nnaudio.c); a club song (an MP3 a player sent) is fetched from the club's server once (kept in
 * <exe folder>\jukebox_cache) and decoded by minimp3. Its sound is added to the game's output (nnaudio.c juke_mix). While
 * a room screen is shown, the game's own music is faded out (nnaudio.c room_quiet). Never in a fight: it stops by itself
 * when the room's screen is not drawn for a moment. */
#ifndef JUKE_H
#define JUKE_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { JUKE_IDLE = 0, JUKE_LOADING, JUKE_DOWNLOADING, JUKE_PLAYING, JUKE_ENDED, JUKE_FAILED };
typedef struct {
    int state;                      /* JUKE_* */
    int kind; uint64_t id;          /* the song this is about */
    float pos_s, len_s;             /* where it plays, its length */
    long bytes;                     /* downloaded so far (JUKE_DOWNLOADING) */
    char msg[96];
} JukeStatus;
void juke_dir(char *out, size_t n, const char *sub);
double juke_now_s(void);            /* the jukebox's clock (seconds; for start_s below) */
/* every menu frame of a room screen: room 1 the Ranked Room (the jukebox plays), 2 the Tournament Room (only the game's
 * music kept quiet); kind -1: no song; else kind 0 a Smash song (id: its stream file's hash40), 1 a club song (id: its
 * number), which began at start_s (juke_now_s's clock); volume 0..1 */
void juke_frame(int room, int kind, uint64_t id, double start_s, float volume);
int juke_room_shown(void);          /* (nnaudio) a room screen was drawn just now */
int juke_running(void);             /* (nnaudio) the jukebox has sound to add */
void juke_mix(int16_t *out, int frames, int rate);     /* (nnaudio) its sound added to a stereo buffer */
void juke_status(JukeStatus *o);
void juke_prefetch(uint32_t club_song);
void juke_set_light(int on);                             /* (2026-12-15) the rooms' light mode: the song cache 100 MB */                 /* fetch a club song ahead (the next of the queue) */
int juke_cached(uint32_t club_song);                    /* 1 = it is here already */
/* the Smash songs (titles from the player's data.arc, in the game's language: read on a thread, juke_catalog_ready) */
int juke_catalog_ready(void);       /* 0 loading (starts it), 1 ready, -1 failed (no titles: "Song n") */
int juke_songs_count(void);
int juke_song(int i, uint64_t *id, const char **title, int *series, uint32_t *ms);
int juke_song_find(uint64_t id);    /* its index, or -1 */
int juke_series_count(void);
const char *juke_series_name(int s);
/* net_shop.inc: the club's songs on the server */
int net_juke_list(const char *out_path);                /* GET /juke.tsv -> HTTP status */
int net_juke_get(uint32_t n, const char *out_path, volatile long *count);       /* GET /juke/<n>.mp3 */
int net_juke_up(const char *mp3_path, const char *title_utf8, uint32_t *id);    /* POST /api/juke/up/<hex title> -> status; 200: *id */
#ifdef __cplusplus
}
#endif
#endif
