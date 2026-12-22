#!/usr/bin/env python3
"""Unit tests of town.py: the fountain (once a day, the streak and what it adds, the day's change), the week's missions
(counted with the daily's rules, paid once, the bonus), SE BUSCA's kings (the week's #1 and the champion; taken by
beating them at the Palenque, once; a refusal raises it, each challenger once, up to the cap; a defense is counted), the
shop (clothes of the week, pets, a piece not bought is taken off the look code), the statues and the ball.
    python -m unittest tools/net/test_town.py        (standard library only)"""
import os
import random
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import coliseo as C  # noqa: E402
import ladder as LD  # noqa: E402
import shop as S  # noqa: E402
import town as T  # noqa: E402

MONDAY = 1797829200.0            # 2026-12-21 05:00 UTC: a shop week starts
WEAR = {"outfit": {140: (500, "Traje dorado"), 141: (900, "Traje neon")}, "hair": {}, "acc": {90: (300, "Corona")}}


class Clock:
    def __init__(self, t=MONDAY + 2 * 3600):
        self.t = t

    def __call__(self):
        return self.t


class TownTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.clock = Clock()
        self.ld = LD.Ladder(os.path.join(self.tmp, "ladder.db"), open_signup=True, now=self.clock)
        self.shop = S.Shop(self.ld.db, None, now=self.clock)
        self.acc, self.seed = {}, 0
        for n, name in enumerate(("Ana", "Beto", "Caro", "Dani"), 1):
            a, _ = self.ld.identify(bytes([64 + n]) * 16, name, key=bytes([n]) * 32, machine=bytes([n]) * 16, ip="10.0.%d.5" % n)
            self.acc[name] = a
            self.shop.give(a, 6000 - self.shop.balance(a))
        self.top = self.acc["Ana"]
        self.town = T.Town(self.shop, top=lambda: self.top, leaders=lambda a, b: [self.acc["Caro"], self.acc["Ana"]],
                           name=lambda acc: next((k for k, v in self.acc.items() if v == acc), "?"), now=self.clock,
                           rng=random.Random(7), wear=WEAR)
        self.a, self.b, self.c = self.acc["Ana"], self.acc["Beto"], self.acc["Caro"]

    def game(self, p1, p2, winner=0, state="ok", c1=1, c2=2, at=None):
        self.seed += 1
        self.ld.db.execute("INSERT INTO games (seed, at, state, p1, p2, winner, chara1, chara2) VALUES (?, ?, ?, ?, ?, ?, ?, ?)",
                           (self.seed, self.clock() if at is None else at, state, p1, p2, winner, c1, c2))
        self.ld.db.commit()

    # ---- the fountain
    def test_fountain_once_a_day(self):
        before = self.shop.balance(self.a)
        why, prize, streak = self.town.toss(self.a)
        self.assertIsNone(why)
        self.assertIn(prize, [c for c, _w in T.FOUNTAIN])
        self.assertEqual(streak, 1)
        self.assertEqual(self.shop.balance(self.a), before + prize)
        why, p2, _ = self.town.toss(self.a)
        self.assertIsNotNone(why)
        self.assertEqual(self.shop.balance(self.a), before + prize)
        day, thrown, st, pz, left = self.town.fountain(self.a)
        self.assertEqual((thrown, st, pz), (1, 1, prize))
        self.assertTrue(0 < left <= 86400)

    def test_fountain_streak(self):
        prizes = []
        for day in range(9):
            why, prize, streak = self.town.toss(self.a)
            self.assertIsNone(why)
            self.assertEqual(streak, day + 1)
            prizes.append(prize)
            self.assertEqual(self.town.streak(self.a), day + 1)
            self.clock.t += 86400
        bases = [c for c, _w in T.FOUNTAIN]
        for day, p in enumerate(prizes):
            self.assertIn(p - min(T.STREAK_MOST, T.STREAK_COINS * day), bases)
        self.assertEqual(self.town.streak(self.a), 9)        # (yesterday's coin: still alive today)
        self.clock.t += 86400                                 # a day without a coin
        self.assertEqual(self.town.streak(self.a), 0)
        self.assertEqual(self.town.toss(self.a)[2], 1)

    def test_fountain_day_is_the_dailys(self):
        self.clock.t = MONDAY + 3600 - 60                     # 05:59 UTC
        self.assertIsNone(self.town.toss(self.a)[0])
        self.clock.t += 120                                   # 06:01: a new day
        self.assertEqual(self.town.toss(self.a)[2], 2)

    def test_fountain_needs_an_account(self):
        self.assertIsNotNone(self.town.toss(b"x" * 16)[0])
        self.ld.db.execute("UPDATE players SET banned = 1 WHERE id = ?", (self.b,))
        self.assertIsNotNone(self.town.toss(self.b)[0])

    def test_fountain_chances(self):
        n = {}
        tw = T.Town(self.shop, now=self.clock, rng=random.Random(1), wear=WEAR)
        for i in range(400):
            self.clock.t += 2 * 86400                         # (never a streak)
            prize = tw.toss(self.a)[1]
            n[prize] = n.get(prize, 0) + 1
        self.assertGreater(n[50], n[75])
        self.assertGreater(n[75], n.get(250, 0))

    # ---- the missions
    def test_missions_count_and_pay(self):
        key, left, rows, allp, _ = self.town.missions(self.a)
        self.assertEqual(len(rows), 3)
        self.assertEqual([r[0] for r in rows], [m[0] for m in self.town.week_missions(key)])
        self.assertTrue(all(r[1] == 0 and r[4] == 0 for r in rows))
        before = self.shop.balance(self.a)
        for k in range(15):                                   # 15 games, all won, 5 rivals... on 4 days, 3 fighters
            self.game(self.a, bytes([k % 5 + 1]) * 16 if k % 5 else self.b, 0, c1=k % 3 + 1, at=MONDAY + 7 * 3600 + (k % 4) * 86400 + k)
        self.clock.t = MONDAY + 5 * 86400
        key, left, rows, allp, paid = self.town.missions(self.a)
        self.assertTrue(all(r[1] == r[2] and r[4] == 1 for r in rows), rows)
        self.assertEqual(allp, 1)
        self.assertEqual(paid, sum(r[3] for r in rows) + T.MISSION_ALL)
        self.assertEqual(self.shop.balance(self.a), before + paid)
        self.assertEqual(self.town.missions(self.a)[4], 0)    # once
        self.assertEqual(self.shop.balance(self.a), before + paid)

    def test_missions_progress(self):
        g = [(True, b"1", 5, "d1"), (True, b"1", 5, "d1"), (False, b"2", 6, "d2"), (True, b"3", 7, "d2"), (True, b"3", 0, "d3")]
        self.assertEqual(T.Town.progress("play", g), 5)
        self.assertEqual(T.Town.progress("win", g), 4)
        self.assertEqual(T.Town.progress("chars", g), 2)
        self.assertEqual(T.Town.progress("rivals", g), 3)
        self.assertEqual(T.Town.progress("days", g), 3)
        self.assertEqual(T.Town.progress("row", g), 2)

    def test_missions_rules(self):
        self.game(self.a, self.b, 1, state="left")            # Ana left: nothing for her, one for Beto
        self.assertEqual(len(self.town.week_games(self.a, MONDAY)), 0)
        self.assertEqual(len(self.town.week_games(self.b, MONDAY)), 1)
        self.game(self.a, self.b, 0, at=MONDAY - 10)          # last week's
        self.assertEqual(len(self.town.week_games(self.a, MONDAY)), 0)
        self.ld.db.execute("UPDATE players SET machine = (SELECT machine FROM players WHERE id = ?) WHERE id = ?", (self.a, self.c))
        self.ld.db.commit()
        self.game(self.a, self.c, 0)                          # the same PC: never counted
        self.assertEqual(len(self.town.week_games(self.a, MONDAY)), 0)

    def test_missions_hourly(self):
        for k in range(15):
            self.game(self.a, bytes([k % 5 + 1]) * 16, 0, c1=k % 3 + 1, at=MONDAY + 7 * 3600 + (k % 4) * 86400 + k)
        self.clock.t = MONDAY + 7 * 86400 + 3600              # the week after: its game never asked
        before = self.shop.balance(self.a)
        self.assertTrue(self.town.hourly())
        self.assertGreater(self.shop.balance(self.a), before)
        after = self.shop.balance(self.a)
        self.town.hourly()
        self.assertEqual(self.shop.balance(self.a), after)

    # ---- the kings
    def test_kings_top_and_champion(self):
        ks = self.town.kings()
        self.assertEqual([(k["kind"], k["target"], k["coins"]) for k in ks], [("top", self.a, T.KING_COINS)])
        self.top = self.b                                     # the ranking changed: the week's poster stays
        self.town.king_week = self.town.kcache = None
        self.assertEqual(self.town.kings()[0]["target"], self.a)
        self.assertTrue(self.town.champion(self.c, 12))
        self.assertFalse(self.town.champion(self.c, 12))
        self.assertEqual([(k["kind"], k["target"]) for k in self.town.kings()], [("top", self.a), ("champ", self.c)])
        self.town.champion(self.b, 13)                        # a new champion: the old poster comes down
        self.assertEqual([(k["kind"], k["target"]) for k in self.town.kings()], [("top", self.a), ("champ", self.b)])
        self.clock.t += 7 * 86400                             # next week: the first of then
        self.assertEqual(self.town.kings()[0]["target"], self.b)
        self.clock.t += 40 * 86400
        self.assertEqual([k["kind"] for k in self.town.kings()], ["top"])

    def test_king_taken_once(self):
        before = self.shop.balance(self.b)
        self.assertEqual(self.town.king_result(self.b, self.a), T.KING_COINS)
        self.assertEqual(self.shop.balance(self.b), before + T.KING_COINS)
        k = self.town.kings()[0]
        self.assertEqual(k["claimed_by"], self.b)
        self.assertEqual(self.town.king_result(self.c, self.a), 0)
        self.assertEqual(self.town.king_result(self.b, self.a), 0)

    def test_king_both_posters(self):
        self.town.champion(self.a, 5)                         # the #1 is the champion too
        self.assertEqual(self.town.king_result(self.b, self.a), 2 * T.KING_COINS)

    def test_king_refusals_and_defenses(self):
        self.assertEqual(self.town.king_reject(self.a, self.b), T.KING_STEP)
        self.assertEqual(self.town.king_reject(self.a, self.b), 0)            # the same challenger: once
        self.assertEqual(self.town.king_reject(self.a, self.c), T.KING_STEP)
        self.assertEqual(self.town.kings()[0]["coins"], T.KING_COINS + 2 * T.KING_STEP)
        self.assertEqual(self.town.king_reject(self.b, self.a), 0)            # Beto is not wanted
        for n in range(30):
            self.town.king_reject(self.a, bytes([100 + n]) * 16)
        self.assertEqual(self.town.kings()[0]["coins"], T.KING_CAP)
        self.assertEqual(self.town.king_result(self.a, self.b), 0)            # the king won: a defense
        self.assertEqual(self.town.kings()[0]["defenses"], 1)
        self.assertEqual(self.town.king_result(self.b, self.a), T.KING_CAP)

    def test_king_same_home(self):
        self.ld.db.execute("UPDATE players SET machine = (SELECT machine FROM players WHERE id = ?) WHERE id = ?", (self.a, self.b))
        self.ld.db.commit()
        self.assertEqual(self.town.king_reject(self.a, self.b), 0)
        self.assertEqual(self.town.king_result(self.b, self.a), 0)
        self.assertIsNone(self.town.kings()[0]["claimed_by"])

    def test_king_at_the_palenque(self):
        for a in (self.a, self.b, self.c):
            for k in range(10):
                self.game(a, b"Z" * 16, 0)
        col = C.Coliseo(self.shop, now=self.clock)
        col.town = self.town
        # Beto challenges the wanted Ana; she says no: more on her head
        self.assertIsNone(col.offer(self.b, self.a, ("Beto", "Ana"), (1500, 1500), 3, 200))
        self.assertTrue(col.decline(self.a))
        self.assertEqual(self.town.kings()[0]["coins"], T.KING_COINS + T.KING_STEP)
        # Caro's offer runs out: more again
        self.assertIsNone(col.offer(self.c, self.a, ("Caro", "Ana"), (1500, 1500), 3, 200))
        self.clock.t += C.OFFER_S + 1
        self.assertEqual(col.tick(), "expired")
        self.assertEqual(self.town.kings()[0]["coins"], T.KING_COINS + 2 * T.KING_STEP)
        # Beto takes his own offer back: nothing
        self.assertIsNone(col.offer(self.b, self.a, ("Beto", "Ana"), (1500, 1500), 3, 200))
        self.assertTrue(col.decline(self.b))
        self.assertEqual(self.town.kings()[0]["coins"], T.KING_COINS + 2 * T.KING_STEP)
        # the fight: Beto wins the set
        self.assertIsNone(col.offer(self.b, self.a, ("Beto", "Ana"), (1500, 1500), 3, 200))
        self.assertIsNone(col.accept(self.a))
        col.start(self.a), col.start(self.b)
        col.set_started(77)
        before = self.shop.balance(self.b)
        res = col.settle(0, "won")
        self.assertEqual(res["king"], T.KING_COINS + 2 * T.KING_STEP)
        self.assertEqual(self.shop.balance(self.b), before + 400 + res["king"])       # the two stakes and the head

    # ---- the shop
    def test_wear(self):
        self.assertEqual(len(self.town.week_wear()), 3)
        before = self.shop.balance(self.a)
        self.assertIsNone(self.town.wear_buy(self.a, "outfit", 140))
        self.assertEqual(self.shop.balance(self.a), before - 500)
        self.assertIsNotNone(self.town.wear_buy(self.a, "outfit", 140))
        self.assertIsNotNone(self.town.wear_buy(self.a, "outfit", 7))        # not the shop's
        self.shop.give(self.b, -self.shop.balance(self.b) + 100)
        self.assertIsNotNone(self.town.wear_buy(self.b, "outfit", 141))
        self.assertEqual(self.shop.balance(self.b), 100)
        self.assertEqual(T.Town(self.shop, now=self.clock, wear=WEAR).owned(self.a)["outfit"], {140})

    def test_look_code(self):
        code = 1 << 31 | 3 | 2 << 4 | 140 << 7 | 9 << 15 | (90 + 1) << 23
        self.assertEqual(T.code_fields(code), {"outfit": 140, "hair": 9, "acc": 90})
        self.assertIsNone(T.code_fields(5))
        got = self.town.code_ok(self.a, code)                 # nothing bought: the two shop pieces come off
        self.assertEqual(T.code_fields(got), {"outfit": 0, "hair": 9, "acc": -1})
        self.assertEqual(got & 127, code & 127)
        self.town.wear_buy(self.a, "outfit", 140)
        self.assertEqual(T.code_fields(self.town.code_ok(self.a, code)), {"outfit": 140, "hair": 9, "acc": -1})
        self.town.wear_buy(self.a, "acc", 90)
        self.assertEqual(self.town.code_ok(self.a, code), code)
        free = 1 << 31 | 12 << 7 | 3 << 23
        self.assertEqual(self.town.code_ok(None, free), free)
        self.assertEqual(self.town.code_ok(self.a, 17), 17)

    def test_pets(self):
        before = self.shop.balance(self.a)
        self.assertEqual(self.town.pet(self.a), 0)
        self.assertIsNone(self.town.pet_buy(self.a, 1))
        self.assertEqual(self.shop.balance(self.a), before - T.PETS[0][2])
        self.assertEqual(self.town.pet(self.a), 1)
        self.assertIsNotNone(self.town.pet_buy(self.a, 1))
        self.assertIsNotNone(self.town.pet_buy(self.a, 99))
        self.assertIsNotNone(self.town.pet_set(self.a, 2))
        self.assertIsNone(self.town.pet_set(self.a, 0))
        self.assertEqual(self.town.pet(self.a), 0)
        self.assertIsNone(self.town.pet_set(self.a, 1))
        self.assertEqual(T.Town(self.shop, now=self.clock, wear=WEAR).pet(self.a), 1)

    # ---- the statues, the lines
    def test_statues_and_lines(self):
        self.town.champion(self.b, 3)
        self.assertEqual(self.town.statues(), [(1, self.c), (2, self.a), (4, self.b)])
        self.town.look_save(self.c, 4, 1 << 31 | 5)
        self.town.pet_buy(self.b, 2)
        for d in range(3):
            self.town.toss(self.b)
            self.clock.t += 86400
        self.clock.t -= 86400
        ips = {self.a: 0x0A000001, self.b: 0x0A000002}
        lines = self.town.lines(self.a, ips.get, [(0x0A000001, self.a), (0x0A000002, self.b), (0x0A000003, None)], "hola", 3)
        tags = [ln.split(" ")[0] for ln in lines]
        for t in ("fn", "mi", "m", "mb", "wt", "sx", "cs", "lk", "pt", "pm", "pr", "sk", "ms"):
            self.assertIn(t, tags, t)
        self.assertEqual(tags.count("m"), 3)
        self.assertIn("pr 0a000002:2", lines)
        self.assertIn("sk 0a000002:3", lines)
        self.assertIn("sx 1 4 %u|Caro" % (1 << 31 | 5), lines)
        self.assertTrue(any(ln.startswith("wt 1 0a000001 1000 0 0 ") and ln.endswith("|Ana|") for ln in lines), lines)
        self.assertTrue(all(len(ln.encode()) < 1000 for ln in lines))
        none = self.town.lines(None)
        self.assertNotIn("fn", [ln.split(" ")[0] for ln in none])

    # ---- the ball
    def test_ball(self):
        b = T.Ball(100.0)
        cx, cy = (T.COURT[0] + T.COURT[2]) / 2, (T.COURT[1] + T.COURT[3]) / 2
        self.assertTrue(b.tick(100.0, "d1"))                  # the day's score begins
        self.assertFalse(b.kick("a", "Ana", cx - 200, cy, 1, 0, 100.0))       # too far
        self.assertTrue(b.kick("a", "Ana", cx - 10, cy, 1, 0, 100.0))
        self.assertFalse(b.kick("a", "Ana", cx - 10, cy, 1, 0, 100.05))       # too soon
        x1, _ = b.at(100.2)
        self.assertGreater(x1, cx)
        goal, t = False, 100.0
        while t < 110.0 and not goal:                         # straight at the right goal
            t += 0.1
            if b.tick(t, "d1") and b.goal_at is not None:
                goal = True
        self.assertTrue(goal)
        self.assertEqual(b.score, [1, 0])
        self.assertFalse(b.kick("b", "Beto", *b.at(t), 1, 0, t + 0.5))        # waiting in the goal
        self.assertTrue(b.tick(t + T.BALL_GOAL_S + 0.1, "d1"))
        self.assertEqual(b.at(t + 3), (cx, cy))
        # a kick at a wall: it comes back and stops inside the court
        self.assertTrue(b.kick("b", "Beto", cx, cy + 10, 0, -1, t + 5))
        bounced, tt = False, t + 5
        while tt < t + 30:
            tt += 0.1
            if b.tick(tt, "d1") and b.vy > 0:
                bounced = True
        self.assertTrue(bounced)
        x, y = b.at(tt)
        self.assertTrue(T.COURT[0] <= x <= T.COURT[2] and T.COURT[1] <= y <= T.COURT[3])
        self.assertEqual((b.vx, b.vy), (0.0, 0.0))
        self.assertTrue(b.tick(tt, "d2"))                     # a new day
        self.assertEqual(b.score, [0, 0])
        self.assertEqual(len(b.state(tt)), 10)


if __name__ == "__main__":
    unittest.main()
