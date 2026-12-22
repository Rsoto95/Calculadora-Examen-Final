#!/usr/bin/env python3
"""The Ranked Room's map (2026-12-14, owner: "the Ranked Room as a map where everyone walks, as in Gather"): writes
hall_map.tmj, a Tiled map (https://www.mapeditor.org) made of LimeZu's "Modern Interiors" 16 px tiles, which bake.py
turns into the files the lobby serves (hall_map_lo.rgba, hall_map_hi.rgba, hall_chars.rgba, hall_map.map).

The pack itself is NOT in this repository (its licence forbids handing its files to others, and a backup of the repository
is public): it lives unpacked in a folder beside the checkout, ../../../hall_art_src from here (C:\\Projects\\hall_art_src
with the repository at C:\\Projects\\<checkout>): mi/ = moderninteriors-win.zip. The .tmj only holds tile numbers.

Run this once to make the first map; after that the map can be changed in Tiled (open hall_map.tmj) and baked again
without touching code. Layers: floor (under everything), below (furniture under the players), above (what hides a player
standing behind it: the top of tall things), solid (any tile = nobody walks there; its own red tile). Objects ("spots"):
station (number; its TV, where the station's number and state are drawn), seat (station, side 1 / 2), bench (station:
the station's line and watchers), place (name: shop, ranking, tourney, signup, replays, youtube, mirror), entry (where a player comes in).

    python tools/hall_map/make_map.py            -> tools/hall_map/hall_map.tmj (+ hall_map_solid.png)
"""
import json
import os
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ART = "../../../hall_art_src/"          # (relative to this folder: the pack beside the checkout)
T16 = ART + "mi/1_Interiors/16x16/"
W, H, TS = 48, 32, 16                   # (the room being made: reset() sets them)
SETS = {                                # key -> (image relative to this folder, columns, rows)
    "floors": (T16 + "Room_Builder_subfiles/Room_Builder_Floors_16x16.png", 15, 40),
    "walls": (T16 + "Room_Builder_subfiles/Room_Builder_Walls_16x16.png", 32, 40),
    "generic": (T16 + "Theme_Sorter/1_Generic_16x16.png", 16, 78),
    "living": (T16 + "Theme_Sorter/2_LivingRoom_16x16.png", 16, 45),
    "bedroom": (T16 + "Theme_Sorter/4_Bedroom_16x16.png", 16, 107),
    "music": (T16 + "Theme_Sorter/6_Music_and_sport_16x16.png", 16, 48),
    "conference": (T16 + "Theme_Sorter/13_Conference_Hall_16x16.png", 16, 12),
    "tv": (T16 + "Theme_Sorter/23_Television_and_Film_Studio.png", 16, 14),
    "solid": ("hall_map_solid.png", 1, 1),
}
ORDER = list(SETS)
FIRST = {}
g = 1
for k in ORDER:
    FIRST[k] = g
    g += SETS[k][1] * SETS[k][2]

layers = {n: [0] * (W * H) for n in ("floor", "below", "above", "solid")}
objects = []


def gid(ts, c, r):
    return FIRST[ts] + r * SETS[ts][1] + c


def put(layer, x, y, ts, c, r):
    if 0 <= x < W and 0 <= y < H:
        layers[layer][y * W + x] = gid(ts, c, r)


def stamp(layer, x, y, ts, c, r, w, h, solid_rows=None):
    """the tileset's block (c, r, w x h) at (x, y); solid_rows: which of its rows nobody walks on (default: all)"""
    for j in range(h):
        for i in range(w):
            put(layer, x + i, y + j, ts, c + i, r + j)
            if solid_rows is None or j in solid_rows:
                layers["solid"][(y + j) * W + x + i] = FIRST["solid"]


def tall(x, y, ts, c, r, w, h):
    """a tall thing: its bottom row is solid and drawn under the players, the rows above it hide a player behind it"""
    for j in range(h):
        for i in range(w):
            put("below" if j == h - 1 else "above", x + i, y + j, ts, c + i, r + j)
    for i in range(w):
        layers["solid"][(y + h - 1) * W + x + i] = FIRST["solid"]


def fill(layer, x0, y0, x1, y1, ts, c, r, pw, ph):
    """a pattern block (pw x ph tiles) repeated over x0..x1, y0..y1 (inclusive)"""
    for y in range(y0, y1 + 1):
        for x in range(x0, x1 + 1):
            put(layer, x, y, ts, c + (x - x0) % pw, r + (y - y0) % ph)


def obj(kind, x, y, **props):
    """a point (in tiles: x, y) of kind; props become Tiled properties"""
    objects.append({"id": len(objects) + 1, "name": props.pop("name", ""), "type": kind, "point": True,
                    "x": round(x * TS, 1), "y": round(y * TS, 1), "width": 0, "height": 0, "rotation": 0, "visible": True,
                    "properties": [{"name": k, "type": "int" if isinstance(v, int) else "string", "value": v} for k, v in props.items()]})


# ---- props: whole objects from the pack's "Theme_Sorter_Singles" (one picture each, never cut from a sheet), placed in
# pixels; bake.py draws them. dark=1 recolours one dark (the club's black desks, chairs, sofas); hi = how many of its top
# pixel rows hide a player standing behind it (drawn over the players)
props = []
SINGLES = {"conf": "13_Conference_Hall_Singles", "basement": "14_Basement_Singles", "museum": "22_Museum_Singles", "music": "6_Music_and_Sport",
           "class": "5_Classroom_and_Library_Singles", "grocery": "16_Grocery_Store_Singles", "bath": "3_Bathroom_Singles",
           "studio": "23_Television_and_Film_Studio_SIngles"}


def prop(theme, n, x, y, dark=0, hi=0, solid=None, screen=0, flip=0, z=0):
    """the single n of theme with its top-left at (x, y) tiles (fractions allowed); solid: (tx0, ty0, tx1, ty1) inclusive"""
    props.append({"id": 1000 + len(props), "name": "", "type": "prop", "point": True, "x": round(x * TS, 1), "y": round(y * TS, 1),
                  "width": 0, "height": 0, "rotation": 0, "visible": True,
                  "properties": [{"name": "theme", "type": "string", "value": SINGLES[theme]}, {"name": "n", "type": "int", "value": n},
                                 {"name": "dark", "type": "int", "value": dark}, {"name": "hi", "type": "int", "value": hi},
                                 {"name": "screen", "type": "int", "value": screen}, {"name": "flip", "type": "int", "value": flip},
                                 {"name": "z", "type": "int", "value": z}]})
    if solid:
        for ty in range(solid[1], solid[3] + 1):
            for tx in range(solid[0], solid[2] + 1):
                if 0 <= tx < W and 0 <= ty < H:
                    layers["solid"][ty * W + tx] = FIRST["solid"]


def logo(x, y, width, z=-1000):
    """the club's logo (owner 2026-12-14: "Smash House, as pixel art, in the room where everyone sees it"): its picture
    (hall_art_src/logo/smash_house.png, not in the repository) made width px wide by bake.py; on the floor / wall, under
    the players"""
    props.append({"id": 1000 + len(props), "name": "", "type": "prop", "point": True, "x": round(x * TS, 1), "y": round(y * TS, 1),
                  "width": 0, "height": 0, "rotation": 0, "visible": True,
                  "properties": [{"name": "theme", "type": "string", "value": "@logo"}, {"name": "n", "type": "int", "value": width},
                                 {"name": "z", "type": "int", "value": z}]})


def desk(x, y, tiles):
    """a black desk (the conference table's middle piece, darkened) tiles wide: its top on row y, its front on row y + 1"""
    for i in range(tiles):
        prop("conf", 26, x + i, y, dark=1, solid=(x + i, y, x + i, y + 1))


def ranked_room():
    """the Ranked Room (hall_map.tmj)"""
    # ---- the room (2026-12-14, owner: "this was our place, make it like that with those colours"; then "too many setups,
    # leave about 15, rugs to mark the areas"): the club's room, light glossy tiles, purple walls, LED strips green -> cyan ->
    # purple (bake.py draws the light); 15 setups on black desks on the left, each area on its own rug
    fill("floor", 1, 3, W - 2, H - 3, "floors", 13, 31, 2, 1)               # light glossy tiles
    for x in range(1, W - 1):
        put("floor", x, 3, "floors", 13 + (x % 2), 30)                       # (the row under the wall: its shadow)
        put("below", x, 1, "walls", 12, 36)                                 # purple wall
        put("below", x, 2, "walls", 12, 37)
    for y in range(0, H):
        layers["solid"][y * W + 0] = layers["solid"][y * W + W - 1] = FIRST["solid"]
    for x in range(W):
        for y in (0, 1, 2, H - 2, H - 1):
            layers["solid"][y * W + x] = FIRST["solid"]
    DOOR = (22, 23, 24, 25)
    for x in DOOR:                                                          # the door at the bottom: a gap in the rim
        layers["solid"][(H - 2) * W + x] = 0
        put("floor", x, H - 2, "floors", 13 + (x % 2), 31)


    def rug(x0, y0, x1, y1, c, r):
        """a rug (a 3 x 2 carpet pattern of the floors sheet) over x0..x1, y0..y1"""
        fill("floor", x0, y0, x1, y1, "floors", c, r, 3, 2)


    # ---- the 15 stations: 3 rows of 5 (the first against the north wall), 4 tiles each on a dark rug: a black desk with two
    # screens (P1 left, P2 right), a dark chair in front of each, a bench behind (the line, the watchers)
    rug(1, 3, 25, 20, 12, 20)
    n = 0
    for r in range(3):
        y = 3 + 6 * r
        for c in range(5):
            n += 1
            sx = 2 + 5 * c
            desk(sx, y, 4)
            for k in (0, 2):
                prop("basement", 164, sx + k, y - 1.3, hi=12, screen=1, z=100)
                prop("class", 2, sx + k + 0.5, y + 1.15, dark=1)
            prop("museum", 36, sx, y + 4, dark=1, solid=(sx, y + 4, sx + 3, y + 4))
            prop("museum", 36, sx + 2, y + 4, dark=1)
            obj("station", sx + 2.0, y + 1.25, station=n)          # (its number: drawn on the desk, between the screens)
            obj("seat", sx + 1.0, y + 2.55, station=n, side=1)
            obj("seat", sx + 3.0, y + 2.55, station=n, side=2)
            obj("bench", sx + 2.0, y + 4.6, station=n, x0=sx, x1=sx + 4)

    # ---- the shop (top right): fridges, snacks, the till, on a red rug
    rug(28, 3, 37, 8, 4, 20)
    prop("grocery", 66, 28, 1.2, hi=20, solid=(28, 3, 29, 3))
    prop("grocery", 70, 30, 1.2, hi=20, solid=(30, 3, 31, 3))
    for i, k in enumerate((98, 99, 102, 106)):
        prop("grocery", k, 32 + i, 1.2, hi=20, solid=(32 + i, 3, 32 + i, 3))
    prop("class", 54, 35, 4.2, hi=14, solid=(35, 6, 36, 6))
    obj("place", 33.0, 7.6, name="shop")

    # ---- the ranking (the north wall, right): posters, the trophy shelves, the medals
    rug(39, 3, 46, 5, 8, 20)
    prop("studio", 48, 38.6, 0.9)
    prop("music", 157, 41, 0.4)
    prop("music", 158, 43, 0.4)
    prop("music", 108, 45.0, 1.0)
    obj("place", 42.0, 4.6, name="ranking")

    # ---- (2026-12-14, owner: "the tournament needs an entrance") the way to the Tournament Room: a doorway in the right
    # wall, a red carpet (the Tournament Room's own) leading to it, plants on both sides, the bracket board beside it
    rug(36, 9, 46, 16, 8, 18)
    prop("class", 32, 38, 9.2, hi=0, solid=(38, 10, 39, 10))
    for y in (11, 12, 13):
        layers["solid"][y * W + W - 1] = 0
    fill("floor", 36, 11, W - 1, 13, "floors", 4, 20, 3, 2)
    for x, y in ((44.6, 8.0), (44.6, 13.6)):
        prop("museum", 197, x, y, hi=24, solid=(int(x + 0.5), int(y) + 2, int(x + 1), int(y) + 2))
    obj("place", 45.2, 12.6, name="tourney")             # (A here, or walking into the doorway: the Tournament Room)
    obj("door", W - 1, 11, to=1, w=1, h=3, dir=2)        # (the doorway; arriving through it: walking left, into the room)

    # ---- the YouTube TV (bottom left; until 2026-12-16 the replays): big screens on a black stand, two long black sofas
    # facing them, on a grey rug. A here: sit down and watch (yt_screen.inc)
    rug(2, 22, 15, 29, 12, 16)
    desk(4, 23, 6)
    for k in (0, 2, 4):
        prop("basement", 164, 4 + k, 21.7, hi=12, screen=1, z=100)
    for y in (25.4, 27.6):
        for i, k in enumerate((4, 5, 5, 5, 5, 6)):
            prop("basement", k, 4 + i, y, dark=1, flip=1, solid=(4 + i, int(y) + 1, 4 + i, int(y) + 1))
    obj("place", 7.0, 25.0, name="youtube")
    # (2026-12-16, owner: "los replays que vayan en otro lado asi como un monitor mas pequeno") the replays: one screen on a
    # small desk of its own, right of the TV's sofas
    desk(12, 23, 2)
    prop("basement", 164, 12, 21.7, hi=12, screen=1, z=100)
    obj("place", 13.0, 25.0, name="replays")

    # ---- the arcade corner (bottom right), the mirror by the door, plants
    rug(36, 19, 46, 29, 8, 16)
    for i, k in enumerate((218, 219, 218, 219)):
        prop("basement", k, 38 + 2 * i, 19.3, hi=24, solid=(38 + 2 * i, 21, 38 + 2 * i, 21))
        obj("place", 38.5 + 2 * i, 22.3, name="arcade%d" % (i + 1))     # (2026-12-15: A here plays it, arcade.c)
    # (2026-12-16, owner: "un espacio para meterse al torneo para que vayas y te podas inscribir ... ahi donde estan las
    # arcades") the tournament's sign-up desk, below the machines on their rug: a black counter with one screen; A in front
    # of it opens the Tournament screen (hall_map.inc: its sign over it says which tournament and when)
    desk(40, 26, 3)
    prop("basement", 164, 41, 24.7, hi=12, screen=1, z=100)
    obj("place", 41.5, 28.0, name="signup")
    prop("bath", 66, 30, 26, hi=16, solid=(30, 27, 30, 27))
    obj("place", 30.5, 28.6, name="mirror")
    for x, y, k in ((26.2, 1.6, 197), (45, 2.2, 196), (17, 25, 197), (33, 21, 196), (45, 26, 197)):
        prop("museum", k, x, y, hi=24, solid=(int(x + 0.5), int(y) + 2, int(x + 1), int(y) + 2))
    stamp("floor", 22, H - 3, "generic", 10, 11, 2, 1, solid_rows=())       # the door mat
    stamp("floor", 24, H - 3, "generic", 10, 11, 2, 1, solid_rows=())
    obj("entry", 24.0, H - 5.0)
    # (2026-12-15, owner: "tenes que salir de la smash house que te lleva a un pueblito que se llama smash town") the door at
    # the bottom leads out to Smash Town (hall_town.tmj): walking into it, or A at it
    obj("door", 22, H - 2, to=2, w=4, h=1, dir=1)                       # (arriving through it: walking up, into the room)
    obj("place", 24.0, H - 2.2, name="town")
    logo(28.6, 10.0, 64)                                                # the club's logo on the floor (owner: "everyone sees it")

    # ---- (2026-12-15, owner: "una rockola que podas elegir la cancion de los ranked rooms") the jukebox, by the logo: its
    # cabinet (bake.py juke_art), solid; A in front of it opens it (juke_screen.inc)
    rect("jukebox", 31.0, 14.6, 2, 3.2)
    for x in (31, 32):
        layers["solid"][17 * W + x] = FIRST["solid"]
    obj("place", 32.0, 18.6, name="jukebox")


def rect(kind, x, y, w, h, **props):
    """(2026-12-15) a rectangle spot (tiles): the stage, the giant screen; bake.py draws them and writes their lines"""
    obj(kind, x, y, w=w, h=h, **props)


def tourney_room():
    """(2026-12-14, owner: "the tournaments in a room of their own with about 15 setups; your set gives you a station, you
    go and sit there and the stage bans open") the Tournament Room (hall_tmap.tmj): a taller wall with the club's logo,
    15 stations on a red rug, the bracket board, sofas for the ones watching, the door back to the Ranked Room.
    (2026-12-15, owner: "una tarima con el set up del stream, los dos jugadores jugando, luces ... bonito y gamer"; "el stream
    seria una pantalla gigante") THE STAGE along the top: a wall of WALL_ROWS rows with the GIANT SCREEN on it (the game
    draws the stream there), a raised platform under it with the stream setup (a black desk, two screens, two chairs:
    station STAGE_STATION, the set on stream), speakers, studio lights and cameras; everything else DY rows lower."""
    WALL_ROWS, DY, STAGE_STATION = 9, 9, 16
    fill("floor", 1, 5 + DY, W - 2, H - 3, "floors", 13, 31, 2, 1)
    for x in range(1, W - 1):
        put("floor", x, 5 + DY, "floors", 13 + (x % 2), 30)
        put("below", x, 1, "walls", 12, 36)
        for y in range(2, WALL_ROWS):
            put("below", x, y, "walls", 12, 37)
    for y in range(0, H):
        layers["solid"][y * W + 0] = layers["solid"][y * W + W - 1] = FIRST["solid"]
    for x in range(W):
        for y in list(range(0, WALL_ROWS)) + [H - 2, H - 1]:
            layers["solid"][y * W + x] = FIRST["solid"]
    door = (13, 14, 15, 16)
    for x in door:
        layers["solid"][(H - 2) * W + x] = 0
        put("floor", x, H - 2, "floors", 13 + (x % 2), 31)

    # ---- the stage: the platform (rows WALL_ROWS .. WALL_ROWS + 4, x 6 .. 33: bake.py draws its dark top and lit lip), the
    # giant screen on the wall above it (16:9, 13.5 x 7.6 tiles), the desk with the two players in the middle
    SX0, SX1, SY0, SY1 = 6, 33, WALL_ROWS, WALL_ROWS + 4
    fill("floor", SX0, SY0, SX1, SY1, "floors", 12, 16, 3, 2)
    rect("stage", SX0, SY0, SX1 - SX0 + 1, SY1 - SY0 + 1)
    rect("bigscreen", 13.25, 1.1, 13.5, 7.59375)
    desk(18, SY0 + 1, 4)
    for k in (0, 2):
        prop("basement", 164, 18 + k, SY0 - 0.3, hi=12, screen=1, z=100)
        prop("class", 2, 18 + k + 0.5, SY0 + 2.15, dark=1)
    prop("basement", 171, 19.5, SY0 + 0.9, z=120)                        # the console on the desk
    obj("station", 20.0, SY0 + 2.25, station=STAGE_STATION)
    obj("seat", 19.0, SY0 + 3.55, station=STAGE_STATION, side=1)
    obj("seat", 21.0, SY0 + 3.55, station=STAGE_STATION, side=2)
    obj("bench", 20.0, SY1 + 2.4, station=STAGE_STATION, x0=16, x1=24)   # (the line / watchers: in front of the stage)
    obj("place", 20.0, SY1 + 1.6, name="stage")                         # (A here: the stream full screen)
    for x in (7, 31):                                                   # big speakers at both ends, a smaller one inside
        prop("music", 184, x, SY0 - 1.2, hi=20, solid=(x, SY0 + 1, x, SY0 + 1))
        prop("music", 183, x + (1 if x < 20 else -1), SY0 - 0.2, hi=12, solid=(x + (1 if x < 20 else -1), SY0 + 1, x + (1 if x < 20 else -1), SY0 + 1))
    for x, n in ((9.4, 8), (27.6, 9)):                                  # studio lights on stands, facing the desk
        prop("studio", n, x, SY0 + 0.6, hi=20, solid=(int(x + 0.5), SY0 + 3, int(x + 1), SY0 + 3))
    for x in (15.6, 23.4):                                              # trophies beside the desk
        prop("music", 160, x, SY0 + 0.2, hi=16, solid=(int(x + 0.5), SY0 + 2, int(x + 0.5), SY0 + 2))
    for x, n in ((12.2, 1), (26.0, 2)):                                 # the cameras at the stage's front
        prop("studio", n, x, SY1 - 0.4, hi=12, solid=(int(x + 0.5), SY1 + 1, int(x + 1), SY1 + 1))
    logo(1.6, 1.2, 72, z=-500)                                          # the club's logo, left of the screen
    # the bracket board (right of the screen, on the wall): A opens the Tournament screen
    prop("class", 32, 33, WALL_ROWS - 2.6)
    prop("class", 32, 35, WALL_ROWS - 2.6)
    prop("music", 157, 37.0, WALL_ROWS - 2.8, hi=16)
    fill("floor", 34, SY0, W - 2, SY1, "floors", 8, 18, 3, 2)
    obj("place", 36.0, SY0 + 1.6, name="bracket")

    # ---- the stations (DY lower than before the stage)
    fill("floor", 1, 7 + DY, 26, 26 + DY, "floors", 4, 20, 3, 2)
    n = 0
    for r in range(3):
        y = 8 + 6 * r + DY
        for c in range(5):
            n += 1
            sx = 2 + 5 * c
            desk(sx, y, 4)
            for k in (0, 2):
                prop("basement", 164, sx + k, y - 1.3, hi=12, screen=1, z=100)
                prop("class", 2, sx + k + 0.5, y + 1.15, dark=1)
            prop("museum", 36, sx, y + 4, dark=1, solid=(sx, y + 4, sx + 3, y + 4))
            prop("museum", 36, sx + 2, y + 4, dark=1)
            obj("station", sx + 2.0, y + 1.25, station=n)
            obj("seat", sx + 1.0, y + 2.55, station=n, side=1)
            obj("seat", sx + 3.0, y + 2.55, station=n, side=2)
            obj("bench", sx + 2.0, y + 4.6, station=n, x0=sx, x1=sx + 4)
    # the ones watching: black sofas facing the stage and the stations
    fill("floor", 28, 15 + DY - 6, W - 2, 26 + DY, "floors", 12, 16, 3, 2)
    for y in (17 + DY - 6, 21 + DY - 6, 25 + DY - 6):
        for i, k in enumerate((4, 5, 5, 5, 5, 6)):
            prop("basement", k, 30 + i, y, dark=1, solid=(30 + i, y + 1, 30 + i, y + 1))
    for x, y, k in ((1.2, WALL_ROWS - 1.4, 197), (27.2, 24 + DY, 196), (W - 3, 24 + DY, 197)):
        prop("museum", k, x, y, hi=24, solid=(int(x + 0.5), int(y) + 2, int(x + 1), int(y) + 2))
    stamp("floor", 13, H - 3, "generic", 10, 11, 2, 1, solid_rows=())
    stamp("floor", 15, H - 3, "generic", 10, 11, 2, 1, solid_rows=())
    obj("place", 15.0, H - 3.2, name="exit")                           # the door: back to the Ranked Room
    obj("door", 13, H - 2, to=0, w=4, h=1, dir=1)                       # (walking into it too; arriving through it: walking up)
    obj("entry", 15.0, H - 4.6)


def rim():
    """nobody walks on the map's outer tiles"""
    for y in range(H):
        layers["solid"][y * W + 0] = layers["solid"][y * W + W - 1] = FIRST["solid"]
    for x in range(W):
        layers["solid"][x] = layers["solid"][(H - 1) * W + x] = FIRST["solid"]


def block(x0, y0, x1, y1, on=True):
    for y in range(y0, y1 + 1):
        for x in range(x0, x1 + 1):
            layers["solid"][y * W + x] = FIRST["solid"] if on else 0


def town():
    """(2026-12-15, owner: "un pueblito que se llama smash town y ahi esta el edificio de el coliseo") SMASH TOWN
    (hall_town.tmj): outside. No tile of the pack is an outdoor one (owner: "con lo que ya hay"), so its ground, its
    buildings' fronts, its fountain and its trees are drawn by bake.py (town_art) from the rectangles here; the benches
    and the planters are the pack's. The Smash House (the door back to the Ranked Room), the COLISEO (the big building),
    two closed fronts for what comes later, a notice board with the Coliseo's fight."""
    rim()
    rect("building", 4, 1, 14, 9, name="house")           # the Smash House: x 4..17, y 1..9, its door at the bottom
    block(4, 1, 17, 9)
    block(10, 9, 11, 9, on=False)
    obj("door", 10, 9, to=0, w=2, h=1, dir=3)              # (arriving through it: walking down, out of the house)
    obj("place", 11.0, 10.7, name="house")
    obj("entry", 11.0, 11.6)
    rect("building", 23, 0, 18, 11, name="coliseo")       # the Coliseo: x 23..40, y 0..10 (its door in its middle)
    block(23, 0, 40, 10)
    block(31, 10, 32, 10, on=False)
    obj("door", 31, 10, to=3, w=2, h=1, dir=3)
    obj("place", 32.0, 11.7, name="coliseo")
    # the fronts below the avenue: the left one is the FURNITURE SHOP of the team houses; (2026-12-22) the right one
    # is THE SHOP (clothes and pets). Its place keeps the name soon2: a game from before reads "coming soon" there.
    for i, x in enumerate((3, 31)):
        rect("building", x, 18, 10, 7, name="shop" if i else "furn")       # (the left one: (2026-12-22) the FURNITURE SHOP, above the houses; its place keeps the name "soon1")
        block(x, 18, x + 9, 24)
        obj("place", x + 5.0, 25.7, name="soon%d" % (i + 1))
    rect("fountain", 20, 16, 4, 4)
    block(20, 17, 23, 19)
    obj("place", 22.0, 20.7, name="fountain")              # (2026-12-22) the lucky fountain: a coin a day
    obj("place", 25.7, 15.3, name="wanted")                # ... and the WANTED poster (the game draws it beside the board)
    rect("court", 17, 22, 10, 6)                           # ... the ball's court: x 17..26, y 22..27 (tools/net/town.py COURT)
    rect("podium", 18, 1, 5, 9)                            # ... the champions' statues, between the Smash House and the Palenque
    for n, x, y in ((4, 20.5, 4.0), (1, 20.5, 7.2), (2, 19.0, 8.6), (3, 22.0, 8.6)):      # 4: the last champion; 1..3: the week's
        obj("statue", x, y, name=str(n))
        block(int(x), int(y) - 1, int(x), int(y) - 1)
    rect("board", 19.5, 12.2, 3, 2.2)                      # the notice board: the Coliseo's fight
    block(20, 13, 21, 13)
    obj("place", 21.0, 15.0, name="board")
    # (2026-12-22, owner: "pense que literalmente iban a hacer casas separadas y que vos entraras con tu avatar ... no hay
    # problema en hacer el town un poco mas grande") THE NEIGHBOURHOOD below the court: 8 lots in two rows of four
    # (tools/net/houses.py LOT_*: the same numbers). A lot's building is 7 x 5 tiles, its door in the middle of its
    # bottom row; the game draws the house that stands there (its team's colour, name and logo), bake.py the empty lot.
    # Streets: one above the first row (from the two fronts' walks), one below each row, three lanes between them.
    rect("street", 2, 29, 40, 2)
    rect("street", 2, 36, 40, 3)
    rect("street", 2, 44, 40, 2)
    for x in (2, 21, 40):
        rect("street", x, 29, 2, 17)
    for x in (7, 35):                                      # the walks down from the furniture shop and from the shop
        rect("street", x, 27, 2, 2)
    for k in range(8):
        lx, ly = 4 + 9 * (k % 4) + 1, (31, 39)[k // 4]
        rect("lot", lx, ly, 7, 5, name=str(k + 1))
        block(lx, ly, lx + 6, ly + 4)
    for x, y in ((1, 3), (1, 12), (41, 13), (14, 20), (27, 20), (1, 24), (41, 24), (14, 26), (28, 26)):
        rect("tree", x, y, 2, 3)
        block(x, y + 2, x + 1, y + 2)
    for x, y in ((14, 14.2), (26, 14.2), (15, 23), (27, 23)):      # benches along the avenue and beside the court
        prop("museum", 36, x, y, solid=(x, int(y) + 1, x + 1, int(y) + 1))
    for x, y in ((8.2, 8.0), (12.2, 8.0)):      # planters beside the Smash House's door
        prop("museum", 197, x, y, hi=24, solid=(int(x + 0.5), int(y) + 2, int(x + 1), int(y) + 2))


def coliseo():
    """(2026-12-21, owner: "en lugar de ser coliseo tiene que ser como un palenque, un estanco de mala muerte que vendan
    bebidas y ahi se apueste") EL PALENQUE (hall_colis.tmj; the file and the room keep their names): a shabby shed seen
    from above. The round dirt pit (redondel) in the middle behind its plank fence (the two fighters are drawn in it by
    the game during their set; nobody else walks in it), wooden bleachers with the public on both sides, the BAR along
    the back wall (drinks are bought there: the place "bar"), the betting table with its chalkboard (the place
    "colidesk": a fight is set up there), plastic tables, beer crates. The door at the bottom goes out to Smash Town.
    All of it is drawn by bake.py (coli_ground) from the rectangles here."""
    rim()
    CX, CY = 20.0, 14.0
    rect("ring", 12, 9, 16, 10)                            # the pit: x 12..27, y 9..18
    for y in range(H):
        for x in range(W):
            u, v = x + 0.5 - CX, y + 0.5 - CY
            if (u / 8.6) ** 2 + (v / 5.6) ** 2 <= 1.0:
                layers["solid"][y * W + x] = FIRST["solid"]
    block(0, 0, W - 1, 2)                                  # the back wall
    rect("bar", 3, 3, 15, 3)                               # the bar: the barman's lane (row 3), the counter (rows 4..5)
    block(3, 3, 17, 5)
    obj("place", 10.5, 6.6, name="bar")                    # (A here: the drinks)
    rect("table", 29, 3, 5, 2)                             # the betting table, its chalkboard on the wall over it
    block(29, 3, 33, 4)
    obj("place", 31.5, 5.7, name="colidesk")               # (A here: a fight is set up)
    for x in (1, 34):                                      # the bleachers, left and right
        rect("stands", x, 8, 5, 14)
        block(x, 8, x + 4, 21)
    for x, y in ((8, 22), (13, 25), (25, 25), (30, 22)):   # plastic tables
        rect("ptable", x, y, 2, 2)
        block(x, y, x + 1, y + 1)
    for x, y in ((1, 24), (36, 24), (36, 4)):              # beer crates, a drum
        rect("crates", x, y, 3, 3)
        block(x, y + 1, x + 2, y + 2)
    obj("place", 20.0, 20.4, name="ring")                  # (A here: the fight, the bets, watch)
    obj("door", 19, H - 2, to=2, w=2, h=1, dir=1)
    obj("place", 20.0, H - 2.4, name="town")
    obj("entry", 20.0, H - 5.6)


def house():
    """(2026-12-22, owner: "casas ... para cada uno de los equipos y que ellos puedan decorar") A TEAM HOUSE's common room
    (hall_house.tmj): one empty shell for every team, its furniture is the team's (drawn by the game from hall_furn).
    Eight doors on the back wall, one per member ("cuarto1".."cuarto8": A there goes into that member's room); the way
    out to Smash Town at the bottom. bake.py draws it (house_ground)."""
    rim()
    block(0, 0, W - 1, 2)                                  # the back wall
    for k in range(8):
        x = 2 + k * 3.4
        rect("rdoor", x, 0, 2, 3, name=str(k + 1))
        obj("place", x + 1.0, 3.7, name="cuarto%d" % (k + 1))
    obj("door", W // 2 - 1, H - 2, to=2, w=2, h=1, dir=1)
    obj("place", W / 2.0, H - 2.4, name="town")
    obj("entry", W / 2.0, H - 4.5)


def broom():
    """(2026-12-22, owner: "que hayan cuartos tambien para cada integrante y que el integrante pueda decorar su cuarto") A
    MEMBER'S ROOM (hall_broom.tmj): one empty shell for every member, its door at the bottom back to the house."""
    rim()
    block(0, 0, W - 1, 2)
    obj("door", W // 2 - 1, H - 2, to=4, w=2, h=1, dir=1)
    obj("place", W / 2.0, H - 2.4, name="casa")
    obj("entry", W / 2.0, H - 4.0)


def solid_png():
    """our own 16 px red tile for the solid layer (no pack file)"""
    row = b"\0" + bytes((220, 40, 40, 110)) * TS
    raw = row * TS
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", TS, TS, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b"")


def reset(w, h):
    global W, H, layers, objects, props
    W, H = w, h
    layers = {n: [0] * (W * H) for n in ("floor", "below", "above", "solid")}
    objects, props = [], []


ROOMS = (("hall_map.tmj", 48, 32, ranked_room, "ranked"), ("hall_tmap.tmj", 40, 39, tourney_room, "tourney"),
         ("hall_town.tmj", 44, 47, town, "town"), ("hall_colis.tmj", 40, 30, coliseo, "coli"),
         ("hall_house.tmj", 30, 20, house, "house"), ("hall_broom.tmj", 16, 13, broom, "broom"))      # (2026-12-22) the team houses


def main():
    with open(os.path.join(HERE, "hall_map_solid.png"), "wb") as f:
        f.write(solid_png())
    for name, w, h, build, led in ROOMS:
        reset(w, h)
        build()
        write(name, led)


def write(fname, led):
    tilesets = []
    for k in ORDER:
        img, cols, rows = SETS[k]
        tilesets.append({"firstgid": FIRST[k], "name": k, "image": img, "imagewidth": cols * TS, "imageheight": rows * TS,
                         "tilewidth": TS, "tileheight": TS, "columns": cols, "tilecount": cols * rows, "margin": 0, "spacing": 0})
    lays, lid = [], 1
    for name in ("floor", "below", "above", "solid"):
        lays.append({"id": lid, "name": name, "type": "tilelayer", "width": W, "height": H, "x": 0, "y": 0, "opacity": 0.5 if name == "solid" else 1,
                     "visible": True, "data": layers[name]})
        lid += 1
    lays.append({"id": lid, "name": "spots", "type": "objectgroup", "draworder": "topdown", "x": 0, "y": 0, "opacity": 1, "visible": True, "objects": objects})
    lid += 1
    lays.append({"id": lid, "name": "props", "type": "objectgroup", "draworder": "topdown", "x": 0, "y": 0, "opacity": 1, "visible": True, "objects": props})
    doc = {"type": "map", "version": "1.10", "properties": [{"name": "led", "type": "string", "value": led}], "tiledversion": "1.10.2", "orientation": "orthogonal", "renderorder": "right-down",
           "width": W, "height": H, "tilewidth": TS, "tileheight": TS, "infinite": False, "nextlayerid": lid + 1, "nextobjectid": 1000 + len(props) + 1,
           "tilesets": tilesets, "layers": lays}
    out = os.path.join(HERE, fname)
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        json.dump(doc, f, separators=(",", ":"))
    print("wrote %s: %d x %d tiles, %d spots" % (out, W, H, len(objects)))


if __name__ == "__main__":
    sys.exit(main())
