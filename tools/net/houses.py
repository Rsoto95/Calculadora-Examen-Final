#!/usr/bin/env python3
"""houses.py - (2026-12-22, owner: "hacemos tipo casas? asi como la Casa Legacy, Casa Twilight, Casa Guineos ... para cada
uno de los equipos y que ellos puedan decorar ... cada quien puede hacer la casa de su equipo y tener 2 o mas
integrantes"; "que hayan cuartos tambien para cada integrante y que el integrante pueda decorar su cuarto") THE TEAM
HOUSES of Smash Town.

  - a house is a team: a name, a colour, a founder, 2 to MEMBERS members (an account lives in one house only). It is made
    by its founder alone and is OPEN (listed for everyone, its common room decorated) from its second member on; a house
    that falls back to one member waits for members again;
  - its founder invites players (one invitation per house and player; the invited one accepts or not), may take a member
    out; anyone may leave. The founder leaving: the oldest member is the founder then; the last one leaving: no house;
  - rooms: 0 the common room (every member decorates it, while the house is open), 1..MEMBERS a member's own room (its
    slot; only that member decorates it). Everyone of the club may walk into any of them;
  - furniture (furn_catalog.py): a free piece is had by everyone, the others are bought with SotoCoins (shop.move, reason
    'furn', never given back). A piece bought belongs to its buyer: placed (house, room, tile x, tile y, flipped) or in
    its inventory; a member that leaves takes everything it placed back into its inventory.

The lobby (ssbu_lobby.py on_house) carries the game's operations here and sends state_lines() back; tested by
test_houses.py. Standard library only."""
import importlib.util
import os
import time

try:
    _spec = importlib.util.spec_from_file_location("furn_catalog", os.path.join(os.path.dirname(os.path.abspath(__file__)), "furn_catalog.py"))
    furn_catalog = importlib.util.module_from_spec(_spec)
    _spec.loader.exec_module(furn_catalog)
except (ImportError, OSError):
    furn_catalog = None

MEMBERS = 8
NAME_MIN, NAME_MAX = 3, 20
COLOURS = 8
ROOM_MOST = (60, 30)                 # pieces placed at most: the common room, a member's room
ROOM_SIZE = ((30, 20), (16, 13))     # tiles (hall_house / hall_broom)
INVITE_S = 7 * 24 * 3600.0
# (2026-12-22, owner: "pense que literalmente iban a hacer casas separadas y que vos entraras con tu avatar") a house
# stands on a LOT of Smash Town's neighbourhood (tools/hall_map/make_map.py town(): the same numbers): 1..LOTS, one
# house a lot, founded at the free lot the founder stands at. LOT_DOOR: the pixel in front of each lot's door.
LOTS = 8
LOT_X0, LOT_W, LOT_ROWS_Y = 4, 9, (31, 39)      # tiles: the first lot's left edge, a lot's width, each row's top (4 lots a row)
LOT_HOUSE = (1, 0, 7, 5)                        # the building inside its lot: dx, dy, w, h (its door in the middle of its bottom row)
TS = 16


def lot_rect(lot):
    """-> the building's tiles (x, y, w, h) of lot 1..LOTS"""
    k = lot - 1
    return LOT_X0 + LOT_W * (k % 4) + LOT_HOUSE[0], LOT_ROWS_Y[k // 4] + LOT_HOUSE[1], LOT_HOUSE[2], LOT_HOUSE[3]


def lot_door(lot):
    """-> the pixel a walker stands at in front of the lot's door"""
    x, y, w, h = lot_rect(lot)
    return int((x + w / 2.0) * TS), (y + h) * TS + 11


# (owner: "a las casas les debes de poder poner logo") a house's logo, made by its founder's game from a picture:
# LOGO_PX x LOGO_PX pixels of a palette: byte n (1..LOGO_COLOURS), n x RGB, then a pixel a byte (255: nothing there)
LOGO_PX, LOGO_COLOURS = 32, 32
LOGO_EVERY = 60.0                    # seconds between two logos of a house


def logo_ok(blob):
    if not blob or len(blob) < 1 + 3 + LOGO_PX * LOGO_PX:
        return False
    n = blob[0]
    if not 1 <= n <= LOGO_COLOURS or len(blob) != 1 + 3 * n + LOGO_PX * LOGO_PX:
        return False
    return all(b < n or b == 255 for b in blob[1 + 3 * n:])

SCHEMA = """
CREATE TABLE IF NOT EXISTS houses (id INTEGER PRIMARY KEY, name TEXT NOT NULL UNIQUE COLLATE NOCASE, colour INTEGER NOT NULL,
  founder BLOB NOT NULL, made REAL NOT NULL);
CREATE TABLE IF NOT EXISTS house_members (account BLOB PRIMARY KEY, house INTEGER NOT NULL, slot INTEGER NOT NULL, joined REAL NOT NULL);
CREATE INDEX IF NOT EXISTS house_members_h ON house_members (house);
CREATE TABLE IF NOT EXISTS house_invites (house INTEGER NOT NULL, account BLOB NOT NULL, at REAL NOT NULL, PRIMARY KEY (house, account));
CREATE TABLE IF NOT EXISTS furn_owned (id INTEGER PRIMARY KEY, account BLOB NOT NULL, piece INTEGER NOT NULL, bought REAL NOT NULL,
  house INTEGER, room INTEGER, x INTEGER, y INTEGER, flip INTEGER);
CREATE INDEX IF NOT EXISTS furn_owned_a ON furn_owned (account);
CREATE INDEX IF NOT EXISTS furn_owned_h ON furn_owned (house, room);
CREATE TABLE IF NOT EXISTS house_logo (house INTEGER PRIMARY KEY, ver INTEGER NOT NULL, data BLOB NOT NULL, by BLOB, at REAL NOT NULL);
"""


def tidy_name(name):
    name = " ".join("".join(ch for ch in (name or "") if ch.isprintable() and ch not in "|\x1f").split())
    return name[:NAME_MAX]


class Houses:
    def __init__(self, shop, ladder, log=None, now=None):
        self.shop, self.ladder, self.db = shop, ladder, ladder.db
        self.log, self.now = log or (lambda s: None), now or time.time
        self.db.executescript(SCHEMA)
        if "lot" not in [r[1] for r in self.db.execute("PRAGMA table_info(houses)")]:      # (a database from before the lots)
            self.db.execute("ALTER TABLE houses ADD COLUMN lot INTEGER")
        for (hid,) in self.db.execute("SELECT id FROM houses WHERE lot IS NULL ORDER BY made, id").fetchall():
            lot = self.free_lot()                         # the houses from before: the first lots, the oldest first
            if lot:
                self.db.execute("UPDATE houses SET lot = ? WHERE id = ?", (lot, hid))
        self.db.commit()
        self.price = dict(furn_catalog.PRICE) if furn_catalog is not None else {}

    # ---- who lives where
    def name_of(self, acc):
        return (self.ladder.player(acc) or ("?",))[0]

    def of(self, acc):
        """-> (house id, slot) of acc, or None"""
        r = self.db.execute("SELECT house, slot FROM house_members WHERE account = ?", (acc,)).fetchone()
        return (r[0], r[1]) if r else None

    def house(self, hid):
        """-> (id, name, colour, founder) or None"""
        r = self.db.execute("SELECT id, name, colour, founder FROM houses WHERE id = ?", (hid,)).fetchone()
        return (r[0], r[1], r[2], bytes(r[3])) if r else None

    def members(self, hid):
        """-> [(account, slot)] the oldest first"""
        return [(bytes(a), s) for a, s in self.db.execute("SELECT account, slot FROM house_members WHERE house = ? ORDER BY joined, slot", (hid,))]

    def is_open(self, hid):
        return len(self.members(hid)) >= 2

    def listing(self):
        """every house: [(id, name, colour, members)] the fullest first"""
        return [tuple(r) for r in self.db.execute(
            "SELECT h.id, h.name, h.colour, (SELECT COUNT(*) FROM house_members m WHERE m.house = h.id) AS n FROM houses h ORDER BY n DESC, h.id")]

    # ---- the lots and the logos
    def lots(self):
        """-> {lot: house id}"""
        return {l: h for h, l in self.db.execute("SELECT id, lot FROM houses WHERE lot IS NOT NULL")}

    def free_lot(self):
        used = self.lots()
        return next((k for k in range(1, LOTS + 1) if k not in used), 0)

    def lot_of(self, hid):
        r = self.db.execute("SELECT lot FROM houses WHERE id = ?", (hid,)).fetchone()
        return r[0] if r and r[0] else 0

    def logo(self, hid):
        """-> (version, the logo's bytes) or None"""
        r = self.db.execute("SELECT ver, data FROM house_logo WHERE house = ?", (hid,)).fetchone()
        return (r[0], bytes(r[1])) if r else None

    def set_logo(self, acc, blob):
        mine = self.of(acc)
        h = self.house(mine[0]) if mine else None
        if h is None or h[3] != acc:
            return "Solo el fundador de la casa le pone el logo."
        if not logo_ok(blob):
            return "Ese logo no se pudo leer. Prueba con otra imagen."
        r = self.db.execute("SELECT ver, at FROM house_logo WHERE house = ?", (h[0],)).fetchone()
        if r and self.now() - r[1] < LOGO_EVERY:
            return "Espera un minuto para cambiar el logo otra vez."
        self.db.execute("INSERT OR REPLACE INTO house_logo (house, ver, data, by, at) VALUES (?, ?, ?, ?, ?)",
                        (h[0], (r[0] if r else 0) + 1, bytes(blob), acc, self.now()))
        self.db.commit()
        self.log("houses: %s put logo %d on house %d '%s'" % (self.name_of(acc), (r[0] if r else 0) + 1, h[0], h[1]))
        return None

    def del_logo(self, name):
        """(admin) the logo of the house with that name taken off. -> True when it had one"""
        r = self.db.execute("SELECT id FROM houses WHERE name = ?", (tidy_name(name),)).fetchone()
        if r is None:
            return False
        cur = self.db.execute("DELETE FROM house_logo WHERE house = ?", (r[0],))
        self.db.commit()
        return cur.rowcount > 0

    # ---- the team
    def found(self, acc, name, colour, lot=0):
        """lot: the free lot the founder stands at (0: the first free one, a game from before the lots)"""
        name = tidy_name(name)
        if self.of(acc):
            return "Ya vives en una casa. Sal de ella para fundar otra."
        if len(name) < NAME_MIN:
            return "El nombre de la casa necesita %d letras o mas." % NAME_MIN
        if self.db.execute("SELECT 1 FROM houses WHERE name = ?", (name,)).fetchone():
            return "Ya hay una casa con ese nombre."
        used = self.lots()
        if lot and (not 1 <= lot <= LOTS or lot in used):
            return "Ese lote ya tiene casa. Busca uno con el letrero LOTE LIBRE."
        lot = lot or self.free_lot()
        if not lot:
            return "No quedan lotes libres en el barrio."
        cur = self.db.execute("INSERT INTO houses (name, colour, founder, made, lot) VALUES (?, ?, ?, ?, ?)", (name, int(colour) % COLOURS, acc, self.now(), lot))
        self.db.execute("INSERT INTO house_members (account, house, slot, joined) VALUES (?, ?, 1, ?)", (acc, cur.lastrowid, self.now()))
        self.db.execute("DELETE FROM house_invites WHERE account = ?", (acc,))
        self.db.commit()
        self.log("houses: %s founded house %d '%s' on lot %d" % (self.name_of(acc), cur.lastrowid, name, lot))
        return None

    def rename(self, acc, hid, name):
        h = self.house(hid)
        if not h or h[3] != acc:
            return "Solo el fundador puede cambiar el nombre de la casa."
        name = tidy_name(name)
        if len(name) < NAME_MIN:
            return "El nombre de la casa necesita %d letras o mas." % NAME_MIN
        if self.db.execute("SELECT 1 FROM houses WHERE name = ? AND id != ?", (name, hid)).fetchone():
            return "Ya hay una casa con ese nombre."
        self.db.execute("UPDATE houses SET name = ? WHERE id = ?", (name, hid))
        self.db.commit()
        return None

    def invite(self, acc, other):
        mine = self.of(acc)
        h = self.house(mine[0]) if mine else None
        if h is None or h[3] != acc:
            return "Solo el fundador de una casa invita."
        if other == acc or self.of(other):
            return "Ese jugador ya vive en una casa."
        if len(self.members(h[0])) >= MEMBERS:
            return "La casa ya tiene %d integrantes." % MEMBERS
        self.db.execute("INSERT OR REPLACE INTO house_invites (house, account, at) VALUES (?, ?, ?)", (h[0], other, self.now()))
        self.db.commit()
        return None

    def invites(self, acc):
        """-> [(house id, name)] the invitations acc may still answer"""
        self.db.execute("DELETE FROM house_invites WHERE at < ?", (self.now() - INVITE_S,))
        return [tuple(r) for r in self.db.execute("SELECT h.id, h.name FROM house_invites i JOIN houses h ON h.id = i.house WHERE i.account = ? ORDER BY i.at", (acc,))]

    def answer(self, acc, hid, yes):
        if not self.db.execute("SELECT 1 FROM house_invites WHERE house = ? AND account = ?", (hid, acc)).fetchone():
            return "Esa invitacion ya no existe."
        self.db.execute("DELETE FROM house_invites WHERE house = ? AND account = ?", (hid, acc))
        err = None
        if yes:
            used = {s for _, s in self.members(hid)}
            if self.of(acc):
                err = "Ya vives en una casa."
            elif self.house(hid) is None or len(used) >= MEMBERS:
                err = "Esa casa ya esta llena."
            else:
                slot = next(k for k in range(1, MEMBERS + 1) if k not in used)
                self.db.execute("INSERT INTO house_members (account, house, slot, joined) VALUES (?, ?, ?, ?)", (acc, hid, slot, self.now()))
                self.db.execute("DELETE FROM house_invites WHERE account = ?", (acc,))
                self.log("houses: %s moved into house %d (room %d)" % (self.name_of(acc), hid, slot))
        self.db.commit()
        return err

    def leave(self, acc):
        """acc leaves its house, with all it placed there. -> error or None"""
        mine = self.of(acc)
        if not mine:
            return "No vives en ninguna casa."
        hid = mine[0]
        free = [p for p, c in self.price.items() if c == 0]
        self.db.execute("DELETE FROM furn_owned WHERE account = ? AND house = ? AND piece IN (%s)" % ",".join("?" * len(free)), [acc, hid] + free)
        self.db.execute("UPDATE furn_owned SET house = NULL, room = NULL, x = NULL, y = NULL, flip = NULL WHERE account = ? AND house = ?", (acc, hid))
        self.db.execute("DELETE FROM house_members WHERE account = ?", (acc,))
        left = self.members(hid)
        h = self.house(hid)
        if not left:
            self.db.execute("DELETE FROM houses WHERE id = ?", (hid,))
            self.db.execute("DELETE FROM house_invites WHERE house = ?", (hid,))
            self.db.execute("DELETE FROM house_logo WHERE house = ?", (hid,))
            self.log("houses: house %d '%s' is empty: gone" % (hid, h[1]))
        elif h[3] == acc:
            self.db.execute("UPDATE houses SET founder = ? WHERE id = ?", (left[0][0], hid))
        self.db.commit()
        self.log("houses: %s left house %d" % (self.name_of(acc), hid))
        return None

    def kick(self, acc, slot):
        mine = self.of(acc)
        h = self.house(mine[0]) if mine else None
        if h is None or h[3] != acc:
            return "Solo el fundador saca a un integrante."
        who = next((a for a, s in self.members(h[0]) if s == slot), None)
        if who is None or who == acc:
            return "Ese integrante no esta."
        return self.leave(who)

    def forget(self, acc):
        """an account deleted (ladder.delete): out of its house, its furniture gone"""
        if self.of(acc):
            self.leave(acc)
        self.db.execute("DELETE FROM furn_owned WHERE account = ?", (acc,))
        self.db.execute("DELETE FROM house_invites WHERE account = ?", (acc,))
        self.db.commit()

    def merged(self, keep, other):
        """ladder.merge: other's account is keep's now: its furniture, and its house if keep has none"""
        if self.of(other):
            if self.of(keep):
                self.leave(other)
            else:
                self.db.execute("UPDATE house_members SET account = ? WHERE account = ?", (keep, other))
                self.db.execute("UPDATE houses SET founder = ? WHERE founder = ?", (keep, other))
        self.db.execute("UPDATE furn_owned SET account = ? WHERE account = ?", (keep, other))
        self.db.execute("DELETE FROM house_invites WHERE account = ?", (other,))
        self.db.commit()

    # ---- furniture
    def may_decorate(self, acc, hid, room):
        mine = self.of(acc)
        if not mine or mine[0] != hid:
            return "Solo los que viven en esta casa la decoran."
        if room == 0:
            return None if self.is_open(hid) else "La casa necesita 2 integrantes para decorar la sala."
        return None if room == mine[1] else "Ese cuarto es de otro integrante."

    def inventory(self, acc):
        """-> {piece: how many acc owns and has not placed} (bought pieces only)"""
        return {p: n for p, n in self.db.execute("SELECT piece, COUNT(*) FROM furn_owned WHERE account = ? AND house IS NULL GROUP BY piece", (acc,))}

    def buy(self, acc, piece):
        price = self.price.get(piece)
        if price is None:
            return "Ese mueble no existe."
        if price == 0:
            return "Ese mueble es gratis: solo colocalo."
        if self.shop.balance(acc) - self.shop.held(acc) < price:
            return "No te alcanza: cuesta %d SotoCoins." % price
        cur = self.db.execute("INSERT INTO furn_owned (account, piece, bought) VALUES (?, ?, ?)", (acc, piece, self.now()))
        self.shop.move(acc, -price, "furn", str(cur.lastrowid), "mueble %d" % piece)
        self.db.commit()
        self.log("houses: %s bought piece %d for %d SotoCoins" % (self.name_of(acc), piece, price))
        return None

    def place(self, acc, hid, room, piece, x, y, flip):
        err = self.may_decorate(acc, hid, room)
        if err:
            return err
        w, h = ROOM_SIZE[1 if room else 0]
        if piece not in self.price or not (0 <= x < w and 0 <= y < h):
            return "Ahi no se puede."
        if self.db.execute("SELECT COUNT(*) FROM furn_owned WHERE house = ? AND room = ?", (hid, room)).fetchone()[0] >= ROOM_MOST[1 if room else 0]:
            return "Este cuarto ya no admite mas muebles."
        if self.price[piece] == 0:
            self.db.execute("INSERT INTO furn_owned (account, piece, bought, house, room, x, y, flip) VALUES (?, ?, ?, ?, ?, ?, ?, ?)",
                            (acc, piece, self.now(), hid, room, x, y, 1 if flip else 0))
        else:
            r = self.db.execute("SELECT id FROM furn_owned WHERE account = ? AND piece = ? AND house IS NULL ORDER BY id LIMIT 1", (acc, piece)).fetchone()
            if r is None:
                return "No tienes ese mueble: compralo primero."
            self.db.execute("UPDATE furn_owned SET house = ?, room = ?, x = ?, y = ?, flip = ? WHERE id = ?", (hid, room, x, y, 1 if flip else 0, r[0]))
        self.db.commit()
        return None

    def pick(self, acc, item):
        """an item placed goes back to its owner's inventory (its owner; in the common room the founder too)"""
        r = self.db.execute("SELECT account, piece, house, room FROM furn_owned WHERE id = ? AND house IS NOT NULL", (item,)).fetchone()
        if r is None:
            return "Ese mueble ya no esta."
        owner, piece, hid, room = bytes(r[0]), r[1], r[2], r[3]
        h = self.house(hid)
        if owner != acc and not (room == 0 and h is not None and h[3] == acc):
            return "Ese mueble es de otro integrante."
        if self.price.get(piece, 1) == 0:
            self.db.execute("DELETE FROM furn_owned WHERE id = ?", (item,))
        else:
            self.db.execute("UPDATE furn_owned SET house = NULL, room = NULL, x = NULL, y = NULL, flip = NULL WHERE id = ?", (item,))
        self.db.commit()
        return None

    def placed(self, hid, room):
        """-> [(item, piece, x, y, flip, owner's slot (0: gone))]"""
        slots = dict(self.members(hid))
        return [(i, p, x, y, f, slots.get(bytes(a), 0)) for i, p, x, y, f, a in self.db.execute(
            "SELECT id, piece, x, y, flip, account FROM furn_owned WHERE house = ? AND room = ? ORDER BY id", (hid, room))]

    # ---- what a game is told
    def state_lines(self, acc, view, room, inside, online, msg=None):
        """the lines of HOUSE_STATE for acc (None: no ranked account) looking at house `view` (0: only the list), room `room`.
        inside: {house id: players in it now}; online: accounts online. Lines:
          me <house (0 none)> <slot> <founder 0/1> <SotoCoins> <held>
          hl <id> <colour> <members> <inside now> <name>                   every house
          lt <house> <lot> <logo version (0 none)>                         where each house stands (3.22)
          iv <house> <name>                                                an invitation to this player
          vw <house> <room> <open 0/1> <may decorate 0/1> <colour> <name>  the house looked at
          hm <slot> <founder 0/1> <online 0/1> <name>                      its members
          fp <item> <piece> <x> <y> <flip> <owner's slot>                  the furniture of that room
          fo <piece>:<n> ...                                               this player's inventory (bought, not placed)
          ms <n> <text>                                                    the lobby's last word to this player"""
        mine = self.of(acc) if acc else None
        h = self.house(mine[0]) if mine else None
        out = ["me %d %d %d %d %d" % (mine[0] if mine else 0, mine[1] if mine else 0, 1 if h and h[3] == acc else 0,
                                      self.shop.balance(acc) if acc else 0, self.shop.held(acc) if acc else 0)]
        for hid, name, colour, n in self.listing()[:60]:
            out.append("hl %d %d %d %d %s" % (hid, colour, n, inside.get(hid, 0), name))
        logos = dict(self.db.execute("SELECT house, ver FROM house_logo"))
        for lot, hid in sorted(self.lots().items()):
            out.append("lt %d %d %d" % (hid, lot, logos.get(hid, 0)))
        for hid, name in (self.invites(acc) if acc else [])[:4]:
            out.append("iv %d %s" % (hid, name))
        v = self.house(view) if view else None
        if v is not None:
            out.append("vw %d %d %d %d %d %s" % (v[0], room, 1 if self.is_open(v[0]) else 0,
                                                1 if acc and self.may_decorate(acc, v[0], room) is None else 0, v[2], v[1]))
            for a, s in self.members(v[0]):
                out.append("hm %d %d %d %s" % (s, 1 if a == v[3] else 0, 1 if a in online else 0, self.name_of(a)))
            for row in self.placed(v[0], room):
                out.append("fp %d %d %d %d %d %d" % row)
        if acc:
            inv = self.inventory(acc)
            if inv:
                inv = sorted(inv.items())
                for i in range(0, len(inv), 60):             # (a line stays under a part's size)
                    out.append("fo " + " ".join("%d:%d" % kv for kv in inv[i:i + 60]))
        if msg:
            out.append("ms %d %s" % msg)
        return out
