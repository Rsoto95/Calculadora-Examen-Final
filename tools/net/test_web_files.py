"""(2026-12-23) The lobby's web files (skins, songs, media) go out in pieces: whole and right, with little memory while many
slow clients take a big one at once (a few 40-60 MB skins at once had killed the lobby three nights in a row).
    python tools/net/test_web_files.py"""
import hashlib
import os
import socket
import sys
import tempfile
import threading
import time
import tracemalloc
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ssbu_lobby as sl  # noqa: E402

MB = 1 << 20


class Files(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        d = self.tmp.name
        for sub in ("items", "thumbs", "media", "juke"):
            os.mkdir(os.path.join(d, sub))
        self.big = os.urandom(MB) * 40 + b"the end"
        self.put("items/7.skn", self.big)
        self.put("items/8.skn", b"")
        self.put("thumbs/7.png", b"\x89PNG small")
        self.put("media/logo.png", b"L" * 70000)
        self.put("media/large.png", b"L" * (sl.MEDIA_MOST + 1))
        lobby = sl.Lobby.__new__(sl.Lobby)
        lobby.ladder = lobby.tourneys = lobby.partner = lobby.replays = None
        lobby.shop, lobby.shop_dir, lobby.media_dir = object(), d, os.path.join(d, "media")
        lobby.shop_used, lobby.by_at = [], {}
        lobby.juke_lib = sl.juke_mod.Library(os.path.join(d, "juke"))
        lobby.juke_lib.songs[1] = ("a", "b")
        self.put("juke/1.mp3", b"M" * 200000)
        self.lobby = lobby
        self.srv = sl.start_status_server(lobby, "127.0.0.1", 0, time.monotonic())
        self.port = self.srv.server_address[1]

    def tearDown(self):
        self.srv.shutdown()
        self.srv.server_close()
        self.tmp.cleanup()

    def put(self, name, data):
        with open(os.path.join(self.tmp.name, name), "wb") as f:
            f.write(data)

    def ask(self, path, how="GET"):
        c = socket.create_connection(("127.0.0.1", self.port), timeout=20)
        c.sendall(("%s %s HTTP/1.0\r\n\r\n" % (how, path)).encode())
        return c

    def get(self, path, how="GET"):
        with self.ask(path, how) as c:
            raw = b"".join(iter(lambda: c.recv(MB), b""))
        head, body = raw.split(b"\r\n\r\n", 1)
        return int(head.split()[1]), head, body

    def test_whole(self):
        code, head, body = self.get("/shop/item/7.skn")
        self.assertEqual((code, hashlib.sha256(body).digest()), (200, hashlib.sha256(self.big).digest()))
        self.assertIn(b"Content-Length: %d" % len(self.big), head)
        self.assertEqual(self.lobby.shop_used, [7])
        self.assertEqual(self.get("/shop/item/8.skn")[::2], (200, b""))
        self.assertEqual(self.get("/shop/thumb/7.png")[2], b"\x89PNG small")
        self.assertEqual(self.get("/media/logo.png")[2], b"L" * 70000)
        self.assertEqual(self.get("/juke/1.mp3")[2], b"M" * 200000)
        self.assertEqual(self.get("/juke/2.mp3")[0], 404)
        self.assertEqual(self.get("/media/large.png")[0], 404)
        self.assertEqual(self.get("/shop/item/9.skn")[0], 404)
        self.assertEqual(self.get("/shop/item/7.skn", "HEAD")[::2], (200, b""))

    def test_memory_many_slow(self):
        tracemalloc.start()
        try:
            cs = [self.ask("/shop/item/7.skn") for _ in range(12)]
            for c in cs:
                c.recv(1000)
            time.sleep(0.5)
            peak = tracemalloc.get_traced_memory()[1]
            for c in cs[6:]:                            # half of them go away in the middle
                c.close()
            got = []

            def rest(c):
                n = 0
                while True:
                    b = c.recv(MB)
                    if not b:
                        break
                    n += len(b)
                got.append(n)
            ts = [threading.Thread(target=rest, args=(c,)) for c in cs[:6]]
            [t.start() for t in ts]
            [t.join(30) for t in ts]
            [c.close() for c in cs[:6]]
        finally:
            tracemalloc.stop()
        self.assertEqual(len(got), 6)
        self.assertTrue(all(n > len(self.big) - 1000 for n in got), got)
        print("12 downloads of 40 MB at once: %.1f MB of memory at most" % (peak / MB))
        self.assertLess(peak, 8 * MB)

    def test_slower_than_ten_seconds(self):
        c = self.ask("/shop/item/7.skn")               # (before: the whole file had to go in 10 s)
        c.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 65536)
        n, t0 = 0, time.monotonic()
        while True:
            b = c.recv(MB)
            if not b:
                break
            n += len(b)
            if time.monotonic() - t0 < 13:
                time.sleep(0.3)
        c.close()
        self.assertGreater(time.monotonic() - t0, 12)
        self.assertGreater(n, len(self.big))


if __name__ == "__main__":
    unittest.main()
