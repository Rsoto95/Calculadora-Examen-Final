#!/usr/bin/env python3
"""ssbu_voice.py's Router: who hears whom (a room's map by nearness, a fight's watchers among themselves, a fighter
nobody), the nearest voices only, the flags, a table gone old.
    python tools/net/test_voice.py        (standard library only)"""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ssbu_voice as V  # noqa: E402


def e(cookie, kind=1, key=0, x=0, y=0, flags=0, part=7):
    return (cookie, 0x0A0D0000 + cookie % 60000, part, kind, key, x, y, flags)


def router(entries, now=0.0, radius=160, most=V.MOST):
    r = V.Router(most)
    r.table(entries, radius, now)
    for c in entries:
        r.here(c[0], ("10.0.0.%d" % c[0], 1000 + c[0]), now)
    return r


class RouterTest(unittest.TestCase):
    def test_a_room_by_nearness(self):
        r = router([e(1, x=100, y=100), e(2, x=200, y=100), e(3, x=100, y=260), e(4, x=100, y=261), e(5, key=8, x=100, y=100)])
        self.assertEqual(sorted(r.listeners(1, 0)), [2, 3], "160 pixels away is heard, 161 is not, another room is not")
        self.assertEqual(r.route(1, 0), [("10.0.0.2", 1002), ("10.0.0.3", 1003)])
        self.assertEqual(r.listeners(5, 0), [])

    def test_watchers_fighters_and_flags(self):
        r = router([e(1, 2, 777), e(2, 2, 777, x=5000), e(3, 2, 778), e(4, 0), e(5, 2, 777, flags=V.NO_LISTEN), e(6, 2, 777, flags=V.NO_SPEAK),
                    e(7, 2, 777, part=8)])
        self.assertEqual(sorted(r.listeners(1, 0)), [2, 6], "a fight's watchers hear each other wherever they are")
        self.assertEqual(r.listeners(4, 0), [], "a fighter is heard by nobody")
        self.assertNotIn(4, r.listeners(1, 0))
        self.assertEqual(r.listeners(6, 0), [], "its microphone is off, or an admin muted it")
        self.assertEqual(sorted(r.listeners(5, 0)), [1, 2, 6], "it does not listen but speaks")

    def test_the_nearest_voices_only(self):
        rows = [e(1, x=100, y=100)] + [e(10 + i, x=100 + 10 * (i + 1), y=100) for i in range(4)]
        r = router(rows, most=3)
        for c in (10, 11, 12, 13):
            r.talk[c] = 0.0
        self.assertEqual([c for c in (10, 11, 12, 13) if 1 in r.listeners(c, 0.1)], [10, 11, 12], "4 speak around it: it hears the 3 nearest")
        self.assertEqual([c for c in (10, 11, 12, 13) if 1 in r.listeners(c, 2.0)], [10, 11, 12, 13], "they stopped: whoever speaks next is heard")

    def test_old_table_and_unknown_games(self):
        r = router([e(1, x=0), e(2, x=10)])
        self.assertEqual(r.listeners(1, V.TABLE_OLD_S + 1), [], "the lobby went quiet: nothing is sent on")
        self.assertFalse(r.here(99, ("1.2.3.4", 5), 0))
        r2 = router([e(1, x=0), e(2, x=10)])
        r2.addr[2] = (r2.addr[2][0], -V.ADDR_OLD_S - 1)
        self.assertEqual(r2.route(1, 0), [], "a game not heard from is not sent to")
        r2.table([e(1, x=0)], 160, 1.0)
        self.assertEqual(r2.route(1, 1.0), [], "it left the table")

    def test_table_bytes(self):
        rows = [e(2 ** 63 + 5, 2, 2 ** 64 - 1, 8191, 3, 3), e(1)]
        self.assertEqual(V.unpack_table(V.pack_table(160, rows)), (160, rows))
        self.assertIsNone(V.unpack_table(V.pack_table(160, rows)[:-1]))


if __name__ == "__main__":
    unittest.main()
