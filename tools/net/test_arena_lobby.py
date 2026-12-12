#!/usr/bin/env python3
"""The arena (a tournament by time) through ssbu_lobby.py over UDP (2026-12-12): made in the game with its format byte,
entered before and during it, its free players paired into one-set matches played as Ranked sets, a point per set won, the
pause, and its end by time (the table's first is the champion).
    python tools/net/test_arena_lobby.py        (standard library only)"""
import json
import os
import struct
import sys
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
os.environ["SSBU_LADDER_GONE_FOR"] = "1"
os.environ["SSBU_ARENA_TEST_S"] = "25"                              # (the lobby under test: an arena lasts 25 s)
import ssbu_lobby as L  # noqa: E402
import test_ladder_queue as Q  # noqa: E402


class ArenaLobbyTest(Q.LadderQueueTest):
    for _n in [k for k in dir(Q.LadderQueueTest) if k.startswith("test_")]:
        locals()[_n] = None

    def make(self, org, name="Arena del sabado"):
        org.view(0, L.T_CREATE, name.encode().ljust(32, b"\0") + bytes((3, 5, 5, 3, 3, 5, 1, 18)))
        _, v = org.view(0)
        tid = int(v["t"][-1][0])
        self.assertEqual(v["ar"][:2], [str(tid), "-1"], "".join(self.lines[-10:]))      # (an arena, not started)
        return tid

    def play_set(self, fs, winner_name):
        """(each set its own game seeds: the ladder counts a seed once)"""
        self.sets_played = getattr(self, "sets_played", 0) + 1
        orig, off = Q.result, self.sets_played << 16
        Q.result = lambda f, seed, *rest: orig(f, seed + off, *rest)
        try:
            super().play_set(fs, winner_name)
        finally:
            Q.result = orig

    def pair_of(self, fs, secs=4.0):
        """the two fakes the lobby put in an arena set"""
        end = time.time() + secs
        while time.time() < end:
            got = [f for f in fs if "lk" in f.view(0, wait=0.05)[1]]
            if len(got) == 2:
                return got
            time.sleep(0.1)
        self.fail("no arena set: " + "".join(self.lines[-25:]))

    def test_an_arena(self):
        a, b, c = self.fake("Rober"), self.fake("napky"), self.fake("Fredy")
        tid = self.make(a)
        a.view(tid, L.T_SIGNUP)
        b.view(tid, L.T_SIGNUP)
        a.view(tid, L.T_START)
        self.assertIn("an arena of 180 min", "".join(self.lines))
        _, v = a.view(0)
        self.assertEqual(v["ar"][3], "1")                           # (in it)
        self.assertGreater(int(v["ar"][1]), 0)                      # (its seconds left)
        p1 = self.pair_of([a, b])
        self.play_set(p1, "Rober")
        doc = a.doc(tid)
        self.assertIn("AT ", doc)
        rows = [l.split() for l in doc.split("\n") if l.startswith("A ")]
        self.assertEqual([(r[2], r[3], r[4]) for r in rows], [("1", "1", "0"), ("2", "0", "1")], doc)
        self.assertIn("AM ", doc)
        c.view(tid, L.T_SIGNUP)                                     # (late: the arena is running)
        got = self.pair_of([a, b, c])
        self.assertIn(c, got)                                       # (not Rober against napky again while Fredy is free)
        self.play_set(got, got[0].name if got[0] is not c else got[1].name)
        b.view(tid, L.T_WITHDRAW)                                   # (napky pauses)
        _, v = b.view(0)
        self.assertEqual(v["ar"][3], "2", "".join(self.lines[-10:]))
        js = json.loads(self.get("/tournament/%d.json" % tid))
        self.assertEqual(js["kind"], "arena")
        self.assertEqual(sum(r["won"] for r in js["arena"]["table"]), 2)
        self.assertEqual(len(js["arena"]["matches"]), 2)
        end = time.time() + 40
        while time.time() < end and not any('" is over' in l for l in self.lines):
            for f in (a, b, c):                                     # (whatever set the lobby still made is played)
                f.view(0, wait=0.05)
            live = [f for f in (a, b, c) if "lk" in f.view(0, wait=0.05)[1]]
            if len(live) == 2:
                self.play_set(live, live[0].name)
            time.sleep(0.3)
        self.assertTrue(any('" is over' in l for l in self.lines), "".join(self.lines[-25:]))
        js = json.loads(self.get("/tournament/%d.json" % tid))
        self.assertEqual(js["state"], "done")
        self.assertEqual(js["standings"][0]["place"], 1)
        _, v = a.view(0)
        self.assertEqual(v["mt"][1], "done")


if __name__ == "__main__":
    unittest.main()
