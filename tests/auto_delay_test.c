/* The Auto input delay's arithmetic (runtime/rollback/services/auto_delay.h). No game files needed.
 *   gcc -Iruntime tests/auto_delay_test.c -o /tmp/auto_delay_test && /tmp/auto_delay_test
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <assert.h>
#include <stdio.h>
#include "rollback/services/auto_delay.h"
/* one game: the round trip measured, the frames raised in it. -> its start delay */
static int last, extra, end_, why;
static void new_opponent(void) { last = extra = end_ = 0; }
static int game(double ms, int raised) {
    int start = auto_delay_next(delay_for_rtt((long)(ms * 1000)), &last, extra, end_, &why);
    int again = auto_delay_next(delay_for_rtt((long)(ms * 1000)), &last, extra, end_, &why);
    assert(start == again);                             /* (asked several times in one handshake) */
    end_ = start + raised > 7 ? 7 : start + raised;
    extra = auto_delay_extra(extra, start, end_);
    return start;
}
int main(void) {
    static const struct { double ms; int d; } t[] = { {4, 1}, {9.4, 1}, {9.6, 2}, {19.8, 2}, {27.4, 2}, {41.9, 3}, {64.4, 3}, {65, 4}, {104, 4}, {110, 5}, {139, 5}, {160, 6}, {200, 7} };
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) assert(delay_for_rtt((long)(t[i].ms * 1000)) == t[i].d);
    assert(delay_for_rtt(-1) == 3);
    /* the owner and jotaro, 2026-12-31: one wrong measure (3) does not stay for the next game */
    new_opponent(); assert(game(41.9, 0) == 3); assert(game(19.8, 0) == 2); assert(game(20.1, 0) == 2);
    /* a delay a game had to raise is the next one's start, and stays while nothing raises it further */
    new_opponent(); assert(game(20, 1) == 2); assert(game(20, 0) == 3 && why == AD_RAISED); assert(game(20, 0) == 3);
    /* at most 2 over the measure, never over 7 */
    new_opponent(); game(20, 2); assert(game(20, 2) == 4); assert(game(20, 0) == 4);
    new_opponent(); game(200, 1); assert(game(200, 1) == 7);
    /* one frame more by the measure alone: the same as before; two: another connection */
    new_opponent(); assert(game(27, 0) == 2); assert(game(28, 0) == 2 && why == AD_KEPT); assert(game(70, 0) == 4);
    /* raised under a wrong high measure, then measured right: the raise goes over the right one */
    new_opponent(); assert(game(41.9, 1) == 3); assert(game(19.8, 0) == 3);
    /* another opponent: nothing kept */
    new_opponent(); assert(game(20, 0) == 2);
    /* the wait: no path change (a lobby game before): ten round trips or 3 s */
    assert(auto_delay_wait(9, 1000, 1, 0, ~0ull) && !auto_delay_wait(10, 1000, 1, 0, ~0ull) && !auto_delay_wait(5, 3000, 1, 0, ~0ull));
    /* that match: straight at ~2.4 s, still sending through the relay; 6 round trips at 3.0 s chose */
    assert(auto_delay_wait(6, 3000, 1, 1, 600)); assert(auto_delay_wait(12, 3600, 1, 1, 1200));
    assert(auto_delay_wait(0, 3900, 1, 0, 0)); assert(auto_delay_wait(9, 4900, 1, 0, 1000)); assert(!auto_delay_wait(10, 5000, 1, 0, 1100));
    /* it always ends: the relay kept, no answers, a path that keeps changing */
    assert(!auto_delay_wait(12, 5000, 1, 1, 2600)); assert(!auto_delay_wait(0, 7000, 1, 1, 0));
    /* taken back in the match: from a wrong 3 to the table's 2; not at a line, not for a number set by hand, not measured yet */
    assert(auto_delay_floor(3, 19800, 32, 1, 0) == 2); assert(auto_delay_floor(3, 26000, 32, 1, 0) == 3);
    assert(auto_delay_floor(4, 19800, 32, 0, 0) == 4); assert(auto_delay_floor(3, 19800, 9, 1, 0) == 3); assert(auto_delay_floor(3, -1, 32, 1, 0) == 3);
    assert(auto_delay_floor(2, 60000, 32, 1, 0) == 2);  /* never up */
    assert(auto_delay_floor(4, 19800, 32, 1, 3) == 3);  /* 2 was tried and raised again */
    /* and the next game starts where that one ended */
    new_opponent(); game(20, 2); end_ = 2; extra = auto_delay_extra(extra, 2, 2); assert(game(20, 0) == 2);
    puts("auto delay: ok");
    return 0;
}
