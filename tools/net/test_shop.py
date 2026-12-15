#!/usr/bin/env python3
"""Unit tests of shop.py: the ledger (balance, idempotent movements, the monthly gift once a month), the catalog,
the weekly rotation (staged ahead, published with the files that arrived, last week's again when none did), buying and
equipping, quarantine and retiring (refunds), moneymatches (offer, expiry, accept = both stakes held, pay, refund,
the anti-farm rules) and the skin package format.
    python -m unittest tools/net/test_shop.py        (standard library only)"""
import json
import os
import sqlite3
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ladder as LD  # noqa: E402
import shop as S  # noqa: E402

MONDAY = 1797829200.0     # 2026-12-21 05:00 UTC, a Monday at a shop period's start


class Clock:
    def __init__(self, t=MONDAY + 3600):
        self.t = t

    def __call__(self):
        return self.t


def item(i, fighter="mario", rarity="comun", size=100):
    return {"id": i, "fighter": fighter, "slot": 4, "name": "Skin %d" % i, "author": "Autor|%d" % i, "link": "https://gamebanana.com/mods/%d" % i,
            "rarity": rarity, "size": size, "sha256": "%064x" % i}


class ShopTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.clock = Clock()
        self.ld = LD.Ladder(os.path.join(self.tmp, "ladder.db"), open_signup=True, now=self.clock)
        self.dir = os.path.join(self.tmp, "shop")
        os.makedirs(os.path.join(self.dir, "items"))
        self.shop = S.Shop(self.ld.db, self.dir, now=self.clock)
        self.a = self.account(b"A" * 16, "Ana", 1)
        self.b = self.account(b"B" * 16, "Beto", 2)

    def account(self, pid, name, n):
        acc, _ = self.ld.identify(pid, name, key=bytes([n]) * 32, machine=bytes([n]) * 16, ip="10.0.%d.5" % n)
        return acc

    def catalog(self, items, files=True):
        with open(os.path.join(self.dir, "catalog.json"), "w") as f:
            json.dump({"items": items}, f)
        self.shop.load_catalog(force=True)
        if files:
            for it in items:
                with open(os.path.join(self.dir, "items", "%d.skn" % it["id"]), "wb") as f:
                    f.write(b"x" * it["size"])

    def counted_games(self, acc, n):
        for k in range(n):
            self.ld.db.execute("INSERT INTO games (seed, at, state, p1, p2, winner) VALUES (?, ?, 'ok', ?, ?, 0)", (k + hash(acc) % 1000 * 100, self.clock(), acc, b"Z" * 16))
        self.ld.db.commit()

    # ---- (2026-12-14) the daily: 5 counted games in a day pay 200 coins once
    def test_daily(self):
        sh, db = self.shop, self.ld.db
        self.clock.t = 1797314400.0 + 3600                         # 2026-12-15 07:00 UTC: an hour into the day "2026-12-15"
        self.assertEqual(S.daily_key(self.clock()), "2026-12-15")
        dly = lambda acc: [x for x in sh.lines(acc) if x.startswith("dly ")][0].split()
        self.assertEqual(dly(self.a)[1:6], ["2026-12-15", "0", "5", "200", "0"])
        bal = sh.balance(self.a)
        def game(p1, p2, state="ok", winner=0, at=None):
            db.execute("INSERT INTO games (seed, at, state, p1, p2, winner) VALUES (?, ?, ?, ?, ?, ?)", (int.from_bytes(os.urandom(4), "big"), self.clock() if at is None else at, state, p1, p2, winner))
            db.commit()
        for k in range(4):
            game(self.a, self.b)
        game(self.a, self.b, at=self.clock() - 2 * 3600)           # (yesterday's: not today's)
        game(self.a, self.b, "left", 1)                            # (Ana left it: nothing for her; Beto's 5th)
        self.assertEqual(dly(self.a)[2], "4")
        self.assertEqual(sh.balance(self.a), bal)
        self.assertEqual(dly(self.b)[1:6], ["2026-12-15", "5", "5", "200", "1"])
        self.assertEqual(sh.balance(self.b), 200)
        game(self.b, self.a)
        self.assertEqual(dly(self.a)[1:6], ["2026-12-15", "5", "5", "200", "1"])
        self.assertEqual(sh.balance(self.a), bal + 200)
        self.assertEqual(dly(self.a)[5], "1")                      # (asked again: paid once)
        self.assertEqual(sh.balance(self.a), bal + 200)
        self.assertEqual(sh.daily_all(), 0)
        self.clock.t += 86400                                      # the next day: from zero
        self.assertEqual(dly(self.a)[1:6], ["2026-12-16", "0", "5", "200", "0"])
        c = self.account(b"C" * 16, "Caro", 3)                     # five games yesterday, its game never asked: the hourly job pays
        for k in range(5):
            game(c, self.b, at=self.clock() - 3600 * 3)
        self.assertEqual(sh.daily_all(), 1)
        self.assertEqual(sh.balance(c), 200)
        d = self.account(b"D" * 16, "Dani", 1)                     # the same machine as Ana: their games count for neither
        for k in range(5):
            game(d, self.a)
        self.assertEqual(dly(d)[2], "0")

    # ---- the ledger
    def test_gift_once_a_period(self):
        self.assertEqual(self.shop.monthly_gift(), 0)            # (no ranked games: no gift)
        self.counted_games(self.a, S.GIFT_MIN_GAMES)            # (Beto plays them too: p2 is Z, so only Ana counts)
        self.assertEqual(self.shop.monthly_gift(), 1)
        self.assertEqual(self.shop.monthly_gift(), 0)
        self.assertEqual(self.shop.balance(self.a), S.GIFT)
        S2 = S.Shop(self.ld.db, self.dir, now=self.clock)        # (a restarted lobby pays nothing twice)
        self.assertEqual(S2.monthly_gift(), 0)
        self.clock.t += S.PERIOD                                 # (a week on: the shop turns, the gift does not)
        self.assertEqual(self.shop.monthly_gift(), 0)
        self.clock.t += S.GIFT_PERIOD - S.PERIOD                 # (the next gift: her games were in the two weeks before)
        self.assertEqual(self.shop.monthly_gift(), 1)
        self.clock.t += S.GIFT_PERIOD                            # (no games in the two weeks before)
        self.assertEqual(self.shop.monthly_gift(), 0)
        self.assertEqual(self.shop.balance(self.a), 2 * S.GIFT)
        self.clock.t = S.PERIOD_ANCHOR + 3600                    # (before GIFT_FROM: 2026-12's monthly gift was given)
        self.assertEqual(self.shop.monthly_gift(), 0)

    def test_mains_and_rarity_mix(self):
        self.catalog([item(i, fighter="captain" if i <= 5 else "roy" if i <= 8 else "mario", rarity=("comun", "rara", "epica", "legendaria")[i % 4]) for i in range(1, 61)])
        out = self.shop.pick("2026-12-21", mains={"captain": 3, "roy": 1, "link": 1})
        figs = [self.shop.item(i)["fighter"] for i in out]
        self.assertEqual(figs[:3], ["captain", "roy", "mario"])  # (one per fighter, the used ones first, most played first; link has none)
        self.assertEqual(figs[3:6], ["captain", "roy", "mario"])  # (then a second of each, ... PER_FIGHTER)
        self.assertTrue(all(figs.count(f) >= S.PER_FIGHTER for f in ("captain", "roy", "mario")))   # (2026-12-15: 3 each at least)
        self.assertGreaterEqual(len(out), S.ROTATION_SIZE)
        rar = [self.shop.item(i)["rarity"] for i in out]
        self.assertTrue(all(rar.count(r) >= 1 for r in ("comun", "rara", "epica", "legendaria")))
        self.assertLess(rar.count("comun"), len(out))

    def test_rotate_now_and_prune(self):
        self.catalog([item(i, fighter=("captain", "roy", "mario")[i % 3]) for i in range(1, 91)])
        wk = S.week_key(self.clock())
        self.shop.publish(wk)
        old = self.shop.week_items(wk)
        new, was = self.shop.rotate_now()
        self.assertEqual(sorted(was), sorted(old))
        self.assertFalse(set(new) & set(old))                     # (other skins)
        self.assertEqual(sorted(self.shop.week_items(wk)), sorted(set(old) | set(new)))   # (added: the old ones stay for now)
        self.assertEqual(self.shop.prune_rotation(new), len(old))
        self.assertEqual(sorted(self.shop.week_items(wk)), sorted(new))

    def test_admin_never_below_zero(self):
        self.shop.give(self.a, 100)
        self.assertEqual(self.shop.give(self.a, -500), 0)

    # ---- the catalog and the rotation
    def test_catalog_text_is_clean(self):
        self.catalog([item(1), {"id": 2, "fighter": "../x", "size": 1, "sha256": "0" * 64}])
        self.assertIsNone(self.shop.item(2))
        self.assertEqual(self.shop.item(1)["author"], "Autor/1")           # (| separates the fields of a line)
        self.assertEqual(self.shop.item(1)["price"], S.PRICES["comun"])

    def test_rotation_published_with_files(self):
        self.catalog([item(i) for i in range(1, 31)])
        wk, items, left = self.shop.current()
        self.assertEqual(wk, "2026-12-21")
        self.assertEqual(len(items), S.ROTATION_SIZE)
        self.assertEqual(left, int(S.PERIOD - 3600))
        self.clock.t += S.PERIOD - 3 * S.DAY                        # three days before the end: the next period is staged
        self.shop.hourly()
        nxt = self.shop.week_items(S.week_key(self.clock.t + S.DAY * 3))
        self.assertEqual(len(nxt), S.ROTATION_SIZE)
        self.assertFalse(set(nxt) & set(items))                    # (30 items: no repeats)

    def test_rotation_missing_files(self):
        self.catalog([item(i) for i in range(1, 31)], files=False)
        self.shop.stage("2026-12-21")
        staged = self.shop.week_items("2026-12-21")
        self.assertEqual(self.shop.current()[1], [])                # (no file yet: nothing shown, all wanted)
        self.assertEqual(sorted(self.shop.wanted())[:len(staged)], sorted(staged)[:len(staged)])
        with open(os.path.join(self.dir, "items", "%d.skn" % staged[0]), "wb") as f:
            f.write(b"x" * 100)
        self.assertEqual(self.shop.current()[1], [staged[0]])       # (it shows as soon as its file arrived)
        self.clock.t += S.PERIOD                                     # a period whose files never arrive: the last one's again
        nxt = self.shop.week_items(S.week_key(self.clock.t + S.DAY * 3))
        if staged[0] not in nxt:
            self.assertEqual(self.shop.current()[1], [staged[0]])

    def test_wanted_file(self):
        self.catalog([item(i) for i in range(1, 31)], files=False)
        self.shop.hourly()
        with open(os.path.join(self.dir, "wanted.txt")) as f:
            self.assertEqual(len(f.read().split()), S.ROTATION_SIZE)

    # ---- buying and equipping
    def test_buy_equip(self):
        self.catalog([item(i, rarity="rara") for i in range(1, 13)] + [item(99, fighter="link")])
        wk, items, _ = self.shop.current()
        iid = items[0]
        self.assertIn("No te alcanzan", self.shop.buy(self.a, iid))
        self.shop.give(self.a, 700)
        self.assertIsNone(self.shop.buy(self.a, iid))
        self.assertEqual(self.shop.balance(self.a), 100)
        self.assertEqual(self.shop.buy(self.a, iid), "Ya tienes ese item.")
        self.assertIsNone(self.shop.equip(self.a, "mario", iid))
        self.assertEqual(self.shop.equipped(self.a), {"mario": iid})
        self.assertEqual(self.shop.equip(self.a, "link", iid), "Ese item es para otro personaje.")
        self.assertEqual(self.shop.equip(self.b, "mario", iid), "No tienes ese item.")
        lines = self.shop.lines(self.a)
        self.assertEqual(lines[0], "bal 100 0")
        self.assertIn("eq mario %d" % iid, lines)
        self.assertTrue(any(l.startswith("it %d 600 rara 1 " % iid) for l in lines))
        self.clock.t += S.PERIOD                                    # next period: still owned, listed as inventory
        lines = self.shop.lines(self.a)
        if iid not in self.shop.current()[1]:
            self.assertTrue(any(l.startswith("inv %d " % iid) for l in lines))

    def test_quarantine_refunds(self):
        self.catalog([item(i) for i in range(1, 13)])
        iid = self.shop.current()[1][0]
        self.shop.give(self.a, 300)
        self.shop.buy(self.a, iid)
        self.shop.equip(self.a, "mario", iid)
        c = self.account(b"C" * 16, "Ceci", 3)
        self.assertFalse(self.shop.report(self.a, iid))
        self.assertFalse(self.shop.report(self.a, iid))            # (the same player twice counts once)
        self.assertFalse(self.shop.report(self.b, iid))
        self.assertTrue(self.shop.report(c, iid))
        self.assertEqual(self.shop.balance(self.a), 300)
        self.assertEqual(self.shop.equipped(self.a), {})
        self.assertNotIn(iid, self.shop.current()[1])
        self.assertEqual(self.shop.retire(iid), 0)                  # (already refunded: not twice)
        self.assertEqual(self.shop.balance(self.a), 300)

    # ---- moneymatches
    def test_moneymatch_rules(self):
        self.assertIn("partidas ranked", self.shop.offer(self.a, self.b, 3, 100))
        self.counted_games(self.a, 10)
        self.counted_games(self.b, 10)
        self.assertIn("No tienes", self.shop.offer(self.a, self.b, 3, 100))
        self.shop.give(self.a, 500)
        self.shop.give(self.b, 500)
        self.assertIn("mejor de 3 o de 5", self.shop.offer(self.a, self.b, 4, 100))
        self.assertIn("de 50 a 1000", self.shop.offer(self.a, self.b, 3, 10))
        self.assertIsNone(self.shop.offer(self.a, self.b, 5, 200))
        self.assertEqual([(x[0], x[1], x[2]) for x in self.shop.offers_to(self.b)], [(self.a, 5, 200)])
        self.clock.t += S.MM_OFFER_S
        self.assertEqual(self.shop.accept(self.b, self.a), "El reto ya vencio.")
        self.assertEqual(self.shop.balance(self.a), 500)

    def test_moneymatch_pay_and_refund(self):
        for x in (self.a, self.b):
            self.counted_games(x, 10)
            self.shop.give(x, 500)
        self.assertIsNone(self.shop.offer(self.a, self.b, 3, 200))
        cid, bo, coins = self.shop.accept(self.b, self.a)
        self.assertEqual((bo, coins), (3, 200))
        self.assertEqual((self.shop.balance(self.a), self.shop.held(self.a)), (300, 200))
        self.assertIn("ya esta en un moneymatch", self.shop.offer(self.a, self.b, 3, 50))
        self.assertEqual(self.shop.pay(cid, self.b), 400)
        self.assertEqual(self.shop.pay(cid, self.b), 0)            # (paid once)
        self.assertEqual((self.shop.balance(self.a), self.shop.balance(self.b)), (300, 700))
        self.assertFalse(self.shop.refund_challenge(cid, "x"))
        # a second one cancelled: both stakes back
        self.shop.offer(self.b, self.a, 3, 100)
        cid2, _, _ = self.shop.accept(self.a, self.b)
        self.assertTrue(self.shop.refund_challenge(cid2, "cancelled before game 1"))
        self.assertEqual((self.shop.balance(self.a), self.shop.balance(self.b)), (300, 700))
        # the daily limit against the same person (b won 200 already)
        was, S.MM_PAIR_DAY = S.MM_PAIR_DAY, 250
        try:
            self.assertIn("muchas SotoCoins", self.shop.offer(self.a, self.b, 3, 100))
            self.assertIsNone(self.shop.offer(self.a, self.b, 3, 50))
        finally:
            S.MM_PAIR_DAY = was

    def test_moneymatch_held_refunded_after_restart_and_timeout(self):
        for x in (self.a, self.b):
            self.counted_games(x, 10)
            self.shop.give(x, 500)
        self.shop.offer(self.a, self.b, 3, 100)
        self.shop.accept(self.b, self.a)
        S.Shop(self.ld.db, self.dir, now=self.clock)               # restart
        self.assertEqual((self.shop.balance(self.a), self.shop.held(self.a)), (500, 0))
        self.shop.offer(self.a, self.b, 3, 100)
        self.shop.accept(self.b, self.a)
        self.clock.t += S.CHALLENGE_MAX_S + 1
        self.shop.hourly()
        self.assertEqual((self.shop.balance(self.b), self.shop.held(self.b)), (500 + S.GIFT_MONTHLY + S.DAILY_COINS, 0))     # (the hour's gift too, and the daily: 10 games that day)

    def test_same_home_blocked(self):
        c = self.account(b"C" * 16, "Ceci", 3)
        self.ld.db.execute("INSERT INTO homes (account, net, seen) SELECT ?, net, seen FROM homes WHERE account = ?", (c, self.a))
        for x in (self.a, c):
            self.counted_games(x, 10)
            self.shop.give(x, 500)
        self.assertIn("misma casa", self.shop.offer(self.a, c, 3, 100))

    # ---- the package
    def test_rival_lines_and_upload(self):
        blob = S.pack_files([("fighter/mario/model/body/c04/x.nutexb", b"\x02" * 40)])
        self.catalog([{"id": 7, "fighter": "mario", "slot": 4, "name": "Verde", "author": "P", "link": "l", "rarity": "comun",
                       "size": len(blob), "sha256": S.sha256_hex(blob)}], files=False)
        self.ld.db.execute("INSERT INTO inventory (account, item, at, price) VALUES (?, 7, 0, 300)", (self.a,))
        self.assertIsNone(self.shop.equip(self.a, "mario", 7))
        self.assertEqual(self.shop.rival_lines(self.a, self.b), ["up 7"])        # (the server lacks it: my game sends it)
        self.assertEqual(self.shop.rival_lines(self.b, self.a), ["rv mario 7 %d %s 0" % (len(blob), S.sha256_hex(blob))])
        self.assertEqual(self.shop.take_upload(self.b, 7, blob), "not yours")
        self.assertEqual(self.shop.take_upload(self.a, 7, blob[:-1] + b"x"), "not the catalog's file")
        self.assertEqual(self.shop.take_upload(self.a, 7, blob), "")
        self.assertEqual(self.shop.rival_lines(self.a, None), [])
        self.assertEqual(self.shop.watch_lines([None, self.a]), ["sw 1 mario 7 %d %s 1" % (len(blob), S.sha256_hex(blob))])     # (a spectator)
        self.assertEqual(self.shop.watch_lines([self.b, None]), [])
        self.assertTrue(self.shop.rival_lines(self.b, self.a)[0].endswith(" 1"))

    def test_pack_roundtrip(self):
        files = [("fighter/mario/model/body/c04/def_mario_001_col.nutexb", b"\x01" * 50), ("manifest.json", b"{}")]
        blob = S.pack_files(files)
        self.assertEqual(S.unpack_files(blob), files)
        with self.assertRaises(ValueError):
            S.unpack_files(blob + b"x")


if __name__ == "__main__":
    unittest.main()
