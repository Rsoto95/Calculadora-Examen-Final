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


def light(lo, hi, W, H, TS):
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


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--map", default=os.path.join(HERE, "hall_map.tmj"))
    ap.add_argument("--art", default=None, help="the folder holding mi/ (the pack); default: as the .tmj says")
    ap.add_argument("--out", default=os.path.join(HERE, "out"))
    ap.add_argument("--preview", default=None)
    a = ap.parse_args()
    with open(a.map, encoding="utf-8") as f:
        doc = json.load(f)
    W, H, TS = doc["width"], doc["height"], doc["tilewidth"]
    mapdir = os.path.dirname(os.path.abspath(a.map))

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
    plist = []
    for l in doc["layers"]:
        if l["type"] == "objectgroup":
            for o in l["objects"]:
                if (o.get("type") or o.get("class")) == "prop":
                    pp = {q["name"]: q["value"] for q in o.get("properties", [])}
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
    light(lo, hi, W, H, TS)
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
    for n in range(1, STATIONS + 1):
        s = st.get(n, {})
        for k in ("tv", "seat1", "seat2", "bench"):
            if k not in s:
                bad.append("station %d has no %s" % (n, k))
    places = {name: (x, y) for kind, name, x, y, p in spots if kind == "place"}
    for want in ("shop", "ranking", "tourney", "replays", "mirror"):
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
    # ---- the avatars: idle and walk rows of the premade characters (each 896 px wide: 56 frames of 16 x 32)
    chars = Image.new("RGBA", (24 * 16, CHARS * 64), (0, 0, 0, 0))
    for i in range(CHARS):
        c = Image.open(os.path.join(art_root, CHAR_DIR % (i + 1))).convert("RGBA")
        chars.paste(c.crop((0, 32, 384, 96)), (0, i * 64))
    os.makedirs(a.out, exist_ok=True)
    rgba_file(os.path.join(a.out, "hall_map_lo.rgba"), lo)
    rgba_file(os.path.join(a.out, "hall_map_hi.rgba"), hi)
    rgba_file(os.path.join(a.out, "hall_chars.rgba"), chars)
    lines = ["hallmap 1", "size %d %d %d" % (W, H, TS), "chars %d" % CHARS]
    for y in range(H):
        lines.append("row " + "".join("#" if solid[y * W + x] else "." for x in range(W)))
    for n in sorted(st):
        s = st[n]
        lines.append("station %d" % n + " %d" * 10 % (tuple(int(round(v)) for v in (s["tv"] + s["seat1"] + s["seat2"] + s["bench"][:2] + s["bench"][2:]))))
    for name, (x, y) in sorted(places.items()):
        lines.append("place %s %d %d" % (name, round(x), round(y)))
    lines.append("entry %d %d" % (round(entry[0][0]), round(entry[0][1])))
    with open(os.path.join(a.out, "hall_map.map"), "w", encoding="ascii", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    print("baked %s: %dx%d px, %d stations, %d places, %d avatars" % (a.out, W * TS, H * TS, len(st), len(places), CHARS))
    if a.preview:
        pv = lo.copy()
        for k, (n, side) in enumerate(((1, 1), (1, 2), (2, 1), (8, 2))):
            sx, sy = st[n]["seat%d" % side]
            fr = chars.crop((1 * 6 * 16, (k * 3 % CHARS) * 64, 1 * 6 * 16 + 16, (k * 3 % CHARS) * 64 + 22))      # (seated: looking up, cut at the chair)
            pv.alpha_composite(fr, (int(sx - 8), int(sy - 28)))
        for k, (x, y) in enumerate(list(places.values()) + [entry[0], (st[3]["bench"][0], st[3]["bench"][1] + 10)]):
            fr = chars.crop((3 * 6 * 16, (k % CHARS) * 64, 3 * 6 * 16 + 16, (k % CHARS) * 64 + 32))
            pv.alpha_composite(fr, (int(x - 8), int(y - 30)))
        pv.alpha_composite(hi)
        pv.save(a.preview)
        print("preview:", a.preview)
    return 0


if __name__ == "__main__":
    sys.exit(main())
