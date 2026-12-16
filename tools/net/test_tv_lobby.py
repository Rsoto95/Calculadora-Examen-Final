#!/usr/bin/env python3
"""The YouTube TV through ssbu_lobby.py over UDP (3.12): TV / TV_STATE: two players sit, one queues a video, both see it,
only its owner pauses it, the other's vote counts, a player who leaves the room is off the seats; and JUKE op 6: a player
who hears the Rocola in fights.
    python tools/net/test_tv_lobby.py        (standard library only)"""
import os
import struct
import sys
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ssbu_lobby as L  # noqa: E402
import test_moneymatch as M  # noqa: E402

A, B = "aaaaaaaaaaa", "bbbbbbbbbbb"


def tv(f, op=4, arg=0, vid="", secs=0, title="", wait=0.5):
    """send a TV op; -> the newest TV_STATE as {tag: text} ("q": a list)"""
    f.tx(L.TV, struct.pack(">QBi", f.cookie, op, arg) + vid.encode().ljust(12, b"\0") + struct.pack(">I", secs) + title.encode("utf-8").ljust(60, b"\0")[:60])
    return state(f, wait)


def state(f, secs=0.5):
    end, last = time.time() + secs, None
    while time.time() < end:
        try:
            got = f.rx(L.TV_STATE, 0.1)
            if not got.startswith(b"sr "):
                last = got
        except AssertionError:
            pass
    out = {"q": []}
    for line in (last or b"").decode("utf-8").splitlines():
        tag, _, rest = line.partition(" ")
        if tag == "q":
            out["q"].append(rest)
        else:
            out[tag] = rest
    return out


def walk(f):
    f.tx(L.HALL_POS, struct.pack(">QHHBBI", f.cookie, 100, 100, 0, 0, 0))


class TvLobbyTest(M.MoneymatchTest):
    for _n in [k for k in dir(M.MoneymatchTest) if k.startswith("test_")]:
        locals()[_n] = None

    def test_tv(self):
        a, b = self.ready_player("Rober"), self.ready_player("napky")
        walk(a), walk(b)
        time.sleep(0.3)
        self.assertEqual(tv(a, 5, 1), {"q": []}, "no TV yet: a pause does nothing")
        v = tv(a, 7)
        st = v["st"].split()
        self.assertEqual((st[0], st[4], st[7]), ("0", "1", "8"), "".join(self.lines[-10:]))
        self.assertRegex(st[10], "^[0-9a-f]{12}$")
        self.assertRegex(st[11], "^[0-9a-f]{10}$")
        tv(b, 7)
        v = tv(a, 1, 0, A, 120, "Un video")
        self.assertEqual(v["now"], A + "\tRober\tUn video", "".join(self.lines[-10:]))
        self.assertEqual(v["st"].split()[7], "12")              # (its video, seated)
        vb = tv(b)
        self.assertEqual((vb["now"], vb["st"].split()[4], vb["st"].split()[7]), (v["now"], "2", "8"))
        self.assertNotEqual(vb["st"].split()[11], v["st"].split()[11])
        self.assertEqual(vb["w"].split(), sorted("%x" % x for x in (a.ip, b.ip)) if a.ip < b.ip else ["%x" % b.ip, "%x" % a.ip])
        time.sleep(2.1)
        vb = tv(b, 1, 0, B, 60, "El otro")
        self.assertEqual(vb["q"], [B + "\t60\tnapky\tEl otro"])
        self.assertEqual(vb["st"].split()[8:10], ["1", "1"])
        vb = tv(b, 5, 1)                                        # (not its video)
        self.assertEqual(vb["st"].split()[1], "0")
        self.assertIn("Only Rober", vb["ms"])
        v = tv(a, 5, 1)
        self.assertEqual(v["st"].split()[1], "1")
        e1 = int(tv(b, wait=1.2)["st"].split()[2])
        self.assertEqual(int(tv(b, wait=0.3)["st"].split()[2]), e1, "paused for everyone: the clock stands")
        tv(a, 5, 0)
        v = tv(a, 6, 30)
        self.assertGreaterEqual(int(v["st"].split()[2]), 30000)
        tv(a, 10, 35)                                           # (its own volume: only its page is told, tools/net/test_tv.py)
        self.assertEqual(tv(a)["now"], A + "\tRober\tUn video")
        vb = tv(b, 3)                                           # (2 seated: 1 vote is enough)
        self.assertEqual(vb["now"], B + "\tnapky\tEl otro", "".join(self.lines[-10:]))
        M.hall(b, L.H_LEAVE) if hasattr(L, "H_LEAVE") else None
        self.assertTrue(any("tv: Rober asks for" in x for x in self.lines))

    def test_juke_in_fights(self):
        a = self.ready_player("Rober")
        walk(a)
        time.sleep(0.3)
        a.tx(L.JUKE, struct.pack(">QBBQ", a.cookie, 6, 0, 0) + b"\0" * 60)
        time.sleep(0.4)
        self.assertTrue(any("hears it in fights: on" in x for x in self.lines), "".join(self.lines[-6:]))
        a.tx(L.JUKE, struct.pack(">QBBQ", a.cookie, 7, 0, 0) + b"\0" * 60)
        time.sleep(0.4)
        self.assertTrue(any("hears it in fights: off" in x for x in self.lines))


if __name__ == "__main__":
    unittest.main()
