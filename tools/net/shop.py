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
week (from Monday ROTATION_HOUR UTC) shows ROTATION_SIZE items; the next week's list is made STAGE_DAYS before it starts
("staged", so the mini PC has days to push its files: wanted()), and published at its start with the items whose files
arrived (missing ones are left out; none at all: last week's list again). An item bought is the player's forever.

QUARANTINE. A skin that fails to load in QUARANTINE_REPORTS different players' games is taken out of the shop and
every buyer gets its price back (as the admin's "Retirar").

MONEYMATCHES. challenge(): the stake of both players is set aside when the challenged one accepts (hold); the set's winner
gets both (win); a set cancelled before its first game, or not finished in CHALLENGE_MAX_S, gives each its stake back
(return). Rules: MM_MIN .. MM_MAX coins, MM_MIN_GAMES counted ladder games each, never between accounts of one home
(ladder.py homes) or one PC, at most MM_PAIR_DAY coins won from the same person in a day.

Python 3.8+, standard library only. No game content."""
import datetime
import hashlib
import json
import os
import random
import sqlite3
import time

GIFT_MONTHLY = 1000               # coins each active account gets every month (owner: "regalo coins cada mes")
GIFT_ACTIVE_DAYS = 30             # active: its game was on the lobby in the last 30 days
PRICES = {"comun": 300, "rara": 600, "epica": 1000, "legendaria": 1500}
RARITY_WEIGHT = {"comun": 6, "rara": 3, "epica": 2, "legendaria": 1}
ROTATION_SIZE = 12
ROTATION_HOUR = 5                 # the week starts on Monday at 05:00 UTC (midnight in Mexico City / Lima / Bogota)
STAGE_DAYS = 4                    # the next week's list is made on Thursday (4 days ahead: the mini PC may be off that long)
ROTATION_REPEAT_WEEKS = 8         # an item shown is not shown again for this many weeks (when the catalog allows)
QUARANTINE_REPORTS = 3            # different players whose game could not load a skin: it leaves the shop
MM_MIN, MM_MAX = 50, 1000         # a moneymatch's stake per player
MM_MIN_GAMES = 10                 # counted ladder games an account needs to play a moneymatch
MM_PAIR_DAY = 2000                # coins one player may win from the same person in 24 h
MM_OFFER_S = 60.0                 # an offer not answered in this many seconds expires (owner: "on the go, rapido")
CHALLENGE_MAX_S = 2 * 3600.0      # a held moneymatch not finished by then: both stakes back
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
CREATE TABLE IF NOT EXISTS challenges (id INTEGER PRIMARY KEY, a BLOB NOT NULL, b BLOB NOT NULL, bo INTEGER NOT NULL,
    coins INTEGER NOT NULL, state TEXT NOT NULL, made REAL NOT NULL, closed REAL, tid INTEGER, winner BLOB, why TEXT,
    games INTEGER NOT NULL DEFAULT 0);
"""


def week_start(t):
    """the start (unix s) of the shop week t is in: Monday ROTATION_HOUR:00 UTC"""
    d = datetime.datetime.fromtimestamp(t, UTC)
    m = datetime.datetime(d.year, d.month, d.day, ROTATION_HOUR, tzinfo=UTC) - datetime.timedelta(days=d.weekday())
    if m > d:
        m -= datetime.timedelta(days=7)
    return m.timestamp()


def week_key(t):
    """"2026-12-14": the date of the week's Monday"""
    return datetime.datetime.fromtimestamp(week_start(t), UTC).strftime("%Y-%m-%d")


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
        """every account seen in the last GIFT_ACTIVE_DAYS gets this month's gift once. Returns how many got it now."""
        month, n = month_key(self.now()), 0
        for (acc,) in self.db.execute("SELECT id FROM players WHERE banned = 0 AND seen IS NOT NULL AND seen > ?",
                                      (self.now() - GIFT_ACTIVE_DAYS * DAY,)).fetchall():
            if self.move(bytes(acc), GIFT_MONTHLY, "gift", month, "regalo de %s" % month):
                n += 1
        if n:
            self.db.commit()
        return n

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
        return wk, items, max(0, int(week_start(t) + 7 * DAY - t))

    def pick(self, week, n=ROTATION_SIZE):
        """n items for week: by rarity weight, none shown in the last ROTATION_REPEAT_WEEKS weeks when the catalog has enough"""
        recent = {r[0] for r in self.db.execute("SELECT item FROM shop_rotation WHERE week < ? AND week >= ?",
                                                (week, (datetime.datetime.strptime(week, "%Y-%m-%d") - datetime.timedelta(weeks=ROTATION_REPEAT_WEEKS)).strftime("%Y-%m-%d")))}
        rows = self.db.execute("SELECT id, rarity, link FROM items WHERE state = 'ok' ORDER BY id").fetchall()
        mod = {r[0]: (r[2] or str(r[0])) for r in rows}
        pool = [(r[0], r[1]) for r in rows]
        fresh = [p for p in pool if p[0] not in recent]
        rng = random.Random(week)            # (the same week picks the same items: a restart changes nothing)
        out, mods = [], set()
        # (2026-12-10) one item per mod (its colours are separate items) while there are other mods: a varied week
        for cand, one_per_mod in ((fresh, True), ([p for p in pool if p not in fresh], True), (fresh, False), (pool, False)):
            cand = [p for p in cand if p[0] not in out]
            while cand and len(out) < n:
                w = [RARITY_WEIGHT.get(r, 1) for _, r in cand]
                k = rng.choices(range(len(cand)), weights=w)[0]
                iid = cand.pop(k)[0]
                if one_per_mod and mod[iid] in mods:
                    continue
                out.append(iid)
                mods.add(mod[iid])
        return out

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
        weeks = (week_key(t), week_key(t + 7 * DAY))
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
            out.append("shop: monthly gift: %d account(s) got %d coins" % (n, GIFT_MONTHLY))
        t = self.now()
        self.current()
        if t >= week_start(t) + (7 - STAGE_DAYS) * DAY:
            self.stage(week_key(t + 7 * DAY))
        if self.dir:
            out += self.write_wanted()
            out += self.clean_files()
            out += self.alerts()
        for (cid,) in self.db.execute("SELECT id FROM challenges WHERE state = 'held' AND made < ?", (t - CHALLENGE_MAX_S,)).fetchall():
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
        keep = {r[0] for r in self.db.execute("SELECT item FROM shop_rotation WHERE week IN (?, ?)", (week_key(t), week_key(t + 7 * DAY)))}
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
            return "La apuesta es de %d a %d SotoCoins." % (MM_MIN, MM_MAX)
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
        out = ["bal %d %d" % (self.balance(acc), self.held(acc)), "wk %s %d" % (wk, left)]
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
