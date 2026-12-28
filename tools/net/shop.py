#!/usr/bin/env python3
"""SotoCoins: the wallet, the skin shop and the moneymatches (plan ~/.claude/plans/estaba-pensando-en-que-vast-flute.md,
owner 2026-12-10). Lives in the ladder's database (ladder.py: the accounts are its accounts).

COINS NEVER TOUCH REAL MONEY: they are only given (the monthly gift, the admin) or won (a moneymatch). Nothing here sells,
buys or cashes them.

THE LEDGER. Every movement of coins is a row of coin_ledger (account, delta, reason, ref, at); a balance is the sum of an
account's rows. (account, reason, ref) is unique, so a movement done twice (a restarted lobby, a message sent again) is
done once: the monthly gift's ref is the month, a purchase's the item, a moneymatch's hold / win / refund the challenge.
Reasons: gift, admin, buy, refund (an item taken out of the shop: its price back), hold (a moneymatch's stake set aside),
win (the pot), return (a stake given back: the set was cancelled).

THE SHOP. items is the catalog (copied every hour from catalog.json, which the owner's mini PC pushes: tools/shop). A
period (PERIOD_DAYS from a Monday ROTATION_HOUR UTC; "week" in the code) shows one skin of each fighter the players use and
others (pick()); the next period's list is made STAGE_DAYS before it starts
("staged", so the mini PC has days to push its files: wanted()), and published at its start with the items whose files
arrived (missing ones are left out; none at all: last week's list again). An item bought is the player's forever.

QUARANTINE. A skin that fails to load in QUARANTINE_REPORTS different players' games is taken out of the shop and
every buyer gets its price back (as the admin's "Retirar").

MONEYMATCHES. challenge(): the stake of both players is set aside when the challenged one accepts (hold); the set's winner
gets both (win); a set cancelled before its first game, or not finished in CHALLENGE_MAX_S, gives each its stake back
(return). Rules: MM_MIN .. MM_MAX coins, MM_MIN_GAMES counted ladder games each, never between accounts of one home
(ladder.py homes) or one PC, at most MM_PAIR_DAY coins won from the same person in a day.

Python 3.8+, standard library only. No game content."""
import base64
import datetime
import hashlib
import hmac
import json
import os
import random
import sqlite3
import time
import urllib.parse

GIFT = 1000                       # coins each active account gets every shop period (owner 2026-12-10: "every two weeks, with the shop")
GIFT_MONTHLY = GIFT               # (the old name)
GIFT_MIN_GAMES = 3                # active: this many counted ranked games in the period before (no coins for idle accounts)
GIFT_FROM = "2026-12-21"          # the first period with the gift (2026-12's monthly gift was given on 2026-12-10)
PERIOD_DAYS = 7                   # (owner 2026-12-10, "rotating the store a little bit faster": option 2) the shop turns over every week
GIFT_DAYS = 14                    # (owner 2026-12-10) the 1000 coins stay every two weeks (from PERIOD_ANCHOR: 12-07, 12-21, ...)
PER_FIGHTER = 3                   # skins of each fighter in a period (owner 2026-12-10: 2 of each fighter used; 2026-12-15: "cada
                                  # personaje deberia de tener 3 skins como minimo": 3, and of every fighter, the used ones first)
PERIOD_ANCHOR = 1796619600.0      # 2026-12-07 05:00 UTC: a period starts there (and every PERIOD_DAYS after)
MAINS_DAYS = 30                   # the fighters the players use: their games of the last 30 days
MAINS_PER_PLAYER = 2              # each player's most played fighters (with MAINS_MIN_GAMES games) get a skin in the shop
MAINS_MIN_GAMES = 3
ROTATION_MAX = 300                # the shop of a period at most (2026-12-15: 3 of each of the 89 fighters + the others)
RARITY_MIX = (("legendaria", 1), ("epica", 2), ("rara", 4), ("comun", 5))   # (owner: "not all of them should cost 300") per 12
PRICES = {"comun": 300, "rara": 600, "epica": 1000, "legendaria": 1500}
RARITY_WEIGHT = {"comun": 6, "rara": 3, "epica": 2, "legendaria": 1}
ROTATION_SIZE = 12                # the others: the period's shop is at least this
ROTATION_HOUR = 5                 # the period starts on a Monday at 05:00 UTC (midnight in Mexico City / Lima / Bogota)
STAGE_DAYS = 4                    # the next week's list is made on Thursday (4 days ahead: the mini PC may be off that long)
ROTATION_REPEAT_WEEKS = 8         # an item shown is not shown again for this many weeks (when the catalog allows)
QUARANTINE_REPORTS = 3            # different players whose game could not load a skin: it leaves the shop
MM_MIN, MM_MAX = 50, 1000         # a moneymatch's stake per player
MM_MIN_GAMES = 10                 # counted ladder games an account needs to play a moneymatch
MM_PAIR_DAY = 2000                # coins one player may win from the same person in 24 h
MM_OFFER_S = 60.0                 # an offer not answered in this many seconds expires (owner: "on the go, rapido")
CHALLENGE_MAX_S = 2 * 3600.0      # a held moneymatch not finished by then: both stakes back
# (2026-12-10, owner: "el fight club" grows by invitation; "incentivar a la gente que invite gente") a member's invitation link
INV_MIN_GAMES = 10                # who can invite: this many counted ranked games,
INV_AGE_DAYS = 7                  # the first of them this many days ago,
INV_ACTIVE_DAYS = 5               # ranked games on this many different days within 7, once in its life (Shop.invite_week),
INV_OPEN_MAX = 20                 # links not used yet at most (owner 2026-12-18: 20; the game's panel lists the newest 12),
INV_DAILY = 20                    # new links a day at most (owner 2026-12-18: 20, all of them in one day)
INV_TTL_DAYS = 7                  # a link opens for this many days
INV_GUEST_GAMES = 10              # the guest's counted ranked games that pay the reward
INV_REWARD = 500                  # coins for the member who invited
INV_WELCOME = 500                 # coins for the guest (both win: the owner wants people to invite)
INV_DAY_SHIFT = 6 * 3600.0        # the days of INV_ACTIVE_DAYS are Mexico City's (UTC-6)
CLUB_URL = "https://elvergalarga.tailea9178.ts.net:10000/alta/unirse/"   # alta.py serves the link (the mini PC)
DAY = 24 * 3600.0
UTC = datetime.timezone.utc
FIGHTER_OK = set("abcdefghijklmnopqrstuvwxyz0123456789_")

SCHEMA = """
CREATE TABLE IF NOT EXISTS coin_ledger (id INTEGER PRIMARY KEY, account BLOB NOT NULL, delta INTEGER NOT NULL,
    reason TEXT NOT NULL, ref TEXT NOT NULL, at REAL NOT NULL, note TEXT, UNIQUE (account, reason, ref));
CREATE INDEX IF NOT EXISTS coin_ledger_acc ON coin_ledger (account);
CREATE TABLE IF NOT EXISTS items (id INTEGER PRIMARY KEY, kind TEXT NOT NULL DEFAULT 'skin', fighter TEXT NOT NULL,
    slot INTEGER NOT NULL DEFAULT 0, name TEXT NOT NULL, author TEXT NOT NULL, link TEXT NOT NULL, rarity TEXT NOT NULL,
    price INTEGER NOT NULL, size INTEGER NOT NULL, sha256 TEXT NOT NULL, state TEXT NOT NULL DEFAULT 'ok',
    added REAL NOT NULL, source TEXT, why TEXT);
CREATE TABLE IF NOT EXISTS inventory (account BLOB NOT NULL, item INTEGER NOT NULL, at REAL NOT NULL, price INTEGER NOT NULL,
    PRIMARY KEY (account, item));
CREATE TABLE IF NOT EXISTS equipped (account BLOB NOT NULL, fighter TEXT NOT NULL, item INTEGER NOT NULL, PRIMARY KEY (account, fighter));
CREATE TABLE IF NOT EXISTS shop_rotation (week TEXT NOT NULL, item INTEGER NOT NULL, PRIMARY KEY (week, item));
CREATE TABLE IF NOT EXISTS shop_weeks (week TEXT PRIMARY KEY, state TEXT NOT NULL, made REAL NOT NULL, published REAL);
CREATE TABLE IF NOT EXISTS skin_reports (item INTEGER NOT NULL, account BLOB NOT NULL, at REAL NOT NULL, why TEXT,
    PRIMARY KEY (item, account));
CREATE TABLE IF NOT EXISTS item_use (item INTEGER PRIMARY KEY, last REAL NOT NULL);
CREATE TABLE IF NOT EXISTS club_invites (code TEXT PRIMARY KEY, inviter BLOB NOT NULL, inviter_name TEXT NOT NULL,
    created REAL NOT NULL, expires REAL NOT NULL, account BLOB, joined REAL, rewarded REAL, told INTEGER NOT NULL DEFAULT 0);
CREATE TABLE IF NOT EXISTS challenges (id INTEGER PRIMARY KEY, a BLOB NOT NULL, b BLOB NOT NULL, bo INTEGER NOT NULL,
    coins INTEGER NOT NULL, state TEXT NOT NULL, made REAL NOT NULL, closed REAL, tid INTEGER, winner BLOB, why TEXT,
    games INTEGER NOT NULL DEFAULT 0);
"""


def club_code(secret, inviter_name, expires, rand=None):
    """a member's invitation code: base32 of random[6] + expires (u32 BE) + HMAC-SHA256(secret, those + the inviter's name)[:8]
    (29 letters: it fits the game's ladder_invite, 40). alta.py checks it with the same secret: no call between the servers."""
    rand = rand if rand is not None else os.urandom(6)
    body = rand + int(expires).to_bytes(4, "big")
    sig = hmac.new(secret, body + inviter_name.encode("utf-8"), hashlib.sha256).digest()[:8]
    return base64.b32encode(body + sig).decode().rstrip("=")


def club_link(code, inviter_name):
    return CLUB_URL + code + "?de=" + urllib.parse.quote(inviter_name, safe="")


def week_start(t):
    """the start (unix s) of the shop period t is in: a Monday ROTATION_HOUR:00 UTC, every PERIOD_DAYS from PERIOD_ANCHOR
    (the code says "week" for a period: the protocol's "wk")"""
    return PERIOD_ANCHOR + ((t - PERIOD_ANCHOR) // (PERIOD_DAYS * DAY)) * PERIOD_DAYS * DAY


PERIOD = PERIOD_DAYS * 24 * 3600.0
GIFT_PERIOD = GIFT_DAYS * 24 * 3600.0
# (2026-12-14, owner: "vamos a hacer dailies osea que si la gente juega 5 partidas al dia le da 200 soto coins") THE DAILY:
# DAILY_GAMES counted ranked games in a day pay DAILY_COINS once (the ledger's key: reason "daily", ref the day). The day
# changes at DAILY_RESET_H UTC (midnight in the owner's time, UTC-6). A game counts when it ended normally, or when the
# rival left it (not for the one who left), and never against an account of the same home (two accounts of one house
# would farm it).
DAILY_GAMES = 5
DAILY_COINS = 200
DAILY_RESET_H = 6
DAILY_FROM = "2026-12-14"         # the first day paid


def daily_start(t):
    """the start of the daily's day t is in"""
    return ((t - DAILY_RESET_H * 3600.0) // 86400.0) * 86400.0 + DAILY_RESET_H * 3600.0


def daily_key(t):
    return time.strftime("%Y-%m-%d", time.gmtime(t - DAILY_RESET_H * 3600.0))


def gift_start(t):
    """the start of the gift's period t is in (every GIFT_DAYS from PERIOD_ANCHOR, a shop week's Monday)"""
    return PERIOD_ANCHOR + ((t - PERIOD_ANCHOR) // GIFT_PERIOD) * GIFT_PERIOD


def gift_key(t):
    return datetime.datetime.fromtimestamp(gift_start(t), UTC).strftime("%Y-%m-%d")


def week_key(t):
    """"2026-12-14": the date of the week's Monday"""
    return datetime.datetime.fromtimestamp(week_start(t), UTC).strftime("%Y-%m-%d")


def item_fighter(key):
    """a ui_chara key (tournament.chara_key) as the items' fighter name: "light_first" -> "elight", "ptrainer" stays"""
    k = (key or "").replace("_first", "")
    return {"light": "elight", "eflame": "eflame", "elight": "elight", "ice_climber": "popo"}.get(k, k)


def month_key(t):
    return datetime.datetime.fromtimestamp(t, UTC).strftime("%Y-%m")


def clean_text(s, n):
    s = " ".join(str(s or "").replace("|", "/").split())
    return "".join(ch for ch in s if ch.isprintable())[:n]


class Shop:
    """The wallet, the shop and the moneymatches over an open sqlite connection (the ladder's). Single writer: the lobby's
    loop. shop_dir: catalog.json, items/<id>.skn, thumbs/<id>.png, wanted.txt (tools/shop/README.md)."""

    def __init__(self, db, shop_dir=None, now=time.time, log=None, lobby=True):
        self.db, self.dir, self.now = db, shop_dir, now
        self.log = log or (lambda s: None)
        self.db.executescript(SCHEMA)
        self.catalog_mtime = 0.0
        self.offers = {}          # (a, b) -> {"bo", "coins", "at"}: moneymatch offers not answered yet (memory only)
        self.requested = {}       # item -> when a player asked for a file Oracle does not have
        # a lobby that stopped with moneymatches held: their sets are gone (ladder.py voids open sets): stakes back
        for (cid,) in (self.db.execute("SELECT id FROM challenges WHERE state = 'held'").fetchall() if lobby else []):
            self.refund_challenge(cid, "the lobby restarted")     # (lobby=False: an admin command beside the running lobby)
        self.db.commit()

    # ---- the wallet
    def balance(self, acc):
        return self.db.execute("SELECT COALESCE(SUM(delta), 0) FROM coin_ledger WHERE account = ?", (acc,)).fetchone()[0]

    def held(self, acc):
        """coins of acc set aside in moneymatches being played"""
        return self.db.execute("SELECT COALESCE(SUM(coins), 0) FROM challenges WHERE state = 'held' AND (a = ? OR b = ?)", (acc, acc)).fetchone()[0]

    def move(self, acc, delta, reason, ref, note=None):
        """one movement; False when it was done already (the same account, reason and ref). No commit."""
        try:
            self.db.execute("INSERT INTO coin_ledger (account, delta, reason, ref, at, note) VALUES (?, ?, ?, ?, ?, ?)",
                            (acc, int(delta), reason, str(ref), self.now(), note))
            return True
        except sqlite3.IntegrityError:
            return False

    def give(self, acc, coins, note="admin"):
        """the admin gives (or, negative, takes) coins; never below zero. Returns the balance after."""
        coins = int(coins)
        if coins < 0:
            coins = -min(-coins, self.balance(acc))
        self.move(acc, coins, "admin", os.urandom(8).hex(), note)
        self.db.commit()
        return self.balance(acc)

    def ledger(self, acc, n=50):
        return self.db.execute("SELECT at, delta, reason, ref, note FROM coin_ledger WHERE account = ? ORDER BY id DESC LIMIT ?", (acc, n)).fetchall()

    def monthly_gift(self):
        """(2026-12-10: every period now) every account with GIFT_MIN_GAMES counted games in the period before gets this
        period's gift once (ref: the period's Monday). Returns how many got it now."""
        t = self.now()
        per, n = gift_key(t), 0
        if per < GIFT_FROM:
            return 0
        start = gift_start(t)
        for (acc,) in self.db.execute("SELECT p.id FROM players p WHERE p.banned = 0 AND (SELECT COUNT(*) FROM games g WHERE g.state = 'ok'"
                                      " AND g.at >= ? AND (g.p1 = p.id OR g.p2 = p.id)) >= ?", (start - GIFT_PERIOD, GIFT_MIN_GAMES)).fetchall():
            if self.move(bytes(acc), GIFT, "gift", per, "regalo del %s" % per):
                n += 1
        if n:
            self.db.commit()
        return n

    # ---- (2026-12-14) the daily
    def daily_games(self, acc, start):
        """acc's games of the day that starts at `start` that count for the daily (at most DAILY_GAMES are looked for)"""
        n, homes = 0, {}
        for p1, p2, state, winner in self.db.execute("SELECT p1, p2, state, winner FROM games WHERE state IN ('ok', 'left') AND at >= ? AND at < ?"
                                                     " AND (p1 = ? OR p2 = ?) ORDER BY at", (start, start + 86400.0, acc, acc)).fetchall():
            p1, p2 = bytes(p1), bytes(p2)
            mine = 0 if p1 == acc else 1
            if state == "left" and winner != mine:
                continue                                 # (the one who left a game gets nothing for it)
            other = p2 if mine == 0 else p1
            if other not in homes:
                homes[other] = self.same_home(acc, other)
            if homes[other]:
                continue
            n += 1
            if n >= DAILY_GAMES:
                break
        return n

    def daily_pay(self, acc, t=None):
        """the day of t (now): acc's games and, with DAILY_GAMES of them, its coins (once). -> (day, games, paid 0/1, paid now)"""
        t = self.now() if t is None else t
        day, start = daily_key(t), daily_start(t)
        if day < DAILY_FROM:
            return day, 0, 0, False
        if self.db.execute("SELECT 1 FROM coin_ledger WHERE account = ? AND reason = 'daily' AND ref = ?", (acc, day)).fetchone():
            return day, DAILY_GAMES, 1, False
        n = self.daily_games(acc, start)
        if n < DAILY_GAMES:
            return day, n, 0, False
        if self.db.execute("SELECT banned FROM players WHERE id = ?", (acc,)).fetchone() in (None, (1,)):
            return day, n, 0, False
        now_ = self.move(acc, DAILY_COINS, "daily", day, "daily del %s" % day)
        self.db.commit()
        return day, DAILY_GAMES, 1, now_

    def daily_all(self):
        """(hourly) the players who finished today's or yesterday's daily and whose game did not ask since: paid here"""
        t, n = self.now(), 0
        for when in (t - 86400.0, t):
            start = daily_start(when)
            if daily_key(when) < DAILY_FROM:
                continue
            accs = set()
            for p1, p2 in self.db.execute("SELECT p1, p2 FROM games WHERE state IN ('ok', 'left') AND at >= ? AND at < ?", (start, start + 86400.0)).fetchall():
                accs.add(bytes(p1)), accs.add(bytes(p2))
            for acc in accs:
                if self.daily_pay(acc, when)[3]:
                    n += 1
        return n

    def mains(self, acc=None, days=MAINS_DAYS):
        """the fighters (the items' names) the players use: each player's MAINS_PER_PLAYER most played with MAINS_MIN_GAMES
        games in `days`; {fighter: players}. acc: only that player's fighters (all of them, most played first: a list)"""
        try:
            import tournament
        except ImportError:
            return [] if acc else {}
        per = {}
        q = "SELECT p1, chara1, p2, chara2 FROM games WHERE state = 'ok' AND at > ?" + (" AND (p1 = ? OR p2 = ?)" if acc else "")
        try:
            rows = self.db.execute(q, (self.now() - days * DAY,) + ((acc, acc) if acc else ())).fetchall()
        except sqlite3.Error:
            return [] if acc else {}
        for a1, c1, a2, c2 in rows:
            for a, c in ((a1, c1), (a2, c2)):
                if a is None or not c or (acc and bytes(a) != bytes(acc)):
                    continue
                f = item_fighter(tournament.chara_key(c))
                if f:
                    d = per.setdefault(bytes(a), {})
                    d[f] = d.get(f, 0) + 1
        if acc:
            d = per.get(bytes(acc), {})
            return sorted(d, key=lambda f: -d[f])
        out = {}
        for d in per.values():
            for f in sorted((f for f in d if d[f] >= MAINS_MIN_GAMES), key=lambda f: -d[f])[:MAINS_PER_PLAYER]:
                out[f] = out.get(f, 0) + 1
        return out

    # ---- the catalog (catalog.json from the mini PC)
    def load_catalog(self, force=False):
        """items of catalog.json added or updated (a retired / quarantined item keeps its state). Returns the items added."""
        if not self.dir:
            return 0
        p = os.path.join(self.dir, "catalog.json")
        try:
            mt = os.path.getmtime(p)
        except OSError:
            return 0
        if mt == self.catalog_mtime and not force:
            return 0
        self.catalog_mtime = mt
        try:
            with open(p, encoding="utf-8") as f:
                cat = json.load(f)
        except (OSError, ValueError) as e:
            self.log("shop: catalog.json unreadable: %r" % (e,))
            return 0
        added = 0
        for it in cat.get("items", []):
            try:
                iid, fighter = int(it["id"]), str(it["fighter"]).lower()
                rarity = it.get("rarity") if it.get("rarity") in PRICES else "comun"
                if iid <= 0 or not fighter or set(fighter) - FIGHTER_OK or len(str(it["sha256"])) != 64:
                    continue
                row = (fighter, max(0, min(99, int(it.get("slot", 0)))), clean_text(it.get("name"), 40) or "Skin", clean_text(it.get("author"), 32) or "?",
                       clean_text(it.get("link"), 120), rarity, int(it.get("price") or PRICES[rarity]), int(it["size"]), str(it["sha256"]).lower(),
                       clean_text(it.get("source"), 40))
            except (KeyError, TypeError, ValueError):
                continue
            cur = self.db.execute("SELECT 1 FROM items WHERE id = ?", (iid,)).fetchone()
            if cur is None:
                self.db.execute("INSERT INTO items (id, fighter, slot, name, author, link, rarity, price, size, sha256, source, added) VALUES"
                                " (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)", (iid,) + row + (self.now(),))
                added += 1
            else:
                self.db.execute("UPDATE items SET fighter = ?, slot = ?, name = ?, author = ?, link = ?, rarity = ?, price = ?, size = ?, sha256 = ?,"
                                " source = ? WHERE id = ?", row + (iid,))
        self.db.commit()
        if added:
            self.log("shop: catalog: %d new item(s), %d in all" % (added, self.db.execute("SELECT COUNT(*) FROM items").fetchone()[0]))
        return added

    def item(self, iid):
        r = self.db.execute("SELECT id, fighter, slot, name, author, link, rarity, price, size, sha256, state FROM items WHERE id = ?", (iid,)).fetchone()
        if r is None:
            return None
        return dict(zip(("id", "fighter", "slot", "name", "author", "link", "rarity", "price", "size", "sha256", "state"), r))

    def file_of(self, iid):
        return os.path.join(self.dir, "items", "%d.skn" % int(iid)) if self.dir else None

    def has_file(self, iid):
        p = self.file_of(iid)
        it = self.item(iid)
        try:
            return p is not None and it is not None and os.path.getsize(p) == it["size"]
        except OSError:
            return False

    def note_use(self, iid):
        """a player downloaded the item's file (the disk clean-up keeps it 30 more days)"""
        self.db.execute("INSERT OR REPLACE INTO item_use (item, last) VALUES (?, ?)", (int(iid), self.now()))
        self.db.commit()

    # ---- the weekly rotation
    def week_items(self, week):
        return [r[0] for r in self.db.execute("SELECT r.item FROM shop_rotation r JOIN items i ON i.id = r.item WHERE r.week = ? AND i.state = 'ok'"
                                              " ORDER BY i.price DESC, r.item", (week,))]

    def shown(self, week):
        """the items of week a player sees: those whose file is here (one arriving later in the week shows then)"""
        return [i for i in self.week_items(week) if not self.dir or self.has_file(i)]

    def current(self):
        """(week key, the items shown, seconds until the next week). A week not published yet is published now. A week
        none of whose files arrived shows the last week that has some (the shop is never empty)."""
        t = self.now()
        wk = week_key(t)
        self.publish(wk)
        items = self.shown(wk)
        if not items:
            for (w,) in self.db.execute("SELECT week FROM shop_weeks WHERE state = 'published' AND week < ? ORDER BY week DESC LIMIT 8", (wk,)).fetchall():
                items = self.shown(w)
                if items:
                    break
        return wk, items, max(0, int(week_start(t) + PERIOD - t))

    def pick(self, week, n=ROTATION_SIZE, mains=None, seed=None, avoid=()):
        """the items of a period: (owner 2026-12-10) one skin of each fighter the players use (mains()), the most played
        first, then others up to n; the rarities mixed as RARITY_MIX (not all commons); one item per mod while there are
        other mods; none shown in the last ROTATION_REPEAT_WEEKS weeks when the catalog has enough. (2026-12-15) every
        fighter of the catalog gets PER_FIGHTER, the used ones first; seed / avoid: a rotation made again (rotate_now)"""
        recent = {r[0] for r in self.db.execute("SELECT item FROM shop_rotation WHERE week < ? AND week >= ?",
                                                (week, (datetime.datetime.strptime(week, "%Y-%m-%d") - datetime.timedelta(weeks=ROTATION_REPEAT_WEEKS)).strftime("%Y-%m-%d")))}
        recent |= set(avoid)
        rows = self.db.execute("SELECT id, rarity, link, fighter FROM items WHERE state = 'ok' ORDER BY id").fetchall()
        if not rows:
            return []
        mod = {r[0]: (r[2] or str(r[0])) for r in rows}
        rar = {r[0]: r[1] for r in rows}
        fig = {r[0]: r[3] for r in rows}
        rng = random.Random(seed or week)    # (the same period picks the same items: a restart changes nothing)
        mains = self.mains() if mains is None else mains
        want = [f for f in sorted(mains, key=lambda f: (-mains[f], f)) if any(fig[i] == f for i in fig)]
        want += sorted({f for f in fig.values() if f} - set(want))      # (2026-12-15) then every other fighter
        size = min(ROTATION_MAX, max(n, PER_FIGHTER * len(want) + n // 2))
        # the rarities of the period's slots: RARITY_MIX scaled to size, shuffled (a fighter's slot takes the next one it has)
        slots = []
        for r, k in RARITY_MIX:
            slots += [r] * max(1, round(size * k / 12.0))
        rng.shuffle(slots)
        out, mods = [], set()

        def take(cands):
            """one of cands (ids): a fresh one of a mod not in the period yet, if any; by the rarity slots"""
            for tier in ([i for i in cands if i not in recent and mod[i] not in mods], [i for i in cands if mod[i] not in mods],
                         [i for i in cands if i not in recent], list(cands)):
                tier = [i for i in tier if i not in out]
                if not tier:
                    continue
                for r in slots + [None]:
                    pool = [i for i in tier if r is None or rar[i] == r]
                    if pool:
                        iid = rng.choice(pool)
                        if r is not None:
                            slots.remove(r)
                        return iid
            return None
        for _ in range(PER_FIGHTER):                     # PER_FIGHTER of each fighter used (a round each: everyone gets one first)
            for f in want:
                if len(out) >= size:
                    break
                iid = take([i for i in fig if fig[i] == f])
                if iid is not None:
                    out.append(iid)
                    mods.add(mod[iid])
        everyone = list(fig)
        while len(out) < size:                           # the others
            iid = take(everyone)
            if iid is None:
                break
            out.append(iid)
            mods.add(mod[iid])
        return out

    def rotate_now(self):
        """(2026-12-15, owner: "rota la tienda") this period's shop made again now, with other skins: the new list is ADDED to
        the period's (the old one stays until the new files arrived: prune_rotation; the shop is never empty) -> (new, old)"""
        wk = week_key(self.now())
        self.publish(wk)
        old = self.week_items(wk)
        new = self.pick(wk, seed="%s/%d" % (wk, int(self.now())), avoid=old)
        for i in new:
            self.db.execute("INSERT OR IGNORE INTO shop_rotation (week, item) VALUES (?, ?)", (wk, i))
        self.db.commit()
        self.log("shop: week %s made again: %d new items beside its %d (they show as their files arrive)" % (wk, len(new), len(old)))
        if self.dir:
            self.write_wanted()
        return new, old

    def prune_rotation(self, keep):
        """the period's items not in keep taken out of its list (rotate_now's second step) -> how many"""
        wk = week_key(self.now())
        keep = set(keep)
        gone = [i for i in self.week_items(wk) if i not in keep]
        for i in gone:
            self.db.execute("DELETE FROM shop_rotation WHERE week = ? AND item = ?", (wk, i))
        self.db.commit()
        return len(gone)

    def stage(self, week):
        """the list of a week to come (made once)"""
        if self.db.execute("SELECT 1 FROM shop_weeks WHERE week = ?", (week,)).fetchone():
            return False
        items = self.pick(week)
        if not items:
            return False
        for i in items:
            self.db.execute("INSERT OR IGNORE INTO shop_rotation (week, item) VALUES (?, ?)", (week, i))
        self.db.execute("INSERT INTO shop_weeks (week, state, made) VALUES (?, 'staged', ?)", (week, self.now()))
        self.db.commit()
        self.log("shop: week %s staged: %d items (the mini PC pushes their files before it starts)" % (week, len(items)))
        return True

    def publish(self, week):
        """the week starts (its list made now if it was not staged)"""
        row = self.db.execute("SELECT state FROM shop_weeks WHERE week = ?", (week,)).fetchone()
        if row is not None and row[0] == "published":
            return False
        if row is None:
            self.stage(week)
        if self.db.execute("SELECT 1 FROM shop_weeks WHERE week = ?", (week,)).fetchone() is None:
            return False                         # (an empty catalog: nothing to publish yet)
        self.db.execute("UPDATE shop_weeks SET state = 'published', published = ? WHERE week = ?", (self.now(), week))
        self.db.commit()
        n, shown = len(self.week_items(week)), len(self.shown(week))
        self.log("shop: week %s published: %d of its %d items have their file%s" % (week, shown, n, "" if shown == n else " (the rest show as they arrive)"))
        return True

    def wanted(self):
        """the item files this server wants from the mini PC: this week's and the next one's lists, and any a player asked for"""
        t = self.now()
        weeks = (week_key(t), week_key(t + PERIOD))
        ids = {r[0] for r in self.db.execute("SELECT r.item FROM shop_rotation r JOIN items i ON i.id = r.item WHERE i.state = 'ok' AND r.week IN (?, ?)", weeks)}
        ids |= {i for i, at in self.requested.items() if t - at < 3 * DAY}
        return sorted(i for i in ids if not self.has_file(i))

    def hourly(self):
        """the lobby's hourly job: catalog, gift, the next week staged (from Thursday), this week published, the wanted list
        written, the files' clean-up, the moneymatches too old refunded. Returns a list of lines for the log."""
        out = []
        self.load_catalog()
        n = self.monthly_gift()
        if n:
            out.append("shop: the period's gift: %d account(s) got %d coins" % (n, GIFT))
        t = self.now()
        self.current()
        if t >= week_start(t) + PERIOD - STAGE_DAYS * DAY:
            self.stage(week_key(t + PERIOD))
        if self.dir:
            out += self.write_wanted()
            out += self.clean_files()
            out += self.alerts()
        out += self.invite_rewards()
        n = self.daily_all()
        if n:
            out.append("shop: daily: %d account(s) got %d coins" % (n, DAILY_COINS))
        for (cid,) in self.db.execute("SELECT id FROM challenges WHERE state = 'held' AND made < ? AND COALESCE(why, '') != 'coliseo'", (t - CHALLENGE_MAX_S,)).fetchall():
            self.refund_challenge(cid, "not finished in 2 hours")
            out.append("moneymatch %d: not finished in 2 hours: both stakes back" % cid)
        self.db.commit()
        return out

    def write_wanted(self):
        """wanted.txt for the mini PC's sync (every 15 min): written hourly and when a player asks for a file"""
        try:
            with open(os.path.join(self.dir, "wanted.txt.tmp"), "w") as f:
                f.write("".join("%d\n" % i for i in self.wanted()))
            os.replace(os.path.join(self.dir, "wanted.txt.tmp"), os.path.join(self.dir, "wanted.txt"))
            return []
        except OSError as e:
            return ["shop: wanted.txt not written: %r" % (e,)]

    def health(self):
        """what would block the shop, for the owner (empty: all well): the mini PC's link silent 3 days, the disk 80 % full, no
        new skin in 30 days. latido.txt (tools/shop/sync.sh): "<time> <ok> <items> <newest item's time>" + the importer's line"""
        t, bad = self.now(), []
        try:
            with open(os.path.join(self.dir, "latido.txt")) as f:
                w = f.readline().split()
            beat, newest = float(w[0]), float(w[3])
        except (OSError, ValueError, IndexError):
            beat = newest = None
        if beat is None:
            if self.db.execute("SELECT COUNT(*) FROM items").fetchone()[0]:
                bad.append("la mini PC nunca mando su latido (tools/shop/sync.sh)")
        else:
            if t - beat > 3 * DAY:
                bad.append("la mini PC no se conecta hace %d dias (luz, internet o el cron de sync.sh)" % ((t - beat) // DAY))
            if newest and t - newest > 30 * DAY:
                bad.append("no entran skins nuevas hace %d dias (importer.log en la mini PC)" % ((t - newest) // DAY))
        try:
            st = os.statvfs(self.dir)
            used = 1 - st.f_bavail / float(st.f_blocks or 1)
            if used > 0.8:
                bad.append("el disco del servidor esta al %d %%" % (used * 100))
        except (OSError, AttributeError):
            pass
        return bad

    def alerts(self):
        """health() once a day in the log as ALERT lines (the owner's alert channel reads the journal)"""
        bad = self.health()
        day = int(self.now() // DAY)
        if not bad or getattr(self, "alert_day", None) == day:
            return []
        self.alert_day = day
        return ["shop: ALERT %s" % b for b in bad]

    def clean_files(self, cap_bytes=5 << 30, keep_days=30):
        """item files past cap_bytes: the oldest not in this or next week's list and not downloaded in keep_days go (the mini
        PC keeps every one)"""
        d = os.path.join(self.dir, "items")
        try:
            files = [(f, os.path.getsize(os.path.join(d, f))) for f in os.listdir(d) if f.endswith(".skn")]
        except OSError:
            return []
        total = sum(s for _, s in files)
        if total <= cap_bytes:
            return []
        t = self.now()
        keep = {r[0] for r in self.db.execute("SELECT item FROM shop_rotation WHERE week IN (?, ?)", (week_key(t), week_key(t + PERIOD)))}
        use = dict(self.db.execute("SELECT item, last FROM item_use").fetchall())
        cand = sorted((use.get(int(f[:-4]), 0.0), f, s) for f, s in files if f[:-4].isdigit() and int(f[:-4]) not in keep)
        gone = 0
        for last, f, s in cand:
            if total <= cap_bytes * 0.9 or t - last < keep_days * DAY:
                break
            try:
                os.remove(os.path.join(d, f))
                total -= s
                gone += 1
            except OSError:
                pass
        return ["shop: disk: %d old item file(s) removed (the mini PC keeps them)" % gone] if gone else []

    # ---- buying and equipping
    def owns(self, acc, iid):
        return self.db.execute("SELECT 1 FROM inventory WHERE account = ? AND item = ?", (acc, iid)).fetchone() is not None

    def buy(self, acc, iid):
        """-> None (bought), or why not (Spanish: the game shows it)"""
        it = self.item(iid)
        if it is None or it["state"] != "ok":
            return "Ese item ya no esta en la tienda."
        wk, items, _ = self.current()
        if iid not in items:
            return "Ese item no esta en la tienda esta semana."
        if self.owns(acc, iid):
            return "Ya tienes ese item."
        if self.balance(acc) < it["price"]:
            return "No te alcanzan las SotoCoins (cuesta %d, tienes %d)." % (it["price"], self.balance(acc))
        with self.db:
            if not self.move(acc, -it["price"], "buy", iid, it["name"]):
                return "Ya tienes ese item."
            self.db.execute("INSERT OR IGNORE INTO inventory (account, item, at, price) VALUES (?, ?, ?, ?)", (acc, iid, self.now(), it["price"]))
        return None

    def equip(self, acc, fighter, iid):
        """iid 0: the fighter's normal colours. -> None, or why not"""
        fighter = str(fighter).lower()
        if not fighter or set(fighter) - FIGHTER_OK:
            return "Personaje desconocido."
        if iid == 0:
            self.db.execute("DELETE FROM equipped WHERE account = ? AND fighter = ?", (acc, fighter))
            self.db.commit()
            return None
        it = self.item(iid)
        if it is None or not self.owns(acc, iid):
            return "No tienes ese item."
        if it["state"] != "ok":
            return "Ese item fue retirado."
        if it["fighter"] != fighter:
            return "Ese item es para otro personaje."
        self.db.execute("INSERT OR REPLACE INTO equipped (account, fighter, item) VALUES (?, ?, ?)", (acc, fighter, iid))
        self.db.commit()
        return None

    def inventory(self, acc):
        return [dict(self.item(r[0]), equipped=bool(r[1])) for r in self.db.execute(
            "SELECT v.item, (SELECT 1 FROM equipped e WHERE e.account = v.account AND e.item = v.item) FROM inventory v JOIN items i ON i.id = v.item"
            " WHERE v.account = ? AND i.state = 'ok' ORDER BY i.fighter, v.at", (acc,)).fetchall()]

    def equipped(self, acc):
        """{fighter: item id}"""
        return {f: i for f, i in self.db.execute("SELECT e.fighter, e.item FROM equipped e JOIN items i ON i.id = e.item WHERE e.account = ? AND i.state = 'ok'", (acc,))}

    # ---- retiring and quarantine
    def retire(self, iid, why="retirado por el admin", state="retired"):
        """the item leaves the shop and every inventory; each buyer gets its price back. -> buyers refunded, or None"""
        it = self.item(iid)
        if it is None:
            return None
        n = 0
        with self.db:
            for acc, price in self.db.execute("SELECT account, price FROM inventory WHERE item = ?", (iid,)).fetchall():
                if self.move(bytes(acc), price, "refund", iid, "%s: %s" % (it["name"], why)):
                    n += 1
            self.db.execute("DELETE FROM inventory WHERE item = ?", (iid,))
            self.db.execute("DELETE FROM equipped WHERE item = ?", (iid,))
            self.db.execute("UPDATE items SET state = ?, why = ? WHERE id = ?", (state, why, iid))
        self.log("shop: item %d (%s) %s: %d buyer(s) refunded" % (iid, it["name"], why, n))
        return n

    def report(self, acc, iid, why=""):
        """acc's game could not load the skin iid. QUARANTINE_REPORTS different players: quarantined (refunded). Returns True then."""
        if self.item(iid) is None:
            return False
        self.db.execute("INSERT OR IGNORE INTO skin_reports (item, account, at, why) VALUES (?, ?, ?, ?)", (iid, acc, self.now(), clean_text(why, 80)))
        self.db.commit()
        n = self.db.execute("SELECT COUNT(*) FROM skin_reports WHERE item = ?", (iid,)).fetchone()[0]
        if n >= QUARANTINE_REPORTS and self.item(iid)["state"] == "ok":
            self.retire(iid, "no carga en %d juegos" % n, "quarantine")
            return True
        return False

    # ---- moneymatches
    def same_home(self, a, b):
        ha = {bytes(r[0]) for r in self.db.execute("SELECT net FROM homes WHERE account = ?", (a,))}
        hb = {bytes(r[0]) for r in self.db.execute("SELECT net FROM homes WHERE account = ?", (b,))}
        ma = self.db.execute("SELECT machine FROM players WHERE id = ?", (a,)).fetchone()
        mb = self.db.execute("SELECT machine FROM players WHERE id = ?", (b,)).fetchone()
        return bool(ha & hb) or (ma is not None and mb is not None and ma[0] is not None and ma[0] == mb[0])

    def won_from(self, winner, loser, since):
        return self.db.execute("SELECT COALESCE(SUM(coins), 0) FROM challenges WHERE state = 'paid' AND winner = ? AND closed > ? AND"
                               " ((a = ? AND b = ?) OR (a = ? AND b = ?))", (winner, since, winner, loser, loser, winner)).fetchone()[0]

    def counted(self, acc):
        return self.db.execute("SELECT COUNT(*) FROM games WHERE state IN ('ok', 'left') AND (p1 = ? OR p2 = ?)", (acc, acc)).fetchone()[0]

    def can_challenge(self, a, b, bo, coins):
        """-> None, or why not (Spanish). Checked at the offer and again at the acceptance."""
        if a == b:
            return "No puedes retarte a ti mismo."
        if bo not in (3, 5):
            return "El reto es al mejor de 3 o de 5."
        if not MM_MIN <= coins <= MM_MAX:
            return "El moneymatch es de %d a %d SotoCoins." % (MM_MIN, MM_MAX)
        for x, who in ((a, "Tu"), (b, "Tu rival")):
            row = self.db.execute("SELECT banned FROM players WHERE id = ?", (x,)).fetchone()
            if row is None or row[0]:
                return "%s no tiene cuenta ranked." % who
            if self.counted(x) < MM_MIN_GAMES:
                return "%s necesita %d partidas ranked para un moneymatch." % (who, MM_MIN_GAMES)
            if self.balance(x) < coins:
                return "No tienes %d SotoCoins." % coins if x == a else "Tu rival no tiene %d SotoCoins." % coins
            if self.active_challenge(x) is not None:
                return "%s ya esta en un moneymatch." % who
        if self.same_home(a, b):
            return "No se puede: las dos cuentas son de la misma casa o PC."
        since = self.now() - DAY
        if self.won_from(a, b, since) + coins > MM_PAIR_DAY or self.won_from(b, a, since) + coins > MM_PAIR_DAY:
            return "Ya se jugaron muchas SotoCoins entre ustedes hoy (maximo %d al dia)." % MM_PAIR_DAY
        return None

    def offer(self, a, b, bo, coins):
        """a challenges b. -> None (offered; b has MM_OFFER_S s to answer), or why not"""
        why = self.can_challenge(a, b, bo, coins)
        if why:
            return why
        for k in [k for k in self.offers if k[0] == a]:      # (one offer at a time per player)
            del self.offers[k]
        self.offers[(a, b)] = {"bo": bo, "coins": coins, "at": self.now()}
        return None

    def offers_to(self, b):
        """[(challenger, bo, coins, seconds left)] for b"""
        t = self.now()
        return [(a, o["bo"], o["coins"], int(MM_OFFER_S - (t - o["at"]))) for (a, bb), o in self.offers.items() if bb == b and t - o["at"] < MM_OFFER_S]

    def offer_of(self, a):
        """a's own offer not answered yet: (b, bo, coins, seconds left) or None"""
        t = self.now()
        for (aa, b), o in self.offers.items():
            if aa == a and t - o["at"] < MM_OFFER_S:
                return b, o["bo"], o["coins"], int(MM_OFFER_S - (t - o["at"]))
        return None

    def expire_offers(self):
        t = self.now()
        gone = [k for k, o in self.offers.items() if t - o["at"] >= MM_OFFER_S]
        for k in gone:
            del self.offers[k]
        return gone

    def withdraw(self, a):
        for k in [k for k in self.offers if k[0] == a]:
            del self.offers[k]

    def decline(self, b, a):
        return self.offers.pop((a, b), None) is not None

    def accept(self, b, a):
        """b accepts a's offer: both stakes held. -> (challenge id, bo, coins) or why not (a string)"""
        o = self.offers.pop((a, b), None)
        if o is None or self.now() - o["at"] >= MM_OFFER_S:
            return "El reto ya vencio."
        why = self.can_challenge(a, b, o["bo"], o["coins"])
        if why:
            return why
        with self.db:
            cur = self.db.execute("INSERT INTO challenges (a, b, bo, coins, state, made) VALUES (?, ?, ?, ?, 'held', ?)", (a, b, o["bo"], o["coins"], self.now()))
            cid = cur.lastrowid
            self.move(a, -o["coins"], "hold", cid, "moneymatch %d" % cid)
            self.move(b, -o["coins"], "hold", cid, "moneymatch %d" % cid)
        for k in [k for k in self.offers if a in k or b in k]:
            del self.offers[k]
        return cid, o["bo"], o["coins"]

    def active_challenge(self, acc):
        r = self.db.execute("SELECT id, a, b, bo, coins, tid, games FROM challenges WHERE state = 'held' AND (a = ? OR b = ?)", (acc, acc)).fetchone()
        return None if r is None else dict(zip(("id", "a", "b", "bo", "coins", "tid", "games"), r))

    def challenge(self, cid):
        r = self.db.execute("SELECT id, a, b, bo, coins, tid, games, state, winner FROM challenges WHERE id = ?", (cid,)).fetchone()
        return None if r is None else dict(zip(("id", "a", "b", "bo", "coins", "tid", "games", "state", "winner"), r))

    def challenge_of_tid(self, tid):
        r = self.db.execute("SELECT id FROM challenges WHERE tid = ? AND state = 'held'", (tid,)).fetchone()
        return r[0] if r else None

    def set_tid(self, cid, tid):
        self.db.execute("UPDATE challenges SET tid = ? WHERE id = ?", (tid, cid))
        self.db.commit()

    def game_started(self, cid):
        """the set's first game began: from now on leaving loses the stake (before: everything back)"""
        self.db.execute("UPDATE challenges SET games = games + 1 WHERE id = ? AND state = 'held'", (cid,))
        self.db.commit()

    def pay(self, cid, winner, why="won the set"):
        """the set is over: the pot (both stakes) to winner. -> coins paid, or 0"""
        c = self.challenge(cid)
        if c is None or c["state"] != "held" or winner not in (bytes(c["a"]), bytes(c["b"])):
            return 0
        with self.db:
            self.move(winner, 2 * c["coins"], "win", cid, "moneymatch %d" % cid)
            self.db.execute("UPDATE challenges SET state = 'paid', closed = ?, winner = ?, why = ? WHERE id = ?", (self.now(), winner, why, cid))
        return 2 * c["coins"]

    def refund_challenge(self, cid, why):
        """both stakes back (a set cancelled before its first game, not finished, impossible to decide)"""
        c = self.challenge(cid)
        if c is None or c["state"] != "held":
            return False
        with self.db:
            for x in (bytes(c["a"]), bytes(c["b"])):
                self.move(x, c["coins"], "return", cid, "moneymatch %d: %s" % (cid, why))
            self.db.execute("UPDATE challenges SET state = 'refunded', closed = ?, why = ? WHERE id = ?", (self.now(), why, cid))
        return True

    # ---- what a game is told (SHOP_STATE lines; shop_lines)
    def lines(self, acc, msg=""):
        """the text lines of SHOP_STATE for acc (see ssbu_lobby.py SHOP)"""
        wk, items, left = self.current()
        mine = self.mains(acc)                           # (this player's fighters first)
        items = sorted(items, key=lambda i: mine.index(self.item(i)["fighter"]) if self.item(i)["fighter"] in mine else len(mine))
        t = self.now()
        out = ["bal %d %d" % (self.balance(acc), self.held(acc)), "wk %s %d" % (wk, left),
               "gf %d" % max(0, int(gift_start(t) + GIFT_PERIOD - t))]      # (2026-12-10) seconds to the next 1000 coins
        # (2026-12-14) the daily: "dly <day> <games> <needed> <coins> <paid 0/1> <seconds to the next day>" (paid here too:
        # the game asks every minute, so the coins come within a minute of the fifth game)
        day, n, paid, now_ = self.daily_pay(acc, t)
        if now_:
            self.log("shop: daily %s: %s got %d coins" % (day, acc.hex()[:8], DAILY_COINS))
        if day >= DAILY_FROM:
            out.append("dly %s %d %d %d %d %d" % (day, n, DAILY_GAMES, DAILY_COINS, paid, max(0, int(daily_start(t) + 86400.0 - t))))
            if now_:
                out[0] = "bal %d %d" % (self.balance(acc), self.held(acc))
        for iid in items:
            it = self.item(iid)
            out.append("it %d %d %s %d %d %s %s %d %d|%s|%s|%s" % (iid, it["price"], it["rarity"], int(self.owns(acc, iid)), it["size"], it["sha256"],
                                                                   it["fighter"], it["slot"], int(self.has_file(iid)) if self.dir else 1,
                                                                   it["name"], it["author"], it["link"]))
        for it in self.inventory(acc):
            if it["id"] in items:
                continue
            out.append("inv %d %d %s %s %d %d|%s|%s|%s" % (it["id"], it["size"], it["sha256"], it["fighter"], it["slot"],
                                                          int(self.has_file(it["id"])) if self.dir else 1, it["name"], it["author"], it["link"]))
        for f, i in sorted(self.equipped(acc).items()):
            out.append("eq %s %d" % (f, i))
        if msg:
            out.append("msg %s" % clean_text(msg, 120))
        return out

    # ---- (2026-12-10) the club's invitations: a member's one-use link brings a friend; both get coins once the friend plays
    def invite_week(self, acc):
        """(2026-12-27, owner: "si ya pudiste invitar una vez no tenes que seguir jugando") the account made an invitation
        before, or once played on INV_ACTIVE_DAYS different days within 7: it is not asked again"""
        if self.db.execute("SELECT 1 FROM club_invites WHERE inviter = ? LIMIT 1", (acc,)).fetchone():
            return True
        first, last = {}, {}                         # each day's first and last game
        for (at,) in self.db.execute("SELECT at FROM games WHERE state IN ('ok', 'left') AND (p1 = ? OR p2 = ?)", (acc, acc)):
            d = int((at - INV_DAY_SHIFT) // DAY)
            first[d] = min(at, first.get(d, at))
            last[d] = max(at, last.get(d, at))
        ds = sorted(first)
        return any(first[b] - last[a] < 7 * DAY for a, b in zip(ds, ds[INV_ACTIVE_DAYS - 1:]))

    def invite_progress(self, acc):
        """(why not, or None; games, first game's age in days, active days of the last 7: all of them once it had its week)"""
        row = self.db.execute("SELECT banned, rank FROM players WHERE id = ?", (acc,)).fetchone()
        g = self.counted(acc)
        first = self.db.execute("SELECT MIN(at) FROM games WHERE state IN ('ok', 'left') AND (p1 = ? OR p2 = ?)", (acc, acc)).fetchone()[0]
        t = self.now()
        age = int((t - first) // DAY) if first else 0
        days = len({int((at - INV_DAY_SHIFT) // DAY) for (at,) in self.db.execute(
            "SELECT at FROM games WHERE state IN ('ok', 'left') AND (p1 = ? OR p2 = ?) AND at > ?", (acc, acc, t - 7 * DAY))})
        if days < INV_ACTIVE_DAYS and self.invite_week(acc):
            days = INV_ACTIVE_DAYS                   # (the game's panel shows it done)
        if row is None or row[0]:
            why = "Necesitas una cuenta ranked."
        elif g < INV_MIN_GAMES:
            why = "Juega %d partidas ranked (llevas %d)." % (INV_MIN_GAMES, g)
        elif row[1] is None or row[1] <= 1:          # (ladder.T_PLACEMENT: no elo yet)
            why = "Termina tus partidas de clasificacion para tener elo."
        elif age < INV_AGE_DAYS:
            why = "Tu primera ranked fue hace %d dia(s): faltan %d." % (age, INV_AGE_DAYS - age)
        elif days < INV_ACTIVE_DAYS:
            why = "Juega ranked %d dias distintos en una semana (llevas %d)." % (INV_ACTIVE_DAYS, days)
        else:
            why = None
        return why, g, age, days

    def invite_issue(self, acc, secret):
        """-> (code, None) or (None, why not)"""
        if not secret:
            return None, "Las invitaciones no estan activas en este servidor."
        why = self.invite_progress(acc)[0]
        if why:
            return None, why
        t = self.now()
        n_open = self.db.execute("SELECT COUNT(*) FROM club_invites WHERE inviter = ? AND account IS NULL AND expires > ?", (acc, t)).fetchone()[0]
        if n_open >= INV_OPEN_MAX:
            return None, "Ya tienes %d enlaces sin usar: espera a que tus amigos entren." % INV_OPEN_MAX
        # (2026-12-27, owner) an invitation already paid or expired does not count against the member
        n_day = self.db.execute("SELECT COUNT(*) FROM club_invites WHERE inviter = ? AND created > ? AND expires > ?"
                                " AND (rewarded IS NULL OR rewarded < 0)", (acc, t - DAY, t)).fetchone()[0]
        if n_day >= INV_DAILY:
            return None, "Hoy ya creaste %d enlaces: manana puedes crear mas." % INV_DAILY
        name = self.db.execute("SELECT name FROM players WHERE id = ?", (acc,)).fetchone()[0]
        exp = int(t + INV_TTL_DAYS * DAY)
        code = club_code(secret, name, exp)
        self.db.execute("INSERT INTO club_invites (code, inviter, inviter_name, created, expires) VALUES (?, ?, ?, ?, ?)",
                        (code, acc, name, t, exp))
        self.db.commit()
        return code, None

    def streamer_lines(self, acc):
        """(2026-12-10, owner: "Kaine me ayuda a stremear ... deberia de tener acceso a stremear") "cap 1" for a player on
        streamers.txt (the shop folder on the server: one ladder name a line, # comments; the owner edits it, read when it
        changes): that player's game lets OBS and the like capture it (display.c capture guard)"""
        row = self.db.execute("SELECT name FROM players WHERE id = ?", (acc,)).fetchone()
        return ["cap 1"] if row and self.is_streamer(row[0]) else []

    def streamers(self):
        """the names on streamers.txt (casefolded), read again when the file changes"""
        if not self.dir:
            return set()
        p = os.path.join(self.dir, "streamers.txt")
        try:
            mt = os.path.getmtime(p)
        except OSError:
            return set()
        if getattr(self, "_streamers_mt", None) != mt:
            try:
                with open(p, encoding="utf-8") as f:
                    self._streamers = {ln.split("#")[0].strip().casefold() for ln in f} - {""}
            except OSError:
                self._streamers = set()
            self._streamers_mt = mt
        return self._streamers

    def is_streamer(self, name):
        """(2026-12-15) name is on streamers.txt: its stream shows on the Tournament Room's giant screen"""
        return bool(name) and str(name).casefold() in self.streamers()

    def invite_lines(self, acc):
        """ivp <can 0/1> <games> <need> <age> <need> <days> <need>|<why not>; ivl <state> <expires> <link>|<guest> (state 0 waiting,
        1 joined, 2 reward paid, 3 expired, 4 no reward: same home); ivt <kind 1 joined / 2 paid> <coins>|<guest> once each"""
        why, g, age, days = self.invite_progress(acc)
        out = ["ivp %d %d %d %d %d %d %d|%s" % (int(why is None), g, INV_MIN_GAMES, age, INV_AGE_DAYS, days, INV_ACTIVE_DAYS, why or "")]
        t = self.now()
        rows = self.db.execute("SELECT c.code, c.inviter_name, c.expires, c.account, c.rewarded, c.told, p.name FROM club_invites c"
                               " LEFT JOIN players p ON p.id = c.account WHERE c.inviter = ? ORDER BY c.created DESC LIMIT 12", (acc,)).fetchall()
        for code, iname, exp, guest, paid, told, gname in rows:
            st = (2 if paid and paid > 0 else 4) if paid else (1 if guest else (3 if exp <= t else 0))
            out.append("ivl %d %d %s|%s" % (st, int(exp), club_link(code, iname), clean_text(gname or "", 32)))
            if guest and told < 1:
                out.append("ivt 1 0|%s" % clean_text(gname or "", 32))
                self.db.execute("UPDATE club_invites SET told = 1 WHERE code = ?", (code,))
            if paid and paid > 0 and told < 2:
                out.append("ivt 2 %d|%s" % (INV_REWARD, clean_text(gname or "", 32)))
                self.db.execute("UPDATE club_invites SET told = 2 WHERE code = ?", (code,))
        mine = self.db.execute("SELECT c.inviter_name, c.rewarded FROM club_invites c WHERE c.account = ?", (acc,)).fetchone()
        if mine and mine[1] and mine[1] > 0:
            out.append("ivw %d|%s" % (INV_WELCOME, clean_text(mine[0], 32)))
        self.db.commit()
        return out

    def invite_rewards(self):
        """(hourly) a guest with INV_GUEST_GAMES counted games: the member and the guest get their coins (once, the ledger's key)"""
        out = []
        for code, inviter, guest in self.db.execute("SELECT code, inviter, account FROM club_invites WHERE account IS NOT NULL"
                                                    " AND rewarded IS NULL").fetchall():
            inviter, guest = bytes(inviter), bytes(guest)
            if self.counted(guest) < INV_GUEST_GAMES:
                continue
            if self.same_home(inviter, guest):
                self.db.execute("UPDATE club_invites SET rewarded = -1 WHERE code = ?", (code,))
                out.append("club: invitation %s..: the guest is from the inviter's home: no reward" % code[:6])
                continue
            self.move(inviter, INV_REWARD, "invite", guest.hex())
            self.move(guest, INV_WELCOME, "welcome", inviter.hex())
            self.db.execute("UPDATE club_invites SET rewarded = ? WHERE code = ?", (self.now(), code))
            out.append("club: invitation %s..: the guest played %d ranked: %d + %d coins" % (code[:6], INV_GUEST_GAMES, INV_REWARD, INV_WELCOME))
        self.db.commit()
        return out

    def rival_lines(self, me, rival):
        """(at a station / in a set) "rv <fighter> <id> <size> <sha256> <on the server 0/1>" for each skin the rival has on
        (its game downloads the one of the rival's fighter: skins only change what is drawn, so each game shows what it has);
        "up <id>" for each of mine the server lacks (my game uploads it: POST /api/shop/up/<id>, its sha256 checked)"""
        out = []
        if rival is not None:
            for f, i in sorted(self.equipped(rival).items()):
                it = self.item(i)
                if it is not None and it["state"] == "ok":
                    out.append("rv %s %d %d %s %d" % (f, i, it["size"], it["sha256"], int(self.has_file(i)) if self.dir else 1))
        if self.dir:
            for f, i in sorted(self.equipped(me).items()):
                it = self.item(i)
                if it is not None and it["state"] == "ok" and not self.has_file(i):
                    out.append("up %d" % i)
        return out

    def watch_lines(self, players):
        """(2026-12-10, owner: "al espectador no le salen las skins?") a spectator's game: "sw <seat> <fighter> <id> <size> <sha256>
        <on the server 0/1>" for each skin the two players of the fight it watches have on (seat 0/1: the station's players
        in order, a set's players in the bracket's order; None: nobody there)"""
        out = []
        for seat, acc in enumerate(players[:2]):
            if acc is None:
                continue
            for f, i in sorted(self.equipped(acc).items()):
                it = self.item(i)
                if it is not None and it["state"] == "ok":
                    out.append("sw %d %s %d %d %s %d" % (seat, f, i, it["size"], it["sha256"], int(self.has_file(i)) if self.dir else 1))
        return out

    def take_upload(self, acc, iid, blob):
        """a player's game sends the file of a skin it owns that the server lacks: kept when its size and sha256 are the
        catalog's. Returns "" (kept) or the reason"""
        it = self.item(iid)
        if it is None or it["state"] != "ok":
            return "no such item"
        if not self.owns(acc, iid):
            return "not yours"
        if self.has_file(iid):
            return ""
        if len(blob) != it["size"] or sha256_hex(blob) != it["sha256"]:
            return "not the catalog's file"
        p = self.file_of(iid)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p + ".tmp", "wb") as f:
            f.write(blob)
        os.replace(p + ".tmp", p)
        self.log("shop: item %d's file came from a player's game" % iid)
        return ""


def pack_files(files):
    """our skin package (.skn): b"LSKN" + version u32 (1) + count u32 + count x (path length u16, path (UTF-8, forward
    slashes, archive path relative to the skin's root), size u32, bytes). files: [(path, bytes)]. Little-endian."""
    import struct
    out = [b"LSKN", struct.pack("<II", 1, len(files))]
    for path, data in files:
        p = path.replace("\\", "/").encode("utf-8")
        out += [struct.pack("<H", len(p)), p, struct.pack("<I", len(data)), data]
    return b"".join(out)


def unpack_files(blob):
    import struct
    if blob[:4] != b"LSKN":
        raise ValueError("not a skin package")
    ver, n = struct.unpack_from("<II", blob, 4)
    o, out = 12, []
    for _ in range(n):
        (pl,) = struct.unpack_from("<H", blob, o)
        path = blob[o + 2:o + 2 + pl].decode("utf-8")
        (sz,) = struct.unpack_from("<I", blob, o + 2 + pl)
        o += 6 + pl
        out.append((path, blob[o:o + sz]))
        o += sz
    if o != len(blob):
        raise ValueError("trailing bytes")
    return out


def sha256_hex(data):
    return hashlib.sha256(data).hexdigest()
