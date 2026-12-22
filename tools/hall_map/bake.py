#!/usr/bin/env python3
"""Bakes the Ranked Room's map (hall_map.tmj, see make_map.py) into the four files the lobby serves from its media folder
(ssbu_lobby.py /media; scripts/run.py fetch_server_media puts them beside the game's exe; runtime/hall_map.inc draws them):

    hall_map_lo.rgba   the floor and the furniture under the players ("RGBA", u32 width, u32 height, the pixels)
    hall_map_hi.rgba   what is drawn over the players (the top of tall things), transparent elsewhere
    hall_chars.rgba    the avatars: CHARS rows of 2 x 32 px (idle, walk), 24 frames of 16 px each (6 per direction:
                       right, up, left, down), from the pack's premade characters
    hall_map.map       text: the size, which tiles are solid, and the spots (stations, seats, benches, places, entry)

Only these baked pictures leave this PC, never the pack's own files (LimeZu's licence: use, not redistribution; credit:
limezu.itch.io). Checks that every station 1..30 has its two seats and a bench, and that every spot can be reached from
the entry; --preview <png> also writes a picture of the whole map with some avatars on it.

    python tools/hall_map/bake.py [--art ../../../hall_art_src] [--out <folder>] [--preview map.png]
Needs Pillow."""
import argparse
import collections
import json
import os
import re
import struct
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
CHARS = 20
STATIONS = 15
CHAR_DIR = "mi/2_Characters/Character_Generator/0_Premade_Characters/16x16/Premade_Character_%02d.png"
VOID = (24, 20, 38, 255)


def rgba_file(path, im):
    im = im.convert("RGBA")
    with open(path, "wb") as f:
        f.write(b"RGBA" + struct.pack("<II", im.size[0], im.size[1]) + im.tobytes())


def darken(im):
    """(the club's furniture is black) a dark-navy recolour that keeps the object's shading"""
    r, g, b, al = im.split()
    lum = Image.merge("RGB", (r, g, b)).convert("L")
    out = Image.merge("RGBA", (lum.point(lambda v: int(16 + v * 0.42)), lum.point(lambda v: int(14 + v * 0.38)),
                               lum.point(lambda v: int(28 + v * 0.48)), al))
    return out


SCREENS = [((90, 170, 255), (255, 200, 60)), ((255, 220, 90), (230, 110, 40)), ((120, 220, 255), (60, 140, 90)),
           ((255, 150, 200), (120, 80, 220))]


def screen_on(im, k):
    """(the club's screens are on, a fight in colours) the dark glass of a TV becomes a bright picture, its glare kept"""
    im = im.copy()
    px = im.load()
    top, bot = SCREENS[k % len(SCREENS)]
    w, h = im.size
    for y in range(h):
        for x in range(w):
            r, g, b, al = px[x, y]
            if al < 200 or not (2 <= x < w - 2 and 2 <= y < h - 8):
                continue
            lum = (r * 3 + g * 6 + b) // 10
            if lum < 95:
                t = y / max(1, h - 8)
                c = [int(top[i] + (bot[i] - top[i]) * t) for i in range(3)]
                if lum > 60:                                  # (the glare lines: lighter)
                    c = [min(255, v + 50) for v in c]
                px[x, y] = (c[0], c[1], c[2], 255)
    return im


def gradient(w, h, stops):
    """a horizontal colour gradient: stops = [(0..1, (r, g, b)), ...]"""
    row = Image.new("RGB", (w, 1))
    px = row.load()
    for x in range(w):
        t = x / max(1, w - 1)
        for (t0, c0), (t1, c1) in zip(stops, stops[1:]):
            if t0 <= t <= t1:
                k = (t - t0) / max(1e-6, t1 - t0)
                px[x, 0] = tuple(int(c0[i] + (c1[i] - c0[i]) * k) for i in range(3))
                break
    return row.resize((w, h))


LED = [(0.0, (40, 255, 120)), (0.38, (40, 225, 255)), (0.62, (60, 160, 255)), (0.8, (190, 70, 255)), (1.0, (255, 70, 220))]
LEDS = {"ranked": LED,      # (the Tournament Room: the logo's colours, purple -> pink -> coral)
        "tourney": [(0.0, (150, 60, 255)), (0.45, (255, 60, 170)), (1.0, (255, 130, 80))]}


def logo_pixel(art_root, width):
    """(owner 2026-12-14: "Smash House, as pixel art") the club's logo (hall_art_src/logo/smash_house.png: its own picture,
    on a white card) cut out and made width px wide, with few colours and hard edges: pixel art"""
    im = Image.open(os.path.join(art_root, "logo", "smash_house.png")).convert("RGBA")
    px = im.load()
    W, H = im.size
    for y in range(H):
        for x in range(W):
            r, g, b, al = px[x, y]
            if (r > 225 and g > 225 and b > 225) or (r < 12 and g < 12 and b < 12 and (x < 25 or y < 25 or x > W - 25 or y > H - 25)):
                px[x, y] = (0, 0, 0, 0)
    im = im.crop(im.getbbox())
    sm = im.resize((width, round(width * im.size[1] / im.size[0])), Image.LANCZOS)
    alpha = sm.split()[3].point(lambda v: 255 if v > 110 else 0)
    q = sm.convert("RGB").quantize(colors=16, method=Image.MEDIANCUT).convert("RGBA")
    q.putalpha(alpha)
    return q


def rects(doc, kind, TS):
    """(2026-12-15) the rectangle spots of a kind (make_map.py rect): [(x0, y0, x1, y1)] in px"""
    out = []
    for l in doc["layers"]:
        if l["type"] != "objectgroup":
            continue
        for o in l["objects"]:
            if (o.get("type") or o.get("class")) == kind:
                pp = {q["name"]: q["value"] for q in o.get("properties", [])}
                x0, y0 = o["x"], o["y"]
                out.append((round(x0), round(y0), round(x0 + float(pp.get("w", 1)) * TS), round(y0 + float(pp.get("h", 1)) * TS)))
    return out


def stage_art(lo, doc, TS, hi=None):
    """(2026-12-15, owner: "una tarima ... luces ... bonito y gamer") the Tournament Room's stage: the platform darker than
    the room with a neon lip along its front (pink -> purple -> cyan) and its glow on the floor; the giant screen's frame
    (its picture is the game's: the stream, drawn over this black)"""
    for x0, y0, x1, y1 in rects(doc, "stage", TS):
        top = lo.crop((x0, y0, x1, y1))
        dark = Image.merge("RGBA", tuple(ImageChops.multiply(c, Image.new("L", top.size, 120)) for c in top.convert("RGB").split()) + (top.split()[3],))
        lo.paste(dark, (x0, y0))
        d = ImageDraw.Draw(lo)
        for gx in range(x0, x1, TS * 2):                          # (the platform's panels)
            d.line((gx, y0, gx, y1 - 6), fill=(40, 34, 60, 255))
        neon = gradient(x1 - x0, 3, [(0.0, (255, 60, 190)), (0.5, (160, 70, 255)), (1.0, (40, 220, 255))]).convert("RGBA")
        d.rectangle((x0, y1 - 6, x1 - 1, y1 - 1), fill=(26, 18, 40, 255))        # the front of the platform
        lo.alpha_composite(neon, (x0, y1 - 6))
        glow = Image.new("RGBA", (x1 - x0 + 24, 30), (0, 0, 0, 0))
        gl = gradient(x1 - x0, 1, [(0.0, (255, 60, 190)), (0.5, (160, 70, 255)), (1.0, (40, 220, 255))]).resize((x1 - x0, 1))
        for gy in range(20):
            row = gl.copy().convert("RGBA"); row.putalpha(int(120 * (1 - gy / 20)))
            glow.alpha_composite(row, (12, gy))
        lo.alpha_composite(glow.filter(ImageFilter.GaussianBlur(3)), (x0 - 12, y1))
        for sx in (x0, x1 - 3):                                   # (its two ends)
            d.rectangle((sx, y0, sx + 2, y1 - 1), fill=(26, 18, 40, 255))
    for x0, y0, x1, y1 in rects(doc, "bigscreen", TS):
        d = ImageDraw.Draw(lo)
        d.rectangle((x0 - 6, y0 - 5, x1 + 5, y1 + 5), fill=(14, 12, 22, 255))      # the bezel
        d.rectangle((x0 - 6, y0 - 5, x1 + 5, y0 - 4), fill=(70, 64, 96, 255))     # (its lit top edge)
        d.rectangle((x0, y0, x1 - 1, y1 - 1), fill=(6, 6, 12, 255))               # the screen (the game draws the stream here)
        if hi is not None:                                                       # (2026-12-17, the Ranked Room's: it crosses the
            hi.paste((0, 0, 0, 0), (max(0, x0 - 6), max(0, y0 - 5), x1 + 6, y1 + 6))     # LED strip, which is drawn over everything)
        for cx in (x0 + (x1 - x0) // 4, x1 - (x1 - x0) // 4):                    # the two cables it hangs from
            d.line((cx, 0, cx, y0 - 6), fill=(30, 28, 40, 255))


def light(lo, hi, W, H, TS, LED=LED):
    """the room's light (the club's LED strips): a colour cast from green (left) through cyan to purple (right), the strip
    along the top of the walls with its glow, its reflections on the glossy floor, a purple spot on the right wall"""
    w, h = W * TS, H * TS
    cast = gradient(w, h, LED)
    soft = Image.blend(cast, Image.new("RGB", (w, h), (255, 255, 255)), 0.62)
    for im in (lo, hi):
        rgb = ImageChops.multiply(im.convert("RGB"), soft)
        im.paste(Image.merge("RGBA", rgb.split() + (im.split()[3],)))
    glow = Image.new("RGB", (w, h), (0, 0, 0))
    strip = gradient(w, 3, LED)
    glow.paste(strip, (0, TS - 1))
    side_l, side_r = Image.new("RGB", (3, h), LED[0][1]), Image.new("RGB", (3, h), LED[-1][1])
    glow.paste(side_l, (TS - 2, TS)); glow.paste(side_r, (w - TS - 1, TS))
    d = ImageDraw.Draw(glow)
    spot = Image.new("RGB", (w, h), (0, 0, 0))
    ImageDraw.Draw(spot).ellipse((int(w * 0.82), -TS * 2, int(w * 0.94), TS * 3), fill=(110, 30, 130))   # the purple spot on the wall
    halo = ImageChops.add(glow.filter(ImageFilter.GaussianBlur(10)), spot.filter(ImageFilter.GaussianBlur(18)))
    refl = Image.new("L", (w, h), 0)                                                        # floor reflections of the strip
    rd = ImageDraw.Draw(refl)
    for y in range(3 * TS, h):
        v = int(max(0, 70 - (y - 3 * TS) * 0.35))
        rd.line((0, y, w, y), fill=v)
    reflc = ImageChops.multiply(cast, Image.merge("RGB", (refl, refl, refl)))
    add = ImageChops.add(ImageChops.add(glow, halo), reflc.filter(ImageFilter.GaussianBlur(3)))
    lo_rgb = ImageChops.add(lo.convert("RGB"), add)
    lo.paste(Image.merge("RGBA", lo_rgb.split() + (lo.split()[3],)))
    strip_rgba = glow.convert("RGBA")
    mask = glow.convert("L").point(lambda v: 255 if v > 40 else 0)
    hi.paste(strip_rgba, (0, 0), mask)                                                      # (the strip is never under anyone)


def juke_art(lo, doc, TS):
    """(2026-12-15, owner: "una rockola que podas elegir la cancion de los ranked rooms") the Ranked Room's jukebox: a
    rounded cabinet with an arched dome of neon tubes (pink -> purple -> cyan), the record window, the speaker grille, its
    glow on the floor"""
    for x0, y0, x1, y1 in rects(doc, "jukebox", TS):
        w, h = x1 - x0, y1 - y0
        glow = Image.new("RGBA", (w + 40, 24), (0, 0, 0, 0))
        dg = ImageDraw.Draw(glow)
        dg.ellipse((4, 2, w + 36, 22), fill=(255, 70, 200, 110))
        lo.alpha_composite(glow.filter(ImageFilter.GaussianBlur(5)), (x0 - 20, y1 - 12))
        im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        r = w // 2
        d.rounded_rectangle((0, r // 2, w - 1, h - 1), radius=4, fill=(58, 24, 40, 255), outline=(24, 10, 18, 255))      # the cabinet
        d.pieslice((0, 0, w - 1, w - 1), 180, 360, fill=(58, 24, 40, 255), outline=(24, 10, 18, 255))                  # its arched top
        for i, col in enumerate(((255, 70, 200), (170, 80, 255), (60, 220, 255))):                                       # the neon tubes
            k = 2 + i * 3
            d.arc((k, k, w - 1 - k, w - 1 - k), 180, 360, fill=col + (255,), width=2)
            d.line((k, r, k, h - 6), fill=col + (255,), width=2)
            d.line((w - 1 - k, r, w - 1 - k, h - 6), fill=col + (255,), width=2)
        d.rounded_rectangle((11, r - 3, w - 12, r + 9), radius=2, fill=(250, 214, 120, 255), outline=(120, 70, 20, 255))     # the record window
        d.ellipse((w // 2 - 4, r - 1, w // 2 + 4, r + 7), fill=(20, 16, 24, 255))                                       # a record in it
        d.rectangle((12, r + 13, w - 13, h - 8), fill=(30, 14, 24, 255))                                                # the speaker grille
        for gy in range(r + 15, h - 9, 2):
            d.line((13, gy, w - 14, gy), fill=(90, 40, 70, 255))
        d.rectangle((2, h - 4, w - 3, h - 1), fill=(24, 10, 18, 255))                                                   # its foot
        lo.alpha_composite(im, (x0, y0))


def rect_named(doc, kind, TS):
    """the rectangle spots of a kind with their name: [(x0, y0, x1, y1, name)] in px"""
    out = []
    for l in doc["layers"]:
        if l["type"] != "objectgroup":
            continue
        for o in l["objects"]:
            if (o.get("type") or o.get("class")) == kind:
                pp = {q["name"]: q["value"] for q in o.get("properties", [])}
                out.append((round(o["x"]), round(o["y"]), round(o["x"] + float(pp.get("w", 1)) * TS), round(o["y"] + float(pp.get("h", 1)) * TS), o.get("name", "")))
    return out


def speckle(im, box, colours, n, seed, size=(1, 2)):
    """n small marks of colours inside box (the same every time: seed)"""
    import random
    rnd = random.Random(seed)
    d = ImageDraw.Draw(im)
    x0, y0, x1, y1 = box
    for _ in range(n):
        x, y = rnd.randrange(x0, max(x0 + 1, x1 - 2)), rnd.randrange(y0, max(y0 + 1, y1 - 2))
        w = rnd.randint(*size)
        d.rectangle((x, y, x + w, y + rnd.randint(0, 1)), fill=rnd.choice(colours))


def paving(im, box, base, line, step=16, shift=8):
    """stone slabs: base with a brick-like grid of line"""
    d = ImageDraw.Draw(im)
    x0, y0, x1, y1 = box
    d.rectangle((x0, y0, x1 - 1, y1 - 1), fill=base)
    for r, y in enumerate(range(y0, y1, step // 2)):
        d.line((x0, y, x1 - 1, y), fill=line)
        for x in range(x0 + (shift if r % 2 else 0), x1, step):
            d.line((x, y, x, min(y1 - 1, y + step // 2)), fill=line)


def arch(d, x0, y0, x1, y1, fill, edge):
    """an arched opening: a rectangle with a round top"""
    r = (x1 - x0) // 2
    d.pieslice((x0, y0, x1, y0 + 2 * r), 180, 360, fill=fill, outline=edge)
    d.rectangle((x0, y0 + r, x1, y1), fill=fill)
    d.line((x0, y0 + r, x0, y1), fill=edge)
    d.line((x1, y0 + r, x1, y1), fill=edge)


def crowd(im, cx, cy, rings, seed, skip=None, step=5.0):
    """the public on the tiers: a head and a body every few px along each ellipse of rings [(rx, ry)] (the same every time)"""
    import math, random
    rnd = random.Random(seed)
    d = ImageDraw.Draw(im)
    cloth = [(200, 60, 60), (60, 90, 190), (230, 200, 80), (240, 240, 235), (120, 170, 90), (150, 90, 170), (220, 130, 60), (90, 170, 200)]
    skin = [(240, 200, 160), (210, 160, 120), (160, 110, 80), (250, 220, 190)]
    for rx, ry in rings:
        n = int(2 * math.pi * math.sqrt((rx * rx + ry * ry) / 2) / step)
        for k in range(n):
            a = (k + rnd.random() * 0.5) * 2 * math.pi / n
            if rnd.random() < 0.12 or (skip and skip(a)):
                continue
            x, y = cx + rx * math.cos(a), cy + ry * math.sin(a)
            d.rectangle((x - 1, y, x + 1, y + 2), fill=rnd.choice(cloth) + (255,))
            d.rectangle((x - 1, y - 2, x, y - 1), fill=rnd.choice(skin) + (255,))


def tiers(d, cx, cy, r_in, r_out, n, shades, edge):
    """n stone tiers between two ellipses (radii pairs), the outer first: each a step, its riser a darker line"""
    for t in range(n, 0, -1):
        f = t / float(n)
        rx, ry = r_in[0] + (r_out[0] - r_in[0]) * f, r_in[1] + (r_out[1] - r_in[1]) * f
        d.ellipse((cx - rx, cy - ry, cx + rx, cy + ry), fill=shades[t % len(shades)], outline=edge)
        d.arc((cx - rx + 1, cy - ry + 2, cx + rx - 1, cy + ry + 1), 200, 340, fill=edge)      # (the far side's riser, seen from the front)


def town_art(lo, hi, doc, W, H, TS):
    """(2026-12-15) Smash Town, drawn here (no outdoor tile in the pack; owner: "con lo que ya hay"): the grass, the paved
    avenue and the walks to the doors, the square with its fountain, the buildings' fronts (the Smash House in the club's
    purple with its neon, the COLISEO in sandstone with its arches, the closed fronts), the notice board, the trees (their
    tops over the players)."""
    w, h = W * TS, H * TS
    d = ImageDraw.Draw(lo)
    d.rectangle((0, 0, w, h), fill=(74, 150, 86, 255))
    speckle(lo, (0, 0, w, h), [(62, 134, 76, 255), (88, 166, 96, 255), (104, 178, 104, 255)], 2600, 7)
    speckle(lo, (0, 0, w, h), [(240, 220, 110, 255), (250, 250, 250, 255), (240, 140, 170, 255)], 90, 8, size=(0, 0))      # flowers
    stone, joint = (196, 180, 150, 255), (166, 150, 124, 255)
    paving(lo, (2 * TS, 12 * TS, (W - 2) * TS, 15 * TS), stone, joint)                # the avenue
    for x0, y0, x1, y1, _n in rect_named(doc, "street", TS):                           # (2026-12-22) the neighbourhood's streets
        paving(lo, (x0, y0, x1, y1), stone, joint)
    for x0, y0, x1, y1, name in rect_named(doc, "lot", TS):                            # ... and its lots: an empty one is a fenced plot (the game draws the house over it)
        d.rectangle((x0, y0, x1 - 1, y1 - 1), fill=(150, 120, 84, 255), outline=(104, 80, 54, 255))
        speckle(lo, (x0 + 2, y0 + 2, x1 - 2, y1 - 2), [(134, 106, 74, 255), (166, 136, 98, 255), (96, 150, 90, 255)], 60, 30 + int(name or 0))
        for fx in range(x0, x1, 8):                                                    # its low fence
            d.line((fx, y0, fx, y0 + 5), fill=(190, 160, 110, 255))
            if not (x0 + x1) // 2 - 12 <= fx <= (x0 + x1) // 2 + 8:
                d.line((fx, y1 - 6, fx, y1 - 1), fill=(190, 160, 110, 255))
        d.line((x0, y0 + 3, x1 - 1, y0 + 3), fill=(190, 160, 110, 255))
    for name, x0, y0, x1, y1 in [(n, a, b, c, e) for a, b, c, e, n in rect_named(doc, "building", TS)]:
        cx = (x0 + x1) // 2
        if y1 <= 12 * TS:
            paving(lo, (cx - TS, y1, cx + TS, 12 * TS), stone, joint)                 # the walk from its door to the avenue
        else:
            paving(lo, (cx - TS, 15 * TS, cx + TS, y0), stone, joint)
            paving(lo, (cx - 3 * TS, y1, cx + 3 * TS, y1 + 2 * TS), stone, joint)
    for x0, y0, x1, y1, _n in rect_named(doc, "fountain", TS):                         # the square and its fountain
        cx, cy = (x0 + x1) // 2, (y0 + y1) // 2
        paving(lo, (x0 - 3 * TS, 15 * TS, x1 + 3 * TS, y1 + 2 * TS), (206, 190, 160, 255), joint)
        d.ellipse((x0 + 2, y0 + 12, x1 - 2, y1 - 2), fill=(120, 110, 100, 255), outline=(70, 64, 60, 255))
        d.ellipse((x0 + 7, y0 + 16, x1 - 7, y1 - 7), fill=(70, 160, 220, 255), outline=(40, 110, 170, 255))
        d.ellipse((cx - 6, cy + 2, cx + 6, cy + 10), fill=(140, 200, 240, 255))
        d.rectangle((cx - 2, cy - 8, cx + 2, cy + 6), fill=(150, 140, 130, 255), outline=(80, 74, 70, 255))
        hd = ImageDraw.Draw(hi)
        hd.ellipse((cx - 5, cy - 16, cx + 5, cy - 6), fill=(190, 230, 255, 230))       # the water's top, over the players
        for k in (-7, 7):
            hd.line((cx, cy - 12, cx + k, cy - 2), fill=(200, 235, 255, 200))
    for x0, y0, x1, y1, name in rect_named(doc, "building", TS):
        bw, bh = x1 - x0, y1 - y0
        if name == "coliseo":                  # (2026-12-21, owner: "un palenque, un estanco de mala muerte") the shed's front
            palenque_front(lo, hi, x0, y0, x1, y1, TS)
        elif name == "house":
            wall, dark = (70, 52, 120, 255), (36, 26, 66, 255)
            d.rectangle((x0, y0 + 2 * TS, x1 - 1, y1 - 1), fill=wall, outline=dark)
            d.polygon(((x0 - 4, y0 + 2 * TS + 4), (x0 + 12, y0), (x1 - 13, y0), (x1 + 3, y0 + 2 * TS + 4)), fill=(46, 34, 84, 255), outline=dark)      # the roof
            for i in range(x0 - 2, x1 + 2, 6):
                d.line((i, y0 + 2 * TS + 3, i + 3, y0 + 2), fill=(60, 46, 104, 255))
            neon = gradient(bw - 8, 2, LED).convert("RGBA")
            lo.alpha_composite(neon, (x0 + 4, y0 + 2 * TS + 6))                         # the club's LED strip under the roof
            for i in range(4):                                                          # windows, lit
                wx = x0 + 12 + i * (bw - 24) // 4 + (10 if i >= 2 else 0)
                if abs(wx + 12 - (x0 + x1) // 2) < 22:
                    continue
                d.rectangle((wx, y0 + 3 * TS + 6, wx + 22, y0 + 5 * TS), fill=(255, 214, 120, 255), outline=dark)
                d.line((wx + 11, y0 + 3 * TS + 6, wx + 11, y0 + 5 * TS), fill=dark)
                d.line((wx, y0 + 4 * TS + 3, wx + 22, y0 + 4 * TS + 3), fill=dark)
            cx = (x0 + x1) // 2
            d.rectangle((cx - TS, y1 - 2 * TS, cx + TS, y1 - 1), fill=(24, 18, 44, 255), outline=(255, 120, 210, 255))      # the door, its pink frame
            d.rectangle((cx - TS - 6, y1 - 2 * TS - 12, cx + TS + 6, y1 - 2 * TS - 3), fill=(24, 18, 44, 255), outline=(60, 220, 255, 255))      # its sign
            for i, col in enumerate(((255, 70, 200), (170, 80, 255), (60, 220, 255))):
                d.rectangle((cx - 16 + i * 12, y1 - 2 * TS - 10, cx - 8 + i * 12, y1 - 2 * TS - 5), fill=col + (255,))
        elif name == "shop":                   # (2026-12-22) THE SHOP (clothes and pets): open, an awning, lit windows
            wall, dark = (226, 150, 96, 255), (96, 52, 34, 255)
            d.rectangle((x0, y0 + TS, x1 - 1, y1 - 1), fill=wall, outline=dark)
            for i in range(x0 + 2, x1 - 2, 8):                                          # its boards
                d.line((i, y0 + TS + 2, i, y1 - 2), fill=(206, 130, 80, 255))
            d.rectangle((x0 - 2, y0, x1 + 1, y0 + TS + 2), fill=(120, 60, 50, 255), outline=dark)                     # its flat roof
            cx = (x0 + x1) // 2
            for i, ax in enumerate(range(x0 - 2, x1 + 2, 10)):                          # the awning: the club's pink and white
                d.polygon(((ax, y0 + 2 * TS + 4), (ax + 10, y0 + 2 * TS + 4), (ax + 10, y0 + 3 * TS + 2), (ax + 5, y0 + 3 * TS + 6), (ax, y0 + 3 * TS + 2)),
                          fill=((255, 110, 190, 255), (250, 246, 240, 255))[i % 2], outline=dark)
            d.rectangle((cx - TS, y1 - 2 * TS - 4, cx + TS, y1 - 1), fill=(60, 34, 30, 255), outline=dark)            # the door, open: warm light inside
            d.rectangle((cx - TS + 3, y1 - 2 * TS - 1, cx + TS - 3, y1 - 1), fill=(255, 220, 140, 255))
            d.rectangle((cx - TS + 3, y1 - 6, cx + TS - 3, y1 - 1), fill=(214, 170, 110, 255))
            for k, wx in enumerate((x0 + 8, x1 - 40)):                                  # the windows: clothes on one side, a pet on the other
                d.rectangle((wx, y0 + 3 * TS + 10, wx + 32, y1 - 8), fill=(255, 232, 170, 255), outline=dark)
                d.line((wx, y1 - 14, wx + 32, y1 - 14), fill=(190, 140, 90, 255), width=2)
                if k == 0:
                    for j, col in enumerate(((230, 60, 80), (70, 120, 230), (250, 200, 60))):
                        hx = wx + 5 + j * 10
                        d.line((hx + 3, y0 + 3 * TS + 13, hx + 3, y0 + 3 * TS + 16), fill=dark)
                        d.polygon(((hx, y0 + 3 * TS + 17), (hx + 7, y0 + 3 * TS + 17), (hx + 8, y0 + 3 * TS + 21), (hx + 6, y0 + 3 * TS + 21), (hx + 6, y1 - 17),
                                   (hx + 1, y1 - 17), (hx + 1, y0 + 3 * TS + 21), (hx - 1, y0 + 3 * TS + 21)), fill=col + (255,), outline=dark)
                else:
                    d.ellipse((wx + 9, y1 - 26, wx + 23, y1 - 15), fill=(150, 150, 170, 255), outline=dark)           # a cat on the sill
                    d.ellipse((wx + 17, y1 - 32, wx + 26, y1 - 23), fill=(150, 150, 170, 255), outline=dark)
                    d.polygon(((wx + 18, y1 - 30), (wx + 19, y1 - 35), (wx + 21, y1 - 31)), fill=(150, 150, 170, 255), outline=dark)
                    d.polygon(((wx + 23, y1 - 31), (wx + 25, y1 - 35), (wx + 26, y1 - 29)), fill=(150, 150, 170, 255), outline=dark)
                    d.point(((wx + 20, y1 - 28), (wx + 23, y1 - 28)), fill=(30, 60, 30, 255))
            d.rectangle((cx - 30, y0 + TS + 5, cx + 30, y0 + TS + 19), fill=(40, 28, 60, 255), outline=(255, 214, 90, 255))   # its sign
            paint_text(lo, cx, y0 + TS + 8, "TIENDA", (255, 226, 120, 255), 1, centre=True)
        elif name == "furn":                   # (2026-12-22) the FURNITURE SHOP (the team houses' furniture): above the neighbourhood
            wall, dark = (120, 170, 190, 255), (40, 66, 84, 255)
            d.rectangle((x0, y0 + TS, x1 - 1, y1 - 1), fill=wall, outline=dark)
            for i in range(y0 + TS + 6, y1 - 2, 6):                                     # its siding
                d.line((x0 + 1, i, x1 - 2, i), fill=(104, 154, 176, 255))
            d.polygon(((x0 - 3, y0 + TS + 3), (x0 + 10, y0 - 2), (x1 - 11, y0 - 2), (x1 + 2, y0 + TS + 3)), fill=(150, 80, 60, 255), outline=dark)      # its roof
            cx = (x0 + x1) // 2
            d.rectangle((cx - TS, y1 - 2 * TS - 4, cx + TS, y1 - 1), fill=(60, 40, 34, 255), outline=dark)            # the door, open
            d.rectangle((cx - TS + 3, y1 - 2 * TS - 1, cx + TS - 3, y1 - 1), fill=(255, 226, 150, 255))
            d.rectangle((cx - TS + 3, y1 - 6, cx + TS - 3, y1 - 1), fill=(214, 170, 110, 255))
            for k, wx in enumerate((x0 + 8, x1 - 40)):                                  # the windows: an armchair, a lamp and a plant
                d.rectangle((wx, y0 + 3 * TS + 2, wx + 32, y1 - 8), fill=(255, 236, 180, 255), outline=dark)
                d.line((wx, y1 - 14, wx + 32, y1 - 14), fill=(190, 140, 90, 255), width=2)
                if k == 0:
                    d.rectangle((wx + 7, y1 - 30, wx + 25, y1 - 16), fill=(200, 70, 80, 255), outline=dark)           # the armchair's back
                    d.rectangle((wx + 5, y1 - 24, wx + 9, y1 - 15), fill=(170, 50, 60, 255), outline=dark)            # its arms
                    d.rectangle((wx + 23, y1 - 24, wx + 27, y1 - 15), fill=(170, 50, 60, 255), outline=dark)
                    d.rectangle((wx + 9, y1 - 21, wx + 23, y1 - 16), fill=(230, 100, 110, 255))                       # its seat
                else:
                    d.line((wx + 10, y1 - 15, wx + 10, y1 - 30), fill=dark)                                            # the lamp
                    d.polygon(((wx + 5, y1 - 30), (wx + 15, y1 - 30), (wx + 13, y1 - 38), (wx + 7, y1 - 38)), fill=(255, 200, 90, 255), outline=dark)
                    d.rectangle((wx + 20, y1 - 22, wx + 27, y1 - 15), fill=(170, 100, 60, 255), outline=dark)         # the plant's pot
                    d.ellipse((wx + 18, y1 - 32, wx + 29, y1 - 21), fill=(70, 150, 80, 255), outline=(40, 100, 50, 255))
            d.rectangle((cx - 34, y0 + TS + 5, cx + 34, y0 + TS + 19), fill=(250, 244, 230, 255), outline=dark)       # its sign
            paint_text(lo, cx, y0 + TS + 8, "MUEBLERIA", (150, 50, 40, 255), 1, centre=True)
        else:                                                                           # a closed front (what comes later)
            wall, dark = (150, 150, 160, 255), (84, 84, 96, 255)
            d.rectangle((x0, y0 + TS, x1 - 1, y1 - 1), fill=wall, outline=dark)
            d.rectangle((x0 - 2, y0, x1 + 1, y0 + TS + 2), fill=(110, 80, 70, 255), outline=dark)                     # its flat roof
            cx = (x0 + x1) // 2
            d.rectangle((cx - TS, y1 - 2 * TS - 4, cx + TS, y1 - 1), fill=(96, 96, 108, 255), outline=dark)           # the shutter, down
            for sy in range(y1 - 2 * TS - 2, y1 - 1, 4):
                d.line((cx - TS + 1, sy, cx + TS - 1, sy), fill=(70, 70, 82, 255))
            for wx in (x0 + 10, x1 - 34):
                d.rectangle((wx, y0 + 2 * TS + 4, wx + 24, y0 + 4 * TS), fill=(60, 66, 84, 255), outline=dark)        # dark windows, boarded
                d.line((wx, y0 + 2 * TS + 4, wx + 24, y0 + 4 * TS), fill=(120, 90, 60, 255), width=2)
            d.rectangle((cx - 26, y0 + TS + 6, cx + 26, y0 + TS + 16), fill=(240, 210, 90, 255), outline=dark)        # its sign (the game writes COMING SOON under it)
    for x0, y0, x1, y1, _n in rect_named(doc, "court", TS):                             # (2026-12-22) the ball's court
        cx, cy = (x0 + x1) // 2, (y0 + y1) // 2
        d.rectangle((x0 - 6, y0 - 6, x1 + 5, y1 + 5), fill=(196, 180, 150, 255), outline=joint)
        d.rectangle((x0, y0, x1 - 1, y1 - 1), fill=(58, 150, 110, 255))
        for i, sx in enumerate(range(x0, x1, 16)):                                      # mown stripes
            if i % 2:
                d.rectangle((sx, y0, min(sx + 15, x1 - 1), y1 - 1), fill=(66, 162, 118, 255))
        white = (240, 246, 240, 255)
        d.rectangle((x0, y0, x1 - 1, y1 - 1), outline=white)
        d.line((cx, y0, cx, y1 - 1), fill=white)
        d.ellipse((cx - 14, cy - 14, cx + 14, cy + 14), outline=white)
        d.ellipse((cx - 1, cy - 1, cx + 1, cy + 1), fill=white)
        hd = ImageDraw.Draw(hi)
        for gx, sgn in ((x0, 1), (x1 - 1, -1)):                                         # the goals: their mouths y cy-16 .. cy+16
            d.rectangle((min(gx, gx + sgn * 14), cy - 22, max(gx, gx + sgn * 14), cy + 22), outline=white)             # the area
            d.rectangle((min(gx, gx - sgn * 7), cy - 16, max(gx, gx - sgn * 7), cy + 16), fill=(40, 110, 84, 255), outline=(230, 230, 236, 255))
            for ny in range(cy - 13, cy + 16, 4):                                       # the net
                d.line((gx, ny, gx - sgn * 7, ny), fill=(200, 214, 210, 255))
            for py_ in (cy - 16, cy + 16):                                              # the posts
                d.rectangle((gx - 1, py_ - 1, gx + 1, py_ + 1), fill=(250, 250, 250, 255), outline=(90, 90, 100, 255))
            hd.line((gx, cy - 16, gx - sgn * 7, cy - 16), fill=(250, 250, 250, 255), width=2)       # the crossbar's far end, over the players
    for x0, y0, x1, y1, _n in rect_named(doc, "podium", TS):                            # (2026-12-22) the champions' corner
        paving(lo, (x0, y0 + TS, x1, y1 + 3 * TS), (214, 204, 190, 255), (176, 166, 152, 255))
        d.rectangle((x0, y0 + TS, x1 - 1, y1 + 3 * TS - 1), outline=(150, 140, 128, 255))
        cx = (x0 + x1) // 2
        d.rectangle((cx - 36, y0 + TS + 3, cx + 36, y0 + TS + 15), fill=(60, 44, 90, 255), outline=(255, 214, 90, 255))
        paint_text(lo, cx, y0 + TS + 5, "CAMPEONES", (255, 226, 120, 255), 1, centre=True)
    for l in doc["layers"]:                                                             # ... its pedestals (the game stands the statues on them)
        for o in l.get("objects", []) if l["type"] == "objectgroup" else []:
            if (o.get("type") or o.get("class")) != "statue":
                continue
            px_, py_ = int(o["x"]), int(o["y"])
            n = int(o.get("name") or 0)
            top = {4: (250, 214, 90), 1: (250, 214, 90), 2: (200, 206, 216), 3: (206, 140, 90)}.get(n, (200, 200, 200))
            hgt = {4: 12, 1: 10, 2: 8, 3: 6}.get(n, 6)
            d.ellipse((px_ - 10, py_ - 3, px_ + 10, py_ + 4), fill=(120, 112, 104, 120))
            d.rectangle((px_ - 8, py_ - hgt, px_ + 7, py_), fill=(170, 164, 158, 255), outline=(96, 90, 86, 255))
            d.rectangle((px_ - 9, py_ - hgt - 3, px_ + 8, py_ - hgt), fill=top + (255,), outline=(96, 90, 86, 255))
            d.line((px_ - 6, py_ - hgt + 3, px_ + 5, py_ - hgt + 3), fill=(140, 134, 128, 255))
    for x0, y0, x1, y1, _n in rect_named(doc, "board", TS):                             # the notice board
        d.rectangle((x0 + 6, y1 - 14, x0 + 9, y1 + 6), fill=(110, 76, 44, 255))
        d.rectangle((x1 - 10, y1 - 14, x1 - 7, y1 + 6), fill=(110, 76, 44, 255))
        hd = ImageDraw.Draw(hi)
        hd.rectangle((x0, y0, x1 - 1, y1 - 10), fill=(126, 88, 50, 255), outline=(70, 46, 24, 255))
        hd.rectangle((x0 + 3, y0 + 3, x1 - 4, y1 - 13), fill=(236, 222, 190, 255))
        hd.rectangle((x0 + 6, y0 + 6, x0 + 20, y0 + 14), fill=(200, 50, 60, 255))
        hd.rectangle((x0 + 24, y0 + 6, x1 - 7, y0 + 14), fill=(50, 90, 200, 255))
        for ly in (y0 + 18, y0 + 21):
            hd.line((x0 + 6, ly, x1 - 8, ly), fill=(120, 110, 100, 255))
    for x0, y0, x1, y1, _n in rect_named(doc, "tree", TS):                              # the trees: trunk under, top over the players
        cx = (x0 + x1) // 2
        d.ellipse((cx - 12, y1 - 8, cx + 12, y1 + 2), fill=(50, 110, 64, 150))
        d.rectangle((cx - 3, y1 - 20, cx + 3, y1 - 2), fill=(112, 78, 46, 255), outline=(70, 46, 24, 255))
        hd = ImageDraw.Draw(hi)
        for ox, oy, r, col in ((0, -34, 15, (40, 112, 58)), (-9, -27, 11, (48, 128, 66)), (9, -27, 11, (48, 128, 66)), (0, -38, 9, (70, 150, 80))):
            hd.ellipse((cx + ox - r, y1 + oy - r, cx + ox + r, y1 + oy + r), fill=col + (255,))
        speckle(hi, (cx - 14, y1 - 48, cx + 14, y1 - 18), [(86, 168, 92, 255), (34, 96, 50, 255)], 26, cx * 31 + y1)
    for x in range(0, w, TS):                                                           # the fence around the town
        for yy in (2, h - TS + 2):
            d.rectangle((x + 6, yy, x + 9, yy + 11), fill=(150, 110, 70, 255), outline=(90, 62, 36, 255))
            d.line((x, yy + 4, x + TS, yy + 4), fill=(170, 128, 84, 255), width=2)
    for y in range(0, h, TS):
        for xx in (2, w - TS + 6):
            d.rectangle((xx, y + 4, xx + 3, y + 15), fill=(150, 110, 70, 255), outline=(90, 62, 36, 255))


def paint_text(im, x, y, text, fill, scale=1, centre=False):
    """small painted letters (Pillow's own bitmap font, no file), scale times bigger, their top left (or top middle) at x, y"""
    from PIL import ImageFont
    font = ImageFont.load_default()
    box = ImageDraw.Draw(im).textbbox((0, 0), text, font=font)
    t = Image.new("RGBA", (box[2] + 2, box[3] + 2), (0, 0, 0, 0))
    ImageDraw.Draw(t).text((0, 0), text, font=font, fill=fill)
    t = t.crop(t.getbbox() or (0, 0, 1, 1))
    if scale != 1:
        t = t.resize((t.width * scale, t.height * scale), Image.NEAREST)
    im.alpha_composite(t, (int(x - (t.width // 2 if centre else 0)), int(y)))
    return t.width, t.height


def blocks(im, box, seed):
    """an unpainted cinder block wall with stains"""
    paving(im, box, (150, 148, 142, 255), (118, 116, 112, 255), step=16, shift=8)
    speckle(im, box, [(136, 134, 128, 255), (160, 158, 150, 255), (126, 120, 110, 255)], (box[2] - box[0]) * (box[3] - box[1]) // 40, seed)


def lamina(im, box, seed):
    """corrugated tin sheets, rusty, with patches"""
    import random
    rnd = random.Random(seed)
    d = ImageDraw.Draw(im)
    x0, y0, x1, y1 = box
    d.rectangle((x0, y0, x1 - 1, y1 - 1), fill=(150, 154, 158, 255))
    for x in range(x0, x1, 3):
        d.line((x, y0, x, y1 - 1), fill=(122, 126, 132, 255))
    for x in range(x0, x1, 28):                                                          # each sheet's edge
        d.line((x, y0, x, y1 - 1), fill=(86, 88, 94, 255))
    for _ in range((x1 - x0) // 14):                                                     # rust
        rx, ry, rw, rh = rnd.randrange(x0, x1 - 6), rnd.randrange(y0, max(y0 + 1, y1 - 5)), rnd.randint(4, 16), rnd.randint(3, 9)
        d.rectangle((rx, ry, min(x1 - 1, rx + rw), min(y1 - 1, ry + rh)), fill=rnd.choice([(150, 84, 44, 255), (128, 66, 36, 255), (170, 104, 56, 255)]))
        for x in range(rx, min(x1 - 1, rx + rw), 3):
            d.line((x, ry, x, min(y1 - 1, ry + rh)), fill=(104, 54, 30, 255))


def crates(d, x, y, n, seed):
    """n beer crates stacked from the ground at (x, y: their foot) upwards"""
    cols = [((222, 178, 44, 255), (150, 110, 20, 255)), ((196, 52, 44, 255), (120, 26, 24, 255)), ((60, 120, 70, 255), (30, 70, 40, 255))]
    for k in range(n):
        c, e = cols[(seed + k) % 3]
        yy = y - 10 * (k + 1)
        d.rectangle((x, yy, x + 15, yy + 9), fill=c, outline=e)
        d.line((x + 5, yy, x + 5, yy + 9), fill=e); d.line((x + 10, yy, x + 10, yy + 9), fill=e)
        d.line((x, yy + 4, x + 15, yy + 4), fill=e)


def drum(d, x, y):
    """an oil drum, its foot at (x, y)"""
    d.rectangle((x, y - 20, x + 13, y), fill=(44, 92, 150, 255), outline=(22, 48, 86, 255))
    d.ellipse((x, y - 24, x + 13, y - 16), fill=(60, 112, 172, 255), outline=(22, 48, 86, 255))
    for yy in (y - 13, y - 6):
        d.line((x, yy, x + 13, yy), fill=(22, 48, 86, 255))
    d.rectangle((x + 3, y - 4, x + 8, y - 1), fill=(150, 84, 44, 255))


def bulbs(im, x0, y0, x1, sag, seed, flags=False):
    """a string of bare bulbs between two points at the same height, sagging; flags: papel picado instead"""
    import random
    rnd = random.Random(seed)
    d = ImageDraw.Draw(im)
    n = max(2, (x1 - x0) // (9 if flags else 14))
    pts = []
    for k in range(n + 1):
        f = k / float(n)
        pts.append((x0 + (x1 - x0) * f, y0 + sag * 4 * f * (1 - f)))
    d.line(pts, fill=(40, 34, 30, 255))
    paper = [(232, 60, 90), (250, 190, 40), (60, 170, 210), (120, 200, 90), (240, 120, 40), (190, 90, 200)]
    for k, (x, y) in enumerate(pts[1:-1]):
        if flags:
            c = paper[(k + seed) % len(paper)] + (235,)
            d.rectangle((x - 3, y + 1, x + 3, y + 6), fill=c)
            d.point((x - 1, y + 3), fill=(0, 0, 0, 0)); d.point((x + 1, y + 4), fill=(0, 0, 0, 0))
        else:
            c = rnd.choice([(255, 232, 150), (255, 240, 190), (255, 120, 90), (130, 230, 140)])
            d.ellipse((x - 4, y - 1, x + 4, y + 7), fill=c + (70,))
            d.rectangle((x - 1, y + 1, x + 1, y + 4), fill=c + (255,))


def rooster(d, x, y, k=1):
    """a painted fighting cock, about 22 x 20 px times k, its top left at (x, y)"""
    P = lambda *q: [(x + a * k, y + b * k) for a, b in zip(q[0::2], q[1::2])]
    d.polygon(P(0, 4, 3, 0, 6, 3, 8, 1, 9, 6, 7, 12, 2, 11), fill=(30, 40, 60, 255))                    # the tail
    d.polygon(P(4, 2, 7, 0, 8, 5), fill=(40, 110, 90, 255))
    d.ellipse((x + 6 * k, y + 7 * k, x + 17 * k, y + 15 * k), fill=(176, 60, 30, 255), outline=(90, 26, 14, 255))      # the body
    d.polygon(P(14, 9, 17, 2, 20, 3, 18, 11), fill=(226, 150, 40, 255), outline=(120, 70, 14, 255))     # the neck
    d.ellipse((x + 16 * k, y + 1 * k, x + 21 * k, y + 6 * k), fill=(226, 150, 40, 255), outline=(120, 70, 14, 255))
    d.polygon(P(17, 1, 18, -2, 19, 0, 20, -2, 21, 1), fill=(210, 30, 36, 255))                           # the comb
    d.polygon(P(21, 3, 24, 4, 21, 5), fill=(240, 200, 60, 255))                                          # the beak
    d.rectangle((x + 19 * k, y + 5 * k, x + 20 * k, y + 7 * k), fill=(210, 30, 36, 255))
    for lx in (9, 13):                                                                                   # the legs, the spurs
        d.line(P(lx, 15, lx, 19), fill=(240, 200, 60, 255), width=max(1, k))
        d.line(P(lx - 1, 19, lx + 2, 19), fill=(240, 200, 60, 255), width=max(1, k))


def people(im, box, seed, step=7, along="y"):
    """the public on a straight bench: a head and a body every few px inside box (the same every time)"""
    import random
    rnd = random.Random(seed)
    d = ImageDraw.Draw(im)
    cloth = [(200, 60, 60), (60, 90, 190), (230, 200, 80), (240, 240, 235), (120, 170, 90), (150, 90, 170), (220, 130, 60), (90, 170, 200)]
    skin = [(240, 200, 160), (210, 160, 120), (160, 110, 80), (250, 220, 190)]
    x0, y0, x1, y1 = box
    for q in range((y0 if along == "y" else x0) + 3, (y1 if along == "y" else x1) - 3, step):
        if rnd.random() < 0.18:
            continue
        x, y = ((x0 + x1) // 2 + rnd.randint(-1, 1), q) if along == "y" else (q, (y0 + y1) // 2 + rnd.randint(-1, 1))
        d.rectangle((x - 2, y, x + 2, y + 4), fill=rnd.choice(cloth) + (255,))
        d.rectangle((x - 1, y - 3, x + 1, y - 1), fill=rnd.choice(skin) + (255,))
        if rnd.random() < 0.3:                                                           # a hat
            d.rectangle((x - 2, y - 4, x + 2, y - 4), fill=(226, 206, 150, 255))


def palenque_front(lo, hi, x0, y0, x1, y1, TS):
    """(2026-12-21, owner: "un palenque, un estanco de mala muerte que vendan bebidas") EL PALENQUE from the street: a
    shed of unpainted block under rusty tin sheets (a tyre and stones keep them down), a hand-painted sign with a
    fighting cock, cantina doors, barred windows, a string of bulbs, beer crates, a drum, a puddle."""
    d = ImageDraw.Draw(lo)
    cx = (x0 + x1) // 2
    roof = y0 + 60
    d.ellipse((x0 + 6, y1 - 10, x1 - 6, y1 + 8), fill=(56, 104, 62, 150))                # its shadow on the grass
    blocks(lo, (x0 + 4, roof, x1 - 4, y1), 21)
    d.rectangle((x0 + 4, roof, x1 - 5, y1 - 1), outline=(70, 68, 66, 255))
    band = Image.new("RGBA", lo.size, (0, 0, 0, 0))                                      # the lower wall once painted: peeling
    ImageDraw.Draw(band).rectangle((x0 + 5, y1 - 46, x1 - 6, y1 - 2), fill=(40, 128, 132, 210))
    speckle(band, (x0 + 5, y1 - 46, x1 - 6, y1 - 2), [(0, 0, 0, 0)], 260, 4, size=(2, 7))
    lo.alpha_composite(band)
    for sx in (x0 + 30, x1 - 80):                                                        # damp stains under the roof
        d.polygon(((sx, roof + 1), (sx + 40, roof + 1), (sx + 30, roof + 22), (sx + 8, roof + 30)), fill=(118, 116, 110, 255))
    lamina(lo, (x0 - 2, y0 + 8, x1 + 2, roof + 6), 9)                                    # the tin roof, leaning
    d.rectangle((x0 - 2, y0 + 8, x1 + 1, roof + 5), outline=(60, 62, 68, 255))
    d.rectangle((x0 - 2, roof + 6, x1 + 1, roof + 9), fill=(54, 40, 30, 255))            # its beam's shadow
    d.ellipse((x0 + 40, y0 + 20, x0 + 66, y0 + 38), fill=(26, 26, 30, 255), outline=(10, 10, 12, 255))       # the tyre
    d.ellipse((x0 + 47, y0 + 25, x0 + 59, y0 + 33), fill=(120, 124, 130, 255), outline=(10, 10, 12, 255))
    for sx, sy in ((x0 + 120, y0 + 30), (x1 - 60, y0 + 22), (x1 - 130, y0 + 40), (x0 + 200, y0 + 18)):       # stones
        d.ellipse((sx, sy, sx + 9, sy + 6), fill=(110, 108, 104, 255), outline=(60, 58, 56, 255))
    d.rectangle((x1 - 40, y0 + 12, x1 - 20, y0 + 30), fill=(170, 60, 40, 255), outline=(90, 26, 14, 255))    # a patch of another colour
    # the sign: a board hung over the door
    sw = 150
    d.rectangle((cx - sw // 2, roof - 18, cx + sw // 2, roof + 16), fill=(238, 196, 60, 255), outline=(96, 60, 20, 255))
    d.rectangle((cx - sw // 2 + 2, roof - 16, cx + sw // 2 - 2, roof + 14), outline=(180, 40, 36, 255))
    paint_text(lo, cx + 12, roof - 13, "EL PALENQUE", (170, 26, 30, 255), scale=2, centre=True)
    rooster(d, cx - sw // 2 + 6, roof - 10, 1)
    paint_text(lo, cx + 12, roof + 21, "CERVEZA BIEN FRIA", (236, 236, 226, 255), centre=True)
    # the door: a dark opening, two half doors
    d.rectangle((cx - 17, y1 - 40, cx + 17, y1 - 1), fill=(22, 16, 14, 255), outline=(60, 40, 26, 255))
    for sx in (cx - 16, cx + 1):
        d.rectangle((sx, y1 - 30, sx + 15, y1 - 8), fill=(134, 86, 46, 255), outline=(70, 42, 20, 255))
        for yy in range(y1 - 27, y1 - 9, 3):
            d.line((sx + 2, yy, sx + 13, yy), fill=(96, 58, 28, 255))
    d.ellipse((cx - 10, y1 - 39, cx + 10, y1 - 31), fill=(255, 220, 120, 60))            # the light inside
    # windows with bars; one boarded up
    for i, wx in enumerate((x0 + 28, x0 + 78, x1 - 106, x1 - 56)):
        d.rectangle((wx, roof + 34, wx + 28, roof + 58), fill=(34, 30, 34, 255) if i != 1 else (88, 60, 36, 255), outline=(70, 68, 66, 255))
        if i == 1:
            d.line((wx, roof + 36, wx + 28, roof + 56), fill=(134, 92, 52, 255), width=3); d.line((wx, roof + 56, wx + 28, roof + 36), fill=(134, 92, 52, 255), width=3)
        else:
            if i == 2:
                d.rectangle((wx + 2, roof + 36, wx + 26, roof + 56), fill=(120, 90, 40, 255))          # a light on inside
            for bx in range(wx + 4, wx + 28, 5):
                d.line((bx, roof + 34, bx, roof + 58), fill=(20, 20, 22, 255))
    paint_text(lo, x0 + 20, y1 - 40, "NO FIAMOS", (236, 236, 226, 255))
    paint_text(lo, x1 - 96, y1 - 40, "HOY PELEA", (238, 196, 60, 255))
    # at its foot: crates, a drum, a bench, a puddle, bottles
    crates(d, x0 + 12, y1 + 2, 3, 0); crates(d, x0 + 29, y1 + 2, 2, 1); crates(d, x1 - 30, y1 + 2, 2, 2)
    drum(d, x1 - 50, y1 + 2)
    d.rectangle((cx + 40, y1 - 8, cx + 78, y1 - 5), fill=(120, 80, 44, 255), outline=(70, 42, 20, 255))      # a plank bench
    for bx in (cx + 43, cx + 73):
        d.rectangle((bx, y1 - 5, bx + 2, y1 + 1), fill=(70, 42, 20, 255))
    d.ellipse((cx - 70, y1 + 3, cx - 36, y1 + 12), fill=(70, 110, 130, 170), outline=(50, 84, 100, 200))     # the puddle
    for bx, col in ((cx - 30, (90, 60, 30, 255)), (cx + 84, (40, 110, 60, 255)), (cx + 90, (90, 60, 30, 255))):
        d.rectangle((bx, y1 - 4, bx + 2, y1 + 1), fill=col); d.point((bx + 1, y1 - 5), fill=col)
    bulbs(hi, x0 + 2, roof + 8, x1 - 2, 9, 31)                                           # bare bulbs under the roof's edge


def house_ground(lo, hi, doc, W, H, TS, kind):
    """(2026-12-22, owner: team houses, a room for every member) the empty shell of a team house's common room (kind
    "house": eight doors with a number on the back wall, a doormat at the way out) or of a member's room ("broom"): a
    plank floor, a papered wall with its skirting, the way out at the bottom. The furniture is the players' (the game
    draws it from hall_furn.rgba)."""
    w, h = W * TS, H * TS
    d = ImageDraw.Draw(lo)
    big = kind == "house"
    a_, b_, edge = ((176, 128, 82, 255), (164, 118, 74, 255), (112, 78, 48, 255)) if big else ((198, 164, 120, 255), (188, 154, 112, 255), (132, 100, 68, 255))
    d.rectangle((0, 0, w, h), fill=(30, 24, 30, 255))
    for y in range(3 * TS, h - TS, 8):                                                    # the planks
        d.rectangle((TS, y, w - TS - 1, y + 7), fill=a_ if (y // 8) % 2 else b_)
        d.line((TS, y + 7, w - TS - 1, y + 7), fill=edge)
        for x in range(TS + (y * 7) % 52, w - TS, 58):
            d.line((x, y, x, y + 6), fill=edge)
    wall, wall2, skirt = ((224, 208, 176, 255), (212, 194, 160, 255), (96, 62, 40, 255)) if big else ((190, 206, 224, 255), (176, 194, 214, 255), (84, 70, 96, 255))
    d.rectangle((TS, 0, w - TS - 1, 3 * TS - 1), fill=wall)
    for x in range(TS, w - TS, 12):                                                       # the wallpaper's stripes
        d.rectangle((x, 4, x + 5, 3 * TS - 6), fill=wall2)
    d.rectangle((TS, 3 * TS - 5, w - TS - 1, 3 * TS - 1), fill=skirt)
    d.rectangle((TS, 0, w - TS - 1, 3), fill=skirt)
    for x0, y0, x1, y1, name in rect_named(doc, "rdoor", TS):                               # the members' doors
        d.rectangle((x0 + 3, y0 + 8, x1 - 4, y1 - 1), fill=(126, 84, 48, 255), outline=(60, 38, 22, 255))
        d.rectangle((x0 + 7, y0 + 13, x1 - 8, y0 + 24), fill=(146, 100, 60, 255), outline=(60, 38, 22, 255))
        d.rectangle((x0 + 7, y0 + 28, x1 - 8, y1 - 5), fill=(146, 100, 60, 255), outline=(60, 38, 22, 255))
        d.ellipse((x1 - 10, y0 + 26, x1 - 7, y0 + 29), fill=(240, 210, 90, 255))
        d.rectangle(((x0 + x1) // 2 - 5, y0 + 1, (x0 + x1) // 2 + 5, y0 + 9), fill=(250, 240, 220, 255), outline=(60, 38, 22, 255))
        paint_text(lo, (x0 + x1) // 2, y0, name, (60, 38, 22, 255), centre=True)
    cx = w // 2                                                                           # the way out: a doormat, the frame
    d.rectangle((cx - TS, h - 2 * TS, cx + TS - 1, h - TS - 1), fill=(120, 50, 44, 255), outline=(70, 26, 24, 255))
    d.rectangle((cx - TS + 3, h - 2 * TS + 3, cx + TS - 4, h - TS - 4), outline=(214, 170, 90, 255))
    d.rectangle((cx - TS, h - TS, cx + TS - 1, h - 1), fill=(60, 38, 22, 255))
    hd = ImageDraw.Draw(hi)
    hd.rectangle((0, h - TS, cx - TS - 1, h - 1), fill=(30, 24, 30, 255))
    hd.rectangle((cx + TS, h - TS, w, h - 1), fill=(30, 24, 30, 255))


def furniture(art_root, out):
    """(2026-12-22) the team houses' furniture: tools/net/furn_catalog.py's pieces packed in hall_furn.rgba (RLE1), and
    hall_furn.map: "furnmap 1", then "furn <id> <x> <y> <w> <h> <kind> <rows> <SotoCoins> <Spanish name>|<English name>"."""
    sys.path.insert(0, os.path.normpath(os.path.join(HERE, "../net")))
    import furn_catalog
    root = os.path.join(art_root, "mi/1_Interiors/16x16/Theme_Sorter_Singles")
    ims = []
    for pid, theme, n, es, en, price, kind, rows in furn_catalog.PIECES:
        folder = os.path.join(root, theme)
        fn = next((f for f in os.listdir(folder) if re.search(r"_%d\.png$" % n, f)), None)
        if fn is None:
            print("furniture: piece %d (%s %d) is not in the pack" % (pid, theme, n))
            return 1
        ims.append((pid, Image.open(os.path.join(folder, fn)).convert("RGBA"), es, en, price, kind, rows))
    AW, x, y, rowh, lines = 512, 0, 0, 0, ["furnmap 1"]
    spots = []
    for pid, im, es, en, price, kind, rows in ims:
        if x + im.size[0] > AW:
            x, y, rowh = 0, y + rowh + 1, 0
        spots.append((x, y))
        lines.append("furn %d %d %d %d %d %d %d %d %s|%s" % (pid, x, y, im.size[0], im.size[1], kind, rows, price, es, en))
        x, rowh = x + im.size[0] + 1, max(rowh, im.size[1])
    atlas = Image.new("RGBA", (AW, y + rowh), (0, 0, 0, 0))
    for (pid, im, *_), at in zip(ims, spots):
        atlas.paste(im, at)
    rle_file(os.path.join(out, "hall_furn.rgba"), atlas)
    with open(os.path.join(out, "hall_furn.map"), "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    atlas.save(os.path.join(out, "preview_furn.png"))
    print("furniture: %d piece(s), atlas %dx%d, %d bytes" % (len(ims), AW, y + rowh, os.path.getsize(os.path.join(out, "hall_furn.rgba"))))
    return 0


def coli_ground(lo, hi, doc, W, H, TS):
    """(2026-12-21, owner: "un palenque, un estanco de mala muerte que vendan bebidas y ahi se apueste") EL PALENQUE's
    inside, drawn here: a dirt floor, block walls, the round pit behind its red and white planks, wooden bleachers full
    of public on both sides, the bar and its shelves of bottles along the back wall, the betting table under a chalkboard,
    plastic tables with buckets of beer, crates, strings of bulbs and of papel picado overhead."""
    w, h = W * TS, H * TS
    d = ImageDraw.Draw(lo)
    hd = ImageDraw.Draw(hi)
    ring = rect_named(doc, "ring", TS)[0]
    cx, cy = (ring[0] + ring[2]) / 2.0, (ring[1] + ring[3]) / 2.0
    wood, wood2, wdark = (134, 92, 52, 255), (116, 78, 44, 255), (70, 44, 24, 255)
    # the floor: packed dirt, worn boards in front of the bar, stains, bottle caps
    d.rectangle((0, 0, w, h), fill=(146, 112, 80, 255))
    speckle(lo, (0, 0, w, h), [(132, 100, 70, 255), (158, 124, 90, 255), (124, 94, 66, 255)], 5200, 3, size=(1, 4))
    for by in range(6 * TS, 8 * TS, 8):                                                  # the boards
        d.rectangle((2 * TS, by, 19 * TS, by + 7), fill=wood if (by // 8) % 2 else wood2, outline=wdark)
        for bx in range(2 * TS + (by * 5) % 40, 19 * TS, 46):
            d.line((bx, by, bx, by + 7), fill=wdark)
    stain = Image.new("RGBA", lo.size, (0, 0, 0, 0))
    sd = ImageDraw.Draw(stain)
    for sx, sy, rw, rh in ((90, 330, 30, 12), (520, 120, 26, 10), (430, 400, 36, 12), (250, 110, 22, 9), (580, 380, 20, 8), (150, 150, 18, 8)):
        sd.ellipse((sx, sy, sx + rw, sy + rh), fill=(70, 50, 36, 90))
    sd.ellipse((330, 420, 372, 434), fill=(60, 100, 120, 120))                           # a puddle of who knows what
    lo.alpha_composite(stain)
    speckle(lo, (TS, 6 * TS, w - TS, h - TS), [(210, 210, 214, 255), (236, 200, 80, 255), (190, 50, 50, 255)], 130, 17, size=(0, 0))      # caps
    # the walls
    blocks(lo, (0, 0, w, 3 * TS), 5)
    d.rectangle((0, 3 * TS - 3, w, 3 * TS - 1), fill=(84, 82, 80, 255))
    band = Image.new("RGBA", lo.size, (0, 0, 0, 0))
    ImageDraw.Draw(band).rectangle((0, 26, w, 3 * TS - 4), fill=(150, 44, 40, 215))        # painted once: peeling red
    speckle(band, (0, 26, w, 3 * TS - 4), [(0, 0, 0, 0)], 420, 8, size=(2, 8))
    lo.alpha_composite(band)
    for x0_ in (0, w - TS):                                                              # the side walls, the front wall
        blocks(lo, (x0_, 3 * TS, x0_ + TS, h), 6 + x0_)
    blocks(lo, (0, h - TS, w, h), 7)
    door = None
    for l in doc["layers"]:
        if l["type"] == "objectgroup":
            for o in l["objects"]:
                if (o.get("type") or o.get("class")) == "door":
                    door = int(o["x"])
    if door is not None:                                                                 # the way out: light from the street
        d.rectangle((door - 2, h - 2 * TS, door + 2 * TS + 1, h), fill=(170, 136, 100, 255), outline=wdark)
        d.rectangle((door + 2, h - TS - 4, door + 2 * TS - 3, h), fill=(214, 196, 150, 255))
        paint_text(lo, door + TS, h - 2 * TS - 12, "SALIDA", (236, 236, 226, 255), centre=True)
    # the bar: shelves of bottles on the wall, the fridge, the barman, the counter
    for x0, y0, x1, y1, _n in rect_named(doc, "bar", TS):
        for sy in (8, 24):
            d.rectangle((x0 + 4, sy + 12, x1 - 40, sy + 14), fill=wdark)
            import random
            rnd = random.Random(sy)
            for bx in range(x0 + 7, x1 - 44, 5):
                col = rnd.choice([(60, 130, 70), (150, 90, 40), (220, 200, 120), (200, 60, 50), (240, 240, 235), (70, 110, 180), (30, 30, 34)])
                bh = rnd.randint(6, 10)
                d.rectangle((bx, sy + 12 - bh, bx + 2, sy + 11), fill=col + (255,))
                d.point((bx + 1, sy + 11 - bh), fill=col + (255,))
                d.point((bx + 1, sy + 9), fill=(250, 250, 240, 255))
        d.rectangle((x1 - 36, 4, x1 - 8, 3 * TS - 2), fill=(228, 232, 236, 255), outline=(90, 96, 104, 255))      # the beer fridge
        d.rectangle((x1 - 34, 8, x1 - 10, 14), fill=(200, 40, 40, 255))
        d.rectangle((x1 - 33, 17, x1 - 11, 3 * TS - 5), fill=(150, 200, 220, 255), outline=(90, 96, 104, 255))
        for fy in (22, 30, 38):
            for fx in range(x1 - 31, x1 - 13, 4):
                d.rectangle((fx, fy, fx + 1, fy + 5), fill=(150, 90, 40, 255) if (fx + fy) % 3 else (60, 130, 70, 255))
        paint_text(lo, (x0 + x1) // 2 - 20, 0, "BAR", (238, 196, 60, 255), centre=True)
        d.rectangle((x0, y0, x1 - 1, y0 + TS - 1), fill=(98, 76, 58, 255))                # the barman's lane
        bx = (x0 + x1) // 2 + 30                                                         # the barman: an apron, a moustache
        d.rectangle((bx - 4, y0 - 2, bx + 4, y0 + 12), fill=(236, 236, 226, 255), outline=(90, 90, 90, 255))
        d.rectangle((bx - 3, y0 - 10, bx + 3, y0 - 3), fill=(210, 160, 120, 255), outline=(110, 70, 50, 255))
        d.rectangle((bx - 4, y0 - 12, bx + 4, y0 - 10), fill=(40, 30, 26, 255))
        d.line((bx - 2, y0 - 5, bx + 2, y0 - 5), fill=(40, 30, 26, 255))
        d.rectangle((x0, y0 + TS, x1 - 1, y1 - 9), fill=(150, 100, 54, 255), outline=wdark)               # the counter's top
        d.line((x0 + 2, y0 + TS + 2, x1 - 3, y0 + TS + 2), fill=(176, 124, 70, 255))
        d.rectangle((x0, y1 - 8, x1 - 1, y1 - 1), fill=(104, 66, 36, 255), outline=wdark)                 # its front
        for px_ in range(x0 + 12, x1 - 4, 24):
            d.line((px_, y1 - 8, px_, y1 - 1), fill=wdark)
        for k, gx in enumerate(range(x0 + 10, x1 - 10, 19)):                             # on it: bottles, glasses, a bucket
            gy = y0 + TS + 6 + (k * 7) % 9
            if k % 5 == 2:
                d.rectangle((gx, gy, gx + 9, gy + 7), fill=(170, 176, 184, 255), outline=(90, 96, 104, 255))
                for q in range(3):
                    d.rectangle((gx + 1 + q * 3, gy - 3, gx + 2 + q * 3, gy + 1), fill=(150, 90, 40, 255))
            elif k % 2:
                d.rectangle((gx, gy, gx + 3, gy + 5), fill=(240, 200, 90, 255), outline=(250, 250, 240, 255))
            else:
                d.rectangle((gx, gy - 3, gx + 2, gy + 5), fill=(60, 130, 70, 255)); d.point((gx + 1, gy - 4), fill=(60, 130, 70, 255))
        for sx in range(x0 + 14, x1 - 8, 26):                                            # the stools
            d.ellipse((sx, y1 + 3, sx + 9, y1 + 10), fill=(170, 40, 40, 255), outline=(80, 16, 16, 255))
            d.point((sx + 4, y1 + 6), fill=(230, 120, 110, 255))
    # the betting table and its chalkboard
    for x0, y0, x1, y1, _n in rect_named(doc, "table", TS):
        d.rectangle((x0 - 4, 4, x1 + 4, 3 * TS - 6), fill=(30, 46, 40, 255), outline=wood)
        d.rectangle((x0 - 5, 3, x1 + 5, 3 * TS - 5), outline=wdark)
        paint_text(lo, (x0 + x1) // 2, 6, "APUESTAS", (236, 236, 226, 255), centre=True)
        for k, ly in enumerate((20, 27, 34)):
            d.line((x0 + 2, ly, x0 + 30 + k * 6, ly), fill=(214, 214, 204, 255))
            d.line((x1 - 22, ly, x1 - 6 - k * 4, ly), fill=(238, 196, 60, 255))
        d.rectangle((x0 + 2, y0 + 8, x1 - 3, y1 + 2), fill=(70, 44, 24, 255))            # its shadow
        d.rectangle((x0, y0 + 2, x1 - 1, y1 - 5), fill=wood, outline=wdark)
        d.rectangle((x0 + 4, y0 + 5, x1 - 5, y1 - 8), fill=(40, 110, 70, 255), outline=(24, 70, 44, 255))      # green cloth
        d.rectangle((x0 + 10, y0 + 8, x0 + 24, y0 + 16), fill=(246, 240, 220, 255), outline=(150, 126, 92, 255))  # the notebook
        for k in range(5):                                                               # coins in piles
            d.ellipse((x1 - 40 + k * 6, y0 + 9 + (k % 2) * 4, x1 - 35 + k * 6, y0 + 13 + (k % 2) * 4), fill=(250, 206, 70, 255), outline=(150, 110, 20, 255))
        d.rectangle((x0 + 30, y0 + 9, x0 + 44, y0 + 15), fill=(120, 170, 110, 255), outline=(60, 100, 60, 255))  # bills
        for lx in (x0 + 2, x1 - 6):
            d.rectangle((lx, y1 - 5, lx + 3, y1 + 2), fill=wdark)
    rooster(d, 20 * TS, 6, 2)                                                            # painted on the back wall
    paint_text(lo, 24 * TS, 28, "NO FIAMOS", (236, 236, 226, 255))
    paint_text(lo, 24 * TS, 4, "PROHIBIDO", (238, 196, 60, 255)); paint_text(lo, 24 * TS, 15, "LLORAR", (238, 196, 60, 255))
    # the bleachers: wooden steps, the public on them
    for i, (x0, y0, x1, y1, _n) in enumerate(rect_named(doc, "stands", TS)):
        left = x0 < w // 2
        d.rectangle((x0 + (3 if not left else 0), y0 + 5, x1 + (0 if not left else 3), y1 + 5), fill=(84, 60, 40, 255))      # its shadow
        n = (x1 - x0) // TS
        for c in range(n):
            sx = x0 + c * TS
            lvl = (n - 1 - c) if left else c                                             # the step farthest from the pit is the highest
            shade = tuple(min(255, v + lvl * 9) for v in wood2[:3]) + (255,)
            d.rectangle((sx, y0, sx + TS - 1, y1 - 1), fill=shade, outline=wdark)
            for yy in range(y0 + 12, y1, 24):
                d.line((sx, yy, sx + TS - 1, yy), fill=wdark)
            people(lo, (sx, y0, sx + TS, y1), 40 + i * 9 + c, step=8)
        d.rectangle((x0, y0 - 4, x1 - 1, y0), fill=wdark); d.rectangle((x0, y1 - 1, x1 - 1, y1 + 3), fill=wdark)
    # the pit: its plank fence, the dirt, the chalk circle
    import math
    fx0, fy0, fx1, fy1 = ring[0] - 8, ring[1] - 6, ring[2] + 8, ring[3] + 9
    d.ellipse((fx0 - 2, fy0 + 3, fx1 + 2, fy1 + 6), fill=(96, 70, 48, 255))              # its shadow
    d.ellipse((fx0, fy0, fx1, fy1), fill=(120, 84, 52, 255), outline=wdark)
    for a in range(0, 360, 6):
        d.arc((fx0, fy0, fx1, fy1), a, a + 6, fill=(196, 44, 40, 255) if (a // 6) % 2 else (236, 232, 220, 255), width=7)
    d.ellipse((fx0, fy0, fx1, fy1), outline=wdark)
    d.ellipse((ring[0] - 1, ring[1] - 1, ring[2] + 1, ring[3] + 1), fill=(184, 146, 100, 255), outline=wdark)
    sand = Image.new("RGBA", lo.size, (0, 0, 0, 0))
    speckle(sand, ring[:4], [(166, 130, 88, 255), (204, 168, 120, 255), (150, 114, 76, 255)], 900, 11)
    for k in range(26):                                                                  # feathers
        a = k * 2.4; r = 0.2 + (k * 37 % 70) / 100.0
        fx, fy = cx + math.cos(a) * r * (ring[2] - ring[0]) * 0.45, cy + math.sin(a) * r * (ring[3] - ring[1]) * 0.45
        ImageDraw.Draw(sand).line((fx, fy, fx + 3, fy + 1), fill=(236, 232, 220, 255) if k % 3 else (176, 60, 30, 255))
    mask = Image.new("L", lo.size, 0)
    ImageDraw.Draw(mask).ellipse((ring[0] + 3, ring[1] + 3, ring[2] - 3, ring[3] - 3), fill=255)
    lo.paste(sand, (0, 0), ImageChops.multiply(mask, sand.split()[3]))
    d.ellipse((cx - 46, cy - 24, cx + 46, cy + 30), outline=(236, 232, 220, 255))        # the chalk circle
    for side, col in ((-1, (200, 50, 60, 255)), (1, (50, 90, 200, 255))):                  # the two fighters' marks
        d.rectangle((cx + side * 22 - 5, cy + 9, cx + side * 22 + 5, cy + 11), fill=col)
    for a in range(18, 162, 6):                                                          # the fence's near side, over the players
        hd.arc((fx0, fy0 - 6, fx1, fy1 - 6), a, a + 6, fill=(196, 44, 40, 255) if (a // 6) % 2 else (236, 232, 220, 255), width=7)
    hd.arc((fx0, fy0 - 6, fx1, fy1 - 6), 18, 162, fill=wdark)
    # plastic tables: a bucket of beers, chairs around
    for i, (x0, y0, x1, y1, _n) in enumerate(rect_named(doc, "ptable", TS)):
        for qx, qy in ((x0 - 9, y0 + 10), (x1 + 1, y0 + 10), (x0 + 11, y0 - 7), (x0 + 11, y1 + 1)):      # the chairs
            if (i + qx) % 4 == 0:
                continue
            c = (196, 44, 40, 255) if i % 2 else (236, 236, 230, 255)
            d.rectangle((qx, qy, qx + 8, qy + 8), fill=c, outline=(90, 90, 96, 255))
        d.ellipse((x0 + 2, y0 + 8, x1 - 2, y1 + 4), fill=(96, 72, 50, 255))
        d.ellipse((x0, y0, x1 - 1, y1 - 3), fill=(240, 240, 234, 255), outline=(130, 130, 136, 255))
        d.ellipse((x0 + 11, y0 + 9, x0 + 21, y0 + 18), fill=(170, 176, 184, 255), outline=(90, 96, 104, 255))  # the bucket
        for q in range(3):
            d.rectangle((x0 + 12 + q * 3, y0 + 6, x0 + 13 + q * 3, y0 + 12), fill=(150, 90, 40, 255) if q != 1 else (60, 130, 70, 255))
        d.rectangle((x0 + 5, y0 + 12, x0 + 6, y0 + 17), fill=(150, 90, 40, 255))        # one fallen, one standing
        d.rectangle((x0 + 22, y0 + 20, x0 + 27, y0 + 21), fill=(60, 130, 70, 255))
    for i, (x0, y0, x1, y1, _n) in enumerate(rect_named(doc, "crates", TS)):
        if i == 2:
            drum(d, x0 + 4, y1 - 2); drum(d, x0 + 22, y1 - 6); crates(d, x0 + 30, y1 - 2, 2, 1)
        else:
            crates(d, x0 + 2, y1 - 2, 3, i); crates(d, x0 + 19, y1 - 2, 2, i + 1); crates(d, x0 + 34, y1 - 2, 1, i + 2)
    # overhead: light pools on the floor, strings of bulbs and of papel picado
    glow = Image.new("RGBA", lo.size, (0, 0, 0, 0))
    gd = ImageDraw.Draw(glow)
    for gx, gy in ((int(cx), int(cy)), (160, 110), (500, 110), (140, 400), (500, 400)):
        for r, al in ((120, 10), (84, 12), (50, 14)):
            gd.ellipse((gx - r, gy - r * 0.6, gx + r, gy + r * 0.6), fill=(255, 220, 130, al))
    lo.alpha_composite(glow)
    bulbs(hi, TS, 6 * TS + 4, w - TS, 10, 3)
    bulbs(hi, TS, 21 * TS, w - TS, 12, 4)
    bulbs(hi, TS, 7 * TS + 8, w - TS, 16, 5, flags=True)
    bulbs(hi, TS, 23 * TS + 4, w - TS, 14, 6, flags=True)


ROOMS = (("hall_map.tmj", "hall_map", ("shop", "ranking", "tourney", "signup", "replays", "youtube", "mirror", "jukebox", "town"), 15),     # the Ranked Room
         ("hall_tmap.tmj", "hall_tmap", ("bracket", "exit", "stage"), 15),                              # the Tournament Room
         ("hall_town.tmj", "hall_town", ("house", "coliseo", "board", "fountain", "wanted", "soon1", "soon2"), 0),                              # (2026-12-15) Smash Town
         ("hall_colis.tmj", "hall_colis", ("colidesk", "ring", "town", "bar"), 0),                      # (2026-12-15) the Coliseo; (2026-12-21) now EL PALENQUE, its bar
         ("hall_house.tmj", "hall_house", ("town",) + tuple("cuarto%d" % k for k in range(1, 9)), 0),   # (2026-12-22) a team house's common room
         ("hall_broom.tmj", "hall_broom", ("casa",), 0))                                                # (2026-12-22) a member's room


# ---- (2026-12-16, owner: "decora el lugar ... dale con las tres") Christmas: each room's lo / hi baked a second time as
# <prefix>_xlo / <prefix>_xhi (packed, RLE1) with the pack's Christmas pieces (15_Christmas_Singles); the game draws them
# instead between Dec 1 and Jan 6 (runtime/hall_map.inc hm_xmas). The same solid tiles: every piece stands on a solid
# tile (a plant's, a wall), or is flat on the wall. The plants become lit trees with gifts at their feet.
XMAS_THEME = "15_Christmas_Singles"
XMAS_TREES = (2, 4, 7, 12, 14, 19)                  # (32 x 48, like the plants they stand in for)
XMAS_GIFTS = (24, 25, 26, 27, 29)                   # (16 x 16)
XMAS = {                                            # prefix -> [(piece, x, y, hi rows: the top drawn over the players)]
    "hall_map": [(60, 94, 12, 0), (61, 174, 12, 0), (60, 254, 12, 0), (61, 334, 12, 0),          # wreaths on the wall between the TVs
                 (69, 334, 448, 32), (75, 418, 448, 32),                                     # nutcrackers beside the door
                 (56, 584, 12, 0), (54, 600, 12, 0), (56, 616, 12, 0)],                         # stockings by the shop
    "hall_tmap": [(60, 120, 50, 0), (61, 160, 50, 0), (60, 460, 50, 0), (61, 500, 50, 0)],   # wreaths on the pink wall
    "hall_town": [(59, 168, 84, 0),                                                          # a wreath over the Smash House's door
                  (63, 120, 290, 0), (63, 568, 290, 0),                                      # ... and over the shops
                  (69, 482, 128, 32), (73, 530, 128, 32)],                                   # nutcrackers at the Coliseo's door
}


def xmas_piece(art_root, n):
    folder = os.path.join(art_root, "mi/1_Interiors/16x16/Theme_Sorter_Singles", XMAS_THEME)
    first = sorted(f for f in os.listdir(folder) if f.endswith("_1.png"))[0]
    return Image.open(os.path.join(folder, first[:-5] + str(n) + ".png")).convert("RGBA")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--art", default=None, help="the folder holding mi/ (the pack); default: as the .tmj says")
    ap.add_argument("--out", default=os.path.join(HERE, "out"))
    ap.add_argument("--preview", default=None, help="a picture of each room: <name>.png and <name>_tourney.png")
    a = ap.parse_args()
    art_root = a.art or os.path.normpath(os.path.join(HERE, "../../../hall_art_src"))
    os.makedirs(a.out, exist_ok=True)
    chars = Image.new("RGBA", (24 * 16, CHARS * 64), (0, 0, 0, 0))
    for i in range(CHARS):
        c = Image.open(os.path.join(art_root, CHAR_DIR % (i + 1))).convert("RGBA")
        chars.paste(c.crop((0, 32, 384, 96)), (0, i * 64))
    rgba_file(os.path.join(a.out, "hall_chars.rgba"), chars)
    part_lines = parts(art_root, a.out)
    if furniture(art_root, a.out):                   # (2026-12-22) the team houses' furniture
        return 1
    for k, (tmj, prefix, need, stations) in enumerate(ROOMS):
        pv = None
        if a.preview:
            pv = a.preview if not k else a.preview[:-4] + ("_tourney.png", "_town.png", "_coliseo.png", "_house.png", "_broom.png")[k - 1]
        if bake_room(a, os.path.join(HERE, tmj), prefix, need, chars, part_lines if not k else [], pv, stations):
            return 1
        if prefix in XMAS and bake_room(a, os.path.join(HERE, tmj), prefix, need, chars, [], pv and pv[:-4] + "_xmas.png", stations, xmas=True):
            return 1
    return 0


# ---- (owner 2026-12-14: "the character generator ... so you can customize your character") LimeZu's Character Generator
# pieces (hall_art_src/cg/.../Character Pieces/<kind>/16x16, each a full sheet like the premade characters'): each piece as
# a strip of 28 frames of 16 x 32 (the idle pose looking right, up, left, down; then the walk, 6 per direction), PART_ROW
# strips a row in hall_parts.rgba; hall_map.map lists them ("part <kind> <style> <colour> <index>"); the game draws a
# character as body, eyes, outfit, hair, accessory, one over the other
CG = "cg/Character Generator 2.0 Linux Build/Character Pieces"
PART_KINDS = (("body", "Bodies", r"Body_(\d+)()"), ("eyes", "Eyes", r"Eyes_(\d+)()"), ("outfit", "Outfits", r"Outfit_(\d+)_(\d+)"),
              ("hair", "Hairstyles", r"Hairstyle_(\d+)_(\d+)"), ("acc", "Accessories", r"Accessory_(\d+)_[A-Za-z_]+?_(\d+)"))
PART_W, PART_H, PART_ROW = 28 * 16, 32, 9


def rle_file(path, im):
    """hall_art.c's packed picture: "RLE1", u32 width, u32 height, then runs: u16 n (bit 15: n & 0x7FFF copies of the next
    4 bytes; else n pixels follow): the pieces are mostly see-through, the plain file would be ~25 MB"""
    im = im.convert("RGBA")
    data = im.tobytes()
    n = im.size[0] * im.size[1]
    out = [b"RLE1" + struct.pack("<II", im.size[0], im.size[1])]
    i = 0
    lit = []
    def flush():
        while lit:
            k = min(len(lit), 0x7FFF)
            out.append(struct.pack("<H", k) + b"".join(lit[:k]))
            del lit[:k]
    while i < n:
        px = data[i * 4:i * 4 + 4]
        j = i + 1
        while j < n and j - i < 0x7FFF and data[j * 4:j * 4 + 4] == px:
            j += 1
        if j - i >= 3:
            flush()
            out.append(struct.pack("<H", 0x8000 | (j - i)) + px)
            i = j
        else:
            lit.append(px)
            i += 1
    flush()
    with open(path, "wb") as f:
        f.write(b"".join(out))


# ---- (2026-12-16, owner: "animaciones a los characters como bailes ... dale con las tres") the emotes: each piece's (and
# each premade character's) frames of three of the pack's animations, all looking down, in a strip like hall_parts' (28
# frames of 16 x 32): the punch (6), the gift (10), the phone (12). hall_pemo.rgba (the pieces, hall_parts' layout) and
# hall_cemo.rgba (the premade characters, a row each); the game draws them while a walker shows an emote (its avatar byte's
# top 3 bits). The dance is made in the game from the walk; hall_bubbles.rgba: the bubbles over the head (16 x 32, 2 frames
# each: heart, notes, !, Z, a gift; the pack's UI_thinking_emotes)
EMO_FRAMES = ((14, 18, 6), (10, 30, 10), (6, 0, 12))     # (sheet row, first column, frames): punch, gift, phone


def emo_strip(sh):
    strip = Image.new("RGBA", (PART_W, PART_H), (0, 0, 0, 0))
    at = 0
    for row, c0, n in EMO_FRAMES:
        strip.paste(sh.crop((c0 * 16, row * 32, (c0 + n) * 16, row * 32 + 32)), (at * 16, 0))
        at += n
    return strip


# (2026-12-18, owner: the tournament's panels over the map use LimeZu's "Modern User Interface" pack, art_root/ui: not
# redistributed, credits required) hall_ui.rgba: the pieces the game draws its panels with, 32 x 32 cells in a row:
# 0 the window's frame (28 x 29 at the cell's top left: drawn in 9 parts, corners of 9 px; its middle is not used)
UI_SHEET = "ui/16x16/Modern_UI_Style_1.png"
UI_PIECES = [(58, 129, 86, 158)]


def ui_pieces(art_root, out):
    path = os.path.join(art_root, UI_SHEET)
    if not os.path.exists(path):
        print("ui: %s is not there: hall_ui.rgba not baked (the game draws plain frames)" % path)
        return
    sh = Image.open(path).convert("RGBA")
    atlas = Image.new("RGBA", (32 * len(UI_PIECES), 32), (0, 0, 0, 0))
    for i, box in enumerate(UI_PIECES):
        atlas.paste(sh.crop(box), (i * 32, 0))
    rle_file(os.path.join(out, "hall_ui.rgba"), atlas)
    print("ui: %d piece(s), %d bytes" % (len(UI_PIECES), os.path.getsize(os.path.join(out, "hall_ui.rgba"))))


def bubbles(art_root, out):
    ui = Image.open(os.path.join(art_root, "mi/4_User_Interface_Elements/UI_thinking_emotes_animation_16x16.png")).convert("RGBA")
    tail = ui.crop((5 * 16, 48, 6 * 16, 64))             # (the heart's sample: its dots under the bubble)
    gift = xmas_piece(art_root, 24)
    frames = []
    for f in range(2):
        frames.append(ui.crop(((4 + f) * 16, 32, (5 + f) * 16, 64)))      # heart (with its own dots)
        for cx, cy in ((6, 7), (0, 4), (6, 5)):                           # notes, !, Z
            im = Image.new("RGBA", (16, 32), (0, 0, 0, 0))
            im.paste(ui.crop(((cx + f) * 16, cy * 16, (cx + f + 1) * 16, (cy + 1) * 16)), (0, 0))
            im.alpha_composite(tail, (0, 16))
            frames.append(im)
        im = Image.new("RGBA", (16, 32), (0, 0, 0, 0))                    # a gift in an empty bubble
        im.paste(ui.crop(((6 + f) * 16, 64, (7 + f) * 16, 80)), (0, 0))
        bb = gift.getbbox()
        g = gift.crop(bb)
        if g.size[0] > 10:
            g = g.resize((10, max(1, g.size[1] * 10 // g.size[0])), Image.NEAREST)
        im.alpha_composite(g, ((16 - g.size[0]) // 2, (16 - g.size[1]) // 2 - f))
        im.alpha_composite(tail, (0, 16))
        frames.append(im)
    n = len(frames) // 2                                  # (2 frames of each: heart 0, notes 1, ! 2, Z 3, gift 4)
    atlas = Image.new("RGBA", (16 * 2 * n, 32), (0, 0, 0, 0))
    for f in range(2):
        for k in range(n):
            atlas.paste(frames[f * n + k], ((k * 2 + f) * 16, 0))
    rle_file(os.path.join(out, "hall_bubbles.rgba"), atlas)


def hat_paint(sh, kind):
    """(2026-12-16) a Christmas hat from a pack piece's sheet: "santa" (the party cone: red, a white trim and pompom), "elf"
    (the party cone in green), "xbeanie" (the beanie in red with a white band)"""
    import colorsys
    sh = sh.copy()
    px = sh.load()
    W, H = sh.size
    def hsv(p):
        return colorsys.rgb_to_hsv(p[0] / 255, p[1] / 255, p[2] / 255)
    def outline(p):
        h, s, v = hsv(p)
        return v < 0.36 and s < 0.45
    for y in range(H):
        for x in range(W):
            p = px[x, y]
            if not p[3] or outline(p):
                continue
            h, s, v = hsv(p)
            hd = h * 360
            red = (hd < 25 or hd > 330) and s > 0.35
            if kind == "santa":
                if 200 <= hd <= 300:                       # (the tip: a white pompom)
                    w = 255 if v > 0.6 else 205
                    px[x, y] = (w, w, min(255, w + 8), p[3])
                elif 35 <= hd <= 75:                       # (the dots: the cone's red)
                    px[x, y] = (205, 40, 38, p[3])
            elif kind == "elf":
                if red or 35 <= hd <= 75:
                    r, g, b = colorsys.hsv_to_rgb(0.34, 0.68, v)
                    px[x, y] = (int(r * 255), int(g * 255), int(b * 255), p[3])
                elif 200 <= hd <= 300:
                    px[x, y] = (220, 40, 40, p[3]) if v > 0.6 else (160, 30, 34, p[3])
            elif kind == "xbeanie":
                r, g, b = colorsys.hsv_to_rgb(0.0, 0.78, min(1.0, v * 1.45))
                px[x, y] = (int(r * 255), int(g * 255), int(b * 255), p[3])
    # the white trim: in each 16 x 32 frame, the lowest 2 coloured rows of every column (not the outline) for the Santa hat
    # and the beanie (its band)
    if kind in ("santa", "xbeanie"):
        for fy in range(0, H, 32):
            for fx in range(0, W, 16):
                for x in range(fx, fx + 16):
                    ys = [y for y in range(fy, fy + 32) if px[x, y][3] and not outline(px[x, y])]
                    if not ys:
                        continue
                    lo = max(ys)
                    band = 3 if kind == "xbeanie" else 2
                    for k, y in enumerate(range(lo, lo - band, -1)):
                        if y in ys:
                            w = 236 if k else 206
                            px[x, y] = (w, w, min(255, w + 10), px[x, y][3])
    return sh


HATS = (("acc", 20, 1, "Accessory_19_Party_Cone_01.png", "santa"), ("acc", 20, 2, "Accessory_11_Beanie_01.png", "xbeanie"),
        ("acc", 21, 1, "Accessory_19_Party_Cone_01.png", "elf"))


def tint_paint(sh, mode):
    """(2026-12-22) a piece only the town's shop gives: a pack piece's sheet in one colour, its shades and outline kept:
    "gold", "neon" (aqua), "club" (the club's purple), "black", "white" """
    import colorsys
    hue, sat, gain, floor_ = {"gold": (0.125, 0.78, 1.25, 0.25), "neon": (0.47, 0.85, 1.35, 0.30), "club": (0.77, 0.66, 1.15, 0.22),
                              "black": (0.70, 0.12, 0.42, 0.06), "white": (0.60, 0.05, 1.5, 0.55),
                              "red": (0.0, 0.80, 1.2, 0.24), "blue": (0.60, 0.76, 1.2, 0.24), "pink": (0.91, 0.58, 1.35, 0.36),
                              "green": (0.33, 0.70, 1.12, 0.20), "orange": (0.07, 0.86, 1.3, 0.28), "silver": (0.60, 0.07, 1.2, 0.38)}[mode]
    sh = sh.copy()
    px = sh.load()
    for y in range(sh.size[1]):
        for x in range(sh.size[0]):
            p = px[x, y]
            if not p[3]:
                continue
            h, s_, v = colorsys.rgb_to_hsv(p[0] / 255, p[1] / 255, p[2] / 255)
            if v < 0.36 and s_ < 0.45:                     # (the outline)
                continue
            r, g, b = colorsys.hsv_to_rgb(hue, sat * (0.75 if v > 0.85 else 1.0), min(1.0, floor_ + v * gain * (1 - floor_)))
            px[x, y] = (int(r * 255), int(g * 255), int(b * 255), p[3])
    return sh


# (2026-12-22) the pieces the town's shop sells, AFTER the hats (a saved character keeps its pieces: they only add):
# kind, a new style number, the pack's file, its paint, SotoCoins, its name. tools/net/town_wear.json lists them for the lobby.
WEAR = (("outfit", 34, "Outfits", "Outfit_01_01.png", "gold", 1200, "Traje dorado"),
        ("outfit", 35, "Outfits", "Outfit_06_01.png", "neon", 900, "Traje neon"),
        ("outfit", 36, "Outfits", "Outfit_10_01.png", "club", 700, "Traje morado del club"),
        ("outfit", 37, "Outfits", "Outfit_18_01.png", "black", 600, "Traje negro"),
        ("outfit", 38, "Outfits", "Outfit_25_01.png", "white", 600, "Traje blanco"),
        ("hair", 30, "Hairstyles", "Hairstyle_01_01.png", "neon", 500, "Pelo neon"),
        ("hair", 31, "Hairstyles", "Hairstyle_08_01.png", "gold", 800, "Pelo dorado"),
        ("hair", 32, "Hairstyles", "Hairstyle_15_01.png", "club", 500, "Pelo morado"),
        ("acc", 22, "Accessories", "Accessory_04_Snapback_01.png", "gold", 1000, "Gorra dorada"),
        ("acc", 23, "Accessories", "Accessory_11_Beanie_01.png", "neon", 400, "Gorro neon"),
        ("acc", 24, "Accessories", "Accessory_15_Glasses_01.png", "gold", 300, "Lentes dorados"),
        ("acc", 25, "Accessories", "Accessory_08_Detective_Hat_01.png", "black", 500, "Sombrero negro"),
        ("acc", 26, "Accessories", "Accessory_03_Backpack_01.png", "club", 1500, "Mochila del club"),
        # (2026-12-22, owner: "anade muchas mas cosas a la tienda la gente esta ganando sotocoins ... y no tienen en que
        # gastarlas") many more, always AFTER the ones above
        ("outfit", 39, "Outfits", "Outfit_02_01.png", "red", 500, "Traje rojo"),
        ("outfit", 40, "Outfits", "Outfit_03_01.png", "blue", 500, "Traje azul"),
        ("outfit", 41, "Outfits", "Outfit_04_01.png", "pink", 500, "Traje rosa"),
        ("outfit", 42, "Outfits", "Outfit_05_01.png", "green", 500, "Traje verde"),
        ("outfit", 43, "Outfits", "Outfit_07_01.png", "orange", 500, "Traje naranja"),
        ("outfit", 44, "Outfits", "Outfit_08_01.png", "silver", 800, "Traje plateado"),
        ("outfit", 45, "Outfits", "Outfit_09_01.png", "gold", 1500, "Traje dorado II"),
        ("outfit", 46, "Outfits", "Outfit_11_01.png", "neon", 900, "Traje neon II"),
        ("outfit", 47, "Outfits", "Outfit_12_01.png", "black", 700, "Traje negro II"),
        ("outfit", 48, "Outfits", "Outfit_13_01.png", "white", 700, "Traje blanco II"),
        ("outfit", 49, "Outfits", "Outfit_14_01.png", "club", 800, "Traje del club II"),
        ("outfit", 50, "Outfits", "Outfit_15_01.png", "red", 600, "Traje rojo II"),
        ("outfit", 51, "Outfits", "Outfit_16_01.png", "blue", 600, "Traje azul II"),
        ("outfit", 52, "Outfits", "Outfit_20_01.png", "gold", 2500, "Traje de campeon"),
        ("outfit", 53, "Outfits", "Outfit_22_01.png", "pink", 600, "Traje rosa II"),
        ("outfit", 54, "Outfits", "Outfit_27_01.png", "silver", 1200, "Traje plateado II"),
        ("hair", 33, "Hairstyles", "Hairstyle_02_01.png", "red", 400, "Pelo rojo"),
        ("hair", 34, "Hairstyles", "Hairstyle_03_01.png", "blue", 400, "Pelo azul"),
        ("hair", 35, "Hairstyles", "Hairstyle_04_01.png", "pink", 400, "Pelo rosa"),
        ("hair", 36, "Hairstyles", "Hairstyle_05_01.png", "green", 400, "Pelo verde"),
        ("hair", 37, "Hairstyles", "Hairstyle_06_01.png", "orange", 400, "Pelo naranja"),
        ("hair", 38, "Hairstyles", "Hairstyle_07_01.png", "silver", 600, "Pelo plateado"),
        ("hair", 39, "Hairstyles", "Hairstyle_09_01.png", "white", 500, "Pelo blanco"),
        ("hair", 40, "Hairstyles", "Hairstyle_10_01.png", "neon", 500, "Pelo neon II"),
        ("hair", 41, "Hairstyles", "Hairstyle_12_01.png", "gold", 900, "Pelo dorado II"),
        ("hair", 42, "Hairstyles", "Hairstyle_18_01.png", "pink", 500, "Pelo rosa II"),
        ("hair", 43, "Hairstyles", "Hairstyle_20_01.png", "blue", 500, "Pelo azul II"),
        ("hair", 44, "Hairstyles", "Hairstyle_22_01.png", "red", 500, "Pelo rojo II"),
        ("hair", 45, "Hairstyles", "Hairstyle_25_01.png", "club", 500, "Pelo morado II"),
        ("hair", 46, "Hairstyles", "Hairstyle_27_01.png", "green", 500, "Pelo verde II"),
        ("acc", 27, "Accessories", "Accessory_04_Snapback_01.png", "red", 400, "Gorra roja"),
        ("acc", 28, "Accessories", "Accessory_04_Snapback_01.png", "blue", 400, "Gorra azul"),
        ("acc", 29, "Accessories", "Accessory_04_Snapback_01.png", "club", 600, "Gorra del club"),
        ("acc", 30, "Accessories", "Accessory_04_Snapback_01.png", "black", 400, "Gorra negra"),
        ("acc", 31, "Accessories", "Accessory_11_Beanie_01.png", "red", 300, "Gorro rojo"),
        ("acc", 32, "Accessories", "Accessory_11_Beanie_01.png", "club", 300, "Gorro morado"),
        ("acc", 33, "Accessories", "Accessory_11_Beanie_01.png", "gold", 800, "Gorro dorado"),
        ("acc", 34, "Accessories", "Accessory_15_Glasses_01.png", "neon", 300, "Lentes neon"),
        ("acc", 35, "Accessories", "Accessory_15_Glasses_01.png", "red", 300, "Lentes rojos"),
        ("acc", 36, "Accessories", "Accessory_15_Glasses_01.png", "black", 400, "Lentes oscuros"),
        ("acc", 37, "Accessories", "Accessory_08_Detective_Hat_01.png", "gold", 1000, "Sombrero dorado"),
        ("acc", 38, "Accessories", "Accessory_08_Detective_Hat_01.png", "white", 500, "Sombrero blanco"),
        ("acc", 39, "Accessories", "Accessory_03_Backpack_01.png", "gold", 2000, "Mochila dorada"),
        ("acc", 40, "Accessories", "Accessory_03_Backpack_01.png", "red", 600, "Mochila roja"),
        ("acc", 41, "Accessories", "Accessory_03_Backpack_01.png", "blue", 600, "Mochila azul"),
        ("acc", 42, "Accessories", "Accessory_06_Policeman_Hat_01.png", "gold", 1200, "Gorra de capitan dorada"),
        ("acc", 43, "Accessories", "Accessory_19_Party_Cone_01.png", "gold", 500, "Gorro de fiesta dorado"),
        ("acc", 44, "Accessories", "Accessory_10_Bolt_01.png", "gold", 1500, "Rayo dorado"),
        ("acc", 45, "Accessories", "Accessory_12_Mustache_01.png", "gold", 700, "Bigote dorado"),
        ("acc", 46, "Accessories", "Accessory_16_Monocle_01.png", "gold", 600, "Monoculo dorado"),
        ("acc", 47, "Accessories", "Accessory_05_Dino_Snapback_01.png", "gold", 1200, "Gorra dino dorada"),
        ("acc", 48, "Accessories", "Accessory_17_Medical_Mask_01.png", "black", 300, "Cubrebocas negro"))

# (2026-12-22) the pets (tools/net/town.py PETS: the same numbers): hall_pets.rgba, a row each of 12 cells of 32 x 32: 3
# frames looking right, up, left, down (the walkers' order). The pack's cat lies down and looks right only; the rest are
# fc/Characters' creatures (16 x 32: down, left, right, up).
PETS = ((1, "cat", None), (2, "cat", "black"), (3, "Fungus - red.png", None), (4, "Fungus - violet.png", None), (5, "Sewers monster.png", None),
        (6, "Fungus - Ghost.png", None), (7, "Fungus - King.png", None),
        (8, "cat", "gold"), (9, "cat", "white"), (10, "cat", "neon"), (11, "cat", "club"), (12, "Sewers monster - ghost.png", None),
        (13, "Fungus - red.png", "gold"), (14, "Fungus - violet.png", "neon"), (15, "Sewers monster.png", "gold"), (16, "cat", "red"))      # (2026-12-22: more)


def pets(art_root, out):
    atlas = Image.new("RGBA", (12 * 32, len(PETS) * 32), (0, 0, 0, 0))
    for row, (_pid, src, paint) in enumerate(PETS):
        if src == "cat":
            sh = Image.open(os.path.join(art_root, "mi/3_Animated_objects/16x16/spritesheets/animated_cat.png")).convert("RGBA")
            if paint:
                sh = tint_paint(sh, paint)
            for f in range(3):
                fr = sh.crop((f * 48, 0, f * 48 + 32, 16))
                for d, flip in enumerate((0, 0, 1, 1)):
                    atlas.alpha_composite(fr.transpose(Image.FLIP_LEFT_RIGHT) if flip else fr, ((d * 3 + f) * 32, row * 32 + 16))
        else:
            sh = Image.open(os.path.join(art_root, "fc/Characters", src)).convert("RGBA")
            if paint:
                sh = tint_paint(sh, paint)
            for d, srow in enumerate((2, 3, 1, 0)):        # right, up, left, down
                for f in range(3):
                    atlas.alpha_composite(sh.crop((f * 16, srow * 32, f * 16 + 16, srow * 32 + 32)), ((d * 3 + f) * 32 + 8, row * 32))
    rle_file(os.path.join(out, "hall_pets.rgba"), atlas)
    print("pets: %d, %d bytes" % (len(PETS), os.path.getsize(os.path.join(out, "hall_pets.rgba"))))
    return atlas


def parts(art_root, out):
    import re
    root = os.path.join(art_root, CG)
    found = []
    for kind, folder, pat in PART_KINDS:
        d = os.path.join(root, folder, "16x16")
        rows = []
        for fn in sorted(os.listdir(d)):
            m = re.fullmatch(pat + r"\.png", fn)
            if m:
                rows.append((int(m.group(1)), int(m.group(2) or 1), os.path.join(d, fn)))
        rows.sort()
        found += [(kind, st, co, path) for st, co, path in rows]
    # (2026-12-16) the Christmas hats after the pack's accessories (a saved character keeps its pieces: they only add)
    found += [(kind, st, co, (os.path.join(root, "Accessories", "16x16", fn), paint)) for kind, st, co, fn, paint in HATS]
    wear = {"outfit": [], "hair": [], "acc": []}       # (2026-12-22) the town's shop: after everything, each with its number within its kind
    for kind, st, folder, fn, paint, price, name in WEAR:
        wear[kind].append({"i": sum(1 for f in found if f[0] == kind), "price": price, "name": name})
        found.append((kind, st, 1, (os.path.join(root, folder, "16x16", fn), "tint:" + paint)))
    with open(os.path.join(HERE, "../net/town_wear.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(wear, f, indent=1)
        f.write("\n")
    pets(art_root, out)
    n = len(found)
    atlas = Image.new("RGBA", (PART_ROW * PART_W, ((n + PART_ROW - 1) // PART_ROW) * PART_H), (0, 0, 0, 0))
    emo = Image.new("RGBA", atlas.size, (0, 0, 0, 0))
    lines = ["parts %d %d %d %d" % (n, PART_W, PART_H, PART_ROW)]
    for i, (kind, st, co, path) in enumerate(found):
        if isinstance(path, tuple) and path[1].startswith("tint:"):
            sh = tint_paint(Image.open(path[0]).convert("RGBA"), path[1][5:])
        elif isinstance(path, tuple):
            sh = hat_paint(Image.open(path[0]).convert("RGBA"), path[1])
        else:
            sh = Image.open(path).convert("RGBA")
        strip = Image.new("RGBA", (PART_W, PART_H), (0, 0, 0, 0))
        for d in range(4):
            strip.paste(sh.crop((d * 96, 32, d * 96 + 16, 64)), (d * 16, 0))      # (the idle pose's first frame)
        strip.paste(sh.crop((0, 64, 384, 96)), (64, 0))                            # (the walk)
        atlas.paste(strip, ((i % PART_ROW) * PART_W, (i // PART_ROW) * PART_H))
        emo.paste(emo_strip(sh), ((i % PART_ROW) * PART_W, (i // PART_ROW) * PART_H))
        lines.append("part %s %d %d %d" % (kind, st, co, i))
    rle_file(os.path.join(out, "hall_parts.rgba"), atlas)
    rle_file(os.path.join(out, "hall_pemo.rgba"), emo)
    cemo = Image.new("RGBA", (PART_W, CHARS * PART_H), (0, 0, 0, 0))
    for c in range(CHARS):
        cemo.paste(emo_strip(Image.open(os.path.join(art_root, CHAR_DIR % (c + 1))).convert("RGBA")), (0, c * PART_H))
    rle_file(os.path.join(out, "hall_cemo.rgba"), cemo)
    bubbles(art_root, out)
    ui_pieces(art_root, out)
    print("parts: %d pieces (%s), %dx%d px, %d KB" % (n, ", ".join("%d %s" % (sum(1 for f in found if f[0] == k), k) for k, _, _ in PART_KINDS),
                                                  atlas.size[0], atlas.size[1], os.path.getsize(os.path.join(out, "hall_parts.rgba")) // 1024))
    return lines


def bake_room(a, mapfile, prefix, need, chars, extra, preview, stations=STATIONS, xmas=False):
    with open(mapfile, encoding="utf-8") as f:
        doc = json.load(f)
    W, H, TS = doc["width"], doc["height"], doc["tilewidth"]
    mapdir = os.path.dirname(os.path.abspath(mapfile))
    led = next((q["value"] for q in doc.get("properties", []) if q["name"] == "led"), "ranked")

    def img_path(p):
        if a.art and p.startswith("../../../hall_art_src/"):
            return os.path.join(a.art, p[len("../../../hall_art_src/"):])
        return os.path.normpath(os.path.join(mapdir, p))
    sets = []
    for ts in doc["tilesets"]:
        im = Image.open(img_path(ts["image"])).convert("RGBA")
        sets.append((ts["firstgid"], ts["columns"], ts["tilecount"], ts["name"], im))
    sets.sort(key=lambda s: s[0])

    def tile(g):
        g &= 0x1FFFFFFF                          # (Tiled's flip bits: not used here)
        for first, cols, count, name, im in reversed(sets):
            if g >= first:
                k = g - first
                if k >= count:
                    return None, None
                return name, im.crop(((k % cols) * TS, (k // cols) * TS, (k % cols + 1) * TS, (k // cols + 1) * TS))
        return None, None
    layers = {l["name"]: l for l in doc["layers"]}
    lo = Image.new("RGBA", (W * TS, H * TS), VOID)
    hi = Image.new("RGBA", (W * TS, H * TS), (0, 0, 0, 0))
    cache = {}
    for lname, dst in (("floor", lo), ("below", lo), ("above", hi)):
        data = layers[lname]["data"]
        for i, g in enumerate(data):
            if not g:
                continue
            if g not in cache:
                cache[g] = tile(g)[1]
            if cache[g] is not None:
                dst.alpha_composite(cache[g], ((i % W) * TS, (i // W) * TS))
    solid = [1 if g else 0 for g in layers["solid"]["data"]]
    if led == "town":                            # (2026-12-15) rooms drawn here, under their props
        town_art(lo, hi, doc, W, H, TS)
    elif led == "coli":
        coli_ground(lo, hi, doc, W, H, TS)
    elif led in ("house", "broom"):              # (2026-12-22) the team houses' empty shells
        house_ground(lo, hi, doc, W, H, TS, led)
    # ---- the props: whole single objects, the farthest (highest bottom edge) first
    art_root = a.art or os.path.normpath(os.path.join(mapdir, "../../../hall_art_src"))
    singles = os.path.join(art_root, "mi/1_Interiors/16x16/Theme_Sorter_Singles")
    plist, logos = [], []
    for l in doc["layers"]:
        if l["type"] == "objectgroup":
            for o in l["objects"]:
                if (o.get("type") or o.get("class")) == "prop":
                    pp = {q["name"]: q["value"] for q in o.get("properties", [])}
                    if pp["theme"] == "@logo":
                        logos.append((int(round(o["x"])), int(round(o["y"])), logo_pixel(art_root, int(pp["n"]))))
                        continue
                    folder = os.path.join(singles, pp["theme"])
                    first = sorted(f for f in os.listdir(folder) if f.endswith("_1.png"))[0]
                    im = Image.open(os.path.join(folder, first[:-5] + str(pp["n"]) + ".png")).convert("RGBA")
                    if pp.get("dark"):
                        im = darken(im)
                    if pp.get("screen"):
                        im = screen_on(im, int(o["x"] // 16) + int(o["y"] // 16))
                    if pp.get("flip"):
                        im = im.transpose(Image.FLIP_TOP_BOTTOM)
                    if xmas and pp["theme"] == "22_Museum_Singles" and pp["n"] in (196, 197):    # (a plant: a lit tree, gifts at its feet)
                        k = len([1 for q in plist if q[5] == "tree"])
                        im = xmas_piece(art_root, XMAS_TREES[k % len(XMAS_TREES)])
                        ox, oy = int(round(o["x"])), int(round(o["y"]))
                        plist.append((oy + im.size[1], ox, oy, im, int(pp.get("hi", 0)), "tree"))
                        for j, gx in enumerate((-2, 18)):
                            g = xmas_piece(art_root, XMAS_GIFTS[(k + j * 2) % len(XMAS_GIFTS)])
                            plist.append((oy + im.size[1] + 1, ox + gx, oy + im.size[1] - 16, g, 0, "gift"))
                        continue
                    plist.append((o["y"] + im.size[1] + int(pp.get("z", 0)), int(round(o["x"])), int(round(o["y"])), im, int(pp.get("hi", 0)), ""))
    if xmas:
        for n, x, y, hrows in XMAS.get(prefix, []):
            im = xmas_piece(art_root, n)
            plist.append((y + im.size[1] if hrows else -1, x, y, im, hrows, "x"))
    for _, x, y, im, hrows, _k in sorted(plist, key=lambda t: t[0]):
        if hrows > 0:
            hi.alpha_composite(im.crop((0, 0, im.size[0], min(hrows, im.size[1]))), (x, y))
            if hrows < im.size[1]:
                lo.alpha_composite(im.crop((0, hrows, im.size[0], im.size[1])), (x, y + hrows))
        else:
            lo.alpha_composite(im, (x, y))
    if led == "town":                            # (outside: the afternoon's warm light, no LED strip)
        for im in (lo, hi):
            rgb = ImageChops.multiply(im.convert("RGB"), Image.new("RGB", im.size, (255, 244, 226)))
            im.paste(Image.merge("RGBA", rgb.split() + (im.split()[3],)))
    elif led == "coli":                          # (the torches' light: warm, darker toward the edges)
        w_, h_ = lo.size
        shade = Image.new("L", (w_, h_), 205)
        ImageDraw.Draw(shade).ellipse((w_ * 0.08, h_ * 0.05, w_ * 0.92, h_ * 0.95), fill=255)
        shade = shade.filter(ImageFilter.GaussianBlur(40))
        warm = Image.merge("RGB", (shade, shade.point(lambda v: int(v * 0.95)), shade.point(lambda v: int(v * 0.86))))
        for im in (lo, hi):
            rgb = ImageChops.multiply(im.convert("RGB"), warm)
            im.paste(Image.merge("RGBA", rgb.split() + (im.split()[3],)))
    elif led in ("house", "broom"):              # (a home: plain daylight, no LED strip)
        pass
    else:
        light(lo, hi, W, H, TS, LEDS.get(led, LED))
    for x, y, im in logos:                       # (after the light: the logo keeps its own colours)
        lo.alpha_composite(im, (x, y))
    stage_art(lo, doc, TS, hi)
    juke_art(lo, doc, TS)
    for l in doc["layers"]:                      # (2026-12-14) a doorway in a side wall: no LED strip across it, its frame, the
        if l["type"] != "objectgroup":           # other room's light coming through
            continue
        for o in l["objects"]:
            if (o.get("type") or o.get("class")) != "door":
                continue
            pp = {q["name"]: q["value"] for q in o.get("properties", [])}
            x0, y0 = int(o["x"]), int(o["y"])
            x1, y1 = x0 + int(pp.get("w", 1)) * TS, y0 + int(pp.get("h", 1)) * TS
            if x1 - x0 >= y1 - y0 or led in ("town", "coli"):
                continue
            hi.paste((0, 0, 0, 0), (x0 - 4, y0, x1, y1))
            glow = Image.new("RGBA", (x1 - x0 + 8, y1 - y0), (0, 0, 0, 0))
            gp = glow.load()
            for gx in range(glow.size[0]):
                a_ = int(200 * gx / max(1, glow.size[0] - 1))
                for gy in range(glow.size[1]):
                    gp[gx, gy] = (255, 90, 190, a_)
            lo.alpha_composite(glow, (x0 - 8, y0))
            frame = Image.new("RGBA", (x1 - x0 + 6, 7), (34, 26, 58, 255))
            ImageDraw.Draw(frame).line((0, 0, frame.size[0], 0), fill=(255, 150, 220, 255))
            lo.alpha_composite(frame, (x0 - 6, y0 - 7)); lo.alpha_composite(frame, (x0 - 6, y1))
    # ---- the spots
    spots = []
    for l in doc["layers"]:
        if l["type"] == "objectgroup":
            for o in l["objects"]:
                p = {q["name"]: q["value"] for q in o.get("properties", [])}
                if (o.get("type") or o.get("class")) != "prop":
                    spots.append((o.get("type") or o.get("class") or "", o.get("name", ""), o["x"], o["y"], p))
    st = {}
    for kind, name, x, y, p in spots:
        if kind in ("station", "seat", "bench"):
            s = st.setdefault(int(p.get("station", 0)), {})
            if kind == "seat":
                s["seat%d" % int(p.get("side", 1))] = (x, y)
            elif kind == "bench":
                s["bench"] = (x, y, int(p.get("x0", 0)) * TS, int(p.get("x1", 0)) * TS)
            else:
                s["tv"] = (x, y)
    bad = []
    for n in range(1, stations + 1):        # (the Ranked Room and the Tournament Room: 15 stations; the town, the Coliseo: none)
        s = st.get(n, {})
        for k in ("tv", "seat1", "seat2", "bench"):
            if k not in s:
                bad.append("station %d has no %s" % (n, k))
    places = {name: (x, y) for kind, name, x, y, p in spots if kind == "place"}
    for want in need:
        if want not in places:
            bad.append("no place %s" % want)
    entry = [(x, y) for kind, name, x, y, p in spots if kind == "entry"]
    if not entry:
        bad.append("no entry")
    # every spot reachable: a free tile within 1.6 tiles of it can be walked to from the entry
    if entry:
        ex, ey = int(entry[0][0] // TS), int(entry[0][1] // TS)
        seen = {(ex, ey)}
        q = collections.deque([(ex, ey)])
        if solid[ey * W + ex]:
            bad.append("the entry is on a solid tile")
        while q:
            x, y = q.popleft()
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                nx, ny = x + dx, y + dy
                if 0 <= nx < W and 0 <= ny < H and not solid[ny * W + nx] and (nx, ny) not in seen:
                    seen.add((nx, ny))
                    q.append((nx, ny))

        def near(px, py):
            return any(((tx + 0.5) * TS - px) ** 2 + ((ty + 0.5) * TS - py) ** 2 <= (1.6 * TS) ** 2 for tx, ty in seen)
        for n, s in st.items():
            for k in ("seat1", "seat2", "bench"):
                if k in s and not near(s[k][0], s[k][1]):
                    bad.append("station %d: its %s cannot be reached" % (n, k))
        for name, (x, y) in places.items():
            if not near(x, y):
                bad.append("the %s cannot be reached" % name)
    if bad:
        for b in bad:
            print("MAP ERROR:", b)
        return 1
    if xmas:                                     # (the Christmas copy: only its two pictures, packed; the .map is the room's own)
        rle_file(os.path.join(a.out, prefix + "_xlo.rgba"), lo)
        rle_file(os.path.join(a.out, prefix + "_xhi.rgba"), hi)
        print("baked %s/%s Christmas: %d KB" % (a.out, prefix, (os.path.getsize(os.path.join(a.out, prefix + "_xlo.rgba")) + os.path.getsize(os.path.join(a.out, prefix + "_xhi.rgba"))) // 1024))
        if preview:
            pv = lo.copy(); pv.alpha_composite(hi); pv.save(preview)
        return 0
    rgba_file(os.path.join(a.out, prefix + "_lo.rgba"), lo)
    rgba_file(os.path.join(a.out, prefix + "_hi.rgba"), hi)
    lines = ["hallmap 1", "size %d %d %d" % (W, H, TS), "chars %d" % CHARS]
    for y in range(H):
        lines.append("row " + "".join("#" if solid[y * W + x] else "." for x in range(W)))
    for n in sorted(st):
        s = st[n]
        lines.append("station %d" % n + " %d" * 10 % (tuple(int(round(v)) for v in (s["tv"] + s["seat1"] + s["seat2"] + s["bench"][:2] + s["bench"][2:]))))
    for name, (x, y) in sorted(places.items()):
        if name.startswith("arcade"):                 # (2026-12-15) the arcade machines: a line of their own, which older games skip
            lines.append("arcade %s %d %d" % (name[6:], round(x), round(y)))
        else:
            lines.append("place %s %d %d" % (name, round(x), round(y)))
    lines.append("entry %d %d" % (round(entry[0][0]), round(entry[0][1])))
    for kind, name, x, y, p in spots:                 # (2026-12-14) the doors: to room, its rectangle (px), the way in
        if kind == "door":
            lines.append("door %d %d %d %d %d %d" % (int(p.get("to", 0)), round(x), round(y), round(x + int(p.get("w", 1)) * TS), round(y + int(p.get("h", 1)) * TS), int(p.get("dir", 3))))
    for x0, y0, x1, y1, name in rect_named(doc, "lot", TS):      # (2026-12-22) the neighbourhood's lots: which, its building (px); older games skip the line
        lines.append("lot %d %d %d %d %d" % (int(name or 0), x0, y0, x1, y1))
    for kind in ("stage", "bigscreen", "ring", "court"):      # (2026-12-15) the stage, its giant screen, the Coliseo's ring; (2026-12-22) the town's court: px rectangles, which older games skip
        for r in rects(doc, kind, TS):
            lines.append("%s %d %d %d %d" % ((kind,) + r))
    for kind, name, x, y, p in spots:                 # (2026-12-22) the statues' pedestals: which (1..3 the week's, 4 the champion), its feet (px)
        if kind == "statue":
            lines.append("statue %d %d %d" % (int(name or 0), round(x), round(y) - {4: 14, 1: 12, 2: 10, 3: 8}.get(int(name or 0), 8)))
    lines += extra
    with open(os.path.join(a.out, prefix + ".map"), "w", encoding="ascii", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    print("baked %s/%s: %dx%d px, %d stations, %d places, %d avatars" % (a.out, prefix, W * TS, H * TS, len(st), len(places), CHARS))
    if preview:
        pv = lo.copy()
        for k, (n, side) in enumerate(((1, 1), (1, 2), (2, 1), (8, 2)) if stations else ()):
            sx, sy = st[n]["seat%d" % side]
            fr = chars.crop((1 * 6 * 16, (k * 3 % CHARS) * 64, 1 * 6 * 16 + 16, (k * 3 % CHARS) * 64 + 22))      # (seated: looking up, cut at the chair)
            pv.alpha_composite(fr, (int(sx - 8), int(sy - 28)))
        for k, (x, y) in enumerate(list(places.values()) + [entry[0]] + ([(st[3]["bench"][0], st[3]["bench"][1] + 10)] if stations else [])):
            fr = chars.crop((3 * 6 * 16, (k % CHARS) * 64, 3 * 6 * 16 + 16, (k % CHARS) * 64 + 32))
            pv.alpha_composite(fr, (int(x - 8), int(y - 30)))
        pv.alpha_composite(hi)
        pv.save(preview)
        print("preview:", preview)
    return 0


if __name__ == "__main__":
    sys.exit(main())
