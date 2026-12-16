/* voice.h - (2026-12-16, owner: "ponerle voice chat") the club's voice chat, the game's side (voice.c; lobby 3.13,
 * tools/net/ssbu_voice.py). The rooms: whoever is near on the map is heard, quieter the farther; watching a fight: its
 * other watchers; fighting: nobody is heard and the microphone is closed. An open microphone: it sends while this
 * player speaks (a gate on its level), nothing in silence. */
#ifndef VOICE_H
#define VOICE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { VOICE_NOWHERE = 0, VOICE_ROOM = 1, VOICE_WATCHING = 2 };
#define VOICE_TALKERS 8
typedef struct {
    int can;                    /* libopus is here: voice is possible at all */
    int server;                 /* 0 the lobby has no voice (or is not there), 1 it has, 2 and the voice server answers this game */
    int admin_muted;            /* an admin muted this player */
    int mic;                    /* 0 closed, 1 open, -1 it could not be opened (no microphone, or Windows does not let the game use it) */
    int speaking, level;        /* this player's voice goes out now; its microphone's level 0..100 */
    int radius, full;           /* the map's pixels a voice is heard from, and from where at full volume */
    int n; struct { uint32_t ip; int level; } talk[VOICE_TALKERS];     /* the voices heard now (level 0..100) */
} VoiceStatus;
/* every frame of the menu (a fight's too): where this player is, and its settings (volume 0..100) */
void voice_frame(int where, int mic_on, int listen, int volume);
void voice_status(VoiceStatus *out);
/* (2026-12-16, owner: "como elijo mi microfono? ... agrega el selector de microfono en F1 > Audio") the microphones
 * Windows / the system has: up to max names (VOICE_MIC_NAME bytes each, UTF-8) -> how many. Slow-ish: not every frame. */
#define VOICE_MIC_NAME 128
int voice_mics(char (*names)[VOICE_MIC_NAME], int max);
/* the microphone to use, by its name ("" or NULL: the system's default one). Changed while open: it is opened again. A
 * name the system no longer has: the default one. Cheap: called every frame with the player's setting. */
void voice_mic_pick(const char *name);
void voice_mic_used(char *out, int n);          /* the name of the microphone open now ("" none) */
void voice_gain(uint32_t ip, float g);          /* how loud that player's voice is here (0..1: its distance on the map; 0: muted by this player) */
void voice_rx(const uint8_t *body, int n);      /* (net_relay.c, its thread) a VOICE_DOWN: speaker u32, seq u16, flags u8, the frame */
int voice_running(void);                        /* (nnaudio.c) there are voices to mix */
void voice_mix(int16_t *out, int frames, int rate);      /* (the sound thread) adds the voices to stereo frames */
#ifdef __cplusplus
}
#endif
#endif
