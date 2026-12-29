#!/usr/bin/env python3
"""Unit tests of coliseo.py: the single fight's steps (offer, accept, START by both, the countdown, the set), the
fighters' stakes (held, paid, back), the public's pool (weights by the moment, one side, limits, closed at set point,
shared with no coin made or lost, everything back when nobody is on the other side or the fight is cancelled) and a
restarted lobby.
    python -m unittest tools/net/test_coliseo.py        (standard library only)"""
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import coliseo as C  # noqa: E402
import ladder as LD  # noqa: E402
import shop as S  # noqa: E402


class Clock:
    def __init__(self, t=1797829200.0 + 3600):
        self.t = t

    def __call__(self):
        return self.t


class ColiseoTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.clock = Clock()
        self.ld = LD.Ladder(os.path.join(self.tmp, "ladder.db"), open_signup=True, now=self.clock)
        self.shop = S.Shop(self.ld.db, None, now=self.clock)
        self.col = C.Coliseo(self.shop, now=self.clock)
        self.acc = {}
        for n, name in enumerate(("Ana", "Beto", "Caro", "Dani", "Eli", "Fito"), 1):
            a, _ = self.ld.identify(bytes([64 + n]) * 16, name, key=bytes([n]) * 32, machine=bytes([n]) * 16, ip="10.0.%d.5" % n)
            self.acc[name] = a
            self.shop.give(a, 6000 - self.shop.balance(a))
            for k in range(10):
                self.ld.db.execute("INSERT INTO games (seed, at, state, p1, p2, winner) VALUES (?, ?, 'ok', ?, ?, 0)", (n * 1000 + k, self.clock(), a, b"Z" * 16))
        self.ld.db.commit()
        self.a, self.b = self.acc["Ana"], self.acc["Beto"]

    def total(self):
        return sum(self.shop.balance(a) for a in self.acc.values())

    def fight(self, ft=5, coins=1000, ratings=(1500, 1500)):
        self.assertIsNone(self.col.offer(self.a, self.b, ("Ana", "Beto"), ratings, ft, coins))
        self.assertIsNone(self.col.accept(self.b))
        self.assertEqual(self.col.start(self.a), "wait")
        self.assertEqual(self.col.start(self.b), "go")

    def test_set_chance(self):
        self.assertAlmostEqual(C.set_p(0, 0, 5, 0.5), 0.5)
        self.assertAlmostEqual(C.set_p(4, 4, 5, 0.6), 0.6)
        self.assertAlmostEqual(C.set_p(2, 0, 3, 0.5), 0.875)
        self.assertEqual(C.set_p(5, 1, 5, 0.5), 1.0)
        self.assertEqual(C.set_p(1, 5, 5, 0.5), 0.0)
        self.assertGreater(C.set_p(0, 0, 10, 0.6), C.set_p(0, 0, 3, 0.6))
        self.assertEqual(C.game_p(3000, 1000), C.GAME_P_MAX)
        self.assertEqual(C.game_p(None, 1000), 0.5)

    def test_share_pool(self):
        bets = [("x", 0, 100, 50.0), ("y", 0, 100, 10.0), ("z", 1, 301, 100.0)]
        got = C.share_pool(bets, 0)
        self.assertEqual(sum(got.values()), 501)
        self.assertEqual(got["z"], 0)
        self.assertEqual(got["y"], 100 + 50)                 # 301 * 10 / 60 = 50.17 -> 50
        self.assertEqual(got["x"], 100 + 251)                # 250.83 -> 250, + the coin lost to rounding
        self.assertEqual(C.share_pool(bets, 1), {"x": 0, "y": 0, "z": 501})
        self.assertEqual(C.share_pool(bets, None), {"x": 100, "y": 100, "z": 301})
        self.assertEqual(C.share_pool(bets[:2], 0), {"x": 100, "y": 100})       # nobody on the other side
        self.assertEqual(C.share_pool(bets[:2], 1), {"x": 100, "y": 100})       # nobody got it right

    def test_steps_and_stakes(self):
        col, t0 = self.col, self.total()
        self.assertIn("5000", col.offer(self.a, self.b, ("Ana", "Beto"), (1500, 1500), 5, 6000))
        self.assertIsNotNone(col.offer(self.a, self.b, ("Ana", "Beto"), (1500, 1500), 4, 500))
        self.assertIsNone(col.offer(self.a, self.b, ("Ana", "Beto"), (1500, 1500), 5, 1000))
        self.assertEqual(col.state(), C.OFFER)
        self.assertIn("ocupado", col.offer(self.acc["Caro"], self.acc["Dani"], ("Caro", "Dani"), (1500, 1500), 3, 100))
        self.assertIsNotNone(col.accept(self.acc["Caro"]))
        self.assertIsNone(col.accept(self.b))
        self.assertEqual(self.total(), t0)                    # nothing held before both press START
        self.assertEqual(col.start(self.a), "wait")
        self.assertEqual(col.start(self.a), "wait")
        self.assertEqual(col.start(self.b), "go")
        self.assertEqual((col.state(), col.n), (C.COUNTDOWN, 1))
        self.assertEqual(self.shop.balance(self.a), 5000)
        self.assertEqual(col.left(), int(C.COUNTDOWN_S))
        self.assertIsNone(col.tick())
        self.clock.t += C.COUNTDOWN_S
        self.assertEqual(col.tick(), "go")
        self.assertIsNone(col.tick())                         # (once)
        col.set_started(77)
        self.assertEqual(col.state(), C.SET)
        self.assertFalse(col.cancel(self.a))                  # (the set is on: no cancelling)
        r = col.settle(1, "won the set")
        self.assertEqual((self.shop.balance(self.a), self.shop.balance(self.b)), (5000, 7000))
        self.assertEqual((r["pay"][self.a], r["pay"][self.b]), (-1000, 1000))
        self.assertEqual((col.state(), self.total()), (C.IDLE, t0))

    def test_offer_expires_and_declines(self):
        col = self.col
        col.offer(self.a, self.b, ("Ana", "Beto"), (1500, 1500), 3, 100)
        self.clock.t += C.OFFER_S
        self.assertEqual(col.tick(), "expired")
        col.offer(self.a, self.b, ("Ana", "Beto"), (1500, 1500), 3, 100)
        self.assertTrue(col.decline(self.b))
        self.assertEqual(col.state(), C.IDLE)
        col.offer(self.a, self.b, ("Ana", "Beto"), (1500, 1500), 3, 100)
        col.accept(self.b)
        self.clock.t += C.AGREED_S
        self.assertEqual(col.tick(), "expired")

    def test_cancel_in_countdown_gives_all_back(self):
        col, t0 = self.col, self.total()
        self.fight()
        self.assertIsNone(col.put(self.acc["Caro"], 0, 200))
        self.assertTrue(col.cancel(self.b))
        self.assertEqual(col.state(), C.IDLE)
        for a in self.acc.values():
            self.assertEqual(self.shop.balance(a), 6000)
        self.assertEqual(self.total(), t0)
        self.assertEqual(col.last["pay"][self.acc["Caro"]], 0)

    def test_pool_rules(self):
        col, caro = self.col, self.acc["Caro"]
        self.assertIn("No hay pelea", col.put(caro, 0, 100))
        self.fight()
        self.assertIn("peleadores", col.put(self.a, 0, 100))
        self.assertIn("minimo", col.put(caro, 0, 5))
        self.assertIsNone(col.put(caro, 0, 600))
        self.assertIn("un lado", col.put(caro, 1, 100))
        self.assertIn("maximo", col.put(caro, 0, 500))
        self.assertIsNone(col.put(caro, 0, 400))
        self.assertEqual(col.mine(caro)[:2], (0, 1000))
        self.assertEqual(self.shop.balance(caro), 5000)
        self.shop.give(self.acc["Dani"], -5995)
        self.assertIn("No tienes", col.put(self.acc["Dani"], 1, 10))
        col.set_started(1)
        col.set_score(4, 2)
        self.assertFalse(col.open())
        self.assertIn("cerro", col.put(self.acc["Eli"], 1, 100))

    def test_bar_drinks(self):
        """(2026-12-21) the Palenque's bar: a drink is paid, carried DRINK_S seconds, refused without coins"""
        col, caro, dani = self.col, self.acc["Caro"], self.acc["Dani"]
        have = self.shop.balance(caro)
        self.assertIn("no esta", col.drink(caro, 0))
        self.assertIn("no esta", col.drink(caro, len(C.DRINKS) + 1))
        self.assertIsNone(col.drink(caro, 2))
        self.assertEqual(self.shop.balance(caro), have - C.DRINKS[1][1])
        self.assertEqual(col.drinkers()[caro][0], 2)
        self.assertIsNone(col.drink(caro, 4))                  # another one: it replaces the first, both are paid
        self.assertEqual(self.shop.balance(caro), have - C.DRINKS[1][1] - C.DRINKS[3][1])
        self.assertEqual(col.drinkers()[caro][0], 4)
        self.shop.give(dani, 5 - self.shop.balance(dani))
        self.assertIn("No te alcanza", col.drink(dani, 1))
        self.assertEqual(self.shop.balance(dani), 5)
        self.assertNotIn(dani, col.drinkers())
        self.clock.t += C.DRINK_S + 1
        self.assertEqual(col.drinkers(), {})

    def test_same_home_cannot_put(self):
        twin, _ = self.ld.identify(b"T" * 16, "Twin", key=b"\x09" * 32, machine=bytes([9]) * 16, ip="10.0.1.5")     # Ana's home
        self.shop.give(twin, 500)
        self.fight()
        self.assertIn("misma casa", self.col.put(twin, 1, 100))

    def test_old_copy_on_a_friends_pc_is_no_home(self):
        """an older game (no PC id) with Caro's identity, run at Ana's: Ana's network is not Caro's home"""
        key, nonce = b"\x0b" * 32, b"n" * 16
        zoe, _ = self.ld.identify(b"Z" * 16, "Zoe", key=key, machine=bytes([11]) * 16, ip="10.0.77.5")
        got, _ = self.ld.identify(b"Z" * 16, "Zoe", nonce=nonce, proof=LD.join_proof(key, nonce), ip="10.0.1.5")
        self.assertEqual(got, zoe)
        self.shop.give(zoe, 500)
        self.fight()
        self.assertIsNone(self.col.put(zoe, 1, 100))

    def test_late_and_favourite_get_less(self):
        col, t0 = self.col, self.total()
        caro, dani, eli, fito = (self.acc[n] for n in ("Caro", "Dani", "Eli", "Fito"))
        self.fight(ft=5)
        self.assertAlmostEqual(col.weight(0), 0.5)
        self.assertIsNone(col.put(caro, 0, 200))              # on Ana at 0-0: weight 0.5
        self.assertIsNone(col.put(eli, 1, 300))               # on Beto
        col.set_started(1)
        col.set_score(3, 0)
        self.assertLess(col.weight(0), 0.15)                  # Ana is the favourite now: a late put on her weighs little
        self.assertGreater(col.weight(1), 0.85)
        self.assertIsNone(col.put(dani, 0, 200))              # the same coins as Caro, late on the favourite
        self.assertIsNone(col.put(fito, 1, 100))
        self.assertGreater(col.mult(1), col.mult(0))
        side, put, would = col.mine(caro)
        self.assertEqual((side, put), (0, 200))
        r = col.settle(0, "won the set")
        win_caro, win_dani = r["pay"][caro], r["pay"][dani]
        self.assertGreater(win_caro, 3 * win_dani)            # the early one takes most of the losers' 400
        self.assertEqual(win_caro + win_dani, 400)
        self.assertEqual(would - 200 <= win_caro + 400, True)
        self.assertEqual((r["pay"][eli], r["pay"][fito]), (-300, -100))
        self.assertEqual(self.total(), t0)                    # no coin made or lost
        self.assertEqual(self.shop.balance(caro), 6000 + win_caro)

    def test_nobody_on_the_other_side(self):
        col, t0 = self.col, self.total()
        self.fight()
        col.put(self.acc["Caro"], 0, 500)
        col.set_started(1)
        r = col.settle(0)
        self.assertEqual(r["pay"][self.acc["Caro"]], 0)
        self.assertEqual(self.shop.balance(self.acc["Caro"]), 6000)
        r = None
        self.fight()
        col.put(self.acc["Caro"], 0, 500)
        col.set_started(2)
        r = col.settle(1)                                     # nobody got it right: back too
        self.assertEqual(r["pay"][self.acc["Caro"]], 0)
        self.assertEqual(self.total(), t0)

    def test_lobby_restart(self):
        col, t0 = self.col, self.total()
        self.fight()
        col.put(self.acc["Caro"], 0, 500)
        col.put(self.acc["Dani"], 1, 300)
        self.assertEqual(self.total(), t0 - 2000 - 800)
        shop2 = S.Shop(self.ld.db, None, now=self.clock)       # the fighters' stakes back
        col2 = C.Coliseo(shop2, now=self.clock)                # the public's coins back
        self.assertEqual(self.total(), t0)
        self.assertEqual(col2.state(), C.IDLE)
        C.Coliseo(shop2, now=self.clock)                       # (again: nothing twice)
        self.assertEqual(self.total(), t0)

    def test_two_hours_do_not_cancel_a_coliseo_fight(self):
        self.fight(ft=10)
        self.col.set_started(1)
        self.clock.t += S.CHALLENGE_MAX_S + 60
        self.shop.hourly()
        self.assertEqual(self.shop.challenge(self.col.f["cid"])["state"], "held")


if __name__ == "__main__":
    unittest.main()
