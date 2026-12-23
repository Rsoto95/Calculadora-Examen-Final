#!/usr/bin/env python3
"""(2026-12-15) The Ranked Room's jukebox (juke.py): the MP3 check, the club library, the queue (one song each), votes,
admins, the random songs and the JUKE_STATE packet.
    python -m unittest tools/net/test_juke.py        (standard library only)"""
import os
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import juke  # noqa: E402

EGG = os.environ.get("JUKE_TEST_MP3") or os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "build_1305", "work", "ranked_egg.mp3")


def fake_mp3(seconds):
    """MPEG-1 layer III, 128 kbit/s, 44.1 kHz: 417-byte frames of 1152 samples (headers only: enough for the check)"""
    frame = b"\xff\xfb\x90\x00" + b"\0" * 413
    return b"ID3\x03\x00\x00\x00\x00\x00\x00" + frame * int(seconds * 44100 / 1152)


class C:
    def __init__(self, name):
        self.name = name


class Mp3(unittest.TestCase):
    def test_length(self):
        self.assertAlmostEqual(juke.mp3_length_ms(fake_mp3(60)) / 1000.0, 60.0, delta=0.1)

    def test_not_mp3(self):
        self.assertIsNone(juke.mp3_length_ms(b"RIFF" + b"\0" * 100000))
        self.assertIsNone(juke.mp3_length_ms(b""))

    @unittest.skipUnless(os.path.exists(EGG), "no ranked_egg.mp3 here")
    def test_real_file(self):
        ms = juke.mp3_length_ms(open(EGG, "rb").read())
        self.assertIsNotNone(ms)
        self.assertGreater(ms, 30000)


class Lib(unittest.TestCase):
    def test_add_same_delete(self):
        with tempfile.TemporaryDirectory() as d:
            lib = juke.Library(d)
            n, why = lib.add(fake_mp3(30), "  My\tsong ", "Ana", "acc1")
            self.assertEqual((n, why), (1, ""))
            self.assertEqual(lib.add(fake_mp3(30), "again", "Bo", "acc2"), (1, ""))     # the same file: its number
            self.assertEqual(lib.add(fake_mp3(5), "short", "Ana", "acc1")[0], None)
            self.assertEqual(lib.add(b"nope" * 1000, "x", "Ana", "acc1")[0], None)
            self.assertAlmostEqual(int(lib.tsv().split(b"\t")[1]), 30000, delta=50)
            self.assertTrue(lib.tsv().endswith(b"\tAna\tMy song\n"))
            self.assertIsNotNone(lib.path(1))
            lib2 = juke.Library(d)                     # (kept on disk)
            self.assertEqual(lib2.get(1)["by"], "Ana")
            self.assertTrue(lib.delete(1))
            self.assertIsNone(lib.path(1))
            self.assertFalse(lib.delete(1))

    def test_per_account(self):
        with tempfile.TemporaryDirectory() as d:
            lib = juke.Library(d)
            old = juke.UP_PER_ACCOUNT
            juke.UP_PER_ACCOUNT = 2
            try:
                for i in range(3):
                    self.assertTrue(lib.add(fake_mp3(20 + i), "s%d" % i, "Ana", "acc")[0])
                    for s in lib.songs.values():
                        s["at"] -= 10 - i          # (older first)
                self.assertEqual(len(lib.songs), 2)
            finally:
                juke.UP_PER_ACCOUNT = old


class Queue(unittest.TestCase):
    def setUp(self):
        self.games = {0x1234567890: 120000, 0x2234567890: 90000}
        self.j = juke.Juke(self.games, None)
        self.a, self.b, self.c = C("a"), C("b"), C("c")

    def test_one_each_and_order(self):
        j = self.j
        self.assertEqual(j.queue_song(self.a, "A", 0, 0x1234567890, "Song 1", 0.0), "")
        self.assertEqual(j.queue_song(self.b, "B", 0, 0x2234567890, "Song 2", 0.0), "")
        self.assertEqual(j.queue_song(self.a, "A", 0, 0x1234567890, "x", 1.0), "too fast")
        self.assertEqual(j.queue_song(self.a, "A", 0, 0x2234567890, "Song 2b", 3.0), "")
        self.assertEqual([(r["name"], r["title"]) for r in j.queue], [("A", "Song 2b"), ("B", "Song 2")])   # (its place kept)
        self.assertEqual(j.queue_song(self.c, "C", 0, 0x999, "nope", 3.0), "no such song")
        self.assertTrue(j.unqueue(self.b))
        self.assertEqual(len(j.queue), 1)

    def test_plays_votes_skip(self):
        j = self.j
        j.queue_song(self.a, "A", 0, 0x1234567890, "Song 1", 0.0)
        j.queue_song(self.b, "B", 0, 0x2234567890, "Song 2", 0.0)
        present = [self.a, self.b, self.c]
        self.assertTrue(j.tick(present, 0.0))
        self.assertEqual(j.now["name"], "A")
        self.assertEqual(j.vote(self.c, False, present, 1.0), "voted")      # 1 of 2
        self.assertEqual(j.vote(self.b, False, present, 2.0), "skipped")    # 2 of 2
        self.assertEqual(j.now["name"], "B")
        self.assertEqual(j.vote(self.b, False, present, 3.0), "skipped")    # its own song: at once
        self.assertIsNotNone(j.now)                                         # a random one now
        self.assertEqual(j.now["name"], "")
        self.assertEqual(j.vote(self.c, True, present, 4.0), "skipped")     # an admin

    def test_song_end_and_empty_room(self):
        j = self.j
        j.queue_song(self.a, "A", 0, 0x2234567890, "Song 2", 0.0)
        j.tick([self.a], 0.0)
        j.tick([self.a], 50.0)
        self.assertEqual(j.now["name"], "A")
        j.tick([self.a], 91.5)
        self.assertEqual(j.now["name"], "")                                  # (its end: a random song)
        j.tick([], 92.0)
        song = j.now["id"]
        self.assertIsNotNone(j.paused_at)                                    # (nobody: the song waits)
        j.tick([self.a], 102.0)                                              # (back 10 s later: on from where it was)
        self.assertEqual((j.now["id"], j.now["start"], j.paused_at), (song, 101.5, None))
        j.tick([], 110.0)
        j.tick([], 110.0 + juke.PAUSE_KEEP + 1)
        self.assertIsNone(j.now)                                             # (nobody for long: nothing plays)

    def test_club_song_not_again_soon(self):
        class Lib:
            songs = {1: {"ms": 60000, "title": "Mine"}}
            def maybe_reload(self):
                pass
            def get(self, n):
                return self.songs.get(n)
        j = juke.Juke(self.games, Lib())
        juke.random.seed(1)
        picks = [j.pick_random()["kind"] for _ in range(40)]
        self.assertEqual(picks.count(1), 1)                                  # (the one club song: once, not again soon)

    def test_state_packet(self):
        j = self.j
        people = [C("p%d" % i) for i in range(20)]
        for i, p in enumerate(people):
            j.queue_song(p, "Player%02d with a long name" % i, 0, 0x1234567890, "A title " * 10, 0.0)
        j.tick(people, 0.0)
        pk = j.state_for(people[5], True, people, 2.5)
        self.assertLess(len(pk) + 4, 1400)
        ver, flags, votes, need, mine, qlen, rows = struct.unpack_from(">BBBBBBB", pk)
        self.assertEqual((ver, flags & 5, need, mine, qlen, rows), (1, 5, 10, 5, 19, juke.ROWS))
        kind, sid, el, ms = struct.unpack_from(">BQII", pk, 7)
        self.assertEqual((kind, sid, el, ms), (0, 0x1234567890, 2500, 120000))
        self.assertEqual(len(pk), 7 + 17 + 80 + juke.ROWS * (13 + 80))

    def test_coins(self):
        """(2026-12-15) a song in the queue costs a SotoCoin: changing it is free, taking it out (or leaving) gives it back,
        playing keeps it; without coins: refused, and the state says so for a moment"""
        j = self.j
        wallet = {self.a: 1, self.b: 0}
        paid, back = [], []
        def pay(c):
            if wallet[c] < 1:
                return None
            wallet[c] -= 1
            paid.append(c)
            return "ref%d" % len(paid)
        def refund(c, ref):
            wallet[c] += 1
            back.append(ref)
        j.pay, j.refund = pay, refund
        self.assertEqual(j.queue_song(self.a, "A", 0, 0x1234567890, "", 0.0), "")
        self.assertEqual(wallet[self.a], 0)
        self.assertEqual(j.queue_song(self.a, "A", 0, 0x2234567890, "", 3.0), "")      # (a change: free)
        self.assertEqual((wallet[self.a], len(paid)), (0, 1))
        self.assertEqual(j.queue_song(self.b, "B", 0, 0x2234567890, "", 3.0), "no coins")
        flags = struct.unpack_from(">BB", j.state_for(self.b, False, [self.a, self.b], 4.0))[1]
        self.assertTrue(flags & 16)
        flags = struct.unpack_from(">BB", j.state_for(self.b, False, [self.a, self.b], 3.0 + juke.BROKE_SHOWN + 1))[1]
        self.assertFalse(flags & 16)
        self.assertTrue(j.unqueue(self.a))
        self.assertEqual((wallet[self.a], back), (1, ["ref1"]))
        j.queue_song(self.a, "A", 0, 0x1234567890, "", 9.0)
        j.tick([self.a], 9.0)                                                      # (it plays: the coin stays spent)
        self.assertEqual(j.now["who"], self.a)
        j.drop_member(self.a)
        self.assertEqual((wallet[self.a], back), (0, ["ref1"]))


if __name__ == "__main__":
    unittest.main()
