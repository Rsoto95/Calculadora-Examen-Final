#!/usr/bin/env python3
"""Unit tests of houses.py: a house needs two members to be open, eight at most, one house per account; who decorates
which room; furniture bought with SotoCoins, placed, picked up; a member that leaves takes its furniture.
    python -m unittest tools/net/test_houses.py        (standard library only)"""
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import houses as H  # noqa: E402
import ladder as LD  # noqa: E402
import shop as S  # noqa: E402


class Clock:
    def __init__(self, t=1797829200.0):
        self.t = t

    def __call__(self):
        self.t += 1
        return self.t


class HousesTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.clock = Clock()
        self.ld = LD.Ladder(os.path.join(self.tmp, "ladder.db"), open_signup=True, now=self.clock)
        self.shop = S.Shop(self.ld.db, None, now=self.clock)
        self.hs = H.Houses(self.shop, self.ld, now=self.clock)
        self.acc = {}
        for n in range(1, 11):
            name = "P%d" % n
            a, _ = self.ld.identify(bytes([64 + n]) * 16, name, key=bytes([n]) * 32, machine=bytes([n]) * 16, ip="10.0.%d.5" % n)
            self.acc[name] = a
            self.shop.give(a, 1000 - self.shop.balance(a))
        self.ld.db.commit()
        self.a, self.b, self.c = self.acc["P1"], self.acc["P2"], self.acc["P3"]

    def tearDown(self):
        self.ld.db.close()

    def team(self):
        self.assertIsNone(self.hs.found(self.a, "Casa Legacy", 2))
        hid = self.hs.of(self.a)[0]
        self.assertIsNone(self.hs.invite(self.a, self.b))
        self.assertEqual(self.hs.invites(self.b), [(hid, "Casa Legacy")])
        self.assertIsNone(self.hs.answer(self.b, hid, True))
        return hid

    def test_found_and_open(self):
        self.assertIsNone(self.hs.found(self.a, "  Casa   Legacy ", 2))
        hid, slot = self.hs.of(self.a)
        self.assertEqual((slot, self.hs.house(hid)[1], self.hs.is_open(hid)), (1, "Casa Legacy", False))
        self.assertIn("necesita 2", self.hs.may_decorate(self.a, hid, 0))
        self.assertIsNone(self.hs.may_decorate(self.a, hid, 1))            # its own room: from the first day
        self.assertIn("Ya vives", self.hs.found(self.a, "Otra", 0))
        self.assertIn("ese nombre", self.hs.found(self.b, "casa legacy", 0))
        self.assertIn("letras", self.hs.found(self.b, "ab", 0))
        self.assertIn("fundador", self.hs.invite(self.b, self.c))
        self.assertIsNone(self.hs.invite(self.a, self.b))
        self.assertIsNone(self.hs.answer(self.b, hid, True))
        self.assertEqual((self.hs.of(self.b), self.hs.is_open(hid)), ((hid, 2), True))
        self.assertIn("ya vive", self.hs.invite(self.a, self.b))
        self.assertIn("ya no existe", self.hs.answer(self.c, hid, True))

    def test_eight_at_most(self):
        hid = self.team()
        for n in range(3, 9):
            self.assertIsNone(self.hs.invite(self.a, self.acc["P%d" % n]))
            self.assertIsNone(self.hs.answer(self.acc["P%d" % n], hid, True))
        self.assertEqual(sorted(s for _, s in self.hs.members(hid)), list(range(1, 9)))
        self.assertIn("8 integrantes", self.hs.invite(self.a, self.acc["P9"]))

    def test_decorate_and_coins(self):
        hid = self.team()
        self.assertIsNone(self.hs.place(self.a, hid, 0, 1, 5, 6, 0))       # a free piece: no purchase
        self.assertIn("compralo", self.hs.place(self.a, hid, 0, 34, 8, 8, 0))
        self.assertIsNone(self.hs.buy(self.a, 34))                         # a piano: 900
        self.assertEqual(self.shop.balance(self.a), 100)
        self.assertEqual(self.hs.inventory(self.a), {34: 1})
        self.assertIsNone(self.hs.place(self.a, hid, 1, 34, 4, 5, 1))
        self.assertEqual(self.hs.inventory(self.a), {})
        self.assertIn("otro integrante", self.hs.place(self.b, hid, 1, 1, 3, 3, 0))     # another member's room
        self.assertIn("viven", self.hs.place(self.c, hid, 0, 1, 3, 3, 0))               # not of the house
        self.assertIn("No te alcanza", self.hs.buy(self.a, 35))            # a grand piano: 1500
        self.assertIsNone(self.hs.buy(self.a, 44))                         # a ball: 100
        self.assertIn("No te alcanza", self.hs.buy(self.a, 44))
        self.assertEqual(self.shop.balance(self.a), 0)
        self.assertIsNone(self.hs.place(self.a, hid, 0, 44, 12, 9, 0))
        item = self.hs.placed(hid, 1)[0]
        self.assertEqual(item[1:], (34, 4, 5, 1, 1))
        self.assertIn("otro integrante", self.hs.pick(self.b, item[0]))
        self.assertIsNone(self.hs.pick(self.a, item[0]))
        self.assertEqual(self.hs.inventory(self.a), {34: 1})
        free = self.hs.placed(hid, 0)[0]
        self.assertIsNone(self.hs.pick(self.a, free[0]))                   # a free piece picked up: just gone
        self.assertEqual([r[1] for r in self.hs.placed(hid, 0)], [44])
        self.assertIn("gratis", self.hs.buy(self.a, 1))

    def test_leaving(self):
        hid = self.team()
        self.assertIsNone(self.hs.buy(self.b, 28))
        self.assertIsNone(self.hs.place(self.b, hid, 0, 28, 9, 9, 0))
        self.assertIsNone(self.hs.place(self.b, hid, 2, 1, 3, 4, 0))
        self.assertIsNone(self.hs.leave(self.b))
        self.assertIsNone(self.hs.of(self.b))
        self.assertEqual(self.hs.inventory(self.b), {28: 1})               # what it bought goes with it
        self.assertEqual(self.hs.placed(hid, 0), [])
        self.assertFalse(self.hs.is_open(hid))
        self.assertIsNone(self.hs.leave(self.a))                           # the last one: no house
        self.assertIsNone(self.hs.house(hid))

    def test_founder_leaves_and_kick(self):
        hid = self.team()
        self.assertIsNone(self.hs.invite(self.a, self.c))
        self.assertIsNone(self.hs.answer(self.c, hid, True))
        self.assertIn("fundador", self.hs.kick(self.b, 3))
        self.assertIsNone(self.hs.kick(self.a, 3))
        self.assertIsNone(self.hs.of(self.c))
        self.assertIsNone(self.hs.leave(self.a))
        self.assertEqual(self.hs.house(hid)[3], self.b)

    def test_state_lines(self):
        hid = self.team()
        self.hs.place(self.a, hid, 0, 2, 7, 8, 0)
        lines = self.hs.state_lines(self.b, hid, 0, {hid: 2}, {self.a}, (3, "hola"))
        self.assertEqual(lines[0], "me %d 2 0 1000 0" % hid)
        self.assertIn("hl %d 2 2 2 Casa Legacy" % hid, lines)
        self.assertIn("vw %d 0 1 1 2 Casa Legacy" % hid, lines)
        self.assertIn("hm 1 1 1 P1", lines)
        self.assertIn("hm 2 0 0 P2", lines)
        self.assertTrue(any(l.startswith("fp ") and l.endswith(" 2 7 8 0 1") for l in lines))
        self.assertEqual(lines[-1], "ms 3 hola")
        self.assertEqual(self.hs.state_lines(None, 0, 0, {}, set())[0], "me 0 0 0 0 0")


if __name__ == "__main__":
    unittest.main()
