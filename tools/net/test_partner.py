#!/usr/bin/env python3
"""Tests of the partner site's door (partner.py, 2026-12-18): linking an account, coins set aside, given back and paid once
only, a market settled whole and never over its pool, corrections, the signature of the calls; and the whole way through
a lobby on this PC (127.0.0.1 only): /enlazar's login, the one-use code, the signed calls.
    py -3 tools/net/test_partner.py        (standard library only)"""
import hashlib
import hmac
import json
import os
import socket
import subprocess
import sys
import tempfile
import time
import unittest
import urllib.error
import urllib.parse
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ladder as LD  # noqa: E402
import partner as P  # noqa: E402
import shop as S  # noqa: E402
from test_ssbu_lobby import free_port, free_tcp_port  # noqa: E402

KEY = b"k" * 32
T0 = 1797829200.0
STATE = "st_" + "a" * 20


class Clock:
    def __init__(self, t=T0):
        self.t = t

    def __call__(self):
        return self.t


class PartnerTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.clock = Clock()
        self.ld = LD.Ladder(os.path.join(self.tmp, "ladder.db"), open_signup=True, now=self.clock)
        self.shop = S.Shop(self.ld.db, None, now=self.clock)
        self.pause = os.path.join(self.tmp, "partner.pause")
        self.pt = P.Partner(self.ld.db, self.shop, KEY, now=self.clock, pause_file=self.pause)
        self.a, self.sa = self.member(b"A" * 16, "Ana", 1, 100)
        self.b, self.sb = self.member(b"B" * 16, "Beto", 2, 100)

    def tearDown(self):
        self.ld.db.close()

    def member(self, pid, name, n, coins):
        acc, why = self.ld.identify(pid, name, key=bytes([n]) * 32, machine=bytes([n]) * 16, ip="10.0.%d.5" % n)
        self.assertIsNotNone(acc, why)
        self.shop.give(acc, coins)
        out = self.pt.handle("exchange", {"code": self.pt.link_code(acc, STATE), "state": STATE})
        self.assertEqual(out["name"], name)
        return acc, out["subject"]

    def reserve(self, op, sub, amount, market="m1", pick=None):
        return self.pt.handle("reserve", {"op": op, "subject": sub, "market": market, "pick": pick or op, "amount": amount})

    def rows(self, acc):
        return self.ld.db.execute("SELECT COUNT(*) FROM coin_ledger WHERE account = ?", (acc,)).fetchone()[0]

    # ---- who
    def test_link_code_once_and_bound_to_state(self):
        code = self.pt.link_code(self.a, STATE)
        self.assertEqual(self.pt.handle("exchange", {"code": code, "state": "x" * 20}), {"error": "bad_code"})     # (another browser's state)
        self.assertEqual(self.pt.handle("exchange", {"code": code, "state": STATE}), {"error": "bad_code"})        # (and it is used up)
        code = self.pt.link_code(self.a, STATE)
        self.clock.t += P.LINK_CODE_S + 1
        self.assertEqual(self.pt.handle("exchange", {"code": code, "state": STATE}), {"error": "bad_code"})        # (too late)
        with self.assertRaises(P.Refused):
            self.pt.link_code(self.a, "short")
        code = self.pt.link_code(self.a, STATE)
        out = self.pt.handle("exchange", {"code": code, "state": STATE})
        self.assertEqual(out["subject"], self.sa)                 # (the same subject every time)
        self.assertFalse(out["linked"])                           # (it was linked already)
        self.assertNotIn(self.a.hex(), json.dumps(out))           # (never the account's id)

    def test_unlink_keeps_what_is_held(self):
        self.assertEqual(self.reserve("r1", self.sa, 30)["state"], "held")
        out = self.pt.handle("unlink", {"subject": self.sa})
        self.assertEqual((out["changed"], out["held"]), (True, 30))
        self.assertEqual(self.pt.handle("balance", {"subject": self.sa}), {"error": "not_linked"})
        self.assertEqual(self.reserve("r2", self.sa, 10)["why"], "not_linked")
        self.assertEqual(self.pt.handle("release", {"op": "x1", "reservation": "r1", "reason": "unlinked"})["state"], "released")
        self.assertEqual(self.shop.balance(self.a), 100)

    def test_banned_account(self):
        self.ld.ban("Ana")
        self.assertEqual(self.reserve("r1", self.sa, 10)["why"], "no_account")
        self.assertEqual(self.pt.handle("balance", {"subject": self.sa}), {"error": "no_account"})

    # ---- coins, once only
    def test_reserve_once_only(self):
        out = self.reserve("r1", self.sa, 10)
        self.assertEqual((out["state"], out["held"], out["available"]), ("held", 10, 90))
        again = self.reserve("r1", self.sa, 10)                   # (the answer was lost: the same call again)
        self.assertTrue(again["repeated"])
        self.assertEqual((again["state"], again["available"]), ("held", 90))
        self.assertEqual(self.shop.balance(self.a), 90)
        self.assertEqual(self.reserve("r1", self.sa, 11), {"error": "op_reused"})      # (the same op, another request)
        self.assertEqual(self.reserve("r1", self.sb, 10), {"error": "op_reused"})
        self.assertEqual(self.shop.balance(self.a), 90)
        self.assertEqual(self.shop.balance(self.b), 100)
        bal = self.pt.handle("balance", {"subject": self.sa})
        self.assertEqual((bal["available"], bal["held"], bal["currency"]), (90, 10, "SotoCoin"))

    def test_never_below_zero(self):
        self.assertEqual(self.reserve("r1", self.sa, 60)["state"], "held")
        out = self.reserve("r2", self.sa, 60)                     # (two picks at once: the second does not fit)
        self.assertEqual((out["state"], out["why"], out["available"]), ("rejected", "insufficient", 40))
        self.assertEqual(self.reserve("r2", self.sa, 60)["why"], "insufficient")       # (kept: the same answer, even after)
        self.shop.give(self.a, 500)
        self.assertEqual(self.reserve("r2", self.sa, 60)["state"], "rejected")
        self.assertEqual(self.reserve("r3", self.sa, 60)["state"], "held")             # (a new op is a new try)
        self.assertGreaterEqual(self.shop.balance(self.a), 0)

    def test_amounts_and_ids(self):
        for bad in (0, -5, 1.5, "10", True, None, P.STAKE_MAX + 1):
            self.assertEqual(self.reserve("r1", self.sa, bad), {"error": "bad_request"}, bad)
        self.assertEqual(self.reserve("bad id!", self.sa, 10), {"error": "bad_request"})
        self.assertEqual(self.pt.handle("nope", {}), {"error": "not_found"})
        self.assertEqual(self.rows(self.a), 1)                    # (only the coins it was given)

    def test_held_limit(self):
        self.shop.give(self.a, 10000)
        for i in range(P.HELD_MAX // P.STAKE_MAX):
            self.assertEqual(self.reserve("r%d" % i, self.sa, P.STAKE_MAX, market="m%d" % i)["state"], "held")
        self.assertEqual(self.reserve("rx", self.sa, 1)["why"], "limit")

    def test_paused_keeps_release_working(self):
        self.assertEqual(self.reserve("r1", self.sa, 10)["state"], "held")
        open(self.pause, "w").close()
        self.assertEqual(self.reserve("r2", self.sa, 10), {"error": "paused"})
        self.assertEqual(self.pt.handle("inspect", {"op": "r2"})["known"], False)      # (not kept: it can be asked again)
        self.assertEqual(self.pt.handle("release", {"op": "x1", "reservation": "r1", "reason": "void"})["state"], "released")
        os.remove(self.pause)
        self.assertEqual(self.reserve("r2", self.sa, 10)["state"], "held")

    def test_release_once(self):
        self.reserve("r1", self.sa, 10)
        out = self.pt.handle("release", {"op": "x1", "reservation": "r1", "reason": "cancelled"})
        self.assertEqual((out["state"], out["amount"], out["already"]), ("released", 10, False))
        self.assertTrue(self.pt.handle("release", {"op": "x1", "reservation": "r1", "reason": "cancelled"})["repeated"])
        out = self.pt.handle("release", {"op": "x2", "reservation": "r1", "reason": "again"})      # (another op: nothing more)
        self.assertEqual((out["state"], out["amount"], out["already"]), ("released", 0, True))
        self.assertEqual(self.shop.balance(self.a), 100)
        self.assertEqual(self.pt.handle("release", {"op": "x3", "reservation": "never", "reason": ""}), {"error": "unknown_reservation"})
        self.assertEqual(self.pt.handle("inspect", {"op": "x3"})["known"], False)

    def test_inspect(self):
        self.assertEqual(self.pt.handle("inspect", {"op": "r1"}), {"op": "r1", "known": False})
        self.reserve("r1", self.sa, 10)
        out = self.pt.handle("inspect", {"op": "r1"})
        self.assertEqual((out["known"], out["kind"], out["state"], out["result"]["held"]), (True, "reserve", "held", 10))
        out = self.pt.handle("inspect", {"reservation": "r1"})
        self.assertEqual((out["state"], out["amount"], out["market"]), ("held", 10, "m1"))
        self.assertEqual(self.pt.handle("inspect", {"reservation": "r9"})["known"], False)

    # ---- a market settled
    def settle(self, op, items, market="m1", rev="v1"):
        return self.pt.handle("settle", {"op": op, "market": market, "revision": rev,
                                         "items": [{"reservation": r, "credit": c} for r, c in items]})

    def test_settle_whole_and_once(self):
        self.reserve("r1", self.sa, 10)
        self.reserve("r2", self.sb, 10)
        self.reserve("r3", self.sb, 5, market="m2")
        out = self.settle("s1", [("r1", 20), ("r2", 0)])
        self.assertEqual((out["state"], out["pool"], out["paid"], out["remainder"], out["reservations"]), ("settled", 20, 20, 0, 2))
        self.assertEqual((self.shop.balance(self.a), self.shop.balance(self.b)), (110, 85))
        self.assertTrue(self.settle("s1", [("r1", 20), ("r2", 0)])["repeated"])           # (the answer was lost)
        self.assertEqual(self.settle("s1", [("r1", 0), ("r2", 20)]), {"error": "op_reused"})
        out = self.settle("s2", [("r1", 20), ("r2", 0)])                                   # (a second payout under another op)
        self.assertEqual((out["state"], out["why"]), ("rejected", "not_held"))
        self.assertEqual((self.shop.balance(self.a), self.shop.balance(self.b)), (110, 85))
        self.assertEqual(self.pt.handle("inspect", {"reservation": "r3"})["state"], "held")       # (the other market: untouched)
        out = self.pt.handle("release", {"op": "x1", "reservation": "r1", "reason": "late"})       # (settled: nothing back)
        self.assertEqual((out["state"], out["amount"]), ("settled", 0))

    def test_settle_never_over_the_pool_nor_in_part(self):
        self.reserve("r1", self.sa, 10)
        self.reserve("r2", self.sb, 10)
        self.assertEqual(self.settle("s1", [("r1", 21), ("r2", 0)])["why"], "over_pool")
        self.assertEqual(self.settle("s2", [("r1", 10)])["why"], "incomplete")             # (r2's coins would stay set aside)
        self.assertEqual(self.settle("s3", [("r1", 10), ("r2", 5), ("r9", 0)])["why"], "not_held")
        self.assertEqual(self.settle("s4", [("r1", -1), ("r2", 0)]), {"error": "bad_request"})
        self.assertEqual(self.settle("s5", [("r1", 5), ("r1", 5), ("r2", 0)]), {"error": "bad_request"})
        self.assertEqual((self.shop.balance(self.a), self.shop.balance(self.b)), (90, 90))  # (nothing moved by any of them)
        out = self.settle("s6", [("r1", 12), ("r2", 7)])                                   # (a remainder: nobody gets it)
        self.assertEqual((out["state"], out["remainder"]), ("settled", 1))
        total = self.ld.db.execute("SELECT SUM(delta) FROM coin_ledger").fetchone()[0]
        self.assertEqual(total, 199)                                                       # (200 given, 1 left out: none made)

    def test_released_before_the_settlement(self):
        self.reserve("r1", self.sa, 10)
        self.reserve("r2", self.sb, 10)
        self.pt.handle("release", {"op": "x1", "reservation": "r2", "reason": "void pick"})
        self.assertEqual(self.settle("s1", [("r1", 10), ("r2", 10)])["why"], "not_held")
        self.assertEqual(self.settle("s2", [("r1", 10)])["state"], "settled")
        self.assertEqual((self.shop.balance(self.a), self.shop.balance(self.b)), (100, 100))

    # ---- a result corrected after the settlement
    def test_correct(self):
        self.reserve("r1", self.sa, 10)
        self.reserve("r2", self.sb, 10)
        self.settle("s1", [("r1", 20), ("r2", 0)])                 # (Ana won... the result was wrong: Beto did)
        fix = {"op": "c1", "settlement": "s1", "reason": "set result corrected",
               "items": [{"subject": self.sa, "delta": -20}, {"subject": self.sb, "delta": 20}]}
        out = self.pt.handle("correct", fix)
        self.assertEqual((out["state"], out["net"]), ("corrected", 0))
        self.assertEqual((self.shop.balance(self.a), self.shop.balance(self.b)), (90, 110))
        self.assertTrue(self.pt.handle("correct", fix)["repeated"])
        self.assertEqual((self.shop.balance(self.a), self.shop.balance(self.b)), (90, 110))
        out = self.pt.handle("correct", {"op": "c2", "settlement": "s1", "reason": "", "items": [{"subject": self.sb, "delta": 1}]})
        self.assertEqual(out["why"], "over_pool")                  # (a correction makes no coins)
        self.assertEqual(self.pt.handle("correct", {"op": "c3", "settlement": "nope", "reason": "", "items": [{"subject": self.sb, "delta": 1}]}),
                         {"error": "unknown_settlement"})

    def test_correct_waits_when_an_account_cannot_pay(self):
        self.reserve("r1", self.sa, 100)
        self.reserve("r2", self.sb, 100)
        self.settle("s1", [("r1", 200), ("r2", 0)])
        self.shop.give(self.a, -150)                               # (Ana spent her prize meanwhile)
        out = self.pt.handle("correct", {"op": "c1", "settlement": "s1", "reason": "corrected",
                                         "items": [{"subject": self.sa, "delta": -200}, {"subject": self.sb, "delta": 200}]})
        self.assertEqual((out["state"], out["why"]), ("review", "cannot_pay"))
        self.assertEqual((self.shop.balance(self.a), self.shop.balance(self.b)), (50, 0))   # (nothing applied)

    def test_merged_account_gets_its_coins(self):
        self.reserve("r1", self.sa, 10)
        self.ld.merge(self.b, self.a)                              # (Ana's account becomes part of Beto's)
        self.ld.db.commit()
        self.assertEqual(self.pt.handle("release", {"op": "x1", "reservation": "r1", "reason": "void"})["state"], "released")
        self.assertEqual(self.shop.balance(self.b), 110)

    # ---- the signature
    def test_signature(self):
        body = b'{"op":"r1"}'
        ts = str(int(T0))
        sig = P.sign(KEY, ts, "/api/partner/inspect", body)
        self.assertTrue(P.signed(KEY, ts, "/api/partner/inspect", body, sig, T0))
        self.assertTrue(P.signed(KEY, ts, "/api/partner/inspect", body, sig.upper(), T0 + 60))
        self.assertFalse(P.signed(KEY, ts, "/api/partner/reserve", body, sig, T0))           # (another call)
        self.assertFalse(P.signed(KEY, ts, "/api/partner/inspect", body + b" ", sig, T0))    # (another body)
        self.assertFalse(P.signed(b"x" * 32, ts, "/api/partner/inspect", body, sig, T0))     # (another key)
        self.assertFalse(P.signed(KEY, ts, "/api/partner/inspect", body, sig, T0 + P.SIGN_WINDOW_S + 1))      # (an old call)
        self.assertFalse(P.signed(KEY, None, "/api/partner/inspect", body, sig, T0))
        self.assertFalse(P.signed(KEY, ts, "/api/partner/inspect", body, None, T0))
        with self.assertRaises(ValueError):
            P.Partner(self.ld.db, self.shop, b"short")


class LobbyPartnerTest(unittest.TestCase):
    """the whole way through a lobby: the member's login on /enlazar, the one-use code, the partner's signed calls"""

    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        db = os.path.join(self.tmp, "ladder.db")
        ld = LD.Ladder(db, open_signup=True)
        self.pid, self.akey = b"A" * 16, b"\x07" * 32
        acc, why = ld.identify(self.pid, "Ana", key=self.akey, machine=b"m" * 16, ip="10.0.1.5")
        self.assertIsNotNone(acc, why)
        S.Shop(ld.db, None, lobby=False).give(acc, 100)
        ld.db.close()
        keyfile = os.path.join(self.tmp, "partner.key")
        with open(keyfile, "w") as f:
            f.write(KEY.hex())
        self.port, self.sport = free_port(), free_tcp_port()
        self.p = subprocess.Popen([sys.executable, "-u", os.path.join(HERE, "ssbu_lobby.py"), "--bind", "127.0.0.1", "--port", str(self.port),
                                   "--stats", "0", "--status-port", str(self.sport), "--ladder-db", db, "--ladder-open",
                                   "--partner-key", keyfile, "--partner-callback", "https://partner.invalid/api/predictions/callback"],
                                  stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        for _ in range(100):
            try:
                socket.create_connection(("127.0.0.1", self.sport), 0.2).close()
                break
            except OSError:
                time.sleep(0.05)

    def tearDown(self):
        self.p.kill()
        self.p.wait()
        self.p.stdout.close()

    def post(self, path, a, headers=None, raw=None):
        body = raw if raw is not None else json.dumps(a).encode()
        req = urllib.request.Request("http://127.0.0.1:%d%s" % (self.sport, path), data=body, method="POST",
                                     headers=dict({"Content-Type": "application/json"}, **(headers or {})))
        try:
            with urllib.request.urlopen(req, timeout=10) as r:
                return r.status, json.loads(r.read())
        except urllib.error.HTTPError as e:
            out = e.code, json.loads(e.read() or b"{}")
            e.close()
            return out

    def call(self, name, a, key=KEY, ts=None):
        path, body = "/api/partner/" + name, json.dumps(a).encode()
        ts = str(int(time.time())) if ts is None else ts
        return self.post(path, None, {"X-Partner-Time": ts, "X-Partner-Sign": P.sign(key, ts, path, body)}, raw=body)

    def test_the_whole_way(self):
        with urllib.request.urlopen("http://127.0.0.1:%d/enlazar?state=%s" % (self.sport, STATE), timeout=10) as r:
            page = r.read().decode()
        self.assertIn("Enlazar tu cuenta con FGC HN", page)
        self.assertIn("function codeBytes", page)
        # the member's browser: logs in with its key (never sent), says yes, gets the partner's address with a code
        _, n = self.post("/api/nonce", {})
        proof = hmac.new(self.akey, n["nonce"].encode(), hashlib.sha256).hexdigest()
        _, lg = self.post("/api/login", {"id": self.pid.hex(), "nonce": n["nonce"], "proof": proof})
        self.assertEqual(lg.get("name"), "Ana", lg)
        _, bad = self.post("/api/partner_link", {"state": "short"}, {"Authorization": "Bearer " + lg["token"]})
        self.assertIn("error", bad)
        _, ln = self.post("/api/partner_link", {"state": STATE}, {"Authorization": "Bearer " + lg["token"]})
        url = urllib.parse.urlsplit(ln["url"])
        self.assertEqual((url.scheme, url.netloc, url.path), ("https", "partner.invalid", "/api/predictions/callback"))
        q = urllib.parse.parse_qs(url.query)
        self.assertEqual(q["state"], [STATE])
        _, again = self.post("/api/partner_link", {"state": STATE}, {"Authorization": "Bearer " + lg["token"]})
        self.assertIn("error", again)                              # (that login was only for this)
        # the partner's server: not without its signature
        self.assertEqual(self.post("/api/partner/exchange", {"code": q["code"][0], "state": STATE})[0], 401)
        self.assertEqual(self.call("exchange", {"code": q["code"][0], "state": STATE}, key=b"x" * 32)[0], 401)
        self.assertEqual(self.call("exchange", {"code": q["code"][0], "state": STATE}, ts=str(int(time.time()) - 600))[0], 401)
        code, ex = self.call("exchange", {"code": q["code"][0], "state": STATE})
        self.assertEqual((code, ex.get("name"), ex.get("linked")), (200, "Ana", True), ex)
        self.assertEqual(self.call("exchange", {"code": q["code"][0], "state": STATE})[1], {"error": "bad_code"})
        sub = ex["subject"]
        self.assertEqual(self.call("balance", {"subject": sub})[1]["available"], 100)
        r = {"op": "reserve:demo-pick-17:v1", "subject": sub, "market": "demo-set-8:winner:v1", "pick": "demo-pick-17", "amount": 10}
        self.assertEqual(self.call("reserve", r)[1]["state"], "held")
        self.assertTrue(self.call("reserve", r)[1]["repeated"])
        self.assertEqual(self.call("balance", {"subject": sub})[1]["available"], 90)
        st = self.call("settle", {"op": "settle:demo-set-8:v1", "market": "demo-set-8:winner:v1", "revision": "r1",
                                  "items": [{"reservation": r["op"], "credit": 10}]})[1]
        self.assertEqual((st["state"], st["paid"]), ("settled", 10))
        self.assertEqual(self.call("balance", {"subject": sub})[1], dict(self.call("balance", {"subject": sub})[1], available=100, held=0))
        self.assertEqual(self.call("nope", {})[1], {"error": "not_found"})
        self.assertEqual(self.post("/api/partner/inspect", None, {"X-Partner-Time": "x", "X-Partner-Sign": "y"}, raw=b"{")[0], 401)


class LobbyWithoutPartnerTest(unittest.TestCase):
    def test_off_without_the_key(self):
        port, sport = free_port(), free_tcp_port()
        p = subprocess.Popen([sys.executable, "-u", os.path.join(HERE, "ssbu_lobby.py"), "--bind", "127.0.0.1", "--port", str(port),
                              "--stats", "0", "--status-port", str(sport)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        try:
            for _ in range(100):
                try:
                    socket.create_connection(("127.0.0.1", sport), 0.2).close()
                    break
                except OSError:
                    time.sleep(0.05)
            for path, data in (("/enlazar", None), ("/api/partner/balance", b"{}")):
                try:
                    urllib.request.urlopen(urllib.request.Request("http://127.0.0.1:%d%s" % (sport, path), data=data), timeout=10).close()
                    code = 200
                except urllib.error.HTTPError as e:
                    code = e.code
                    e.close()
                self.assertEqual(code, 404, path)
        finally:
            p.kill()
            p.wait()
            p.stdout.close()


if __name__ == "__main__":
    unittest.main()
