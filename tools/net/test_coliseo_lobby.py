#!/usr/bin/env python3
"""The Coliseo through ssbu_lobby.py over UDP (3.10): COLI / COLI_STATE: the offer, the acceptance, START by both, the
countdown announced to every game on the lobby, the public's coins, the set (first to 3) played, the stakes and the pool
paid; a fighter who cancels in the countdown (everything back); a fighter gone longer than its time loses the set.
    python tools/net/test_coliseo_lobby.py        (standard library only)"""
import json
import os
import struct
import sys
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
os.environ["SSBU_COLI_COUNTDOWN"] = "5"
os.environ["SSBU_COLI_GONE_FOR"] = "2"
os.environ["SSBU_SET_LEAVE_AFTER"] = "1"
import ssbu_lobby as L  # noqa: E402
import test_moneymatch as M  # noqa: E402


def coli(f, op=7, ft=0, arg=0, coins=0, secs=0.6):
    """send a COLI op; -> the newest COLI_STATE as {tag: [fields]}"""
    f.tx(L.COLI, struct.pack(">QBBIH", f.cookie, op, ft, arg, coins))
    return state(f, secs)


def state(f, secs=0.6):
    end, last = time.time() + secs, None
    while time.time() < end:
        try:
            last = f.rx(L.COLI_STATE, 0.1)
        except AssertionError:
            pass
    assert last is not None, "no COLI_STATE"
    out = {}
    for line in last.decode("utf-8").splitlines():
        tag, _, rest = line.partition(" ")
        out[tag] = rest.split(" ") if tag not in ("ms", "rs") else rest.split(" ", 1 if tag == "ms" else 5)
    return out


class ColiseoLobbyTest(M.MoneymatchTest):
    for _n in [k for k in dir(M.MoneymatchTest) if k.startswith("test_")]:
        locals()[_n] = None

    def countdown(self, ft=3, coins=1000):
        a, b = self.ready_player("Rober", 2000), self.ready_player("napky", 2000)
        v = coli(a, 1, ft, b.ip, coins)
        self.assertEqual(v["st"][0], "1", "".join(self.lines[-10:]))
        vb = coli(b)
        self.assertIn("te reta en el Palenque", vb["ms"][1])
        self.assertEqual((vb["st"][0], vb["me"][0]), ("1", "2"))
        self.assertEqual(coli(b, 2)["st"][0], "2")
        self.assertEqual(self.balance("Rober"), 2000)
        v = coli(a, 5)
        self.assertEqual((v["st"][0], v["me"][4:6]), ("2", ["1", "0"]))
        v = coli(b, 5)
        self.assertEqual((v["st"][0], v["st"][2], v["st"][3], v["st"][6]), ("3", str(ft), str(coins), "1"), "".join(self.lines[-10:]))
        self.assertEqual((self.balance("Rober"), self.balance("napky")), (2000 - coins, 2000 - coins))
        return a, b

    def test_bar_drink(self):
        """(2026-12-21) the Palenque's bar over UDP: op 8 buys a drink; its buyer and the others see it"""
        a, b = self.ready_player("Rober", 2000), self.ready_player("napky", 2000)
        v = coli(a, 8, 0, 2)
        self.assertIn("Salud", v["ms"][1], "".join(self.lines[-10:]))
        self.assertEqual(v["dm"][0], "2")
        self.assertEqual(v["dp"], ["10", "20", "30", "50"])
        self.assertEqual(self.balance("Rober"), 2000 - 20)
        self.assertIn("%08x:2" % a.ip, coli(b)["dr"])
        self.assertIn("no esta", coli(a, 8, 0, 9)["ms"][1])
        self.assertEqual(self.balance("Rober"), 2000 - 20)

    def test_fight_paid(self):
        c, d = self.ready_player("Caro", 500), self.ready_player("Dani", 500)
        e = self.fake("Eli")                                        # on the lobby, in no room: told too
        a, b = self.countdown()
        v = state(e, 0.3)
        self.assertEqual((v["st"][0], v["a"][2], v["b"][2]), ("3", "Rober", "napky"))
        self.assertIn("ocupado", coli(c, 1, 3, d.ip, 100)["ms"][1])
        self.assertIn("peleadores", coli(a, 6, 0, 1, 100)["ms"][1])
        v = coli(c, 6, 0, 1, 100)
        self.assertEqual((v["me"][1], v["me"][2]), ("1", "100"), v)
        v = coli(d, 6, 0, 2, 200)
        self.assertEqual(v["pl"][:4], ["100", "200", "1", "1"])
        self.assertIn("un lado", coli(d, 6, 0, 1, 50)["ms"][1])
        self.assertEqual(json.loads(self.get("/online.json"))["coliseo"]["state"], "countdown")
        time.sleep(5.2)
        v = state(e, 0.5)
        self.assertEqual(v["st"][0], "4", "".join(self.lines[-20:]))
        tid = int(v["st"][5])
        self.assertGreater(tid, 0)
        _, va = a.view(0)
        self.assertEqual(va["round"], ["W", "1", "5"])
        _, vw = c.view(tid, L.T_WATCH, struct.pack(">HB", 0, 1))    # the public watches the set
        self.assertIn("wt", vw, vw)
        self.play_set([a, b], "Rober")
        v = state(c, 0.8)
        self.assertEqual(v["st"][0], "0")
        self.assertEqual(v["rs"][1:5], ["1", "200", "3", "0"], v)
        self.assertEqual((self.balance("Rober"), self.balance("napky")), (3000, 1000), "".join(self.lines[-20:]))
        self.assertEqual((self.balance("Caro"), self.balance("Dani")), (700, 300))
        self.assertIn("del pozo", v["ms"][1])
        self.assertIsNone(json.loads(self.get("/online.json"))["coliseo"])

    def test_cancel_in_the_countdown(self):
        c = self.ready_player("Caro", 500)
        a, b = self.countdown()
        coli(c, 6, 0, 2, 300)
        self.assertEqual(self.balance("Caro"), 200)
        v = coli(b, 4)
        self.assertEqual(v["st"][0], "0")
        self.assertEqual((self.balance("Rober"), self.balance("napky"), self.balance("Caro")), (2000, 2000, 500))
        self.assertIn("se devolvieron", state(a, 0.3)["ms"][1])

    def test_a_fighter_gone_loses_the_set(self):
        c, d = self.ready_player("Caro", 500), self.ready_player("Dani", 500)
        a, b = self.countdown()
        coli(c, 6, 0, 1, 100)
        coli(d, 6, 0, 2, 100)
        time.sleep(5.2)
        self.assertEqual(state(a, 0.5)["st"][0], "4", "".join(self.lines[-20:]))
        b.tx(L.LEAVE, struct.pack(">Q", b.cookie))                  # napky's game closes and does not come back
        time.sleep(4.0)
        v, end = {}, time.time() + 8
        while "rs" not in v and time.time() < end:                  # (the guard's sweep settles it within a few seconds)
            a.view(0)
            v = coli(c, 7, secs=0.5)
        self.assertEqual((self.balance("Rober"), self.balance("napky")), (3000, 1000), "".join(self.lines[-20:]))
        self.assertEqual((self.balance("Caro"), self.balance("Dani")), (600, 400))
        self.assertEqual(v["rs"][1], "1")


if __name__ == "__main__":
    unittest.main()
