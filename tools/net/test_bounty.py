#!/usr/bin/env python3
"""Unit tests of bounty.py (SE BUSCA): the ranked win streak from the ladder's games, the reward's size, paid once to the
one that ends the streak, nothing between accounts of one home, a rival's wins past two a day not counted.
    python -m unittest tools/net/test_bounty.py        (standard library only)"""
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import bounty as B  # noqa: E402
import ladder as LD  # noqa: E402
import shop as S  # noqa: E402


class Clock:
    def __init__(self, t=1797829200.0 + 3600):
        self.t = t

    def __call__(self):
        return self.t


def report(seed, slot, stocks):
    return {"seed": seed, "slot": slot, "stage": 7, "chara": (0x11, 0x22), "stocks": stocks, "dmg": (30, 80), "frames": 9000,
            "rule_kind": LD.RULE_STOCK, "stock": LD.LADDER_STOCKS, "desyncs": 0, "flags": 0}


class BountyTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.clock = Clock()
        self.ld = LD.Ladder(os.path.join(self.tmp, "ladder.db"), open_signup=True, now=self.clock)
        self.shop = S.Shop(self.ld.db, None, now=self.clock)
        self.by = B.Bounty(self.shop, self.ld)
        self.acc, self.seed = {}, 100
        for n, name in enumerate(("Ana", "Beto", "Caro", "Dani", "Eli", "Fito", "Gabo"), 1):
            a, _ = self.ld.identify(bytes([64 + n]) * 16, name, key=bytes([n]) * 32, machine=bytes([n]) * 16, ip="10.0.%d.5" % n)
            self.acc[name] = a
            self.shop.give(a, 1000 - self.shop.balance(a))
        self.ld.db.commit()

    def tearDown(self):
        self.ld.db.close()

    def play(self, winner, loser):
        """a ranked game winner beats loser; -> bounty.settle's event"""
        w, l = self.acc[winner], self.acc[loser]
        self.seed += 1
        self.clock.t += 400
        self.assertIsNone(self.ld.report(w, l, report(self.seed, 0, (2, 0))))
        out = self.ld.report(l, w, report(self.seed, 1, (2, 0)))
        self.assertEqual({o["state"] for o in out.values()}, {"ok"})
        self.assertTrue(out[w]["won"])
        self.assertFalse(out[l]["won"])
        return self.by.settle(out), out

    def test_coins(self):
        self.assertEqual([B.coins_of(n) for n in (0, 4, 5, 6, 12, 13, 40)], [0, 0, 100, 150, 450, 500, 500])

    def test_streak_and_reward(self):
        for k, rival in enumerate(("Beto", "Caro", "Dani", "Eli", "Fito"), 1):
            ev, _ = self.play("Ana", rival)
            self.assertEqual((ev["streak"], ev["new"], ev["paid"]), (k, k == 5, 0))
        self.assertEqual(self.by.streak(self.acc["Ana"]), 5)
        ev, _ = self.play("Ana", "Gabo")
        self.assertEqual((ev["streak"], ev["new"]), (6, False))
        ev, out = self.play("Beto", "Ana")
        self.assertEqual((ev["was_wanted"], ev["streak_lost"], ev["paid"]), (True, 6, 150))
        self.assertEqual(self.shop.balance(self.acc["Beto"]), 1150)
        self.assertEqual(self.shop.balance(self.acc["Ana"]), 1000)          # nobody loses coins
        self.assertEqual(self.by.streak(self.acc["Ana"]), 0)
        self.assertEqual(self.by.streak(self.acc["Beto"]), 1)
        ev = self.by.settle(out)                                            # the same game told again: not paid twice
        self.assertEqual(ev["paid"], 0)
        self.assertEqual(self.shop.balance(self.acc["Beto"]), 1150)

    def test_same_rival_twice_a_day(self):
        for k in range(6):
            ev, _ = self.play("Ana", "Beto")
        self.assertEqual(ev["streak"], 2)                                   # only two of them count that day
        self.clock.t += B.DAY
        ev, _ = self.play("Ana", "Beto")
        self.assertEqual(ev["streak"], 3)

    def test_same_home(self):
        net = os.urandom(16)
        for n in ("Ana", "Beto"):
            self.ld.db.execute("INSERT OR REPLACE INTO homes (account, net, seen) VALUES (?, ?, 0)", (self.acc[n], net))
        for rival in ("Caro", "Dani", "Eli", "Fito", "Gabo"):
            self.play("Ana", rival)
        ev, _ = self.play("Ana", "Beto")
        self.assertEqual(ev["streak"], 5)                                   # a win over one of its home: not counted
        ev, _ = self.play("Beto", "Ana")
        self.assertEqual((ev["was_wanted"], ev["paid"]), (True, 0))         # and its home does not take the reward
        self.assertEqual(self.shop.balance(self.acc["Beto"]), 1000)

    def test_restart(self):
        for rival in ("Beto", "Caro", "Dani", "Eli", "Fito"):
            self.play("Ana", rival)
        self.assertEqual(B.Bounty(self.shop, self.ld).streak(self.acc["Ana"]), 5)


if __name__ == "__main__":
    unittest.main()
