#!/usr/bin/env python3
"""Voice chat through ssbu_lobby.py (3.13) and ssbu_voice.py, both run for real: games on a room's map hear the near
ones, a fight's watchers hear each other, a fighter hears nobody and is heard by nobody, a microphone off sends nothing.
    python tools/net/test_voice_lobby.py        (standard library only)"""
import os
import struct
import subprocess
import sys
import threading
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ssbu_lobby as L  # noqa: E402
import ssbu_voice as V  # noqa: E402
import test_moneymatch as M  # noqa: E402
import test_tournament_lobby as T  # noqa: E402


def walk(f, x, y, look=0):
    f.tx(L.HALL_POS, struct.pack(">QHHBBI", f.cookie, x, y, look, 0, 0))


class VoiceLobbyTest(M.MoneymatchTest):
    for _n in [k for k in dir(M.MoneymatchTest) if k.startswith("test_")]:
        locals()[_n] = None

    def setUp(self):
        self.vport = T.free_port()
        self.vproc = subprocess.Popen([sys.executable, "-I", os.path.join(HERE, "ssbu_voice.py"), "--bind", "127.0.0.1", "--port", str(self.vport)],
                                      stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        self.vlines = []
        threading.Thread(target=lambda: self.vlines.extend(iter(self.vproc.stdout.readline, "")), daemon=True).start()
        real = subprocess.Popen

        def popen(args, **kw):                          # (the lobby of the tests, with the voice process's port)
            return real(list(args) + ["--voice-port", str(self.vport)], **kw)
        subprocess.Popen = popen
        try:
            super().setUp()
        finally:
            subprocess.Popen = real

    def tearDown(self):
        super().tearDown()
        self.vproc.terminate()
        self.vproc.wait(5)
        self.vproc.stdout.close()

    def voice(self, f, flags=3):
        f.tx(L.VOICE, struct.pack(">QB", f.cookie, flags))
        return struct.unpack(">HHHB", f.rx(L.VOICE_INFO)[:7])

    def up(self, f, seq, frame=b""):
        f.s.sendto(V.HDR + bytes((V.T_UP,)) + struct.pack(">QHB", f.cookie, seq, 0) + frame, ("127.0.0.1", self.vport))

    def down(self, f, secs=0.4):
        """the frames that game hears in secs: [(speaker's ip, seq, frame)] (the answers to its "I am here" left out)"""
        out, end = [], time.time() + secs
        while time.time() < end:
            try:
                b = f.rx(V.T_DOWN, 0.1)
            except AssertionError:
                continue
            ip, seq, _ = struct.unpack_from(">IHB", b)
            if ip:
                out.append((ip, seq, b[7:]))
        return out

    def settle(self, fs):
        time.sleep(0.5)                                 # (the lobby's next table)
        for f in fs:
            self.up(f, 0)
            self.down(f, 0.15)

    def test_voice(self):
        a, b, c = self.ready_player("Rober"), self.ready_player("napky"), self.ready_player("Fredy")
        walk(a, 100, 100), walk(b, 180, 100), walk(c, 1000, 100)
        port, radius, full, flags = self.voice(a)
        self.assertEqual((port, radius, full, flags & 1), (self.vport, L.VOICE_RADIUS, L.VOICE_FULL, 0), "".join(self.lines[-8:]))
        self.voice(b), self.voice(c)
        self.settle((a, b, c))
        self.assertEqual(self.voice(a)[3] & 2, 2, "the voice process answers the lobby")
        self.up(a, 1, b"hola")
        self.assertEqual(self.down(b), [(a.ip, 1, b"hola")], "".join(self.lines[-8:] + self.vlines[-8:]))
        self.assertEqual(self.down(c, 0.2), [], "too far on the map")
        self.assertEqual(self.down(a, 0.2), [], "nobody hears itself")
        walk(c, 100, 100, 0x08)                         # (the same place of another room)
        self.settle((c,))
        self.up(a, 2, b"x")
        self.assertEqual(self.down(c, 0.3), [])
        self.down(b, 0.1)
        # a microphone off: its frames go nowhere
        self.voice(a, 2)
        self.settle((a,))
        self.up(a, 3, b"x")
        self.assertEqual(self.down(b, 0.3), [])
        self.voice(a, 3)
        # a fight's watchers hear each other, not the map
        for f in (b, c):
            f.tx(L.RB_GROUP, struct.pack(">QQ", f.cookie, 777))
        self.settle((a, b, c))
        self.up(b, 4, b"viendo")
        self.assertEqual(self.down(c), [(b.ip, 4, b"viendo")])
        self.assertEqual(self.down(a, 0.2), [])
        self.up(a, 5, b"x")
        self.assertEqual(self.down(b, 0.3), [], "a watcher does not hear the map")
        # a fighter: nothing in, nothing out
        c.tx(L.RB, struct.pack(">QI", c.cookie, b.ip) + b"12345")
        self.settle((c,))
        self.up(b, 6, b"x")
        self.assertEqual(self.down(c, 0.3), [], "whoever fights hears nobody")
        self.up(c, 7, b"x")
        self.assertEqual(self.down(b, 0.3), [], "whoever fights is heard by nobody")
        self.assertTrue(any("voice: Rober's game has voice" in x for x in self.lines))
        # a frame too long, a cookie that is not a game's
        self.up(b, 8, b"z" * (V.MAX_FRAME + 1))
        c.s.sendto(V.HDR + bytes((V.T_UP,)) + struct.pack(">QHB", 12345, 9, 0) + b"x", ("127.0.0.1", self.vport))
        self.assertEqual(self.down(c, 0.3), [])


if __name__ == "__main__":
    unittest.main()
