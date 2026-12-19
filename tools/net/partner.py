#!/usr/bin/env python3
"""A partner site's door to the accounts and the SotoCoins (2026-12-18; owner: "aprobadas todas las decisiones, esto no deja
de ser dinero de mentira"). The first partner is the FGC HN rankings site: its "Predicciones" page lets a member of the club
say who wins a tournament set, for free or with SotoCoins set aside. That site keeps the sets, the picks and the results;
this file only says WHO a visitor is and moves the coins it is told to, safely. Off unless the lobby starts with
--partner-key.

COINS NEVER TOUCH REAL MONEY (shop.py): nothing here buys, sells or cashes them. Coins won here are coins like any other.

WHO. A member links its account on OUR page (/enlazar: it logs in there as on /tournaments, the account's key never
leaves its browser and is never typed on the partner's site). The page gets a one-use code (LINK_CODE_S seconds) bound to
the partner's own `state`; the partner's server changes it for the member's SUBJECT: HMAC(key, account), the same for an
account every time, and never the account's id. A subject's link can be ended (unlink): no new coins are set aside for it;
what is set aside is still given back or paid.

COINS. Every movement is a row of shop.py's coin_ledger (a balance is the sum of the rows), so coins set aside are out
of the balance at once:
  reserve   -amount  reason pred_hold    ref = the reserve's op id (the reservation's id)
  release   +amount  reason pred_return  ref = the reservation
  settle    +credit  reason pred_win     ref = the reservation; the whole market in ONE operation, and the credits never
                                         add up to more than what was set aside in it (nothing is made out of thin air)
  correct   +/-      reason pred_fix     ref = the correction's op id + the subject; never more than what the settlement
                                         left over; a debit an account cannot pay: nothing is applied, state "review"

ONCE ONLY. Every writing call names an `op` (the partner's own id of it). partner_ops keeps the op, a fingerprint of what
was asked and the answer, written in the same transaction as the coins: the same op with the same request gives the same
answer again and moves nothing; the same op with another request is refused ("op_reused"). inspect tells a lost answer.
Answers that depend on the moment (paused, an unknown reservation, a bad request) are not kept: the call can be made again.

THE CALLS are signed by the partner's server: X-Partner-Time (unix seconds, within SIGN_WINDOW_S of ours) and
X-Partner-Sign = hex HMAC-SHA256(key, time + "\\n" + path + "\\n" + body). A call repeated inside the window changes
nothing (once only, above).

Python 3.8+, standard library only. No game content."""
import hashlib
import hmac
import json
import os
import re
import secrets
import time

CURRENCY = "SotoCoin"
STAKE_MIN, STAKE_MAX = 1, 1000    # coins set aside by one reservation (as a moneymatch's stake: shop.py MM_MAX)
HELD_MAX = 5000                   # coins one account has set aside here at a time, at most
SETTLE_MOST = 2000                # reservations of one market
FIX_MOST = 200                    # accounts in one correction
LINK_CODE_S = 120.0               # a link code is changed for its subject within this many seconds
LINK_CODES_MOST = 1000
SIGN_WINDOW_S = 120.0
BODY_MOST = 256 * 1024            # a call's body (a settlement of SETTLE_MOST reservations fits)
ID_RE = re.compile(r"^[A-Za-z0-9_.:\-]{1,96}$")
STATE_RE = re.compile(r"^[A-Za-z0-9_\-]{16,128}$")

SCHEMA = """
CREATE TABLE IF NOT EXISTS partner_links (subject TEXT PRIMARY KEY, account BLOB NOT NULL UNIQUE, created REAL NOT NULL, ended REAL);
CREATE TABLE IF NOT EXISTS partner_ops (op TEXT PRIMARY KEY, fp TEXT NOT NULL, kind TEXT NOT NULL, state TEXT NOT NULL,
    ref TEXT, result TEXT NOT NULL, at REAL NOT NULL);
CREATE TABLE IF NOT EXISTS partner_holds (op TEXT PRIMARY KEY, account BLOB NOT NULL, market TEXT NOT NULL, pick TEXT NOT NULL,
    amount INTEGER NOT NULL CHECK (amount > 0), state TEXT NOT NULL, made REAL NOT NULL, closed REAL, closed_by TEXT);
CREATE INDEX IF NOT EXISTS partner_holds_market ON partner_holds (market, state);
CREATE INDEX IF NOT EXISTS partner_holds_account ON partner_holds (account, state);
"""


class Refused(Exception):
    """a call not done, and not kept: `code` is told to the partner, who may call again"""

    def __init__(self, code):
        Exception.__init__(self, code)
        self.code = code


def sign(key, ts, path, body):
    """X-Partner-Sign of a call (hex)"""
    return hmac.new(key, ("%s\n%s\n" % (ts, path)).encode() + body, hashlib.sha256).hexdigest()


def signed(key, ts, path, body, sig, now):
    """is this call the partner's (its key) and of now?"""
    try:
        t = int(str(ts))
    except (TypeError, ValueError):
        return False
    if abs(now - t) > SIGN_WINDOW_S or not isinstance(sig, str):
        return False
    return hmac.compare_digest(sign(key, str(ts), path, body), sig.strip().lower())


def fingerprint(kind, a):
    return hashlib.sha256((kind + "\n" + json.dumps(a, sort_keys=True, separators=(",", ":"), ensure_ascii=True)).encode()).hexdigest()


def an_id(v):
    if not isinstance(v, str) or not ID_RE.match(v):
        raise Refused("bad_request")
    return v


def an_int(v, lo, hi):
    if isinstance(v, bool) or not isinstance(v, int) or not lo <= v <= hi:
        raise Refused("bad_request")
    return v


class Partner:
    """Over the ladder's open sqlite connection and its Shop (shop.py). Single writer: the lobby's loop."""

    def __init__(self, db, shop, key, now=time.time, log=None, pause_file=None):
        if not key or len(key) < 32:
            raise ValueError("the partner key is too short (32 bytes or more)")
        self.db, self.shop, self.key, self.now = db, shop, bytes(key), now
        self.log = log or (lambda s: None)
        self.pause_file = pause_file      # a file that exists: no new coins are set aside (the rest keeps working)
        self.codes = {}                   # link code -> (account, state, until): memory only
        self.db.executescript(SCHEMA)
        self.db.commit()

    # ---- who
    def subject_of(self, acc):
        return "s_" + hmac.new(self.key, b"subject\n" + bytes(acc), hashlib.sha256).hexdigest()[:32]

    def live(self, acc):
        """the account acc is today: itself, or the one it was merged into (ladder.py merge: its id is an alias then)"""
        acc = bytes(acc)
        if self.db.execute("SELECT 1 FROM players WHERE id = ?", (acc,)).fetchone():
            return acc
        row = self.db.execute("SELECT account FROM aliases WHERE id = ?", (acc,)).fetchone()
        return bytes(row[0]) if row else acc

    def account_of(self, subject, active=True):
        """the account of a subject (active: only while its link is on); None when there is none"""
        if not isinstance(subject, str):
            return None
        row = self.db.execute("SELECT account, ended FROM partner_links WHERE subject = ?", (subject,)).fetchone()
        if row is None or (active and row[1] is not None):
            return None
        return self.live(row[0])

    def name_of(self, acc):
        row = self.db.execute("SELECT name, banned FROM players WHERE id = ?", (acc,)).fetchone()
        return (None, True) if row is None else (row[0], bool(row[1]))

    def link_code(self, acc, state):
        """(our page, the member logged in and said yes) -> the one-use code the partner's server changes for the subject"""
        if not isinstance(state, str) or not STATE_RE.match(state):
            raise Refused("bad_state")
        t = self.now()
        self.codes = {c: v for c, v in self.codes.items() if v[2] > t}
        if len(self.codes) >= LINK_CODES_MOST:
            raise Refused("busy")
        code = secrets.token_urlsafe(24)
        self.codes[code] = (bytes(acc), state, t + LINK_CODE_S)
        return code

    def exchange(self, a):
        """{"code", "state"} -> {"subject", "name", "linked"}: once, within LINK_CODE_S, with the state the code was made for"""
        v = self.codes.pop(a.get("code") if isinstance(a.get("code"), str) else "", None)
        if v is None or v[2] <= self.now() or not isinstance(a.get("state"), str) or not hmac.compare_digest(v[1], a["state"]):
            raise Refused("bad_code")
        acc = self.live(v[0])
        name, banned = self.name_of(acc)
        if name is None or banned:
            raise Refused("no_account")
        sub = self.subject_of(acc)
        row = self.db.execute("SELECT ended FROM partner_links WHERE subject = ?", (sub,)).fetchone()
        with self.db:
            if row is None:
                self.db.execute("INSERT INTO partner_links (subject, account, created) VALUES (?, ?, ?)", (sub, acc, self.now()))
            elif row[0] is not None:
                self.db.execute("UPDATE partner_links SET ended = NULL WHERE subject = ?", (sub,))
        self.log("partner: %s linked its account" % name)
        return {"subject": sub, "name": name, "linked": row is None or row[0] is not None}

    def unlink(self, a):
        """{"subject"}: the link ends (no new coins set aside for it); what is set aside stays until released or settled"""
        sub = an_id(a.get("subject"))
        with self.db:
            n = self.db.execute("UPDATE partner_links SET ended = ? WHERE subject = ? AND ended IS NULL", (self.now(), sub)).rowcount
        return {"subject": sub, "linked": False, "changed": bool(n), "held": self.held_of_subject(sub)}

    # ---- reading
    def held(self, acc):
        return self.db.execute("SELECT COALESCE(SUM(amount), 0) FROM partner_holds WHERE account = ? AND state = 'held'", (acc,)).fetchone()[0]

    def held_of_subject(self, sub):
        acc = self.account_of(sub, active=False)
        return 0 if acc is None else self.held(acc)

    def balance(self, a):
        """{"subject"} -> what it can use now (coins set aside are out of it already) and what it has set aside here"""
        acc = self.account_of(a.get("subject"))
        if acc is None:
            raise Refused("not_linked")
        name, banned = self.name_of(acc)
        if name is None or banned:
            raise Refused("no_account")
        return {"subject": a["subject"], "name": name, "available": int(self.shop.balance(acc)), "held": int(self.held(acc)),
                "currency": CURRENCY, "at": int(self.now())}

    def inspect(self, a):
        """{"op"} -> what became of a call (a lost answer); {"reservation"} -> a reservation's state. Unknown is said so:
        it is not a refusal"""
        if "reservation" in a:
            rid = an_id(a.get("reservation"))
            row = self.db.execute("SELECT market, pick, amount, state, closed_by FROM partner_holds WHERE op = ?", (rid,)).fetchone()
            if row is None:
                return {"reservation": rid, "known": False}
            return {"reservation": rid, "known": True, "market": row[0], "pick": row[1], "amount": row[2], "state": row[3], "closed_by": row[4]}
        op = an_id(a.get("op"))
        row = self.db.execute("SELECT kind, state, fp, result, at FROM partner_ops WHERE op = ?", (op,)).fetchone()
        if row is None:
            return {"op": op, "known": False}
        return {"op": op, "known": True, "kind": row[0], "state": row[1], "fingerprint": row[2], "result": json.loads(row[3]), "at": int(row[4])}

    # ---- once only
    def seen(self, op, kind, a):
        """the kept answer of op when it was done with this same request; None: not done yet. Another request: refused"""
        row = self.db.execute("SELECT fp, result FROM partner_ops WHERE op = ?", (op,)).fetchone()
        if row is None:
            return None
        if not hmac.compare_digest(row[0], fingerprint(kind, a)):
            raise Refused("op_reused")
        out = json.loads(row[1])
        out["repeated"] = True
        return out

    def keep(self, op, kind, a, out, ref=None):
        """the answer of op, kept (inside the caller's transaction)"""
        self.db.execute("INSERT INTO partner_ops (op, fp, kind, state, ref, result, at) VALUES (?, ?, ?, ?, ?, ?, ?)",
                        (op, fingerprint(kind, a), kind, out["state"], ref, json.dumps(out, sort_keys=True), self.now()))
        return out

    def paused(self):
        return bool(self.pause_file) and os.path.exists(self.pause_file)

    # ---- coins
    def reserve(self, a):
        """{"op", "subject", "market", "pick", "amount"}: amount coins of the subject set aside for its pick"""
        op, market, pick = an_id(a.get("op")), an_id(a.get("market")), an_id(a.get("pick"))
        sub, amount = an_id(a.get("subject")), an_int(a.get("amount"), STAKE_MIN, STAKE_MAX)
        got = self.seen(op, "reserve", a)
        if got is not None:
            return got
        if self.paused():
            raise Refused("paused")
        acc = self.account_of(sub)
        why = None
        if acc is None:
            why = "not_linked"
        else:
            name, banned = self.name_of(acc)
            if name is None or banned:
                why = "no_account"
            elif self.held(acc) + amount > HELD_MAX:
                why = "limit"
            elif self.shop.balance(acc) < amount:
                why = "insufficient"
        with self.db:
            if why:
                return self.keep(op, "reserve", a, {"op": op, "state": "rejected", "why": why,
                                                    "available": int(self.shop.balance(acc)) if acc is not None else 0})
            if not self.shop.move(acc, -amount, "pred_hold", op, "prediccion %s" % market):
                raise RuntimeError("the ledger already has pred_hold %s" % op)
            self.db.execute("INSERT INTO partner_holds (op, account, market, pick, amount, state, made) VALUES (?, ?, ?, ?, ?, 'held', ?)",
                            (op, acc, market, pick, amount, self.now()))
            return self.keep(op, "reserve", a, {"op": op, "state": "held", "reservation": op, "market": market, "pick": pick,
                                                "held": amount, "available": int(self.shop.balance(acc)), "currency": CURRENCY})

    def release(self, a):
        """{"op", "reservation", "reason"}: the coins of a reservation back to its account, once"""
        op, rid = an_id(a.get("op")), an_id(a.get("reservation"))
        reason = str(a.get("reason") or "")[:80]
        got = self.seen(op, "release", a)
        if got is not None:
            return got
        row = self.db.execute("SELECT account, amount, state, market FROM partner_holds WHERE op = ?", (rid,)).fetchone()
        if row is None:
            raise Refused("unknown_reservation")      # (its reserve may still be on its way: not kept)
        acc, amount, state, market = self.live(row[0]), row[1], row[2], row[3]
        with self.db:
            if state != "held":
                return self.keep(op, "release", a, {"op": op, "state": state, "reservation": rid, "amount": 0, "already": True}, rid)
            if not self.shop.move(acc, amount, "pred_return", rid, ("prediccion %s: %s" % (market, reason))[:120]):
                raise RuntimeError("the ledger already has pred_return %s" % rid)
            self.db.execute("UPDATE partner_holds SET state = 'released', closed = ?, closed_by = ? WHERE op = ?", (self.now(), op, rid))
            return self.keep(op, "release", a, {"op": op, "state": "released", "reservation": rid, "amount": amount, "already": False}, rid)

    def settle(self, a):
        """{"op", "market", "revision", "items": [{"reservation", "credit"}]}: the market is over. EVERY reservation still
        set aside in it is named, each with the coins its account gets (0: it lost), and the credits add up to the pool
        at most. All of it or none."""
        op, market, rev = an_id(a.get("op")), an_id(a.get("market")), an_id(a.get("revision"))
        items = a.get("items")
        if not isinstance(items, list) or len(items) > SETTLE_MOST:
            raise Refused("bad_request")
        got = self.seen(op, "settle", a)
        if got is not None:
            return got
        want = {}
        for it in items:
            if not isinstance(it, dict):
                raise Refused("bad_request")
            rid = an_id(it.get("reservation"))
            if rid in want:
                raise Refused("bad_request")
            want[rid] = an_int(it.get("credit"), 0, SETTLE_MOST * STAKE_MAX)
        held = {r[0]: (self.live(r[1]), r[2]) for r in self.db.execute(
            "SELECT op, account, amount FROM partner_holds WHERE market = ? AND state = 'held'", (market,))}
        pool, paid = sum(v[1] for v in held.values()), sum(want.values())
        why = None
        if set(want) - set(held):
            why = "not_held"              # (a reservation of another market, released, settled before, or never made)
        elif set(held) - set(want):
            why = "incomplete"            # (the market has coins set aside that the settlement does not name)
        elif paid > pool:
            why = "over_pool"
        with self.db:
            if why:
                bad = sorted((set(want) - set(held)) or (set(held) - set(want)))[:20]
                return self.keep(op, "settle", a, {"op": op, "state": "rejected", "why": why, "market": market, "pool": pool,
                                                   "credits": paid, "reservations": bad}, market)
            for rid, credit in want.items():
                if credit and not self.shop.move(held[rid][0], credit, "pred_win", rid, "prediccion %s" % market):
                    raise RuntimeError("the ledger already has pred_win %s" % rid)
            self.db.execute("UPDATE partner_holds SET state = 'settled', closed = ?, closed_by = ? WHERE market = ? AND state = 'held'",
                            (self.now(), op, market))
            self.log("partner: market %s settled (%d reservations, pool %d, paid %d)" % (market, len(want), pool, paid))
            return self.keep(op, "settle", a, {"op": op, "state": "settled", "market": market, "revision": rev, "reservations": len(want),
                                               "pool": pool, "paid": paid, "remainder": pool - paid, "currency": CURRENCY}, market)

    def correct(self, a):
        """{"op", "settlement", "reason", "items": [{"subject", "delta"}]}: a settled market's result changed. The deltas
        add up to what the settlement (and its earlier corrections) left over at most. An account that cannot pay its
        debit: nothing is applied, state "review" (the owner decides)."""
        op, sop = an_id(a.get("op")), an_id(a.get("settlement"))
        items = a.get("items")
        if not isinstance(items, list) or not items or len(items) > FIX_MOST:
            raise Refused("bad_request")
        got = self.seen(op, "correct", a)
        if got is not None:
            return got
        row = self.db.execute("SELECT kind, state, result FROM partner_ops WHERE op = ?", (sop,)).fetchone()
        if row is None or row[0] != "settle" or row[1] != "settled":
            raise Refused("unknown_settlement")
        st = json.loads(row[2])
        deltas = {}
        for it in items:
            if not isinstance(it, dict):
                raise Refused("bad_request")
            sub = an_id(it.get("subject"))
            d = an_int(it.get("delta"), -st["pool"], st["pool"])
            if sub in deltas or d == 0:
                raise Refused("bad_request")
            deltas[sub] = d
        spent = sum(json.loads(r[0]).get("net", 0) for r in self.db.execute(
            "SELECT result FROM partner_ops WHERE kind = 'correct' AND state = 'corrected' AND ref = ?", (sop,)))
        net = sum(deltas.values())
        accs = {sub: self.account_of(sub, active=False) for sub in deltas}
        why = None
        if any(v is None for v in accs.values()):
            why, state = "unknown_subject", "rejected"
        elif net > st["remainder"] - spent:
            why, state = "over_pool", "rejected"
        elif any(d < 0 and self.shop.balance(accs[sub]) < -d for sub, d in deltas.items()):
            why, state = "cannot_pay", "review"
        with self.db:
            if why:
                if state == "review":
                    self.log("partner: correction %s of %s waits for the owner (an account cannot pay its debit)" % (op, sop))
                return self.keep(op, "correct", a, {"op": op, "state": state, "why": why, "settlement": sop}, sop)
            for sub, d in deltas.items():
                if not self.shop.move(accs[sub], d, "pred_fix", "%s:%s" % (op, sub), ("correccion %s: %s" % (st["market"], str(a.get("reason") or "")))[:120]):
                    raise RuntimeError("the ledger already has pred_fix %s:%s" % (op, sub))
            self.log("partner: settlement %s corrected (%d accounts, net %d)" % (sop, len(deltas), net))
            return self.keep(op, "correct", a, {"op": op, "state": "corrected", "settlement": sop, "accounts": len(deltas), "net": net}, sop)

    # ---- the door
    CALLS = ("exchange", "unlink", "balance", "inspect", "reserve", "release", "settle", "correct")

    def handle(self, call, a):
        """one signed call (the lobby checked its signature): -> its answer, or {"error": code}"""
        if call not in self.CALLS or not isinstance(a, dict):
            return {"error": "not_found"}
        try:
            return getattr(self, call)(a)
        except Refused as e:
            return {"error": e.code}
