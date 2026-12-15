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


def stage_art(lo, doc, TS):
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


ROOMS = (("hall_map.tmj", "hall_map", ("shop", "ranking", "tourney", "replays", "mirror", "jukebox")),     # the Ranked Room
         ("hall_tmap.tmj", "hall_tmap", ("bracket", "exit", "stage")))                                  # the Tournament Room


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
    for k, (tmj, prefix, need) in enumerate(ROOMS):
        pv = None
        if a.preview:
            pv = a.preview if not k else a.preview[:-4] + "_tourney.png"
        if bake_room(a, os.path.join(HERE, tmj), prefix, need, chars, part_lines if not k else [], pv):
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
    n = len(found)
    atlas = Image.new("RGBA", (PART_ROW * PART_W, ((n + PART_ROW - 1) // PART_ROW) * PART_H), (0, 0, 0, 0))
    lines = ["parts %d %d %d %d" % (n, PART_W, PART_H, PART_ROW)]
    for i, (kind, st, co, path) in enumerate(found):
        sh = Image.open(path).convert("RGBA")
        strip = Image.new("RGBA", (PART_W, PART_H), (0, 0, 0, 0))
        for d in range(4):
            strip.paste(sh.crop((d * 96, 32, d * 96 + 16, 64)), (d * 16, 0))      # (the idle pose's first frame)
        strip.paste(sh.crop((0, 64, 384, 96)), (64, 0))                            # (the walk)
        atlas.paste(strip, ((i % PART_ROW) * PART_W, (i // PART_ROW) * PART_H))
        lines.append("part %s %d %d %d" % (kind, st, co, i))
    rle_file(os.path.join(out, "hall_parts.rgba"), atlas)
    print("parts: %d pieces (%s), %dx%d px, %d KB" % (n, ", ".join("%d %s" % (sum(1 for f in found if f[0] == k), k) for k, _, _ in PART_KINDS),
                                                  atlas.size[0], atlas.size[1], os.path.getsize(os.path.join(out, "hall_parts.rgba")) // 1024))
    return lines


def bake_room(a, mapfile, prefix, need, chars, extra, preview):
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
                    plist.append((o["y"] + im.size[1] + int(pp.get("z", 0)), int(round(o["x"])), int(round(o["y"])), im, int(pp.get("hi", 0))))
    for _, x, y, im, hrows in sorted(plist, key=lambda t: t[0]):
        if hrows > 0:
            hi.alpha_composite(im.crop((0, 0, im.size[0], min(hrows, im.size[1]))), (x, y))
            if hrows < im.size[1]:
                lo.alpha_composite(im.crop((0, hrows, im.size[0], im.size[1])), (x, y + hrows))
        else:
            lo.alpha_composite(im, (x, y))
    light(lo, hi, W, H, TS, LEDS.get(led, LED))
    for x, y, im in logos:                       # (after the light: the logo keeps its own colours)
        lo.alpha_composite(im, (x, y))
    stage_art(lo, doc, TS)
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
            if x1 - x0 >= y1 - y0:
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
    for n in range(1, STATIONS + 1):        # (both rooms: 15 stations)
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
    for kind in ("stage", "bigscreen"):               # (2026-12-15) the stage and its giant screen: px rectangles, which older games skip
        for r in rects(doc, kind, TS):
            lines.append("%s %d %d %d %d" % ((kind,) + r))
    lines += extra
    with open(os.path.join(a.out, prefix + ".map"), "w", encoding="ascii", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    print("baked %s/%s: %dx%d px, %d stations, %d places, %d avatars" % (a.out, prefix, W * TS, H * TS, len(st), len(places), CHARS))
    if preview:
        pv = lo.copy()
        for k, (n, side) in enumerate(((1, 1), (1, 2), (2, 1), (8, 2))):
            sx, sy = st[n]["seat%d" % side]
            fr = chars.crop((1 * 6 * 16, (k * 3 % CHARS) * 64, 1 * 6 * 16 + 16, (k * 3 % CHARS) * 64 + 22))      # (seated: looking up, cut at the chair)
            pv.alpha_composite(fr, (int(sx - 8), int(sy - 28)))
        for k, (x, y) in enumerate(list(places.values()) + [entry[0], (st[3]["bench"][0], st[3]["bench"][1] + 10)]):
            fr = chars.crop((3 * 6 * 16, (k % CHARS) * 64, 3 * 6 * 16 + 16, (k % CHARS) * 64 + 32))
            pv.alpha_composite(fr, (int(x - 8), int(y - 30)))
        pv.alpha_composite(hi)
        pv.save(preview)
        print("preview:", preview)
    return 0


if __name__ == "__main__":
    sys.exit(main())
