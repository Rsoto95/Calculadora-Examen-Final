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
        if name == "coliseo":                  # (owner: "estilo coliseo romano") the amphitheatre from the front and a little above
            import math
            wall, dark, light, hole = (226, 208, 170, 255), (150, 124, 88, 255), (244, 232, 204, 255), (64, 46, 38, 255)
            cx, rx, ry = (x0 + x1) // 2, bw // 2 - 3, 56
            ey = y0 + ry + 6                                                            # the oval's middle
            hf = y1 - 1 - (ey + ry)                                                     # the front's height under the oval
            arc = [(cx + rx * math.sin(math.radians(a)), ey + ry * math.cos(math.radians(a))) for a in range(-90, 91, 3)]
            d.ellipse((cx - rx + 4, y1 - 14, cx + rx - 4, y1 + 6), fill=(60, 110, 66, 150))                       # its shadow on the ground
            d.polygon(arc + [(x, y + hf) for x, y in reversed(arc)], fill=wall, outline=dark)                     # the curved front
            d.ellipse((cx - rx, ey - ry, cx + rx, ey + ry), fill=(236, 228, 208, 255), outline=dark)              # the top: the awning's ring
            for a in range(0, 360, 10):                                                 # (its ropes)
                ca, sa = math.cos(math.radians(a)), math.sin(math.radians(a))
                d.line((cx + rx * ca, ey + ry * sa, cx + rx * 0.8 * ca, ey + ry * 0.76 * sa), fill=(196, 184, 160, 255))
            ix, iy = rx * 0.8, ry * 0.76
            tiers(d, cx, ey + 2, (ix * 0.5, iy * 0.46), (ix, iy), 5, [(196, 178, 142, 255), (214, 196, 158, 255)], dark)      # the tiers inside
            crowd(lo, cx, ey + 2, [(ix * (0.56 + 0.1 * t), iy * (0.53 + 0.1 * t)) for t in range(5)], 77, step=4.0)
            d.ellipse((cx - ix * 0.5, ey + 2 - iy * 0.46, cx + ix * 0.5, ey + 2 + iy * 0.46), fill=(150, 70, 50, 255), outline=dark)      # the arena's wall
            d.ellipse((cx - ix * 0.46, ey + 5 - iy * 0.4, cx + ix * 0.46, ey + 2 + iy * 0.42), fill=(226, 200, 144, 255))                # its sand
            # the nearer wall hides the near tiers: the front again from the oval's lower edge, a little inside
            for row in range(3):                                                        # three storeys of arches, following the curve
                oy = 4 + row * (hf - 6) / 3.0
                d.line([(x, y + oy - 3) for x, y in arc], fill=light, width=2)           # its cornice
                d.line([(x, y + oy - 1) for x, y in arc], fill=dark)
                for a in range(-80, 81, 8):
                    t = math.radians(a)
                    ax, ay = cx + rx * math.sin(t), ey + ry * math.cos(t) + oy
                    hw = max(1.5, 4.6 * math.cos(t))
                    if row == 2 and abs(a) < 8:
                        continue                                                        # (the great door is there)
                    arch(d, int(ax - hw), int(ay + 1), int(ax + hw), int(ay + (hf - 6) / 3.0 - 4), hole, dark)
                    if row < 2 and a % 32 == 0 and hw > 3:                              # red cloths hang in some
                        d.rectangle((int(ax - hw) + 1, int(ay + 5), int(ax + hw) - 1, int(ay + 11)), fill=(180, 44, 44, 255))
            d.line([(x, y + hf - 1) for x, y in arc], fill=dark, width=2)                 # its foot
            arch(d, cx - 13, y1 - 30, cx + 13, y1 - 1, (30, 20, 18, 255), dark)           # the great door
            d.rectangle((cx - 16, y1 - 34, cx + 16, y1 - 31), fill=light, outline=dark)
            for bx in (cx - 30, cx + 20):                                               # banners beside it
                d.rectangle((bx, y1 - 30, bx + 9, y1 - 10), fill=(190, 40, 50, 255), outline=(110, 20, 30, 255))
                d.polygon(((bx, y1 - 10), (bx + 5, y1 - 5), (bx + 9, y1 - 10)), fill=(190, 40, 50, 255))
                d.ellipse((bx + 2, y1 - 26, bx + 7, y1 - 21), fill=(255, 200, 70, 255))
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


def coli_ground(lo, hi, doc, W, H, TS):
    """(2026-12-15, owner: "estilo coliseo romano ... no son sillones si no como graderias") the Coliseo's inside, drawn
    here: a Roman amphitheatre from above. From the outside in: the awning (velarium) and its ropes, the public's tiers
    (full), the tiers the players walk on with their stairways, the arena's red wall, the sand."""
    import math
    w, h = W * TS, H * TS
    d = ImageDraw.Draw(lo)
    ring = rect_named(doc, "ring", TS)[0]; st = rect_named(doc, "stands", TS)[0]; cr = rect_named(doc, "crowd", TS)[0]
    cx, cy = (ring[0] + ring[2]) / 2.0, (ring[1] + ring[3]) / 2.0
    r_ar = ((ring[2] - ring[0]) / 2.0, (ring[3] - ring[1]) / 2.0)
    r_st = ((st[2] - st[0]) / 2.0, (st[3] - st[1]) / 2.0)
    r_cr = ((cr[2] - cr[0]) / 2.0, (cr[3] - cr[1]) / 2.0)
    stone, stone2, edge = (222, 206, 170, 255), (206, 188, 150, 255), (150, 126, 92, 255)
    d.rectangle((0, 0, w, h), fill=(236, 228, 208, 255))                                   # the awning, to the edges
    for a in range(0, 360, 6):                                                           # its ropes and seams
        ca, sa = math.cos(math.radians(a)), math.sin(math.radians(a))
        d.line((cx + r_cr[0] * ca, cy + r_cr[1] * sa, cx + 2.2 * r_cr[0] * ca, cy + 2.2 * r_cr[1] * sa), fill=(200, 188, 164, 255))
    d.ellipse((cx - r_cr[0] - 5, cy - r_cr[1] - 5, cx + r_cr[0] + 5, cy + r_cr[1] + 5), fill=(170, 146, 110, 255), outline=(110, 90, 64, 255))      # the top wall
    tiers(d, cx, cy, r_st, r_cr, 4, [(176, 158, 124, 255), (190, 172, 136, 255)], (120, 100, 74, 255))      # the public's tiers
    door = None
    for l in doc["layers"]:
        if l["type"] == "objectgroup":
            for o in l["objects"]:
                if (o.get("type") or o.get("class")) == "door":
                    door = int(o["x"])
    gap = (lambda a: abs(math.degrees(a) - 90) < 7)                                       # (nobody over the passage)
    crowd(lo, cx, cy, [(r_st[0] + (r_cr[0] - r_st[0]) * f, r_st[1] + (r_cr[1] - r_st[1]) * f) for f in (0.14, 0.38, 0.62, 0.86)], 5, skip=gap)
    tiers(d, cx, cy, (r_ar[0] + 12, r_ar[1] + 10), r_st, 5, [stone, stone2], edge)        # the tiers the players stand on
    speckle(lo, (int(cx - r_st[0]), int(cy - r_st[1]), int(cx + r_st[0]), int(cy + r_st[1])), [(216, 200, 164, 255), (200, 182, 146, 255)], 500, 3)
    for a in (22, 68, 112, 158, 202, 248, 292, 338):                                      # stairways down through the tiers
        ca, sa = math.cos(math.radians(a)), math.sin(math.radians(a))
        nx, ny = -sa * 5, ca * 5
        p0 = (cx + (r_ar[0] + 13) * ca, cy + (r_ar[1] + 11) * sa); p1 = (cx + (r_st[0] - 2) * ca, cy + (r_st[1] - 2) * sa)
        d.polygon(((p0[0] - nx, p0[1] - ny), (p0[0] + nx, p0[1] + ny), (p1[0] + nx, p1[1] + ny), (p1[0] - nx, p1[1] - ny)), fill=(236, 222, 190, 255), outline=edge)
        for k in range(1, 12):
            f = k / 12.0
            qx, qy = p0[0] + (p1[0] - p0[0]) * f, p0[1] + (p1[1] - p0[1]) * f
            d.line((qx - nx, qy - ny, qx + nx, qy + ny), fill=edge)
    if door is not None:                                                                 # the passage from the door, its red carpet
        d.rectangle((door - 3, cy + r_st[1] - 20, door + 2 * TS + 2, h - TS), fill=(120, 100, 76, 255), outline=(80, 64, 46, 255))
        d.rectangle((door + 4, ring[3] + 14, door + 2 * TS - 5, h - TS), fill=(150, 36, 44, 255), outline=(250, 200, 80, 255))
    # the arena: its wall (podium), the sand
    d.ellipse((ring[0] - 9, ring[1] - 6, ring[2] + 9, ring[3] + 10), fill=(232, 220, 190, 255), outline=edge)
    d.ellipse((ring[0] - 5, ring[1] - 3, ring[2] + 5, ring[3] + 7), fill=(150, 58, 44, 255), outline=(96, 34, 28, 255))
    d.ellipse(ring[:4], fill=(226, 200, 144, 255), outline=(150, 120, 80, 255))
    sand = Image.new("RGBA", lo.size, (0, 0, 0, 0))
    speckle(sand, ring[:4], [(206, 178, 124, 255), (240, 218, 168, 255), (190, 160, 108, 255)], 800, 11)
    mask = Image.new("L", lo.size, 0)
    ImageDraw.Draw(mask).ellipse((ring[0] + 3, ring[1] + 3, ring[2] - 3, ring[3] - 3), fill=255)
    lo.paste(sand, (0, 0), ImageChops.multiply(mask, sand.split()[3]))
    for side, col in ((-1, (200, 50, 60, 255)), (1, (50, 90, 200, 255))):                  # the two fighters' marks
        d.rectangle((cx + side * 22 - 5, cy + 9, cx + side * 22 + 5, cy + 11), fill=col)
    for gx in (ring[0] + 4, ring[2] - 14):                                                # the two gates of the arena
        arch(d, int(gx), int(cy - 9), int(gx + 10), int(cy + 8), (40, 28, 26, 255), (96, 34, 28, 255))
    hd = ImageDraw.Draw(hi)
    hd.arc((ring[0] - 5, ring[1] - 9, ring[2] + 5, ring[3] + 1), 15, 165, fill=(150, 58, 44, 255), width=5)      # the wall's near side, over the players
    hd.arc((ring[0] - 5, ring[1] - 11, ring[2] + 5, ring[3] - 1), 15, 165, fill=(232, 220, 190, 255), width=2)
    bx, by = int(cx), int(cy - r_st[1]) + 4                                               # the box of honour at the top: a red canopy
    d.rectangle((bx - 30, by - 4, bx + 30, by + 22), fill=(214, 198, 162, 255), outline=edge)
    d.rectangle((bx - 26, by - 12, bx + 26, by + 4), fill=(170, 36, 44, 255), outline=(250, 200, 80, 255))
    for k in range(-24, 25, 8):
        d.polygon(((bx + k - 4, by + 4), (bx + k, by + 9), (bx + k + 4, by + 4)), fill=(170, 36, 44, 255))
    for px_ in (bx - 28, bx + 26):
        d.rectangle((px_, by - 10, px_ + 2, by + 22), fill=(244, 232, 204, 255), outline=edge)
    for x0, y0, x1, y1, _n in rect_named(doc, "table", TS):                               # the stone table, a red cloth, a scroll
        d.rectangle((x0 + 2, y0 + 6, x1 - 2, y1 + 2), fill=(120, 100, 76, 255))
        d.rectangle((x0, y0, x1 - 1, y1 - 6), fill=(236, 224, 196, 255), outline=edge)
        d.rectangle((x0 + 10, y0, x1 - 11, y1 - 2), fill=(170, 36, 44, 255), outline=(250, 200, 80, 255))
        d.rectangle((x0 + 22, y0 + 6, x0 + 40, y0 + 14), fill=(250, 244, 220, 255), outline=(150, 126, 92, 255))
        for cxp in (x0 + 2, x1 - 6):
            d.rectangle((cxp, y1 - 6, cxp + 3, y1 + 2), fill=(206, 188, 150, 255), outline=edge)


ROOMS = (("hall_map.tmj", "hall_map", ("shop", "ranking", "tourney", "signup", "replays", "youtube", "mirror", "jukebox", "town"), 15),     # the Ranked Room
         ("hall_tmap.tmj", "hall_tmap", ("bracket", "exit", "stage"), 15),                              # the Tournament Room
         ("hall_town.tmj", "hall_town", ("house", "coliseo", "board"), 0),                              # (2026-12-15) Smash Town
         ("hall_colis.tmj", "hall_colis", ("colidesk", "ring", "town"), 0))                             # (2026-12-15) the Coliseo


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
    for k, (tmj, prefix, need, stations) in enumerate(ROOMS):
        pv = None
        if a.preview:
            pv = a.preview if not k else a.preview[:-4] + ("_tourney.png", "_town.png", "_coliseo.png")[k - 1]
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
    n = len(found)
    atlas = Image.new("RGBA", (PART_ROW * PART_W, ((n + PART_ROW - 1) // PART_ROW) * PART_H), (0, 0, 0, 0))
    emo = Image.new("RGBA", atlas.size, (0, 0, 0, 0))
    lines = ["parts %d %d %d %d" % (n, PART_W, PART_H, PART_ROW)]
    for i, (kind, st, co, path) in enumerate(found):
        if isinstance(path, tuple):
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
    for kind in ("stage", "bigscreen", "ring"):       # (2026-12-15) the stage, its giant screen, the Coliseo's ring: px rectangles, which older games skip
        for r in rects(doc, kind, TS):
            lines.append("%s %d %d %d %d" % ((kind,) + r))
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
