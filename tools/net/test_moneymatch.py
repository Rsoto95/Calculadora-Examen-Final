#!/usr/bin/env python3
"""SotoCoins through ssbu_lobby.py over UDP (3.5, 2026-12-10): a moneymatch in the Ranked Room (HALL ops 15..18 and the
"MM" block: offer, accept, the ladder-kind set played with its stake held, the pot to the winner), one cancelled before
its first game (both stakes back), and the shop (SHOP / SHOP_STATE: the week, buying, equipping; the files over HTTP).
    python tools/net/test_moneymatch.py        (standard library only)"""
import json
import os
import sqlite3
import struct
import sys
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
os.environ["SSBU_LADDER_GONE_FOR"] = "1"
os.environ["SSBU_MONEY_NOSHOW"] = "4"                               # (2026-12-12: a moneymatch nobody comes to: cancelled in 4 s)
os.environ["SSBU_SET_LEAVE_AFTER"] = "1"
import ssbu_lobby as L  # noqa: E402
import shop as S  # noqa: E402
import test_ladder_queue as Q  # noqa: E402


def hall(f, op, arg=0, extra=b""):
    f.tx(L.HALL, struct.pack(">QBI", f.cookie, op, arg) + b"SMASH" + struct.pack(">II", 0, 0) + extra)


def mm(f, secs=1.0):
    """the newest HALL_STATE's "MM" block"""
    end, last = time.time() + secs, None
    while time.time() < end:
        try:
            last = f.rx(L.HALL_STATE, 0.1)
        except AssertionError:
            pass
    assert last is not None, "no HALL_STATE"
    o = last.rfind(b"MM")
    bal, held, n = struct.unpack_from(">IIB", last, o + 2)
    o += 11
    offers = [struct.unpack_from(">IBHB", last, o + 8 * k) for k in range(n)]
    o += 8 * n
    mine = struct.unpack_from(">IBHB", last, o)
    o += 8
    ml = last[o + 1]
    msg = last[o + 2:o + 2 + ml].decode("utf-8")
    act = struct.unpack_from(">IBH", last, o + 2 + ml)
    return {"balance": bal, "held": held, "offers": offers, "mine": mine, "msg": msg, "active": act}


class MoneymatchTest(Q.LadderQueueTest):
    test_a_ladder_set = test_leave_the_queue_and_tournament_players = test_a_player_leaves = None
    test_link_cut_both_on_the_lobby_nobody_blamed = test_disconnect_after_two_minutes_loses = None
    for _n in [k for k in dir(Q.LadderQueueTest) if k.startswith("test_")]:
        locals()[_n] = None

    def db_do(self, sql, args=()):
        db = sqlite3.connect(self.db)
        try:
            db.execute(sql, args)
            db.commit()
        finally:
            db.close()

    def acc(self, name):
        db = sqlite3.connect(self.db)
        try:
            return bytes(db.execute("SELECT id FROM players WHERE name = ?", (name,)).fetchone()[0])
        finally:
            db.close()

    def balance(self, name):
        db = sqlite3.connect(self.db)
        try:
            return db.execute("SELECT COALESCE(SUM(delta), 0) FROM coin_ledger WHERE account = ?", (self.acc(name),)).fetchone()[0]
        finally:
            db.close()

    def ready_player(self, name, coins=1000):
        f = self.fake(name)
        a = self.acc(name)
        self.db_do("INSERT INTO coin_ledger (account, delta, reason, ref, at) VALUES (?, ?, 'admin', 'test', 0)", (a, coins))
        for k in range(S.MM_MIN_GAMES):
            self.db_do("INSERT INTO games (seed, at, state, p1, p2, winner) VALUES (?, 0, 'ok', ?, ?, 0)", (hash(name) % 100000 * 100 + k, a, b"Z" * 16))
        self.db_do("INSERT OR REPLACE INTO homes (account, net, seen) VALUES (?, ?, 0)", (a, os.urandom(16)))
        hall(f, L.H_STAY)
        return f

    def offer(self, a, b, bo=3, coins=200):
        hall(a, L.H_MONEY, b.ip, bytes((bo,)) + struct.pack(">H", coins))
        return mm(b)

    def test_moneymatch_paid(self):
        a, b = self.ready_player("Rober"), self.ready_player("napky")
        v = self.offer(a, b, 3, 200)
        self.assertEqual([(x[0], x[1], x[2]) for x in v["offers"]], [(a.ip, 3, 200)], "".join(self.lines[-10:]))
        self.assertIn("te reta", v["msg"])
        self.assertEqual(mm(a)["mine"][:3], (b.ip, 3, 200))
        hall(b, L.H_MONEY_ACCEPT, a.ip)
        v = mm(b)
        self.assertEqual((v["balance"], v["held"]), (800, 200))
        self.assertEqual(v["active"], (a.ip, 3, 200))
        _, va = a.view(0)
        self.assertIn("lk", va, "".join(self.lines[-20:]))
        self.assertEqual(va["round"], ["W", "1", "3"])
        self.assertEqual(va["f"][0], va["mt"][0], va)    # (2026-12-13) the set is the tournament looked at: the game shows it
        hall(b, L.H_MONEY_ACCEPT, a.ip)                  # the accept again: no "could not accept"
        self.assertNotIn("no pudo aceptar", mm(a, 0.3)["msg"])
        self.assertNotIn("vencio", mm(b, 0.3)["msg"])
        self.play_set([a, b], "napky")
        self.assertEqual((self.balance("Rober"), self.balance("napky")), (800, 1200))
        hall(a, L.H_STAY)
        self.assertIn("Perdiste", mm(a)["msg"])

    def test_bo5_cancelled_before_the_first_game(self):
        a, b = self.ready_player("Rober"), self.ready_player("napky")
        self.offer(a, b, 5, 300)
        hall(b, L.H_MONEY_ACCEPT, a.ip)
        _, va = a.view(0)
        self.assertEqual(va["round"], ["W", "1", "5"])
        self.assertEqual(self.balance("Rober"), 700)
        b.tx(L.LEAVE, struct.pack(">Q", b.cookie))                  # (napky closes the game before game 1)
        time.sleep(2.0)
        a.view(0)
        self.assertEqual((self.balance("Rober"), self.balance("napky")), (1000, 1000), "".join(self.lines[-20:]))

    def test_nobody_plays_it_both_are_free_again(self):
        """(2026-12-12, Chino / Hitboy: the set stayed for 24 minutes and the Ranked Room refused both) nobody comes to the
        set: it is cancelled at its no-show time, the stakes go back, and the Ranked Room takes the players again"""
        a, b = self.ready_player("Rober"), self.ready_player("napky")
        self.offer(a, b, 5, 300)
        hall(b, L.H_MONEY_ACCEPT, a.ip)
        hall(a, L.H_SIT, 1)                                         # (its set waits: no station meanwhile, and it is told how long)
        self.assertIn("se cancela solo en", mm(a, 0.6)["msg"], "".join(self.lines[-20:]))
        time.sleep(5.0)
        hall(a, L.H_STAY)
        v = mm(a)
        self.assertIn("te devolvimos", v["msg"], "".join(self.lines[-20:]))
        self.assertEqual((self.balance("Rober"), self.balance("napky")), (1000, 1000))
        self.assertEqual(v["active"][0], 0)
        self.assertIn("no-show of both: the match is cancelled", "".join(self.lines))

    def test_a_player_cancels_it(self):
        a, b = self.ready_player("Rober"), self.ready_player("napky")
        self.offer(a, b, 3, 200)
        hall(b, L.H_MONEY_ACCEPT, a.ip)
        mm(b, 0.3)
        _, v = a.view(0, L.T_LEAVE_SET)                             # (not in its first second: no dodging a set just made)
        time.sleep(1.2)
        a.view(0, L.T_LEAVE_SET)
        time.sleep(0.5)
        self.assertEqual((self.balance("Rober"), self.balance("napky")), (1000, 1000), "".join(self.lines[-20:]))
        self.assertIn("cancelled it before its first game", "".join(self.lines))

    def test_decline_and_rules(self):
        a, b = self.ready_player("Rober"), self.ready_player("napky", coins=100)
        v = self.offer(a, b, 3, 200)
        self.assertEqual(v["offers"], [])
        self.assertIn("Tu rival no tiene 200", mm(a)["msg"])
        v = self.offer(a, b, 3, 100)
        hall(b, L.H_MONEY_DECLINE, a.ip)
        self.assertIn("rechazo", mm(a)["msg"])
        self.assertEqual(self.balance("Rober"), 1000)

    def shop_op(self, f, op, arg=0, txt=b"", seq=[0]):
        if op != L.SH_LOOK:
            seq[0] += 1
        f.tx(L.SHOP, struct.pack(">QHBI", f.cookie, seq[0], op, arg) + txt + b"\0")
        parts, end = {}, time.time() + 1.0
        while time.time() < end:
            try:
                b = f.rx(L.SHOP_STATE, 0.1)
            except AssertionError:
                continue
            _, i, n, ver = struct.unpack_from(">HBBI", b)
            parts.setdefault(ver, {})[i] = (n, b[8:])
        ver = max(v for v, p in parts.items() if len(p) == next(iter(p.values()))[0])
        return b"".join(parts[ver][i][1] for i in sorted(parts[ver])).decode().splitlines()

    def test_shop(self):
        sd = os.path.join(os.path.dirname(self.db), "shop")
        blob = S.pack_files([("fighter/mario/model/body/c04/def_mario_001_col.nutexb", b"\x01" * 64)])
        items = []
        for i in range(1, 4):
            with open(os.path.join(sd, "items", "%d.skn" % i), "wb") as f:
                f.write(blob)
            items.append({"id": i, "fighter": "mario", "slot": 4, "name": "Verde %d" % i, "author": "Polar_PT", "link": "https://gamebanana.com/mods/352802",
                          "rarity": "rara", "size": len(blob), "sha256": S.sha256_hex(blob)})
        with open(os.path.join(sd, "catalog.json"), "w") as f:
            json.dump({"items": items}, f)
        a = self.ready_player("Rober", coins=700)
        lines = self.shop_op(a, L.SH_LOOK)
        self.assertEqual(lines[0], "bal 700 0")
        its = [l for l in lines if l.startswith("it ")]
        self.assertEqual(len(its), 3)
        lines = self.shop_op(a, L.SH_BUY, 2)
        self.assertIn("msg Compraste Verde 2. Equipala en el Casillero.", lines)
        self.assertEqual(lines[0], "bal 100 0")
        lines = self.shop_op(a, L.SH_EQUIP, 2, b"mario")
        self.assertIn("eq mario 2", lines)
        self.assertEqual(self.get("/shop/item/2.skn"), blob)
        self.assertEqual([x["id"] for x in json.loads(self.get("/shop.json"))["items"]].count(2), 1)


if __name__ == "__main__":
    unittest.main()
