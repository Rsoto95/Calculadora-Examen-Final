#!/usr/bin/env python3
"""(2026-12-16) The Ranked Room's YouTube TV (tv.py): ids and links, the results page, the queue (one video each), the
clock (pause, nobody seated, moves), votes, what the page reports, the TV_STATE text and the web paths.
    python -m unittest tools/net/test_tv.py        (standard library only)"""
import json
import os
import struct
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tv  # noqa: E402

A, B = "aaaaaaaaaaa", "bbbbbbbbbbb"


class C:
    def __init__(self, name, ip=1):
        self.name, self.ip = name, ip


def lines(body):
    return {l.split(" ", 1)[0]: l.split(" ", 1)[1] if " " in l else "" for l in body.decode().split("\n")}


class Ids(unittest.TestCase):
    def test_links(self):
        self.assertEqual(tv.video_id("dQw4w9WgXcQ"), "dQw4w9WgXcQ")
        self.assertEqual(tv.video_id("https://www.youtube.com/watch?v=dQw4w9WgXcQ&t=3s"), "dQw4w9WgXcQ")
        self.assertEqual(tv.video_id("https://youtu.be/dQw4w9WgXcQ?si=x"), "dQw4w9WgXcQ")
        self.assertEqual(tv.video_id("youtube.com/shorts/dQw4w9WgXcQ"), "dQw4w9WgXcQ")
        self.assertIsNone(tv.video_id("mario kart"))
        self.assertIsNone(tv.video_id("https://example.com/watch?v=short"))

    def test_length(self):
        self.assertEqual(tv.length_s("4:05"), 245)
        self.assertEqual(tv.length_s("1:02:03"), 3723)
        self.assertEqual(tv.length_s("EN VIVO"), 0)

    def test_results_page(self):
        doc = {"contents": {"x": [{"videoRenderer": {"videoId": A, "title": {"runs": [{"text": "Uno\tdos"}]}, "lengthText": {"simpleText": "3:20"},
                                                     "ownerText": {"runs": [{"text": "Canal"}]}}},
                                  {"adRenderer": {"videoId": "no"}},
                                  {"videoRenderer": {"videoId": A, "title": {"simpleText": "again"}}},
                                  {"videoRenderer": {"videoId": B, "title": {"simpleText": "Live"}}}]}}
        page = "<script>var ytInitialData = %s;</script>" % json.dumps(doc)
        rows = tv.parse_results(page)
        self.assertEqual([r["id"] for r in rows], [A, B])
        self.assertEqual(rows[0], {"id": A, "s": 200, "by": "Canal", "title": "Uno dos"})
        self.assertEqual(tv.parse_results("<html>nothing</html>"), [])

    def test_search_link(self):
        rows = tv.search_youtube("https://youtu.be/" + A, get=lambda url: json.dumps({"title": "T", "author_name": "Who"}))
        self.assertEqual(rows, [{"id": A, "s": 0, "by": "Who", "title": "T"}])

        def down(url):
            raise OSError("no net")
        self.assertEqual(tv.search_youtube(A, get=down)[0]["title"], "YouTube " + A)


class Queue(unittest.TestCase):
    def setUp(self):
        self.t = tv.Tv()
        self.a, self.b, self.c = C("a", 1), C("b", 2), C("c", 3)

    def test_one_each_and_order(self):
        t = self.t
        t.sit(self.a, 0)
        self.assertEqual(t.queue_video(self.a, "a", A, 100, "first", 0), "")
        self.assertEqual(t.now["vid"], A)                       # (nothing played: it starts at once)
        self.assertEqual(t.queue_video(self.b, "b", B, 50, "b1", 1), "")
        self.assertEqual(t.queue_video(self.b, "b", A, 50, "b2", 4), "")
        self.assertEqual([r["title"] for r in t.queue], ["b2"])
        self.assertEqual(t.queue_video(self.b, "b", A, 50, "b3", 4.5), "too fast")
        self.assertEqual(t.queue_video(self.c, "c", "", 0, "not a video", 9), "that is not a YouTube video")
        self.assertEqual(t.queue_video(self.c, "c", "", 0, "https://youtu.be/" + B, 12), "")
        self.assertEqual(t.queue[-1]["vid"], B)
        self.assertTrue(t.unqueue(self.b))
        self.assertFalse(t.unqueue(self.b))

    def test_clock(self):
        t = self.t
        t.queue_video(self.a, "a", A, 100, "x", 0)             # (nobody seated: it waits at 0)
        self.assertEqual(t.elapsed(30), 0.0)
        t.sit(self.a, 30)
        self.assertAlmostEqual(t.elapsed(40), 10.0)
        self.assertTrue(t.pause(self.a, False, True, 40))
        self.assertAlmostEqual(t.elapsed(70), 10.0)
        self.assertFalse(t.pause(self.b, False, False, 70))     # (not its video)
        self.assertIn("Only a", t.msg[self.b][1])
        self.assertTrue(t.pause(self.b, True, False, 70))       # (an admin)
        self.assertAlmostEqual(t.elapsed(75), 15.0)
        t.stand(self.a, 75)
        self.assertAlmostEqual(t.elapsed(200), 15.0)
        t.sit(self.b, 200)
        self.assertAlmostEqual(t.elapsed(201), 16.0)
        self.assertTrue(t.move(self.a, False, 30, 201))
        self.assertAlmostEqual(t.elapsed(201), 46.0)
        self.assertTrue(t.move(self.a, False, -600, 201))
        self.assertAlmostEqual(t.elapsed(201), 0.0)
        self.assertTrue(t.move(self.a, False, 500, 201))
        self.assertAlmostEqual(t.elapsed(201), 99.0)            # (never past its end)
        self.assertFalse(t.move(self.b, False, 5, 201))

    def test_ends_and_next(self):
        t = self.t
        t.sit(self.a, 0)
        t.queue_video(self.a, "a", A, 10, "x", 0)
        t.queue_video(self.b, "b", B, 0, "y", 3)
        t.tick({self.a}, 11)
        self.assertEqual(t.now["vid"], A)
        t.tick({self.a}, 12)
        self.assertEqual(t.now["vid"], B)
        t.web_event(B, "d", 20, "p1")
        self.assertEqual(t.now["s"], 20)
        t.web_event(B, "end", 1, "p1")                          # (far from its end: a page that says so too early is not believed)
        t.tick({self.a}, 20)
        self.assertEqual(t.now["vid"], B)
        t.tick({self.a}, 29)
        self.assertIsNone(t.now)

    def test_votes(self):
        t = self.t
        for x in (self.a, self.b, self.c):
            t.sit(x, 0)
        t.queue_video(self.a, "a", A, 100, "x", 0)
        self.assertEqual(t.need(), 2)
        self.assertEqual(t.vote(self.b, False, 1), "voted")
        self.assertEqual(t.vote(self.b, False, 1), "voted")
        self.assertEqual(t.vote(C("d"), False, 1), "")          # (not seated)
        self.assertEqual(t.vote(self.c, False, 2), "skipped")
        self.assertIsNone(t.now)
        t.queue_video(self.a, "a", A, 100, "x", 10)
        self.assertEqual(t.vote(self.a, False, 11), "skipped")  # (its own video)

    def test_cannot_play_here(self):
        t = self.t
        t.sit(self.a, 0)
        t.queue_video(self.a, "a", A, 100, "x", 0)
        t.web_event(A, "err", 150, "p1")
        t.tick({self.a}, 1)
        self.assertIsNone(t.now)
        self.assertIn("skipped", t.msg[self.a][1])

    def test_leaves(self):
        t = self.t
        t.sit(self.a, 0)
        t.sit(self.b, 0)
        t.queue_video(self.a, "a", A, 100, "x", 0)
        t.queue_video(self.b, "b", B, 100, "y", 0)
        t.tick({self.a}, 5)                                     # (b is in a match now)
        self.assertEqual(t.seated, {self.a})
        t.drop_member(self.b, 6)
        self.assertEqual(t.queue, [])
        t.tick(set(), 7)
        self.assertAlmostEqual(t.elapsed(500), 7.0)
        t.tick(set(), 7 + tv.KEEP + 1)
        self.assertIsNone(t.now)


class Packets(unittest.TestCase):
    def test_state(self):
        t = tv.Tv()
        a, b = C("a", 0x0A0D0001), C("b", 0x0A0D0002)
        t.sit(a, 0)
        t.queue_video(a, "Ana", A, 100, "Título uno", 0)
        t.queue_video(b, "Beto", B, 61, "dos", 0)
        t.vote(b, False, 1)                                     # (not seated: nothing)
        got = lines(t.state_for(a, False, 4))
        st = got["st"].split()
        self.assertEqual(st[:10], ["1", "0", "4000", "100000", "1", "0", "1", "12", "0", "1"])
        self.assertEqual(st[10:], [t.key, "-"])
        self.assertEqual(lines(t.state_for(a, False, 4, "abc123"))["st"].split()[11], "abc123")
        self.assertEqual(got["now"], A + "\tAna\tTítulo uno")
        self.assertEqual(got["q"], B + "\t61\tBeto\tdos")
        self.assertEqual(got["w"], "a0d0001")
        self.assertEqual(lines(t.state_for(b, True, 4))["st"].split()[7:9], ["2", "1"])
        for i in range(40):
            t.queue_video(C("p%d" % i), "n" * 20, B, 9, "ñ" * 60, 100 + i * 3)
        self.assertLessEqual(len(t.state_for(a, False, 300)), tv.PACKET_MOST)

    def test_results(self):
        rows = [{"id": A, "s": 5, "by": "c" * 30, "title": "ñ" * 60}] * 8
        body = tv.results_text(3, "hola", rows)
        self.assertLessEqual(len(body), tv.PACKET_MOST)
        self.assertTrue(body.startswith(b"sr 3 hola\nr " + A.encode() + b"\t5\t"))

    def test_unpack(self):
        p = struct.pack(">Bi", 6, -15) + A.encode().ljust(12, b"\0") + struct.pack(">I", 77) + "tí".encode().ljust(60, b"\0")
        self.assertEqual(tv.unpack(p), (6, -15, A, 77, "tí"))

    def test_search_cache_and_pace(self):
        calls = []

        def get(url):
            calls.append(url)
            return "<script>var ytInitialData = %s;</script>" % json.dumps({"a": [{"videoRenderer": {"videoId": A, "title": {"simpleText": "x"}}}]})
        s = tv.Searcher(get=get)
        a = C("a")
        self.assertEqual(s.ask(a, "x", 0), "type at least 2 letters")
        self.assertEqual(s.ask(a, "mario", 10), "")
        self.assertEqual(s.ask(a, "mario", 10.5), "too fast")
        import time
        for _ in range(100):
            done = s.done()
            if done:
                break
            time.sleep(0.02)
        self.assertEqual((done[0][1], done[0][2], done[0][3][0]["id"]), (1, "mario", A))
        self.assertEqual(s.ask(a, "MARIO", 20), "")             # (kept: no second fetch)
        self.assertEqual(len(s.done()), 1)
        self.assertEqual(len(calls), 1)


class Web(unittest.TestCase):
    def test_paths(self):
        t = tv.Tv()
        a = C("a")
        t.sit(a, 0)
        t.queue_video(a, "a", A, 0, "x", 0)
        self.assertIsNone(tv.web("/ladder"))
        self.assertEqual(tv.web("/tv/p/" + t.key)[0], 200)
        self.assertIn(b"iframe_api", tv.web("/tv/p/" + t.key)[1])
        self.assertEqual(tv.web("/tv/s/000000000000")[0], 404)
        doc = json.loads(tv.web("/tv/s/" + t.key)[1])
        self.assertEqual((doc["v"], doc["p"], doc["vol"]), (A, False, -1))
        t.set_vol("me1", 140)
        self.assertEqual(json.loads(tv.web("/tv/s/%s/me1" % t.key)[1])["vol"], 100)
        self.assertEqual(tv.web("/tv/p/%s/me1" % t.key)[0], 200)
        self.assertEqual(tv.web("/tv/e/%s/%s/d/123/page1" % (t.key, A))[0], 200)
        self.assertEqual(t.now["s"], 123)
        self.assertEqual(tv.web("/tv/e/%s/%s/boom/1/page1" % (t.key, A))[0], 404)


if __name__ == "__main__":
    unittest.main()
