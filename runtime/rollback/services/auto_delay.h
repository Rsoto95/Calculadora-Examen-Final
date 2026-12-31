/* The Auto input delay's arithmetic (net_session.c hs_auto_delay), apart so tests/auto_delay_test.c runs it alone.
 * (2026-12-31, the owner against jotaro at 20 ms: delay 3, the table says 2) three things made a match start above the table
 * for its real round trip (35% of 2,686 fights):
 *  - the measure: jotaro's game took 41.9 ms from 6 round trips while its pings still went through the relay and the answers
 *    came straight. The round trips start over when the path changes (net_relay.c g_rbd_gen) and the choice waits for ten of
 *    the new path (auto_delay_wait)
 *  - "the same opponent's delay kept" also held a delay ABOVE the new measure. Now it only holds one below it
 *  - "the delay the last game ended with" held the start delay even when nothing had raised it. Now only the raises are kept */
#pragma once
/* the table (see net_session.c, over hs_auto_delay's notes) */
static int delay_for_rtt(long rtt_us) {
    static const long cut_us[] = { 9500, 27500, 64500, 104500, 139500, 170500 };      /* (round trips are shown rounded: "up to 9 ms" is under 9.5) */
    if (rtt_us <= 0) return 3;
    int d = 1;
    while (d < 7 && rtt_us > cut_us[d - 1]) d++;
    return d;
}
/* 1 = not yet. n: round trips of the path in use; waited: ms since the opponent was found; direct: its messages come straight
 * now; relayed: this game's still go through the relay (not on purpose); since: ms since the path last changed */
#define AUTO_DELAY_WAIT_MAX 7000                        /* (an arena's handshake may take 10 s) */
static int auto_delay_wait(int n, unsigned long long waited, int direct, int relayed, unsigned long long since) {
    if (waited >= AUTO_DELAY_WAIT_MAX) return 0;
    if (direct && relayed && since < 2500) return 1;    /* (one way each: the relay is left ~1.5 s after its last message) */
    return n < 10 && (waited < 3000 || (direct && since < 1500));      /* (pings every 100 ms: about a second) */
}
/* measured: the table's delay now; *last: the one of the last game against this opponent without its raises (0 = none), updated;
 * extra: the frames that were raised in the games against this opponent; end: the delay the last one ended with */
enum { AD_MEASURED, AD_KEPT, AD_RAISED };
static int auto_delay_next(int measured, int *last, int extra, int end, int *why) {
    int a = measured;
    *why = AD_MEASURED;
    if (*last > 0 && measured == *last + 1) { a = *last; *why = AD_KEPT; }      /* (one frame more by the measure alone: not for that) */
    *last = a;
    int b = a + (extra > 2 ? 2 : extra);
    if (b > end) b = end;
    if (b > 7) b = 7;
    if (b > a) { a = b; *why = AD_RAISED; }
    return a;
}
/* (2026-12-31, owner: "no hay problema que el delay baje enmedio de la pelea") how low the calm may take this game's delay in a
 * match that started with `base`: on Auto down to the table's for the round trip measured now (2 ms from a line: the higher
 * row), else base. low: not under this one (a frame taken back too far was raised again in this match; 0 = none) */
static int auto_delay_floor(int base, long mid_us, int n, int is_auto, int low) {
    if (!is_auto || n < 10 || mid_us <= 0) return base;
    int t = delay_for_rtt(mid_us + 2000);
    if (t < low) t = low;
    return t < base ? t : base;
}
/* at a match's end: before: extra of the games before it against the same opponent (0: another one) */
static int auto_delay_extra(int before, int start, int end) {
    int e = before + (end > start ? end - start : 0);
    return e > 2 ? 2 : e;
}
