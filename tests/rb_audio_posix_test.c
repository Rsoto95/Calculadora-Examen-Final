/* Linux rollback audio regression tests, with synthetic buffers and voices.
 * clang -O2 -ffunction-sections -fdata-sections -Iruntime/plat -Iruntime \
 *   tests/rb_audio_posix_test.c runtime/gfx_options.c -pthread -Wl,--gc-sections -o /tmp/rb_audio_test
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <assert.h>
#include "nnaudio.c"
#include "rollback/controller/rollback_controller.c"

int gfx_fight_sound_auto_off(void);
int gfx_fight_sound_was_auto_off(void);
FILE *g_log;
int g_rg_nomem;
long long g_rg_cap_fail, g_rg_caps, g_rg_refused;
static long long confirmed;
static int attempts, lockstep;
double now_ms(void) { return 0; }
void rbn_set_lockstep(int on) { lockstep = on; }
long long rbn_confirmed(void) { return confirmed; }
void r1_ring_let_go(void) {}
void ls_fight_over(void) {}
int r1_ring_rebase(long long frame, Ctx *ctx) { return ++attempts == 3; }

static void check_fallback(void) {
    g_log = stdout;
    rbg_fallback_reset();
    g_rg_cap_fail = RBG_FB_CAPTURE_RUN;
    rbg_fallback_watch();
    assert(g_rbg_fb_why);
    rbg_fallback_go(8136);
    assert(lockstep && g_credit < 0);
    confirmed = 9035;
    rbg_fallback_try_recover(9035, NULL);
    rbg_fallback_try_recover(9036, NULL); /* outstanding prediction */
    assert(!attempts);
    for (confirmed = 9036; confirmed < 9156; confirmed++) {
        rbg_fallback_try_recover(confirmed, NULL);
        assert(attempts == (confirmed < 9096 ? 1 : 2) && lockstep);
    }
    rbg_fallback_try_recover(9156, NULL);
    assert(attempts == 3 && !lockstep && !rbg_noring_now());
}

static VoiceLinks voices[5];
uint8_t *g_win1 = (uint8_t *)voices;
uint64_t g_wn1 = sizeof voices;
static uint64_t head;
static int wakes;
static long long ticks;

HANDLE GetCurrentProcess(void) { return NULL; }
BOOL ReadProcessMemory(HANDLE proc, LPCVOID src, LPVOID dst, SIZE_T n, SIZE_T *got) {
    memcpy(dst, src, n);
    *got = n;
    return TRUE;
}
BOOL QueryPerformanceCounter(LARGE_INTEGER *t) { t->QuadPart = ticks; return TRUE; }
uint64_t ga(uint64_t addr) { assert(addr == 0x7106dd47d8ULL); return (uintptr_t)&head; }
void os_signal_event(uint64_t key) { assert(key == g_event); wakes++; }
MMRESULT waveOutUnprepareHeader(HWAVEOUT w, WAVEHDR *h, UINT size) { abort(); }

static uint64_t voice(int n) { return (uintptr_t)&voices[n]; }
static void normal_list(void) {
    for (int i = 0; i < 5; i++)
        voices[i] = (VoiceLinks){0x4f56534e, i ? 312 : 0, i == 4 ? 0 : voice(i+1), i ? voice(i-1) : 0};
    head = voice(0);
}
static void check_voices(void) {
    normal_list();
    VoiceLinks expected[5];
    memcpy(expected, voices, sizeof voices);
    assert(!repair_voice_cycle(head));
    for (int i = 1; i <= 4; i++) {
        /* Append an existing voice, including a one-node cycle at the tail. */
        voices[4].next = voice(i);
        voices[i].prev = voice(4);
        nnaudio_before_mix();
        assert(!memcmp(expected, voices, sizeof voices));
    }
    voices[2].prev = voice(4);  /* inconsistent but acyclic */
    assert(!repair_voice_cycle(head) && voices[2].prev == voice(4));
    voices[4].next = voice(2);
    voices[3].tag = 0;
    assert(!repair_voice_cycle(head) && voices[4].next == voice(2));
    normal_list();
    voices[1].next = UINT64_MAX;
    assert(!repair_voice_cycle(head));
}

int main(void) {
    setenv("SSBU_AUTO_SOUND_OFF", "1", 1);
    assert(!gfx_fight_sound_auto_off() && !gfx_fight_sound_was_auto_off());
    Ctx c = {0};
    pthread_mutex_init(&g_lock, NULL);
    g_freq.QuadPart = 1000;
    g_event = 1;
    for (int i = 0; i < 4; i++) g_released[g_rel_tail++] = i + 1;
    nnaudio_gate(1);
    nnaudio_grant(2);
    nnaudio_replay(1);
    ticks += CREDIT_STALE_MS + 1;
    audio_GetReleasedAudioOutBuffer(&c);
    assert(!c.x[0] && !g_rel_head); /* stale credits cannot feed replay */
    nnaudio_replay(1);
    int prev = wakes;
    nnaudio_replay(0);
    assert(wakes == prev + 1);
    for (int i = 1; i <= 2; i++) {
        audio_GetReleasedAudioOutBuffer(&c);
        assert(c.x[0] == i);
    }
    nnaudio_replay(0);
    audio_GetReleasedAudioOutBuffer(&c);
    assert(!c.x[0] && wakes == prev + 1); /* no extra grant on a normal tick */
    check_voices();
    nnaudio_replay(1);
    nnaudio_gate(0);
    audio_GetReleasedAudioOutBuffer(&c);
    assert(c.x[0] == 3 && !g_replaying && !g_check_voices);
    nnaudio_gate(1);
    audio_GetReleasedAudioOutBuffer(&c);
    assert(!c.x[0]);
    nnaudio_grant(2);
    audio_GetReleasedAudioOutBuffer(&c);
    assert(c.x[0] == 4);
    check_fallback();
    puts("Linux rollback audio passed");
}
