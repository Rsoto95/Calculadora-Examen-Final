/* (2026-12-15, owner: "una tarima con el set up del stream ... el stream seria una pantalla gigante") The Tournament Room's
 * giant screen: the stream of a listed streamer (lobby 3.8 "tv" line), played inside the game. tv_stream.c reads the club
 * server's HLS (MediaMTX: /hls/<stream id>/, fMP4 pieces), takes the H.264 pictures and Opus sound out of them itself and
 * decodes them with the movies' FFmpeg (plat_mf.c tvd_*). Never in a fight: it stops by itself when nobody asked for it
 * (tv_want) for a moment, as the menu is not drawn in a fight. */
#ifndef TV_STREAM_H
#define TV_STREAM_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { TV_OFF = 0, TV_CONNECTING, TV_BUFFERING, TV_PLAYING, TV_ENDED, TV_NO_DECODER };
typedef struct {
    int state;                      /* TV_* */
    int w, h;                       /* the picture handed to the menu (0: none yet) */
    int src_w, src_h;               /* the stream's own size */
    float fps, kbps, buffered_s;    /* pictures shown a second, the stream's bit rate, seconds held ahead of the clock */
    int sound;                      /* 1: the stream has sound this game can play */
    char sid[16], msg[120];
} TvStatus;
void tv_want(const char *sid, float volume, float duck);   /* every menu frame while the screen should play (sid NULL / "": nothing);
                                                            * volume 0..1 of the stream, duck 0..1 the game's own sound is kept at */
void tv_stop(const char *why);
int tv_running(void);
void tv_status(TvStatus *o);
int tv_frame(unsigned char **rgba, int *w, int *h, unsigned *gen);   /* the newest picture when gen changed: a malloc'd copy (1), else 0 */
void tv_mix(int16_t *out, int frames, int rate);       /* (nnaudio) its sound added to a stereo buffer */
#ifdef __cplusplus
}
#endif
#endif
