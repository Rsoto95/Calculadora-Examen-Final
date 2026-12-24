#!/usr/bin/env python3
"""The team houses over UDP (ssbu_lobby.py + houses.py): found, invite, accept, furniture bought and placed, HOUSE_STATE's
lines; where a walker is (HALL_POS's last two bytes, HALL_WALK's "HS" block), and what a game that does not know the
houses is shown (the walker at the houses' door in the town, no "HS").
    python tools/net/test_houses_lobby.py        (standard library only; starts its own lobby)"""
import os
import struct
import sys
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ssbu_lobby as L  # noqa: E402
import test_moneymatch as M  # noqa: E402


def house(f, op=1, a=0, b=0, c=0, text="", secs=0.8):
    """a HOUSE operation; -> the newest HOUSE_STATE's lines as {key: [fields of each line]}"""
    tb = text.encode("utf-8")
    f.tx(L.HOUSE, struct.pack(">QBIIIB", f.cookie, op, a, b, c, len(tb)) + tb)
    return state(f, secs)


def state(f, secs=0.8):
    end, parts, ver = time.time() + secs, {}, None
    while time.time() < end:
        try:
            p = f.rx(L.HOUSE_STATE, 0.1)
        except AssertionError:
            continue
        i, n, v = struct.unpack_from(">BBI", p, 0)
        if v != ver:
            parts, ver = {}, v
        parts[i] = p[6:]
    out = {}
    for ln in b"".join(parts[k] for k in sorted(parts)).decode("utf-8").split("\n"):
        if ln:
            k, _, rest = ln.partition(" ")
            out.setdefault(k, []).append(rest)
    return out


def pos(f, x, y, look, where=None):
    f.tx(L.HALL_POS, struct.pack(">QHHBBI", f.cookie, x, y, look, 4, 0) + (struct.pack(">H", where) if where is not None else b""))


def walks(f, secs=0.6):
    """-> {address: (x, y, look, house * 16 + room or None when the packet has no "HS")}"""
    out, end = {}, time.time() + secs
    while time.time() < end:
        try:
            b = f.rx(L.HALL_WALK, max(0.05, end - time.time()))
        except AssertionError:
            break
        n = b[0]
        hs = b[1 + 14 * n:]
        for i in range(n):
            ip, px, py, look, av, code = struct.unpack_from(">IHHBBI", b, 1 + 14 * i)
            out[ip] = (px, py, look, struct.unpack_from(">H", hs, 2 + 2 * i)[0] if hs[:2] == b"HS" else None)
    return out


class HousesLobbyTest(M.MoneymatchTest):
    for _n in [k for k in dir(M.MoneymatchTest) if k.startswith("test_")]:
        locals()[_n] = None

    def test_team_house(self):
        a, b, old = self.ready_player("Rober", 1000), self.ready_player("napky", 1000), self.ready_player("Viejo", 0)
        v = house(a, 2, 3, 6, text="Casa Inicial")            # (3.22: founded on lot 6)
        self.assertIn("Casa fundada", v["ms"][0], "".join(self.lines[-10:]))
        hid = int(v["me"][0].split()[0])
        self.assertEqual(v["me"][0], "%d 1 1 1000 0" % hid)
        v = house(a, 13, hid, text="Casa Legacy")
        self.assertIn("Nombre de la casa actualizado.", v["ms"][0])
        v = house(a)
        self.assertEqual(v["hl"], ["%d 3 1 0 Casa Legacy" % hid])
        self.assertEqual(v["lt"], ["%d 6 0" % hid])
        self.assertIn("ya tiene casa", house(b, 2, 1, 6, text="Otra Casa")["ms"][0])
        # its logo: sent by the founder's game, then asked for by anybody
        logo = bytes([1, 10, 20, 30]) + bytes([0, 255] * 512)
        a.tx(L.HOUSE, struct.pack(">QBIIIB", a.cookie, 11, 0, 0, 0, 0) + logo)
        v = state(a)
        self.assertIn("Logo puesto", v["ms"][0], "".join(self.lines[-10:]))
        self.assertEqual(v["lt"], ["%d 6 1" % hid])
        self.assertEqual(state(b, 0.5)["lt"], ["%d 6 1" % hid])              # (every game is told the lots changed)
        b.tx(L.HOUSE, struct.pack(">QBIIIB", b.cookie, 12, hid, 0, 0, 0))
        got = b.rx(L.HOUSE_LOGO, 1.0)
        self.assertEqual((struct.unpack_from(">II", got, 0), got[8:]), ((hid, 1), logo))
        self.assertIn("Invitacion enviada", house(a, 3, b.ip)["ms"][0])
        vb = state(b, 0.3) or house(b)
        vb = house(b)
        self.assertEqual(vb["iv"], ["%d Casa Legacy" % hid])
        vb = house(b, 4, hid)
        self.assertEqual(vb["me"][0], "%d 2 0 1000 0" % hid)
        # where each one walks: a and b in the house's common room, the old game in the town
        pos(a, 100, 100, 0x40, hid * 16)
        pos(b, 120, 100, 0x40, hid * 16)
        pos(old, 300, 300, 0x40)
        time.sleep(0.4)
        pos(a, 104, 100, 0x40 | 4, hid * 16)
        pos(b, 124, 100, 0x40 | 4, hid * 16 + 2)             # b goes into its own room (2)
        wa, wo = walks(a, 0.6), walks(old, 0.6)
        self.assertEqual(wa.get(b.ip), (124, 100, 0x44, hid * 16 + 2), wa)
        door = L.houses_mod.lot_door(6)
        self.assertEqual(wo.get(b.ip), (door[0], door[1], 0x40, None), wo)      # an older game: at that house's door
        # furniture: a free piece in the common room, a bought one in b's room; a is told of what b places in the room it looks at
        house(a, 1, hid, 0)
        v = house(a, 9, 1, 5, 6)
        self.assertEqual([x.split()[1:] for x in v["fp"]], [["1", "5", "6", "0", "1"]], "".join(self.lines[-10:]))
        self.assertEqual(v["vw"], ["%d 0 1 1 3 Casa Legacy" % hid])
        self.assertEqual(sorted(v["hm"]), ["1 1 1 Rober", "2 0 1 napky"])
        self.assertIn("Comprado", house(b, 8, 28)["ms"][0])
        self.assertEqual(self.balance("napky"), 700)
        house(b, 1, hid, 2)
        v = house(b, 9, 28, 4, 5 | 1 << 8)
        self.assertEqual([x.split()[1:] for x in v["fp"]], [["28", "4", "5", "1", "2"]])
        self.assertNotIn("fo", v)
        self.assertIn("otro integrante", house(a, 10, int(v["fp"][0].split()[0]))["ms"][0])
        self.assertIn("Saliste", house(b, 6)["ms"][0])
        self.assertEqual(house(b)["fo"], ["28:1"])

    def test_no_account(self):
        f = self.fake("SinCuenta", ladder=False) if "ladder" in self.fake.__code__.co_varnames else None
        if f is None:
            self.skipTest("every fake has an account here")
        M.hall(f, L.H_STAY)
        self.assertIn("cuenta ranked", house(f, 2, 0, text="Casa X")["ms"][0])


if __name__ == "__main__":
    unittest.main()
