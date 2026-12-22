#!/usr/bin/env python3
"""Smash Town's things through ssbu_lobby.py over UDP (3.21): TOWN / TOWN_STATE / BALL: the fountain's coin (once a day),
the state's lines, a pet bought and seen by the others, the ball kicked by a player in the town (and by nobody outside
it), and SE BUSCA's king: a refused fight at the Palenque raises what is on its head, the set won there pays it once.
    python tools/net/test_town_lobby.py        (standard library only)"""
import os
import struct
import sys
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
os.environ["SSBU_COLI_COUNTDOWN"] = "3"
os.environ["SSBU_COLI_GONE_FOR"] = "2"
os.environ["SSBU_SET_LEAVE_AFTER"] = "1"
import shop as S  # noqa: E402
import ssbu_lobby as L  # noqa: E402
import test_coliseo_lobby as CL  # noqa: E402
import test_moneymatch as M  # noqa: E402
import town as T  # noqa: E402

SEQ = [100]


def town(f, op=L.TW_LOOK, arg=0, arg2=0, secs=0.6):
    """send a TOWN op; -> the newest whole TOWN_STATE as {tag: [the lines' rests]}"""
    SEQ[0] += 1
    f.tx(L.TOWN, struct.pack(">QHBII", f.cookie, SEQ[0], op, arg, arg2))
    end, parts, total = time.time() + secs, {}, 1
    while time.time() < end:
        try:
            b = f.rx(L.TOWN_STATE, 0.1)
        except AssertionError:
            continue
        _seq, part, total = struct.unpack_from(">HBB", b, 0)
        if part == 0:
            parts = {}
        parts[part] = b[4:]
    assert len(parts) == total and parts, "no whole TOWN_STATE"
    out = {}
    for line in b"".join(parts[k] for k in sorted(parts)).decode("utf-8").splitlines():
        tag, _, rest = line.partition(" ")
        out.setdefault(tag, []).append(rest)
    return out


def walk(f, x, y, room=2):
    f.tx(L.HALL_POS, struct.pack(">QHHBBI", f.cookie, x, y, (8 if room & 1 else 0) | (0x40 if room & 2 else 0), 3, 0))


def ball(f, secs=0.5, first=False):
    end, last = time.time() + secs, None
    while time.time() < end and not (first and last is not None):
        try:
            last = f.rx(L.BALL, 0.1)
        except AssertionError:
            pass
    if last is None:
        return None
    return struct.unpack_from(">hhhhHHHHB", last, 0) + (last[17:49].rstrip(b"\0").decode("utf-8"),)


class TownLobbyTest(M.MoneymatchTest):
    for _n in [k for k in dir(M.MoneymatchTest) if k.startswith("test_")]:
        locals()[_n] = None

    def test_fountain_pet_and_lines(self):
        a, b = self.ready_player("Rober", 3000), self.ready_player("napky", 100)
        v = town(a)
        for tag in ("fn", "mi", "m", "mb", "pt", "pm"):
            self.assertIn(tag, v, "".join(self.lines[-10:]))
        self.assertEqual(v["fn"][0].split(" ")[1:4], ["0", "0", "0"])
        self.assertEqual(len(v["m"]), 3)
        self.assertEqual(len(v["pt"]), len(T.PETS))
        v = town(a, L.TW_TOSS)
        self.assertIn("La fuente te dio", v["ms"][0], "".join(self.lines[-10:]))
        fn = v["fn"][0].split(" ")
        self.assertEqual(fn[1:3], ["1", "1"])
        self.assertEqual(self.balance("Rober"), 3000 + int(fn[3]))
        v = town(a, L.TW_TOSS)
        self.assertIn("Ya tiraste", v["ms"][0])
        self.assertEqual(self.balance("Rober"), 3000 + int(fn[3]))
        # a pet: bought, seen by the other; too dear for the other
        walk(a, 300, 300), walk(b, 310, 300)
        v = town(a, L.TW_PET, 1)
        self.assertIn("Es tuya", v["ms"][0])
        self.assertEqual(v["pm"], ["1"])
        self.assertEqual(self.balance("Rober"), 3000 + int(fn[3]) - T.PETS[0][2])
        self.assertIn("%08x:1" % a.ip, town(b)["pr"][0])
        self.assertIn("No te alcanza", town(b, L.TW_PET, 2)["ms"][0])
        self.assertIn("No tienes", town(b, L.TW_PET_SET, 1)["ms"][0])
        self.assertNotIn("pr", town(a, L.TW_PET_SET, 0))
        self.assertIn("no esta en la tienda", town(a, L.TW_WEAR, 2, 5)["ms"][0])

    def test_ball(self):
        a, b = self.ready_player("Rober"), self.ready_player("napky")
        cx, cy = int((T.COURT[0] + T.COURT[2]) / 2), int((T.COURT[1] + T.COURT[3]) / 2)
        walk(a, cx - 12, cy)                                  # in the town, beside the ball
        walk(b, 100, 100, room=0)                             # in the Ranked Room: no ball for it
        st = ball(a, 1.6)
        self.assertIsNotNone(st, "".join(self.lines[-10:]))
        self.assertEqual(st[:4], (cx, cy, 0, 0))
        self.assertIsNone(ball(b, 0.3))
        b.tx(L.TOWN, struct.pack(">QHBII", b.cookie, 1, L.TW_KICK, struct.unpack(">I", struct.pack(">hh", 100, 0))[0], 0))
        walk(a, cx - 12, cy)
        self.assertEqual(ball(a, 0.4)[2:4], (0, 0))           # (kicked from another room: nothing)
        a.tx(L.TOWN, struct.pack(">QHBII", a.cookie, 2, L.TW_KICK, struct.unpack(">I", struct.pack(">hh", 100, 0))[0], 0))
        st = ball(a, 0.5, first=True)
        self.assertEqual((st[2], st[3], st[9]), (int(T.BALL_KICK), 0, "Rober"), st)
        end, goal = time.time() + 6, None
        while time.time() < end and goal is None:             # straight into the right goal: the left side's point
            walk(a, cx - 12, cy)
            st = ball(a, 0.3)
            if st is not None and st[8]:
                goal = st
        self.assertIsNotNone(goal, "".join(self.lines[-10:]))
        self.assertEqual(goal[5:7], (1, 0))

    def king(self, name):
        self.db_do("INSERT OR REPLACE INTO town_kings (kind, key, target, made) VALUES ('top', ?, ?, ?)", (S.week_key(time.time()), self.acc(name), time.time()))

    def test_king_refuses_then_loses(self):
        a, b, c = self.ready_player("Rober", 2000), self.ready_player("napky", 2000), self.ready_player("Caro", 500)
        self.king("napky")
        wt = town(a)["wt"][0]
        self.assertTrue(wt.startswith("1 %08x %d 0 0 " % (b.ip, T.KING_COINS)) and wt.endswith("|napky|"), wt)
        # Caro's fight refused: more on napky's head (once for her)
        for _ in range(2):
            self.assertEqual(CL.coli(c, 1, 3, b.ip, 100)["st"][0], "1", "".join(self.lines[-10:]))
            CL.coli(b, 3)
        self.assertEqual(town(a)["wt"][0].split(" ")[2], str(T.KING_COINS + T.KING_STEP))
        # Rober's fight: accepted, played, won: the stake and the head
        self.assertEqual(CL.coli(a, 1, 3, b.ip, 500)["st"][0], "1")
        self.assertEqual(CL.coli(b, 2)["st"][0], "2")
        CL.coli(a, 5)
        self.assertEqual(CL.coli(b, 5)["st"][0], "3", "".join(self.lines[-10:]))
        end, st = time.time() + 9, "3"
        while st != "4" and time.time() < end:
            st = CL.coli(a, 7, secs=0.5)["st"][0]
        self.assertEqual(st, "4", "".join(self.lines[-20:]))
        a.view(0)
        self.play_set([a, b], "Rober")
        v = CL.state(a, 0.8)
        self.assertIn("recompensa de SE BUSCA", v["ms"][1], v)
        self.assertEqual((self.balance("Rober"), self.balance("napky")), (2000 + 500 + T.KING_COINS + T.KING_STEP, 1500), "".join(self.lines[-20:]))
        wt = town(a)["wt"][0]                                 # (Caro's game was silent through the set: gone by now)
        self.assertTrue(wt.split(" ")[4] == "1" and wt.endswith("|napky|Rober"), wt)


if __name__ == "__main__":
    unittest.main()
