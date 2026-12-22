#!/usr/bin/env python3
"""The Coliseo of Smash Town (2026-12-15, owner: "una sala ... tipo coliseo o pelea de gallos ... solo se podria hacer
una a la vez ... cuando elijan comenzar tienen que esperar 5mins y un anuncio le cae a todos"): ONE big moneymatch at a
time, a long set (first to 3 / 5 / 7 / 10) between two fighters for a stake each, announced to the whole club, and the
public puts SotoCoins on who wins.

On screen this is a "moneymatch (sin dinero)": players "ponen SotoCoins" in a "pozo". The words "apostar" / "apuesta" are
never used (owner's rule), and the guides say nothing of coins.

The fight's life (Coliseo.f, memory only; the coins are in the ladder's database through shop.Shop):
  idle -> offer      a offers b (ft, coins); b has OFFER_S to answer
       -> agreed     b accepted; each presses START (either may still cancel; no coin moved yet)
       -> countdown  both pressed: the two stakes are held (shop's challenges row, like a Ranked Room moneymatch), the
                     club is told, COUNTDOWN_S later the lobby starts the set (go). A fighter cancelling: all back.
       -> set        the set is played (a ladder-kind one-set tournament of the lobby, rules coli=1)
       -> idle       settle(): the stakes to the winner, the public's pool shared

The public's pool (owner: "pozo repartido ... todo el set pero el que entra tarde o con mucho chance de ganar tiene un %
menor asi tipo en las casas de apuesta en vivo"): no coin is made or lost. Each put has a weight = 1 - the chance its
side had of winning the set at that moment (from the score and the two ratings), WEIGHT_MIN .. WEIGHT_MAX; its shares =
coins x weight. When the set ends, each winning put gets its coins back plus the losers' coins split by shares. Nobody on
one side, or no winner: everything back. Open from the countdown until a fighter is one game from the set.

Rules: fighters COINS_MIN .. COINS_MAX each, MIN_GAMES counted ladder games, never two accounts of one home / PC, at
most PAIR_DAY coins won from the same person a day. Public: PUT_MIN .. PUT_MAX in all per fight, one side, never a
fighter nor an account of a fighter's home / PC.
"""
import os
import time

OFFER_S = 90.0                    # an offer not answered expires
AGREED_S = 300.0                  # agreed but START not pressed by both: the fight is dropped
COUNTDOWN_S = float(os.environ.get("SSBU_COLI_COUNTDOWN", "300"))     # owner: "tienen que esperar 5mins" (tests: shorter)
# (2026-12-21, owner: "un palenque, un estanco de mala muerte que vendan bebidas") the Palenque's bar: a drink costs a few
# coins (they leave the game: nobody gets them) and its buyer carries it for DRINK_S seconds, seen by the others. Kinds 1..4.
DRINKS = (("Agua de horchata", 10), ("Cerveza", 20), ("Michelada", 30), ("Tequila", 50))
DRINK_S = float(os.environ.get("SSBU_COLI_DRINK", "180"))
FTS = (3, 5, 7, 10)               # first to N games (a set of 2N - 1)
COINS_MIN, COINS_MAX = 100, 5000  # a fighter's stake (owner: "mas alto en el Coliseo")
PUT_MIN, PUT_MAX = 10, 1000       # one of the public, in all, in one fight
MIN_GAMES = 10
PAIR_DAY = 10000                  # coins one fighter may win from the same person in 24 h in the Coliseo
WEIGHT_MIN, WEIGHT_MAX = 0.10, 0.90
GAME_P_MIN, GAME_P_MAX = 0.35, 0.65       # one game's chance from the ratings, never surer than this
DAY = 86400.0
IDLE, OFFER, AGREED, COUNTDOWN, SET = 0, 1, 2, 3, 4

SCHEMA = """
CREATE TABLE IF NOT EXISTS coli_fights (id INTEGER PRIMARY KEY, a BLOB NOT NULL, b BLOB NOT NULL, ft INTEGER NOT NULL,
    coins INTEGER NOT NULL, cid INTEGER, state TEXT NOT NULL, made REAL NOT NULL, closed REAL, winner BLOB, why TEXT,
    pool_a INTEGER NOT NULL DEFAULT 0, pool_b INTEGER NOT NULL DEFAULT 0);
CREATE TABLE IF NOT EXISTS coli_bets (id INTEGER PRIMARY KEY, fight INTEGER NOT NULL, account BLOB NOT NULL,
    side INTEGER NOT NULL, coins INTEGER NOT NULL, shares REAL NOT NULL, at REAL NOT NULL, score TEXT,
    state TEXT NOT NULL DEFAULT 'held', paid INTEGER NOT NULL DEFAULT 0);
CREATE INDEX IF NOT EXISTS coli_bets_fight ON coli_bets (fight, state);
"""


def game_p(ra, rb):
    """the chance fighter a wins one game, from the two ladder ratings"""
    try:
        p = 1.0 / (1.0 + 10.0 ** ((float(rb) - float(ra)) / 400.0))
    except (TypeError, ValueError, OverflowError):
        p = 0.5
    return max(GAME_P_MIN, min(GAME_P_MAX, p))


def set_p(sa, sb, ft, q):
    """the chance a wins a first-to-ft set from sa - sb, winning each game with chance q"""
    if sa >= ft:
        return 1.0
    if sb >= ft:
        return 0.0
    need_a, need_b = ft - sa, ft - sb
    row = [1.0] * (need_b + 1)              # row[j]: a needs 0 more, b needs j more -> 1 (j = 0 unused)
    for i in range(1, need_a + 1):
        new = [0.0] * (need_b + 1)
        for j in range(1, need_b + 1):
            new[j] = q * (row[j] if i - 1 > 0 else 1.0) + (1.0 - q) * (new[j - 1] if j - 1 > 0 else 0.0)
        row = new
    return row[need_b]


def share_pool(bets, winner):
    """bets: [(key, side, coins, shares)], winner: 0 / 1 / None. -> {key: coins it gets} (its own coins included), the
    sum always equal to the sum put. No winner, nobody on the winning side or nobody on the other: everything back."""
    out = {}
    win = [b for b in bets if b[1] == winner]
    lose = sum(b[2] for b in bets if b[1] != winner)
    total = sum(b[3] for b in win)
    if winner not in (0, 1) or not win or not lose or total <= 0:
        for k, _s, coins, _sh in bets:
            out[k] = out.get(k, 0) + coins
        return out
    given = 0
    for k, _s, coins, sh in win:
        extra = int(lose * sh / total)
        given += extra
        out[k] = out.get(k, 0) + coins + extra
    best = max(win, key=lambda b: b[3])[0]                  # (the coins lost to rounding down: to the biggest share)
    out[best] += lose - given
    for k, _s, _c, _sh in bets:
        out.setdefault(k, 0)
    return out


class Coliseo:
    """The single fight. shop: shop.Shop (its database and its wallet). Single writer: the lobby's loop."""

    def __init__(self, shop, now=time.time, log=None, lobby=True):
        self.shop, self.db, self.now = shop, shop.db, now
        self.log = log or (lambda s: None)
        self.db.executescript(SCHEMA)
        self.f = None
        self.last = None            # the last fight's result, shown a while: {"id", "names", "winner", "pay": {acc: delta}, "at"}
        self.n = 0                  # the announcements' counter (a new countdown: +1)
        self.drinks, self.dn = {}, 0    # (2026-12-21) the bar: {account: (kind, until)}; the purchases' counter
        self.town = None            # (2026-12-22) town.Town: SE BUSCA's kings (the #1 and the champion) are fought here
        if lobby:                   # a lobby that stopped with a fight on: its set is gone: the public's coins back
            for (fid,) in self.db.execute("SELECT id FROM coli_fights WHERE state = 'open'").fetchall():
                self._return_all(fid, "the lobby restarted")
            self.db.commit()

    # ---- the fighters
    def state(self):
        return self.f["state"] if self.f else IDLE

    def side_of(self, acc):
        f = self.f
        return None if f is None else 0 if acc == f["a"] else 1 if acc == f["b"] else None

    def can_fight(self, a, b, ft, coins):
        """-> None, or why not (Spanish)"""
        sh = self.shop
        if a == b:
            return "No puedes retarte a ti mismo."
        if ft not in FTS:
            return "El set del Palenque es a %s games." % ", ".join(str(x) for x in FTS)
        if not COINS_MIN <= coins <= COINS_MAX:
            return "En el Palenque cada peleador apuesta de %d a %d SotoCoins." % (COINS_MIN, COINS_MAX)
        for x, who in ((a, "Tu"), (b, "Tu rival")):
            row = self.db.execute("SELECT banned FROM players WHERE id = ?", (x,)).fetchone()
            if row is None or row[0]:
                return "%s no tiene cuenta ranked." % who
            if sh.counted(x) < MIN_GAMES:
                return "%s necesita %d partidas ranked para pelear en el Palenque." % (who, MIN_GAMES)
            if sh.balance(x) < coins:
                return "No tienes %d SotoCoins." % coins if x == a else "Tu rival no tiene %d SotoCoins." % coins
            if sh.active_challenge(x) is not None:
                return "%s ya esta en un moneymatch." % who
        if sh.same_home(a, b):
            return "No se puede: las dos cuentas son de la misma casa o PC."
        since = self.now() - DAY
        if sh.won_from(a, b, since) + coins > PAIR_DAY or sh.won_from(b, a, since) + coins > PAIR_DAY:
            return "Ya se jugaron muchas SotoCoins entre ustedes hoy (maximo %d al dia)." % PAIR_DAY
        return None

    def offer(self, a, b, names, ratings, ft, coins):
        """a offers b a fight. -> None (b has OFFER_S to answer), or why not"""
        if self.f is not None and not (self.f["state"] == OFFER and self.f["a"] == a):
            return "El Palenque esta ocupado: solo hay una pelea a la vez. Espera a que termine."
        why = self.can_fight(a, b, ft, coins)
        if why:
            return why
        self.f = {"id": 0, "a": a, "b": b, "names": list(names), "ratings": list(ratings), "ft": ft, "coins": coins,
                  "state": OFFER, "at": self.now(), "start": set(), "cid": None, "tid": 0, "score": [0, 0]}
        return None

    def decline(self, acc):
        """b says no, or a takes its offer back (before the countdown, either drops the fight). -> True when dropped"""
        f = self.f
        if f is None or f["state"] not in (OFFER, AGREED) or acc not in (f["a"], f["b"]):
            return False
        if f["state"] == OFFER and acc == f["b"]:
            self._refused(f)
        self.f = None
        return True

    def _refused(self, f):
        """(2026-12-22) b said no to a's offer, or let it run out: if b is wanted (town.py's kings), more on its head"""
        if self.town is not None:
            try:
                f["king_up"] = self.town.king_reject(f["b"], f["a"])
            except Exception as e:      # (the poster never breaks the fight)
                self.log("coliseo: wanted: %r" % (e,))

    def accept(self, b):
        f = self.f
        if f is None or f["state"] != OFFER or f["b"] != b:
            return "El reto ya no existe."
        why = self.can_fight(f["a"], f["b"], f["ft"], f["coins"])
        if why:
            self.f = None
            return why
        f["state"], f["at"] = AGREED, self.now()
        return None

    def start(self, acc):
        """a fighter presses START. Both: the stakes are held and the countdown begins. -> None, "wait" (the other has
        not pressed), "go" (the countdown began), or why not"""
        f = self.f
        if f is None or f["state"] != AGREED or acc not in (f["a"], f["b"]):
            return "No hay pelea que comenzar."
        f["start"].add(acc)
        if len(f["start"]) < 2:
            return "wait"
        why = self.can_fight(f["a"], f["b"], f["ft"], f["coins"])
        if why:
            self.f = None
            return why
        t = self.now()
        with self.db:
            cur = self.db.execute("INSERT INTO challenges (a, b, bo, coins, state, made, why) VALUES (?, ?, ?, ?, 'held', ?, 'coliseo')",
                                  (f["a"], f["b"], 2 * f["ft"] - 1, f["coins"], t))
            f["cid"] = cur.lastrowid
            for x in (f["a"], f["b"]):
                self.shop.move(x, -f["coins"], "hold", f["cid"], "coliseo %d" % f["cid"])
            cur = self.db.execute("INSERT INTO coli_fights (a, b, ft, coins, cid, state, made) VALUES (?, ?, ?, ?, ?, 'open', ?)",
                                  (f["a"], f["b"], f["ft"], f["coins"], f["cid"], t))
            f["id"] = cur.lastrowid
        f["state"], f["at"] = COUNTDOWN, t
        self.n = (self.n + 1) & 0xFF
        return "go"

    def cancel(self, acc, why="a fighter cancelled"):
        """a fighter leaves the fight before its set: everything back. -> True when cancelled"""
        f = self.f
        if f is None or f["state"] == SET or (acc is not None and acc not in (f["a"], f["b"])):
            return False
        if f["state"] == COUNTDOWN:
            self.settle(None, why)
        else:
            self.f = None
        return True

    def left(self):
        """seconds of the current step left (the offer, the countdown), or 0"""
        f = self.f
        if f is None:
            return 0
        span = {OFFER: OFFER_S, AGREED: AGREED_S, COUNTDOWN: COUNTDOWN_S}.get(f["state"])
        return 0 if span is None else max(0, int(span - (self.now() - f["at"]) + 0.999))

    def tick(self):
        """-> "expired" (an offer / an agreement ran out: dropped), "go" (the countdown ended: the lobby starts the set
        and calls set_started), or None"""
        f = self.f
        if f is None:
            return None
        age = self.now() - f["at"]
        if (f["state"] == OFFER and age >= OFFER_S) or (f["state"] == AGREED and age >= AGREED_S):
            if f["state"] == OFFER:
                self._refused(f)
            self.f = None
            return "expired"
        if f["state"] == COUNTDOWN and age >= COUNTDOWN_S and not f.get("going"):
            f["going"] = True
            return "go"
        return None

    def set_started(self, tid):
        f = self.f
        if f is not None and f["state"] == COUNTDOWN:
            f["state"], f["at"], f["tid"] = SET, self.now(), tid

    def set_score(self, sa, sb):
        """-> True when it changed"""
        f = self.f
        if f is None or f["score"] == [sa, sb]:
            return False
        f["score"] = [sa, sb]
        return True

    # ---- the public's pool
    def p_a(self):
        f = self.f
        return set_p(f["score"][0], f["score"][1], f["ft"], game_p(*f["ratings"]))

    def weight(self, side):
        p = self.p_a() if side == 0 else 1.0 - self.p_a()
        return max(WEIGHT_MIN, min(WEIGHT_MAX, 1.0 - p))

    def open(self):
        """may the public put coins now?"""
        f = self.f
        return f is not None and f["state"] in (COUNTDOWN, SET) and max(f["score"]) < f["ft"] - 1

    def bets(self):
        f = self.f
        if f is None or not f["id"]:
            return []
        return [(bytes(r[0]), r[1], r[2], r[3]) for r in
                self.db.execute("SELECT account, side, coins, shares FROM coli_bets WHERE fight = ? AND state = 'held'", (f["id"],))]

    def pools(self):
        """-> ([coins on a, coins on b], [accounts on a, accounts on b], [shares on a, shares on b])"""
        coins, who, shares = [0, 0], [set(), set()], [0.0, 0.0]
        for acc, side, c, sh in self.bets():
            coins[side] += c
            who[side].add(acc)
            shares[side] += sh
        return coins, [len(who[0]), len(who[1])], shares

    def mult(self, side, coins=100):
        """what one coin put on side now would become if side wins (1.0 = only its own coin back), for a put of coins"""
        pool, _n, shares = self.pools()
        sh = coins * self.weight(side)
        return 1.0 + (pool[1 - side] * sh / (shares[side] + sh)) / coins if coins > 0 else 1.0

    def mine(self, acc):
        """-> (side or None, coins put, coins it would get if its side wins now)"""
        bets = self.bets()
        own = [b for b in bets if b[0] == acc]
        if not own:
            return None, 0, 0
        side = own[0][1]
        return side, sum(b[2] for b in own), share_pool(bets, side).get(acc, 0)

    def put(self, acc, side, coins):
        """one of the public puts coins on a fighter. -> None, or why not"""
        f, sh = self.f, self.shop
        if f is None or f["state"] not in (COUNTDOWN, SET):
            return "No hay pelea en el Palenque ahora."
        if not self.open():
            return "El pozo ya cerro: un peleador esta a un game de ganar."
        if side not in (0, 1):
            return "Elige a un peleador."
        if acc in (f["a"], f["b"]):
            return "Los peleadores no pueden apostar en el pozo."
        if self.db.execute("SELECT 1 FROM players WHERE id = ? AND NOT banned", (acc,)).fetchone() is None:
            return "Necesitas una cuenta ranked."
        if sh.same_home(acc, f["a"]) or sh.same_home(acc, f["b"]):
            return "No se puede: tu cuenta es de la misma casa o PC que un peleador."
        mine_side, have, _ = self.mine(acc)
        if mine_side is not None and mine_side != side:
            return "Ya apostaste a %s: solo se puede a un lado." % f["names"][mine_side]
        if coins < PUT_MIN:
            return "Lo minimo son %d SotoCoins." % PUT_MIN
        if have + coins > PUT_MAX:
            return "Lo maximo por pelea son %d SotoCoins (ya apostaste %d)." % (PUT_MAX, have)
        if sh.balance(acc) < coins:
            return "No tienes %d SotoCoins." % coins
        w = self.weight(side)
        with self.db:
            cur = self.db.execute("INSERT INTO coli_bets (fight, account, side, coins, shares, at, score) VALUES (?, ?, ?, ?, ?, ?, ?)",
                                  (f["id"], acc, side, coins, coins * w, self.now(), "%d-%d" % tuple(f["score"])))
            sh.move(acc, -coins, "coli_hold", "%d:%d" % (f["id"], cur.lastrowid), "coliseo %d: %s" % (f["id"], f["names"][side]))
        return None

    # ---- (2026-12-21) the bar
    def drink(self, acc, kind):
        """acc buys the drink kind (1..len(DRINKS)) at the bar. -> None, or why not"""
        if not isinstance(kind, int) or not 1 <= kind <= len(DRINKS):
            return "Esa bebida no esta en la barra."
        if self.db.execute("SELECT 1 FROM players WHERE id = ? AND NOT banned", (acc,)).fetchone() is None:
            return "Necesitas una cuenta ranked."
        name, price = DRINKS[kind - 1]
        if self.shop.balance(acc) - self.shop.held(acc) < price:
            return "No te alcanza: %s cuesta %d SotoCoins. Aqui no fiamos." % (name, price)
        self.dn += 1
        with self.db:
            self.shop.move(acc, -price, "coli_drink", "%d:%d" % (int(self.now() * 1000), self.dn), name)
        self.drinks[acc] = (kind, self.now() + DRINK_S)
        self.log("coliseo: bar: %s for %d coins" % (name, price))
        return None

    def drinkers(self):
        """who carries a drink now: {account: (kind, seconds left)}"""
        t = self.now()
        for acc in [a for a, (_k, until) in self.drinks.items() if until <= t]:
            del self.drinks[acc]
        return {acc: (k, int(until - t)) for acc, (k, until) in self.drinks.items()}

    # ---- the end
    def _return_all(self, fid, why):
        back = {}
        for acc, coins in self.db.execute("SELECT account, SUM(coins) FROM coli_bets WHERE fight = ? AND state = 'held' GROUP BY account", (fid,)).fetchall():
            self.shop.move(bytes(acc), coins, "coli_return", fid, "coliseo %d: %s" % (fid, why))
            back[bytes(acc)] = 0
        self.db.execute("UPDATE coli_bets SET state = 'returned', paid = coins WHERE fight = ? AND state = 'held'", (fid,))
        self.db.execute("UPDATE coli_fights SET state = 'cancelled', closed = ?, why = ? WHERE id = ?", (self.now(), why, fid))
        return back

    def settle(self, winner, why=""):
        """the fight is over: winner 0 / 1 (the set's), or None (cancelled, no game played: everything back). Pays the
        fighters' stakes and the public's pool. -> {"winner", "pay": {account: coins won or lost (0: all back)}, ...}"""
        f = self.f
        if f is None or f["state"] not in (COUNTDOWN, SET):
            return None
        sh = self.shop
        pay = {}
        king = 0
        pool, _n, _s = self.pools()
        if winner in (0, 1):
            w, l = (f["a"], f["b"]) if winner == 0 else (f["b"], f["a"])
            sh.pay(f["cid"], w, why or "won the set")
            if self.town is not None:                   # (2026-12-22) SE BUSCA: the loser was wanted: what was on its head
                try:
                    king = self.town.king_result(w, l)
                except Exception as e:
                    self.log("coliseo: wanted: %r" % (e,))
            pay[w], pay[l] = f["coins"], -f["coins"]
            bets = [(k, s, c, s_) for k, s, c, s_ in self.bets()]
            got = share_pool(bets, winner)
            put = {}
            for k, _s, c, _sh in bets:
                put[k] = put.get(k, 0) + c
            everything_back = all(got[k] == put[k] for k in put)
            with self.db:
                for k, coins in got.items():
                    if coins > 0:
                        sh.move(k, coins, "coli_return" if everything_back else "coli_win", f["id"], "coliseo %d" % f["id"])
                    pay[k] = coins - put[k]
                self.db.execute("UPDATE coli_bets SET state = ? WHERE fight = ? AND state = 'held'", ("returned" if everything_back else "paid", f["id"]))
                self.db.execute("UPDATE coli_fights SET state = 'paid', closed = ?, winner = ?, why = ?, pool_a = ?, pool_b = ? WHERE id = ?",
                                (self.now(), w, why, pool[0], pool[1], f["id"]))
        else:
            sh.refund_challenge(f["cid"], why or "cancelled")
            pay[f["a"]] = pay[f["b"]] = 0
            with self.db:
                pay.update(self._return_all(f["id"], why or "cancelled"))
        self.last = {"id": f["id"], "names": list(f["names"]), "winner": winner, "pay": pay, "at": self.now(), "score": list(f["score"]),
                     "ft": f["ft"], "coins": f["coins"], "pool": pool, "a": f["a"], "b": f["b"], "king": king}
        self.f = None
        return self.last
