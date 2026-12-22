#!/usr/bin/env python3
"""town.py - (2026-12-22, owner: "que mas le podriamos meter al smash town para que sea mas interactivo y la gente quiera
volver") SMASH TOWN's own things, all of them over the ladder's database and shop.Shop's wallet:

  the FOUNTAIN   one coin thrown a day (the daily's day, 06:00 UTC): a prize by chance; days in a row are a streak that adds
                 to the prize and shows as a flame beside the name on the map
  the MISSIONS   three a week (the shop's week), from a fixed list, the same for everyone; counted from the ladder's games
                 with the daily's rules; paid by themselves, once each, plus a bonus for the three
  the KINGS      SE BUSCA's upper half (owner: "que sea del campeon de el ultimo torneo o el #1 de el ranking ambos y para
                 cobrar esa recompensa tiene que retarlo a una batalla en el palenque"): the ranking's #1 of the week and
                 the last tournament's champion each carry KING_COINS that the game puts up; whoever beats one of them in
                 a set at EL PALENQUE takes it, once. A refused challenge raises it KING_STEP (each challenger counts once),
                 up to KING_CAP. A set the king wins is a defense, counted on the poster. (bounty.py is the lower half:
                 the ranked win streaks.)
  the SHOP       clothes for the map's figure (pieces only the shop gives: tools/hall_map/bake.py writes town_wear.json)
                 and pets that follow it. Bought with SotoCoins, kept for good. WEAR_SHOWN clothes a week.
  the STATUES    the last finished week's three with most ranked wins and the last champion, with their figures
  the BALL       one ball in the square's court, kicked by walking into it; two goals, the day's score (memory only)

Coins: always shop.move with a ref that says what was paid (a second time is refused by the ledger's unique key); what the
shop sells leaves the game (nobody gets it). Every number is in the block below: they are this file's guesses, not the
owner's, except the kings' (1000, +100 a refusal, 2000 at most).

Standard library only. Used by ssbu_lobby.py (TOWN / TOWN_STATE / BALL) and coliseo.py (the kings); tested by test_town.py.
"""
import json
import math
import os
import random
import time

try:
    import shop as shop_mod
except ImportError:                      # (the lobby loads its modules by path: it hands its own)
    shop_mod = None

# ---- the numbers
FOUNTAIN = ((50, 55), (75, 25), (100, 14), (250, 5), (500, 1))     # (coins, chances in 100)
STREAK_COINS, STREAK_MOST = 10, 70       # each day in a row after the first adds this, at most
STREAK_FLAME = 3                         # days in a row from which the flame shows
MISSIONS_SHOWN = 3
MISSION_ALL = 300                        # the three done (owner 2026-12-22: 500 -> 300, the furniture dearer instead)
# id, coins, needed, Spanish, English ("%d": needed)
MISSIONS = (
    ("play", 300, 15, "Juega %d partidas ranked", "Play %d ranked games"),
    ("win", 300, 10, "Gana %d partidas ranked", "Win %d ranked games"),
    ("chars", 300, 3, "Gana con %d peleadores distintos", "Win with %d different fighters"),
    ("rivals", 250, 5, "Juega contra %d rivales distintos", "Play against %d different rivals"),
    ("row", 200, 3, "Gana %d ranked seguidas", "Win %d ranked games in a row"),
    ("days", 250, 4, "Juega ranked en %d dias distintos", "Play ranked on %d different days"),
)
KING_COINS, KING_STEP, KING_CAP = 1000, 100, 2000      # (the owner's, 2026-12-22)
KING_CHAMP_DAYS = 30                     # a champion's poster comes down after this long without a new tournament
WEAR_SHOWN = 24                         # (2026-12-22: 8 -> 24 of the 65; a game before that day shows the first 16)
WEAR_KINDS = ("outfit", "hair", "acc")   # (the look code's fields that the shop may lock; their numbers in the game: 2, 3, 4)
WEAR_KIND_N = {"outfit": 2, "hair": 3, "acc": 4}
# (their pictures: tools/hall_map/bake.py PETS, the same numbers)
PETS = ((1, "Gato", 2000), (2, "Gato negro", 2500), (3, "Honguito rojo", 2500), (4, "Honguito morado", 3000), (5, "Monstruito", 3500),
        (6, "Fantasmita", 4000), (7, "Hongo Rey", 5000),
        # (2026-12-22, owner: "anade muchas mas cosas a la tienda"; tools/hall_map/bake.py PETS: the same numbers)
        (8, "Gato dorado", 6000), (9, "Gato blanco", 2500), (10, "Gato neon", 3000), (11, "Gato morado", 3000),
        (12, "Monstruito fantasma", 4500), (13, "Honguito dorado", 6000), (14, "Honguito neon", 3500), (15, "Monstruito dorado", 7000),
        (16, "Gato rojo", 3000))
KINGS_S = 2.0                            # the posters are read from the database at most this often
MISSIONS_S = 20.0                        # one account's missions are counted again at most this often
STATUES_S = 600.0                        # the statues are worked out again this often
WEEK = 7 * 86400.0
DAY = 86400.0
# the ball (pixels of the town's map; tools/hall_map/make_map.py town(): the court is tiles x 17..26, y 22..27, 16 px each)
COURT = (272.0, 352.0, 432.0, 448.0)     # x0, y0, x1, y1
GOAL_Y = (384.0, 416.0)                  # the goals' mouths on the left and right edges
BALL_R = 5.0
BALL_K = 1.4                             # friction: speed = speed0 * exp(-K t)
BALL_KICK = 230.0                        # px / s after a kick
BALL_REACH = 26.0                        # how near its kicker must be
BALL_STILL = 6.0                         # px / s under which it stops
BALL_GOAL_S = 2.0                        # after a goal the ball waits this long in the middle
KICK_GAP = 0.2                           # one player's kicks at most this often

SCHEMA = """
CREATE TABLE IF NOT EXISTS town_fountain (account BLOB NOT NULL, day TEXT NOT NULL, prize INTEGER NOT NULL,
    streak INTEGER NOT NULL, at REAL NOT NULL, PRIMARY KEY (account, day));
CREATE TABLE IF NOT EXISTS town_owned (account BLOB NOT NULL, kind TEXT NOT NULL, piece INTEGER NOT NULL, at REAL NOT NULL,
    price INTEGER NOT NULL, PRIMARY KEY (account, kind, piece));
CREATE TABLE IF NOT EXISTS town_pet (account BLOB PRIMARY KEY, pet INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS town_looks (account BLOB PRIMARY KEY, avatar INTEGER NOT NULL, code INTEGER NOT NULL, at REAL NOT NULL);
CREATE TABLE IF NOT EXISTS town_kings (id INTEGER PRIMARY KEY, kind TEXT NOT NULL, key TEXT NOT NULL, target BLOB NOT NULL,
    rejects INTEGER NOT NULL DEFAULT 0, defenses INTEGER NOT NULL DEFAULT 0, claimed_by BLOB, claimed REAL, paid INTEGER,
    made REAL NOT NULL, UNIQUE (kind, key));
CREATE TABLE IF NOT EXISTS town_rejects (king INTEGER NOT NULL, challenger BLOB NOT NULL, PRIMARY KEY (king, challenger));
"""


def _daily_start(t):
    return ((t - 6 * 3600.0) // DAY) * DAY + 6 * 3600.0


def _daily_key(t):
    return time.strftime("%Y-%m-%d", time.gmtime(t - 6 * 3600.0))


def king_coins(rejects):
    return min(KING_CAP, KING_COINS + KING_STEP * max(0, int(rejects)))


def load_wear(path=None):
    """town_wear.json (written by tools/hall_map/bake.py): {"outfit": [{"i": index, "price": coins, "name": ...}], ...}
    -> {kind: {index: (price, name)}}; no file: nothing is locked and the shop has no clothes"""
    path = path or os.path.join(os.path.dirname(os.path.abspath(__file__)), "town_wear.json")
    out = {k: {} for k in WEAR_KINDS}
    try:
        with open(path, encoding="utf-8") as f:
            doc = json.load(f)
        for k in WEAR_KINDS:
            for it in doc.get(k) or []:
                out[k][int(it["i"])] = (int(it["price"]), str(it.get("name") or "")[:40])
    except (OSError, ValueError, KeyError, TypeError):
        return {k: {} for k in WEAR_KINDS}
    return out


def code_fields(code):
    """the map figure's look code -> {"outfit", "hair", "acc"} piece indexes (acc: -1 none); None: a ready-made figure"""
    if not code >> 31 & 1:
        return None
    return {"outfit": code >> 7 & 255, "hair": code >> 15 & 255, "acc": (code >> 23 & 255) - 1}


def code_with(code, kind, index):
    if kind == "outfit":
        return (code & ~(255 << 7)) | ((index & 255) << 7)
    if kind == "hair":
        return (code & ~(255 << 15)) | ((index & 255) << 15)
    return (code & ~(255 << 23)) | (((index + 1) & 255) << 23)


class Ball:
    """The square's ball: a straight run that friction slows (x(t) = x0 + v0 / K * (1 - exp(-K t)), the same sum in the
    game, so only a kick, a bounce and a goal are sent). Memory only."""

    def __init__(self, now):
        self.score, self.day = [0, 0], None
        self.seq, self.last, self.goal_at, self.sent = 0, "", None, 0.0
        self.kicks = {}
        self.place(now)

    def place(self, now):
        self.x0, self.y0 = (COURT[0] + COURT[2]) / 2, (COURT[1] + COURT[3]) / 2
        self.vx = self.vy = 0.0
        self.t0 = now

    def at(self, now):
        f = (1.0 - math.exp(-BALL_K * max(0.0, now - self.t0))) / BALL_K
        return self.x0 + self.vx * f, self.y0 + self.vy * f

    def speed(self, now):
        d = math.exp(-BALL_K * max(0.0, now - self.t0))
        return self.vx * d, self.vy * d

    def restart(self, now, x, y, vx, vy):
        self.x0, self.y0, self.vx, self.vy, self.t0 = x, y, vx, vy, now
        self.seq = (self.seq + 1) & 0xFFFF

    def kick(self, who, name, px, py, dx, dy, now):
        """a player at (px, py) kicks towards (dx, dy). -> True when the ball went"""
        if self.goal_at is not None or now - self.kicks.get(who, -1e9) < KICK_GAP:
            return False
        x, y = self.at(now)
        n = math.hypot(dx, dy)
        if n < 1e-3 or math.hypot(px - x, py - y) > BALL_REACH:
            return False
        self.kicks[who] = now
        if len(self.kicks) > 200:
            self.kicks = {k: v for k, v in self.kicks.items() if now - v < 5.0}
        self.last = name
        self.restart(now, x, y, dx / n * BALL_KICK, dy / n * BALL_KICK)
        return True

    def tick(self, now, day):
        """-> True when something to tell happened (a bounce, a goal, the ball back in the middle, a new day)"""
        if day != self.day:
            self.day, self.score = day, [0, 0]
            return True
        if self.goal_at is not None:
            if now - self.goal_at < BALL_GOAL_S:
                return False
            self.goal_at = None
            self.place(now)
            self.seq = (self.seq + 1) & 0xFFFF
            return True
        if not self.vx and not self.vy:
            return False
        x, y = self.at(now)
        vx, vy = self.speed(now)
        if math.hypot(vx, vy) < BALL_STILL:
            self.restart(now, min(max(x, COURT[0] + BALL_R), COURT[2] - BALL_R), min(max(y, COURT[1] + BALL_R), COURT[3] - BALL_R), 0.0, 0.0)
            return True
        hit = False
        for side, edge in ((0, COURT[0] + BALL_R), (1, COURT[2] - BALL_R)):
            if (x <= edge and vx < 0) if side == 0 else (x >= edge and vx > 0):
                if GOAL_Y[0] <= y <= GOAL_Y[1]:
                    self.score[1 - side] += 1                # (a ball in the left goal: the right side's goal)
                    self.goal_at = now
                    self.restart(now, x, y, 0.0, 0.0)
                    return True
                x, vx, hit = edge, -vx * 0.8, True
        if y <= COURT[1] + BALL_R and vy < 0:
            y, vy, hit = COURT[1] + BALL_R, -vy * 0.8, True
        elif y >= COURT[3] - BALL_R and vy > 0:
            y, vy, hit = COURT[3] - BALL_R, -vy * 0.8, True
        if hit:
            self.restart(now, x, y, vx, vy)
        return hit

    def state(self, now):
        """-> (x, y, vx, vy at the run's start, the run's age in ms, score left, score right, seq, goal 0/1, last kicker)"""
        return (int(self.x0), int(self.y0), int(self.vx), int(self.vy), min(65535, int(max(0.0, now - self.t0) * 1000)),
                self.score[0], self.score[1], self.seq, 1 if self.goal_at is not None else 0, self.last)


class Town:
    """shop: shop.Shop. top: () -> the ranking's first account (or None). leaders: (start, end) -> accounts by ranked wins.
    name: account -> its name. Single writer: the lobby's loop."""

    def __init__(self, shop, top=None, leaders=None, name=None, now=time.time, log=None, rng=None, wear=None):
        self.shop, self.db, self.now = shop, shop.db, now
        self.top, self.leaders = top or (lambda: None), leaders or (lambda a, b: [])
        self.name = name or (lambda acc: "?")
        self.log = log or (lambda s: None)
        self.rng = rng or random.Random()
        self.db.executescript(SCHEMA)
        self.db.commit()
        self.wear = wear if wear is not None else load_wear()
        self.own, self.pets, self.looks = {}, {}, {}      # caches: account -> {kind: set}, account -> pet, account -> (avatar, code)
        self.looks_dirty = False
        self.fires, self.mcache = {}, {}                  # account -> (day, streak); account -> (when, missions())
        self.king_week = None
        self.kcache = None                                # (when, kings()): the posters are read at most every KINGS_S
        self.stat, self.stat_at = [], -1e9
        self.ball = Ball(time.monotonic())

    def ok(self, acc):
        return acc is not None and self.db.execute("SELECT 1 FROM players WHERE id = ? AND NOT banned", (acc,)).fetchone() is not None

    def week(self, t=None):
        t = self.now() if t is None else t
        if shop_mod is not None:
            return shop_mod.week_start(t), shop_mod.week_key(t)
        s = (t // WEEK) * WEEK
        return s, time.strftime("%Y-%m-%d", time.gmtime(s))

    def spare(self, acc):
        """coins acc may spend now"""
        return self.shop.balance(acc)

    # ---- the fountain
    def streak(self, acc):
        """acc's days in a row with a coin thrown, alive today (thrown today, or yesterday and not yet today)"""
        t = self.now()
        today = _daily_key(t)
        hit = self.fires.get(acc)
        if hit is not None and hit[0] == today:
            return hit[1]
        n = 0
        for day in (today, _daily_key(t - DAY)):
            row = self.db.execute("SELECT streak FROM town_fountain WHERE account = ? AND day = ?", (acc, day)).fetchone()
            if row:
                n = row[0]
                break
        if len(self.fires) > 2000:
            self.fires.clear()
        self.fires[acc] = (today, n)
        return n

    def fountain(self, acc):
        """-> (day, thrown today 0/1, streak, today's prize (0: not thrown), seconds to the next day)"""
        t = self.now()
        day = _daily_key(t)
        row = self.db.execute("SELECT prize, streak FROM town_fountain WHERE account = ? AND day = ?", (acc, day)).fetchone()
        left = int(_daily_start(t) + DAY - t)
        return (day, 1, row[1], row[0], left) if row else (day, 0, self.streak(acc), 0, left)

    def toss(self, acc):
        """acc throws today's coin. -> (None, prize, streak), or (why not, 0, 0)"""
        if not self.ok(acc):
            return "La fuente necesita una cuenta ranked.", 0, 0
        t = self.now()
        day = _daily_key(t)
        if self.db.execute("SELECT 1 FROM town_fountain WHERE account = ? AND day = ?", (acc, day)).fetchone():
            return "Ya tiraste tu moneda de hoy. Vuelve manana.", 0, 0
        y = self.db.execute("SELECT streak FROM town_fountain WHERE account = ? AND day = ?", (acc, _daily_key(t - DAY))).fetchone()
        streak = (y[0] if y else 0) + 1
        roll, base = self.rng.random() * sum(w for _c, w in FOUNTAIN), FOUNTAIN[0][0]
        for coins, w in FOUNTAIN:
            if roll < w:
                base = coins
                break
            roll -= w
        prize = base + min(STREAK_MOST, STREAK_COINS * (streak - 1))
        with self.db:
            if not self.shop.move(acc, prize, "fountain", day, "fuente del %s (racha %d)" % (day, streak)):
                return "Ya tiraste tu moneda de hoy. Vuelve manana.", 0, 0
            self.db.execute("INSERT INTO town_fountain (account, day, prize, streak, at) VALUES (?, ?, ?, ?, ?)", (acc, day, prize, streak, t))
        self.fires[acc] = (day, streak)
        self.log("town: fountain: %s +%d (streak %d)" % (self.name(acc), prize, streak))
        return None, prize, streak

    # ---- the missions
    def week_missions(self, key):
        return random.Random("missions " + key).sample(MISSIONS, MISSIONS_SHOWN)

    def week_games(self, acc, start):
        """acc's games of the week that starts at `start` that count (the daily's rules): [(won, rival, fighter, day)]"""
        out, homes = [], {}
        for p1, p2, state, winner, c1, c2, at in self.db.execute(
                "SELECT p1, p2, state, winner, chara1, chara2, at FROM games WHERE state IN ('ok', 'left') AND at >= ? AND at < ?"
                " AND (p1 = ? OR p2 = ?) ORDER BY at, id", (start, start + WEEK, acc, acc)).fetchall():
            if p1 is None or p2 is None:
                continue
            p1, p2 = bytes(p1), bytes(p2)
            mine = 0 if p1 == acc else 1
            if state == "left" and winner != mine:
                continue
            other = p2 if mine == 0 else p1
            if other not in homes:
                homes[other] = self.shop.same_home(acc, other)
            if homes[other]:
                continue
            out.append((winner == mine, other, c1 if mine == 0 else c2, _daily_key(at)))
        return out

    @staticmethod
    def progress(mid, games):
        if mid == "play":
            return len(games)
        if mid == "win":
            return sum(1 for g in games if g[0])
        if mid == "chars":
            return len({g[2] for g in games if g[0] and g[2]})
        if mid == "rivals":
            return len({g[1] for g in games})
        if mid == "days":
            return len({g[3] for g in games})
        best = run = 0                                       # "row"
        for g in games:
            run = run + 1 if g[0] else 0
            best = max(best, run)
        return best

    def missions(self, acc, t=None):
        """the week of t (now): pays what is done and not paid. -> (week key, seconds left, [(id, have, need, coins, paid,
        es, en)], all three paid 0/1, coins paid now)"""
        t = self.now() if t is None else t
        start, key = self.week(t)
        games = self.week_games(acc, start)
        paid_refs = {r[0] for r in self.db.execute("SELECT ref FROM coin_ledger WHERE account = ? AND reason IN ('mission', 'mission_all')"
                                                   " AND ref LIKE ?", (acc, key + "%")).fetchall()}
        can = self.ok(acc)
        rows, now_paid, done = [], 0, 0
        for mid, coins, need, es, en in self.week_missions(key):
            have = min(need, self.progress(mid, games))
            ref = "%s:%s" % (key, mid)
            paid = ref in paid_refs
            if have >= need and not paid and can and self.shop.move(acc, coins, "mission", ref, "mision %s" % mid):
                paid, now_paid = True, now_paid + coins
            done += 1 if paid else 0
            rows.append((mid, have, need, coins, 1 if paid else 0, es % need, en % need))
        all_paid = key in paid_refs
        if done == len(rows) and not all_paid and can and self.shop.move(acc, MISSION_ALL, "mission_all", key, "las 3 misiones"):
            all_paid, now_paid = True, now_paid + MISSION_ALL
        if now_paid:
            self.db.commit()
            self.log("town: missions: %s +%d" % (self.name(acc), now_paid))
        return key, int(start + WEEK - t), rows, 1 if all_paid else 0, now_paid

    def missions_all(self):
        """(hourly) whoever played this week or the last one and whose game did not ask since: paid here"""
        t, n = self.now(), 0
        for when in (t - WEEK, t):
            start, _key = self.week(when)
            accs = set()
            for p1, p2 in self.db.execute("SELECT p1, p2 FROM games WHERE state IN ('ok', 'left') AND at >= ? AND at < ?", (start, start + WEEK)).fetchall():
                if p1 is not None and p2 is not None:
                    accs.add(bytes(p1)), accs.add(bytes(p2))
            for acc in accs:
                if self.missions(acc, min(when, start + WEEK - 1) if when < t else t)[4]:
                    n += 1
        return n

    # ---- the kings (SE BUSCA: the ranking's first and the last champion)
    def kings_refresh(self):
        """this week's #1 gets its poster (once a week: whoever was first when the week was first looked at)"""
        _start, key = self.week()
        if key == self.king_week:
            return
        if self.db.execute("SELECT 1 FROM town_kings WHERE kind = 'top' AND key = ?", (key,)).fetchone() is None:
            acc = self.top()
            if acc is None:
                return                                      # (nobody ranked yet: looked at again later)
            self.db.execute("INSERT OR IGNORE INTO town_kings (kind, key, target, made) VALUES ('top', ?, ?, ?)", (key, bytes(acc), self.now()))
            self.db.commit()
            self.log("town: wanted: the week's #1 is %s" % self.name(bytes(acc)))
        self.king_week = key

    def champion(self, acc, tid):
        """a tournament ended: its champion gets the poster (the last one's comes down). -> True when new"""
        cur = self.db.execute("INSERT OR IGNORE INTO town_kings (kind, key, target, made) VALUES ('champ', ?, ?, ?)", (str(tid), bytes(acc), self.now()))
        self.db.commit()
        self.stat_at, self.kcache = -1e9, None
        if cur.rowcount:
            self.log("town: wanted: the champion of tournament %s is %s" % (tid, self.name(bytes(acc))))
        return bool(cur.rowcount)

    def kings(self):
        """the posters up now: [{"id", "kind" ("top" / "champ"), "target", "coins", "rejects", "defenses", "claimed_by"}]"""
        t = self.now()
        if self.kcache is not None and 0 <= t - self.kcache[0] < KINGS_S:
            return self.kcache[1]
        self.kings_refresh()
        _start, key = self.week()
        rows = []
        r = self.db.execute("SELECT id, kind, target, rejects, defenses, claimed_by FROM town_kings WHERE kind = 'top' AND key = ?", (key,)).fetchone()
        if r:
            rows.append(r)
        r = self.db.execute("SELECT id, kind, target, rejects, defenses, claimed_by FROM town_kings WHERE kind = 'champ' AND made > ?"
                            " ORDER BY id DESC LIMIT 1", (self.now() - KING_CHAMP_DAYS * DAY,)).fetchone()
        if r:
            rows.append(r)
        out = [{"id": i, "kind": k, "target": bytes(tg), "coins": king_coins(rj), "rejects": rj, "defenses": df,
                "claimed_by": bytes(cb) if cb is not None else None} for i, k, tg, rj, df, cb in rows]
        self.kcache = (t, out)
        return out

    def king_open(self, acc):
        """the posters on acc that nobody took yet"""
        return [k for k in self.kings() if k["target"] == acc and k["claimed_by"] is None]

    def king_reject(self, target, challenger):
        """target refused (or let run out) challenger's fight at the Palenque. -> the coins added to its head now"""
        added = 0
        for k in self.king_open(target):
            if self.shop.same_home(target, challenger):
                continue
            cur = self.db.execute("INSERT OR IGNORE INTO town_rejects (king, challenger) VALUES (?, ?)", (k["id"], challenger))
            if cur.rowcount and k["coins"] < KING_CAP:
                self.db.execute("UPDATE town_kings SET rejects = rejects + 1 WHERE id = ?", (k["id"],))
                added += king_coins(k["rejects"] + 1) - k["coins"]
        self.db.commit()
        self.kcache = None
        if added:
            self.log("town: wanted: %s refused %s: +%d on its head" % (self.name(target), self.name(challenger), added))
        return added

    def king_result(self, winner, loser):
        """a Palenque set ended. The loser was wanted: the winner takes what was on its head (once a poster). The winner
        was wanted: a defense. -> coins paid to the winner"""
        paid = 0
        if not self.shop.same_home(winner, loser):
            for k in self.king_open(loser):
                if self.shop.move(winner, k["coins"], "bounty_king", str(k["id"]), "se busca: %s" % self.name(loser)):
                    paid += k["coins"]
                self.db.execute("UPDATE town_kings SET claimed_by = ?, claimed = ?, paid = ? WHERE id = ? AND claimed_by IS NULL",
                                (winner, self.now(), k["coins"], k["id"]))
            for k in self.king_open(winner):
                self.db.execute("UPDATE town_kings SET defenses = defenses + 1 WHERE id = ?", (k["id"],))
        self.db.commit()
        self.kcache = None
        if paid:
            self.log("town: wanted: %s beat %s at the Palenque: +%d SotoCoins" % (self.name(winner), self.name(loser), paid))
        return paid

    # ---- the shop: clothes
    def owned(self, acc):
        got = self.own.get(acc)
        if got is None:
            got = {k: set() for k in WEAR_KINDS + ("pet",)}
            for kind, piece in self.db.execute("SELECT kind, piece FROM town_owned WHERE account = ?", (acc,)).fetchall():
                got.setdefault(kind, set()).add(piece)
            if len(self.own) > 2000:
                self.own.clear()
            self.own[acc] = got
        return got

    def week_wear(self, key=None):
        """the clothes on sale this week: [(kind, index, price, name)]"""
        key = key or self.week()[1]
        every = sorted((k, i, p, n) for k in WEAR_KINDS for i, (p, n) in self.wear[k].items())
        if len(every) <= WEAR_SHOWN:
            return every
        return sorted(random.Random("wear " + key).sample(every, WEAR_SHOWN))

    def _pay(self, acc, price, reason, ref, note):
        if self.spare(acc) < price:
            return "No te alcanza: cuesta %d SotoCoins." % price
        return None if self.shop.move(acc, -price, reason, ref, note) else "Ya lo tienes."

    def wear_buy(self, acc, kind, index):
        """-> None, or why not"""
        if not self.ok(acc):
            return "La tienda necesita una cuenta ranked."
        it = next((w for w in self.week_wear() if w[0] == kind and w[1] == index), None)
        if it is None:
            return "Esa prenda no esta en la tienda esta semana."
        if index in self.owned(acc)[kind]:
            return "Ya tienes esa prenda."
        with self.db:
            why = self._pay(acc, it[2], "wear", "%s:%d" % (kind, index), it[3])
            if why:
                return why
            self.db.execute("INSERT OR IGNORE INTO town_owned (account, kind, piece, at, price) VALUES (?, ?, ?, ?, ?)", (acc, kind, index, self.now(), it[2]))
        self.owned(acc)[kind].add(index)
        self.log("town: shop: %s bought %s %d (%s) for %d" % (self.name(acc), kind, index, it[3], it[2]))
        return None

    def code_ok(self, acc, code):
        """the look code a game sent, with every piece the shop sells and acc does not have taken off"""
        f = code_fields(code)
        if f is None or not any(self.wear.values()):
            return code
        own = self.owned(acc) if acc is not None else None
        for kind in WEAR_KINDS:
            if f[kind] in self.wear[kind] and (own is None or f[kind] not in own[kind]):
                code = code_with(code, kind, -1 if kind == "acc" else 0)
        return code

    # ---- the shop: pets
    def pet(self, acc):
        if acc not in self.pets:
            row = self.db.execute("SELECT pet FROM town_pet WHERE account = ?", (acc,)).fetchone()
            if len(self.pets) > 2000:
                self.pets.clear()
            self.pets[acc] = row[0] if row else 0
        return self.pets[acc]

    def pet_buy(self, acc, pid):
        if not self.ok(acc):
            return "La tienda necesita una cuenta ranked."
        it = next((p for p in PETS if p[0] == pid), None)
        if it is None:
            return "Esa mascota no existe."
        if pid in self.owned(acc)["pet"]:
            return "Ya tienes esa mascota."
        with self.db:
            why = self._pay(acc, it[2], "pet", str(pid), it[1])
            if why:
                return why
            self.db.execute("INSERT OR IGNORE INTO town_owned (account, kind, piece, at, price) VALUES (?, 'pet', ?, ?, ?)", (acc, pid, self.now(), it[2]))
            self.db.execute("INSERT OR REPLACE INTO town_pet (account, pet) VALUES (?, ?)", (acc, pid))
        self.owned(acc)["pet"].add(pid)
        self.pets[acc] = pid
        self.log("town: shop: %s bought the pet %s for %d" % (self.name(acc), it[1], it[2]))
        return None

    def pet_set(self, acc, pid):
        """acc takes its pet pid out (0: none). -> None, or why not"""
        if pid and pid not in self.owned(acc)["pet"]:
            return "No tienes esa mascota."
        self.db.execute("INSERT OR REPLACE INTO town_pet (account, pet) VALUES (?, ?)", (acc, pid))
        self.db.commit()
        self.pets[acc] = pid
        return None

    # ---- the figures (for the statues and the posters, of players not in the room too)
    def look_save(self, acc, avatar, code):
        if self.looks.get(acc) == (avatar, code):
            return
        if len(self.looks) > 2000:
            self.looks.clear()
        self.looks[acc] = (avatar, code)
        self.db.execute("INSERT OR REPLACE INTO town_looks (account, avatar, code, at) VALUES (?, ?, ?, ?)", (acc, avatar, code, self.now()))
        self.looks_dirty = True

    def look(self, acc):
        got = self.looks.get(acc)
        if got is None:
            row = self.db.execute("SELECT avatar, code FROM town_looks WHERE account = ?", (acc,)).fetchone()
            got = (row[0], row[1]) if row else (hash(acc) % 20 & 31, 0)
        return got

    def statues(self):
        """[(place 1..3 of the last finished week / 4 the last champion, account)]"""
        t = self.now()
        if t - self.stat_at < STATUES_S:
            return self.stat
        start, _key = self.week(t)
        out = []
        try:
            lead = list(self.leaders(start - WEEK, start))[:3] or list(self.leaders(start, start + WEEK))[:3]
        except Exception as e:          # (the ladder's own connection: never the room's problem)
            self.log("town: statues: %r" % (e,))
            lead = []
        for i, acc in enumerate(lead):
            out.append((i + 1, bytes(acc)))
        row = self.db.execute("SELECT target FROM town_kings WHERE kind = 'champ' ORDER BY id DESC LIMIT 1").fetchone()
        if row:
            out.append((4, bytes(row[0])))
        self.stat, self.stat_at = out, t
        return out

    # ---- the hour, the second
    def hourly(self):
        n = self.missions_all()
        self.kings_refresh()
        return ["town: missions paid to %d account(s) whose game had not asked" % n] if n else []

    def flush(self):
        if self.looks_dirty:
            self.looks_dirty = False
            self.db.commit()

    # ---- TOWN_STATE's lines
    def lines(self, acc, ip_of=None, present=(), msg="", msg_n=0):
        """acc: the asking game's account (None: no ranked account). ip_of: account -> its address in the room now (or
        None). present: [(address, account)] of the room's members (their pets and streaks)."""
        ip_of = ip_of or (lambda a: None)
        out = []
        if acc is not None:
            day, thrown, streak, prize, left = self.fountain(acc)
            out.append("fn %s %d %d %d %d" % (day, thrown, streak, prize, left))
            hit = self.mcache.get(acc)                       # (the week's games are read at most every MISSIONS_S for one account)
            if hit is None or not 0 <= self.now() - hit[0] < MISSIONS_S:
                if len(self.mcache) > 2000:
                    self.mcache.clear()
                hit = self.mcache[acc] = (self.now(), self.missions(acc))
            key, left, rows, all_paid, _now = hit[1]
            left = max(0, left - int(self.now() - hit[0]))
            out.append("mi %s %d" % (key, left))
            for mid, have, need, coins, paid, es, en in rows:
                out.append("m %s %d %d %d %d|%s|%s" % (mid, have, need, coins, paid, es, en))
            out.append("mb %d %d" % (MISSION_ALL, all_paid))
        for k in self.kings():
            av, code = self.look(k["target"])
            out.append("wt %d %08x %d %d %d %d %u|%s|%s" % (1 if k["kind"] == "top" else 2, ip_of(k["target"]) or 0, k["coins"], k["defenses"],
                                                            1 if k["claimed_by"] is not None else 0, av, code, self.name(k["target"]),
                                                            self.name(k["claimed_by"]) if k["claimed_by"] is not None else ""))
        for place, a in self.statues():
            av, code = self.look(a)
            out.append("sx %d %d %u|%s" % (place, av, code, self.name(a)))
        own = self.owned(acc) if acc is not None else {k: set() for k in WEAR_KINDS + ("pet",)}
        for kind, index, price, name in self.week_wear():
            out.append("cs %d %d %d %d|%s" % (WEAR_KIND_N[kind], index, price, 1 if index in own[kind] else 0, name))
        for kind in WEAR_KINDS:                              # (every piece the shop locks, and which of them are this player's)
            if self.wear[kind]:
                out.append("lk %d %s" % (WEAR_KIND_N[kind], " ".join(str(i) for i in sorted(self.wear[kind]))))
            if own[kind]:
                out.append("ow %d %s" % (WEAR_KIND_N[kind], " ".join(str(i) for i in sorted(own[kind]))))
        for pid, name, price in PETS:
            out.append("pt %d %d %d|%s" % (pid, price, 1 if pid in own["pet"] else 0, name))
        if acc is not None:
            out.append("pm %d" % self.pet(acc))
        pets, fires = [], []
        for ip, a in present:
            if a is None:
                continue
            p = self.pet(a)
            if p:
                pets.append("%08x:%d" % (ip, p))
            s = self.streak(a)
            if s >= STREAK_FLAME:
                fires.append("%08x:%d" % (ip, min(s, 999)))
        for tag, lst in (("pr", pets), ("sk", fires)):
            for i in range(0, len(lst), 60):                 # (a line stays under a part's size)
                out.append(tag + " " + " ".join(lst[i:i + 60]))
        if msg:
            out.append("ms %d %s" % (msg_n, msg))
        return out
