#!/usr/bin/env python3
"""SE BUSCA over UDP (ssbu_lobby.py + bounty.py): a wanted player's streak in HALL_ROSTER's "WT" block (after "FC", with
the rule), in /online.json, and an older game's read of the page (rows and "FC" where they were).
    python tools/net/test_bounty_lobby.py        (standard library only; starts its own lobby)"""
import json
import os
import struct
import sys
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ssbu_lobby as L  # noqa: E402
import test_moneymatch as M  # noqa: E402


class BountyLobbyTest(M.MoneymatchTest):
    for _n in [k for k in dir(M.MoneymatchTest) if k.startswith("test_")]:
        locals()[_n] = None

    def roster(self, f, secs=4.0):
        end = time.time() + secs
        while time.time() < end:
            try:
                r = f.rx(L.HALL_ROSTER, 0.5)
            except AssertionError:
                continue
            return r
        self.fail("no HALL_ROSTER")

    def test_wanted_in_the_roster(self):
        a = self.fake("Rober")
        acc = self.acc("Rober")
        now = time.time()
        for k in range(6):                               # six ranked wins in a row of the season, six rivals
            self.db_do("INSERT INTO games (seed, at, state, p1, p2, winner, season) VALUES (?, ?, 'ok', ?, ?, 0, 1)",
                       (7000 + k, now - 600 + k, acc, bytes([200 + k]) * 16))
        M.hall(a, L.H_STAY)
        b = self.fake("napky")
        M.hall(b, L.H_STAY)
        time.sleep(1.2)
        r = None
        for _ in range(6):
            r = self.roster(b)
            if r[3] == 2:
                break
        k = r[3]
        self.assertEqual(k, 2, "".join(self.lines[-10:]))
        o = 4 + 41 * k
        self.assertEqual(r[o:o + 2], b"FC")              # (an older game: the rows and FC as before)
        o += 2 + 4 * k
        self.assertEqual(r[o:o + 2], b"WT")
        self.assertEqual(tuple(r[o + 2:o + 6]), (5, 10, 5, 50))
        wt = {struct.unpack_from(">I", r, 4 + 41 * i)[0]: r[o + 6 + i] for i in range(k)}
        self.assertEqual((wt[a.ip], wt[b.ip]), (6, 0))
        self.assertEqual(len(r), o + 6 + k)
        who = {w["name"]: w["streak"] for w in json.loads(self.get("/online.json"))["who"]}
        self.assertEqual((who["Rober"], who["napky"]), (6, 0))


if __name__ == "__main__":
    unittest.main()
