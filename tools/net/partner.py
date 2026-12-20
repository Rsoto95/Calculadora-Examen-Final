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

WEB ACCOUNTS (2026-12-18, owner: "que la persona pueda crear una cuenta de sotosmash desde la pagina de rankings con usuario
y contrasena ... y un boton dentro del juego de Link account"). Someone without the game makes an account on the partner's
page: a user name and a password (register), WEB_COINS coins to start with, no place on the ladder, one account for a device (its browser's fingerprint) and WEB_PER_IP for an address. The partner's server
sends both in its signed call; only a salted scrypt of the password is kept, and it is never logged. Later, with the game:
F1 > Online > Link account sends that user name and password to the lobby's own /api/link_web with the game account's
proof (link_web): the web account's coins and coins set aside become the game account's, for good. One web account for a
game account, one game account for a web account. The web account's subject stays the same and is the game account from
then on. The scrypt is worked out OFF the lobby's thread (with_hash: it takes some 50 ms, a fight's relay must not wait).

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
WEB_COINS = 1000                  # coins a web account starts with (owner 2026-12-18)
WEB_PER_IP = 5                    # web accounts made from one address, ever (owner 2026-12-19: 5, a venue shares one address)
DEVICE_RE = re.compile(r"^[a-f0-9]{64}$")      # the browser's fingerprint, as the partner's page works it out: one account each, ever
WEB_PER_DAY = 200                 # web accounts made in a day, all addresses
WEB_PW_MIN, WEB_PW_MAX = 8, 128   # a password's length
WEB_FAILS, WEB_LOCK_S = 8, 900.0  # wrong passwords in a row -> the account takes no password for this long
USER_RE = re.compile(r"^[A-Za-z0-9_]{3,20}$")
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
CREATE TABLE IF NOT EXISTS web_users (username TEXT PRIMARY KEY, shown TEXT NOT NULL, salt BLOB NOT NULL, hash BLOB NOT NULL,
    account BLOB NOT NULL UNIQUE, created REAL NOT NULL, ip TEXT NOT NULL DEFAULT '', linked_to BLOB UNIQUE, linked_at REAL,
    fails INTEGER NOT NULL DEFAULT 0, locked_until REAL NOT NULL DEFAULT 0);
CREATE INDEX IF NOT EXISTS web_users_made ON web_users (created);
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


def pw_hash(password, salt):
    """what is kept of a password (scrypt, some 16 MB and 50 ms: see with_hash)"""
    return hashlib.scrypt(password.encode("utf-8"), salt=salt, n=1 << 14, r=8, p=1, dklen=32)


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
        if "device" not in [r[1] for r in self.db.execute("PRAGMA table_info(web_users)")]:      # (2026-12-19)
            self.db.execute("ALTER TABLE web_users ADD COLUMN device TEXT NOT NULL DEFAULT ''")
        self.db.commit()

    # ---- who
    def subject_of(self, acc):
        return "s_" + hmac.new(self.key, b"subject\n" + bytes(acc), hashlib.sha256).hexdigest()[:32]

    def live(self, acc):
        """the account acc is today: itself, or the one it was merged into (ladder.py merge: its id is an alias then)"""
        acc = bytes(acc)
        for _ in range(4):
            if self.db.execute("SELECT 1 FROM players WHERE id = ?", (acc,)).fetchone():
                return acc
            row = self.db.execute("SELECT account FROM aliases WHERE id = ?", (acc,)).fetchone() \
                or self.db.execute("SELECT linked_to FROM web_users WHERE account = ? AND linked_to IS NOT NULL", (acc,)).fetchone()
            if row is None:
                return acc
            acc = bytes(row[0])                  # (a web account linked to a game account that was merged later: once more)
        return acc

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
        if row is None:                          # a web account not linked to a game account yet: its user name
            row = self.db.execute("SELECT shown, 0 FROM web_users WHERE account = ? AND linked_to IS NULL", (acc,)).fetchone()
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

    # ---- web accounts
    def web_salt(self, username):
        """the salt of a user name's password; of a name nobody has: one that is the same every time (so that asking
        does not tell whether the name exists)"""
        u = username.lower() if isinstance(username, str) else ""
        row = self.db.execute("SELECT salt FROM web_users WHERE username = ?", (u,)).fetchone()
        return bytes(row[0]) if row else hmac.new(self.key, b"salt\n" + u.encode("utf-8", "replace"), hashlib.sha256).digest()[:16]

    def with_hash(self, a, on_loop, new=False):
        """(the web server's thread) a's password worked out here, off the lobby's thread: -> a with _salt and _hash in
        place of nothing (the password stays for the checks of its length). on_loop(fn) runs fn on the lobby's thread."""
        if not isinstance(a, dict) or not isinstance(a.get("password"), str) or not isinstance(a.get("username"), str) \
                or not WEB_PW_MIN <= len(a["password"]) <= WEB_PW_MAX or not USER_RE.match(a["username"]):
            return a
        salt = os.urandom(16) if new else on_loop(lambda: self.web_salt(a["username"]))
        return dict(a, _salt=salt, _hash=pw_hash(a["password"], salt))

    def hashed(self, a, salt):
        if isinstance(a.get("_salt"), bytes) and a["_salt"] == salt and isinstance(a.get("_hash"), bytes):
            return a["_hash"]
        return pw_hash(a["password"], salt)           # (a direct call, as the tests': worked out here)

    def web_fields(self, a):
        u, pw = a.get("username"), a.get("password")
        if not isinstance(u, str) or not USER_RE.match(u):
            raise Refused("bad_name")
        if not isinstance(pw, str) or not WEB_PW_MIN <= len(pw) <= WEB_PW_MAX:
            raise Refused("weak_password")
        return u, pw

    def register(self, a):
        """{"username", "password", "ip", "device"} -> {"subject", "name"}: a new web account with its WEB_COINS coins"""
        u, _ = self.web_fields(a)
        ip = a.get("ip") if isinstance(a.get("ip"), str) else ""
        ip, t = ip.strip()[:64], self.now()
        dev = a.get("device") if isinstance(a.get("device"), str) else ""
        if not ip or not DEVICE_RE.match(dev):
            raise Refused("bad_request")              # (the partner's server always says the visitor's address and device)
        if self.db.execute("SELECT 1 FROM web_users WHERE username = ?", (u.lower(),)).fetchone():
            raise Refused("name_taken")
        cand = self.player_named(u) is not None       # a player's name in the game (owner 2026-12-19): the web account is
                                                      # only a candidate for it, confirmed when THAT game account links it
        if self.db.execute("SELECT 1 FROM web_users WHERE device = ?", (dev,)).fetchone():
            raise Refused("device_used")              # (owner 2026-12-19: one account for a device)
        if self.db.execute("SELECT COUNT(*) FROM web_users WHERE ip = ?", (ip,)).fetchone()[0] >= WEB_PER_IP \
                or self.db.execute("SELECT COUNT(*) FROM web_users WHERE created > ?", (t - 86400.0,)).fetchone()[0] >= WEB_PER_DAY:
            raise Refused("too_many")
        salt = a["_salt"] if isinstance(a.get("_salt"), bytes) and len(a["_salt"]) == 16 else os.urandom(16)
        acc, sub = os.urandom(16), None
        with self.db:
            self.db.execute("INSERT INTO web_users (username, shown, salt, hash, account, created, ip, device) VALUES (?, ?, ?, ?, ?, ?, ?, ?)",
                            (u.lower(), u, salt, self.hashed(a, salt), acc, t, ip, dev))
            sub = self.subject_of(acc)
            self.db.execute("INSERT INTO partner_links (subject, account, created) VALUES (?, ?, ?)", (sub, acc, t))
            self.shop.move(acc, WEB_COINS, "web_welcome", u.lower(), "cuenta web")
        self.log("partner: web account %s made" % u)
        return {"subject": sub, "name": u, "created": True, "available": WEB_COINS, "currency": CURRENCY, "candidate": cand}

    def player_named(self, name):
        """the game account whose player has that name (any case), or None"""
        row = self.db.execute("SELECT id FROM players WHERE name = ?", (name,)).fetchone()
        return bytes(row[0]) if row else None

    def web_check(self, a):
        """the web account of a's user name and password -> its row (account, shown, linked_to); Refused otherwise.
        Wrong passwords in a row lock the account for a while (and that is kept)."""
        u, _ = self.web_fields(a)
        row = self.db.execute("SELECT salt, hash, account, shown, linked_to, fails, locked_until FROM web_users WHERE username = ?",
                              (u.lower(),)).fetchone()
        salt = bytes(row[0]) if row else self.web_salt(u)
        ok = hmac.compare_digest(self.hashed(a, salt), bytes(row[1]) if row else b"\0" * 32)
        if row is None:
            raise Refused("bad_login")
        if row[6] > self.now():
            raise Refused("locked")
        with self.db:
            if not ok:
                lock = row[5] + 1 >= WEB_FAILS
                self.db.execute("UPDATE web_users SET fails = ?, locked_until = ? WHERE username = ?",
                                (0 if lock else row[5] + 1, self.now() + WEB_LOCK_S if lock else 0, u.lower()))
            elif row[5]:
                self.db.execute("UPDATE web_users SET fails = 0 WHERE username = ?", (u.lower(),))
        if not ok:
            raise Refused("bad_login")
        return bytes(row[2]), row[3], (bytes(row[4]) if row[4] is not None else None)

    def login(self, a):
        """{"username", "password"} -> {"subject", "name"}: the web account's subject (after link_web: the game account)"""
        web, shown, _ = self.web_check(a)
        acc = self.live(web)
        name, banned = self.name_of(acc)
        if name is None or banned:
            raise Refused("no_account")
        sub = self.subject_of(web)
        with self.db:
            self.db.execute("UPDATE partner_links SET ended = NULL WHERE subject = ? AND ended IS NOT NULL", (sub,))
        return {"subject": sub, "name": name, "username": shown, "linked_game": acc != web,
                "candidate": acc == web and self.player_named(shown) is not None}

    def link_web(self, game, a):
        """(the game, F1 > Online > Link account; the lobby checked the game account's proof) the web account of a's user
        name and password becomes part of the game account: its coins and its coins set aside. Once, for good."""
        game = self.live(game)
        web, shown, to = self.web_check(a)
        if to is not None:
            if self.live(to) == game:
                return {"state": "linked", "already": True, "username": shown, "balance": int(self.shop.balance(game))}
            raise Refused("web_linked")               # that web account is another game account's already
        owner = self.player_named(shown)
        if owner is not None and self.live(owner) != game:
            raise Refused("name_other")               # a web account with a player's name: only that player links it
        other = self.db.execute("SELECT shown FROM web_users WHERE linked_to = ?", (game,)).fetchone()
        if other is not None:
            raise Refused("game_linked")              # this game account has its web account already
        moved = int(self.shop.balance(web))
        with self.db:
            self.db.execute("UPDATE coin_ledger SET account = ? WHERE account = ?", (game, web))
            self.db.execute("UPDATE partner_holds SET account = ? WHERE account = ?", (game, web))
            self.db.execute("UPDATE web_users SET linked_to = ?, linked_at = ? WHERE account = ?", (game, self.now(), web))
        self.log("partner: web account %s linked to %s (%d coins)" % (shown, self.name_of(game)[0], moved))
        return {"state": "linked", "already": False, "username": shown, "moved": moved, "balance": int(self.shop.balance(game))}

    def web_of(self, game):
        """the user name of the web account linked to a game account, or None"""
        row = self.db.execute("SELECT shown FROM web_users WHERE linked_to = ?", (self.live(game),)).fetchone()
        return row[0] if row else None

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
    CALLS = ("exchange", "unlink", "balance", "inspect", "reserve", "release", "settle", "correct", "register", "login")

    def handle(self, call, a):
        """one signed call (the lobby checked its signature): -> its answer, or {"error": code}"""
        if call not in self.CALLS or not isinstance(a, dict):
            return {"error": "not_found"}
        try:
            return getattr(self, call)(a)
        except Refused as e:
            if call in ("register", "login"):         # (2026-12-20: a refused web account said nothing in the log)
                self.log("partner: web %s refused %s: user %r ip %r device %r" % (call, e.code, str(a.get("username", ""))[:40],
                                                                               str(a.get("ip", ""))[:64], str(a.get("device", ""))[:12]))
            return {"error": e.code}
