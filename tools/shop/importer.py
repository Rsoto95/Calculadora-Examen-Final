#!/usr/bin/env python3
"""The SotoCoins shop's catalog maker (2026-12-10). Runs on the owner's mini PC (the whole catalog lives there); Oracle only
gets the items of the week (sync.sh). Standard library only (.7z and .rar through 7-Zip's 7zz).

Sources are pluggable (SOURCES): GameBanana (the Smash Ultimate "Skins" category, through its public API) and the manual
inbox ~/tienda/entrada/ (a .zip and a .txt beside it: "author | link | name", one line). Every mod goes through the same
checks; one that fails is noted with its reason in state.json and skipped.

Checks (a skin must never change a fight: only what is drawn):
  - its author lets it be shared: GameBanana's checklist says "yes" to "Redistribute this Mod on other sites", or its
    license is a Creative Commons one (they all allow sharing it unchanged with credit; ours never changes a file);
  - no adult content rating; one fighter; one or more colour slots (each slot is an item of its own);
  - only files under fighter/<name>/model/**/cNN/ (textures, materials, meshes, helper bones: .nutexb .numatb .numdlb
    .numshb .numshexb .nuhlpb; skeletons, animations, params, scripts are out). An added slot (c08..) is fine: the game puts
    any slot's files in the player's colour, and refuses a skin with models when one of its files is unknown to it and ui/replace(_patch)/chara/chara_N/chara_N_<name>_NN.bntx;
    anything else (.prc, motion, .nus3audio, effect, ...) refuses the whole mod;
  - valid headers (nutexb footer " XNT"/" XET", SSBH "HBSS" models, "BNTX"), at most 64 MB an item.

Files (~/tienda by default):
    catalog.json            every item: id, fighter, slot, name, author, link, rarity, size, sha256, source, mod
    items/<id>.skn          the item's files (tools/net/shop.py pack_files: paths keep their own cNN; the game remaps)
    thumbs/<id>.jpg         its picture (the mod's first preview image, GameBanana's 220 px one)
    state.json              per source mod: when it was looked at, its result (item ids or the reason it was refused)
    importer.log            what each run did

    python3 importer.py dry [--limit N]        look at GameBanana without downloading anything: how many pass, why the rest don't
    python3 importer.py run [--limit N]        import what is new (GameBanana newest first, then the inbox)
    python3 importer.py inbox                  the inbox only
    python3 importer.py stats                  the catalog by fighter / rarity / source
"""
import argparse
import hashlib
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "net"))
try:
    from shop import pack_files, sha256_hex  # noqa: E402  (tools/net/shop.py: the one .skn format)
except ImportError:                                  # (deployed alone: a copy beside this file)
    sys.path.insert(0, HERE)
    from shop import pack_files, sha256_hex  # noqa: E402

UA = "SotoSmashShop/1.0 (catalog importer; few requests, cached)"
GB = "https://gamebanana.com/apiv11"
GB_GAME, GB_SKINS = 6498, 3330
PAUSE = 0.6                                          # (seconds between GameBanana requests: polite)
MAX_ITEM = 64 << 20
MAX_ARCHIVE = 300 << 20
RETRY_AFTER = 30 * 86400                             # (a refused mod is looked at again when it changes, or after this)

MODEL_EXT = {".nutexb", ".numatb", ".numdlb", ".numshb", ".numshexb", ".nuhlpb"}
RE_MODEL = re.compile(r"^fighter/([a-z_0-9]+)/model/[a-z_0-9]+/c(\d\d)/[^/]+$")
RE_UI = re.compile(r"^ui/replace(?:_patch)?/chara/chara_\d/chara_\d_([a-z_0-9]+)_(\d\d)\.bntx$")
IGNORED = re.compile(r"(^|/)(info\.toml|preview\.(png|jpe?g|webp)|readme[^/]*|[^/]*\.(txt|md|url|png|jpe?g|webp|gif|psd|blend|db|ini))$", re.I)


def log(*a):
    line = time.strftime("%Y-%m-%d %H:%M:%S ") + " ".join(str(x) for x in a)
    print(line, flush=True)
    try:
        with open(os.path.join(ROOT, "importer.log"), "a", encoding="utf-8") as f:
            f.write(line + "\n")
    except OSError:
        pass


def http(url, binary=False, limit=MAX_ARCHIVE, tries=3):
    for k in range(tries):
        try:
            req = urllib.request.Request(url, headers={"User-Agent": UA})
            with urllib.request.urlopen(req, timeout=60) as r:
                data = r.read(limit + 1)
            time.sleep(PAUSE)
            if len(data) > limit:
                raise ValueError("too big")
            return data if binary else json.loads(data.decode("utf-8"))
        except (urllib.error.URLError, OSError, ValueError) as e:
            if isinstance(e, ValueError) and str(e) == "too big":
                raise
            if isinstance(e, urllib.error.HTTPError) and e.code in (403, 404, 410):
                raise
            time.sleep(5 * (k + 1))
    raise OSError("no answer: " + url)


# ---------------------------------------------------------------------------------------------------------------- checks
RE_GAME_PATH = re.compile(r"[^a-z0-9/._-]")      # (a character the game refuses in a package's path; paths are lower case here)


def norm(path):
    """a path inside a mod's archive -> the game's path (the mod's own top folders dropped), or None (not a game file)"""
    p = path.replace("\\", "/").strip("/")
    low = p.lower()
    for root in ("fighter/", "ui/", "sound/", "effect/", "stage/", "prebuilt;/", "camera/", "assist/", "item/", "boss/", "param/", "stream;/"):
        i = low.find(root)
        if i == 0 or (i > 0 and low[i - 1] == "/"):
            return low[i:]
    return None


def classify(paths):
    """the archive's file names -> (fighter, {slot: [(archive path, game path)]}) or a reason string"""
    slots, fighters, bad = {}, set(), []
    for ap in paths:
        if ap.endswith("/"):
            continue
        gp = norm(ap)
        if gp is None:
            base = ap.replace("\\", "/").rsplit("/", 1)[-1].lower()
            if base == "config.json":                # (an added slot's file list: the game maps the slot to the player's colour)
                continue
            if IGNORED.search(ap.replace("\\", "/")) or not base:
                continue
            bad.append(ap)
            continue
        # (2026-12-17, item 333 "Sonic Adventure 2 Upgrades": textures named "bounce col.nutexb") the game only unpacks a
        # package whose paths are letters, digits and / . _ - (runtime/net_shop.inc sk_path_ok): any other name made the
        # whole skin "download failed" for everyone who wore it or met its owner
        if RE_GAME_PATH.search(gp):
            return "nombre de archivo que el juego no acepta (espacios o simbolos)"
        m = RE_MODEL.match(gp)
        if m and os.path.splitext(gp)[1] in MODEL_EXT:
            fighters.add(m.group(1))
            slots.setdefault(int(m.group(2)), []).append((ap, gp))
            continue
        m = RE_UI.match(gp)
        if m:
            fighters.add(m.group(1))
            slots.setdefault(int(m.group(2)), []).append((ap, gp))
            continue
        if IGNORED.search(gp):
            continue
        bad.append(gp)
    if bad:
        kind = bad[0]
        ext = os.path.splitext(kind)[1] or kind.split("/")[0]
        return "archivo no permitido (%s)" % ext
    if not slots:
        return "sin archivos de skin"
    for v in slots.values():
        if len({g for _, g in v}) != len(v):
            return "trae varias opciones (carpetas repetidas)"
    if len(fighters) != 1:
        return "mas de un personaje" if fighters else "sin personaje"
    f = fighters.pop()
    slots = {s: v for s, v in slots.items() if any("/model/" in g for _, g in v)}
    if not slots:
        return "solo imagenes de menu"
    # (2026-12-11, Hitboy paid for "Blue Falcon Alts": only the Final Smash car) a slot must change the fighter itself:
    # model/body, a Mii outfit (model/b_*) or the trainer (model/ptrainer); a weapon, vehicle, Kirby hat, ... alone is no skin
    slots = {s: v for s, v in slots.items() if any(main_model(f, g) for _, g in v)}
    if not slots:
        return "solo accesorios (no cambia al personaje)"
    return f, slots


def main_model(fighter, gp):
    """gp is a file of the fighter's own model (what a player sees as the character), not of one of its props"""
    part = gp.split("/")[3] if gp.startswith("fighter/") and gp.count("/") >= 4 else ""
    return part == "body" or part.startswith("b_") or part == fighter == "ptrainer"


def valid_file(gp, data):
    ext = os.path.splitext(gp)[1]
    if ext == ".nutexb":
        return len(data) > 0xb0 and data[-8:-4] == b" XET" and b" XNT" in data[-0xb0:]
    if ext in (".numatb", ".numdlb", ".numshb", ".nuhlpb"):
        return data[:4] == b"HBSS"
    if ext == ".numshexb":
        return len(data) >= 16
    if ext == ".bntx":
        return data[:4] == b"BNTX"
    return False


RE_NO_REUPLOAD = re.compile(r"(do ?n[o']?t|don.t|never|no|please don.t|not allowed to|prohibited to)\s+(re-?upload|re-?distribut|re-?post|share|port)"
                            r"|no\s+(re-?uploads?|re-?distribution)|(re-?upload|re-?distribut)\w*\s+(is\s+)?(not allowed|prohibited|forbidden)"
                            r"|sin permiso|no (resubir|redistribuir|compartir)", re.I)
STRICT = False                                       # (--strict: only an explicit "yes" to redistributing)


def license_ok(prof):
    """(ok, why): the author lets the mod be shared elsewhere. GameBanana's default for a mod is CC BY-NC-ND 4.0 (sharing it
    unchanged, not for money, with credit: what the shop does) with "ask" on its checklist; an author's own "no", or a
    description that asks not to reupload it, always refuses it"""
    cl = prof.get("_aLicenseChecklist") or {}
    yes = [s.lower() for s in cl.get("yes", [])]
    no = [s.lower() for s in cl.get("no", [])]
    if any("redistribute" in s for s in no):
        return False, "el autor no permite compartirla"
    text = re.sub(r"<[^>]+>", " ", prof.get("_sText") or "")
    if RE_NO_REUPLOAD.search(text):
        return False, "el autor pide no resubirla"
    if any("redistribute" in s for s in yes):
        return True, "permiso"
    lic = (prof.get("_sLicense") or "").lower()
    if not STRICT and ("creativecommons.org/licenses/" in lic or "creative commons" in lic):
        return True, "cc"
    ask = [s.lower() for s in cl.get("ask", [])]
    if any("redistribute" in s for s in ask):
        return False, "hay que pedirle permiso al autor"
    return False, "sin permiso de compartir"


# (2026-12-10, owner: the lingerie skins out) GameBanana's API does not say which mods are for adults: their name and text do
ADULT = re.compile(r"lingerie|underwear|\bnude\b|\bnudity\b|nsfw|\blewd|hentai|\bsexy\b|panties|\bthong|\bbra\b|fetish|18\+|ecchi|"
                   r"stripper|bondage|\bporn|\bboobs?\b|\bbutt\b|jiggle|\bxxx\b", re.I)


def adult(prof):
    """a mod for adults (its name, its text or its tags say so)"""
    p = prof or {}
    text = " ".join([p.get("_sName") or "", re.sub(r"<[^>]+>", " ", p.get("_sText") or ""), " ".join(str(t) for t in p.get("_aTags") or [])])
    return bool(ADULT.search(text))


def rarity_of(likes, downloads):
    score = likes * 20 + downloads
    if score >= 20000:
        return "legendaria"
    if score >= 6000:
        return "epica"
    if score >= 1500:
        return "rara"
    return "comun"


# --------------------------------------------------------------------------------------------------------------- archive
def seven_zip():
    """7-Zip's own Linux program (it opens .7z and .rar): ~/tienda/bin/7zz or on PATH"""
    for p in (os.path.join(ROOT, "bin", "7zz"), os.path.join(HERE, "..", "bin", "7zz")):
        if os.access(p, os.X_OK):
            return p
    return shutil.which("7zz") or shutil.which("7z")


def open_archive(name, blob):
    """(list of names, read(name) -> bytes) for a zip (always) or a 7z (py7zr installed), else a reason string"""
    low = name.lower()
    if low.endswith(".zip") or blob[:4] == b"PK\x03\x04":
        try:
            z = zipfile.ZipFile(io.BytesIO(blob))
            infos = [i for i in z.infolist() if not i.is_dir()]
            if sum(i.file_size for i in infos) > MAX_ARCHIVE * 3:
                return "archivo demasiado grande"
            return [i.filename for i in infos], lambda n: z.read(n)
        except (zipfile.BadZipFile, OSError, RuntimeError, NotImplementedError):
            return "zip danado"
    if low.endswith((".7z", ".rar")) or blob[:6] == b"7z\xbc\xaf\x27\x1c" or blob[:4] == b"Rar!":
        exe = seven_zip()
        if not exe:
            return "7z/rar sin 7zz"
        with tempfile.TemporaryDirectory() as td:
            arc = os.path.join(td, "mod.bin")
            out = os.path.join(td, "x")
            with open(arc, "wb") as f:
                f.write(blob)
            try:
                r = subprocess.run([exe, "x", "-y", "-bd", "-p-", "-o" + out, arc], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=600)
            except (OSError, subprocess.TimeoutExpired):
                return "7z/rar danado"
            if r.returncode != 0:
                return "7z/rar danado"
            got, total = {}, 0
            for dp, _, fns in os.walk(out):
                for fn in fns:
                    fp = os.path.join(dp, fn)
                    if os.path.islink(fp):
                        continue
                    total += os.path.getsize(fp)
                    if total > MAX_ARCHIVE * 3:
                        return "archivo demasiado grande"
                    with open(fp, "rb") as f:
                        got[os.path.relpath(fp, out).replace(os.sep, "/")] = f.read()
            return list(got), lambda n: got[n]
    return "formato de archivo desconocido"


# ---------------------------------------------------------------------------------------------------------------- state
class Catalog:
    def __init__(self, root):
        self.root = root
        for d in ("items", "thumbs", "entrada", "entrada/hecho"):
            os.makedirs(os.path.join(root, d), exist_ok=True)
        self.cat = self._load("catalog.json", {"items": []})
        self.state = self._load("state.json", {})
        self.by_key = {(it.get("source"), it.get("mod"), it.get("slot")): it for it in self.cat["items"]}
        self.by_sha = {it["sha256"]: it for it in self.cat["items"]}

    def _load(self, name, empty):
        try:
            with open(os.path.join(self.root, name), encoding="utf-8") as f:
                return json.load(f)
        except (OSError, ValueError):
            return empty

    def save(self):
        for name, obj in (("catalog.json", self.cat), ("state.json", self.state)):
            p = os.path.join(self.root, name)
            with open(p + ".tmp", "w", encoding="utf-8") as f:
                json.dump(obj, f, ensure_ascii=False, indent=0 if name == "catalog.json" else None)
            os.replace(p + ".tmp", p)

    def next_id(self):
        return max([it["id"] for it in self.cat["items"]] + [0]) + 1

    def add(self, source, mod, slot, fighter, files, meta, thumb):
        """one item: its .skn written, catalog row added (or updated when the same mod slot changed); returns it or a reason"""
        blob = pack_files(sorted(files))
        if len(blob) > MAX_ITEM:
            return "skin de mas de 64 MB"
        sha = sha256_hex(blob)
        if sha in self.by_sha:
            return self.by_sha[sha]
        it = self.by_key.get((source, mod, slot))
        if it is None:
            it = {"id": self.next_id(), "source": source, "mod": mod, "slot": slot, "added": int(time.time())}
            self.cat["items"].append(it)
            self.by_key[(source, mod, slot)] = it
        it.update(fighter=fighter, size=len(blob), sha256=sha, updated=int(time.time()), **meta)
        self.by_sha[sha] = it
        p = os.path.join(self.root, "items", "%d.skn" % it["id"])
        with open(p + ".tmp", "wb") as f:
            f.write(blob)
        os.replace(p + ".tmp", p)
        if thumb:
            with open(os.path.join(self.root, "thumbs", "%d.jpg" % it["id"]), "wb") as f:
                f.write(thumb)
        return it


# 64 Fox stores a single body mesh in c00. Item 3480 has the matching
# descriptor and purple textures but needs the mesh when installed alone.
FOX_3480 = "d5a4ff2a3c62ffb64272ff2e1441474d411c583e3cd882c0995f4fc8e0b52eb1"
FOX_MESH = "fighter/fox/model/body/c00/model.numshb"


def fox_purple_mesh(files, mesh):
    """Only share the verified c00 mesh with this exact c02 package."""
    if (sha256_hex(mesh) == "8704befeca415bb665df52a6af0527a88d1e54aa3f0d162b4939a2fbe5a384a2"
            and sha256_hex(pack_files(sorted(files))) == FOX_3480):
        return files + [(FOX_MESH.replace("/c00/", "/c02/"), mesh)]
    return files


def import_archive(cat, source, mod, name, blob, meta, thumb):
    """a mod's archive -> its items (a list) or the reason it was refused"""
    got = open_archive(name, blob)
    if isinstance(got, str):
        return got
    names, read = got
    c = classify(names)
    if isinstance(c, str):
        return c
    fighter, slots = c
    out = []
    fox_mesh = None
    for slot, pairs in sorted(slots.items()):
        files = []
        for ap, gp in pairs:
            data = read(ap)
            if not valid_file(gp, data):
                return "archivo danado (%s)" % gp.rsplit("/", 1)[-1]
            files.append((gp, data))
            if gp == FOX_MESH:
                fox_mesh = data
        if slot == 2 and fox_mesh is not None:
            files = fox_purple_mesh(files, fox_mesh)
        m = dict(meta, name="%s (%d)" % (meta["name"][:34], slot + 1)) if len(slots) > 1 else meta
        r = cat.add(source, mod, slot, fighter, files, m, thumb)
        if isinstance(r, str):
            return r
        out.append(r["id"])
    return out


# ------------------------------------------------------------------------------------------------------------- sources
class GameBanana:
    name = "gamebanana"

    def pages(self, limit):
        n, page = 0, 1
        while True:
            d = http("%s/Mod/Index?_nPage=%d&_nPerpage=50&_aFilters%%5BGeneric_Category%%5D=%d&_sSort=Generic_Newest" % (GB, page, GB_SKINS))
            recs = d.get("_aRecords") or []
            for r in recs:
                yield r
                n += 1
                if limit and n >= limit:
                    return
            if not recs or (d.get("_aMetadata") or {}).get("_bIsComplete"):
                return
            page += 1

    @staticmethod
    def thumb(rec):
        for im in ((rec.get("_aPreviewMedia") or {}).get("_aImages") or [])[:1]:
            f = im.get("_sFile220") or im.get("_sFile")
            if f and im.get("_sBaseUrl", "").startswith("https://images.gamebanana.com/"):
                try:
                    return http(im["_sBaseUrl"] + "/" + f, binary=True, limit=1 << 20)
                except OSError:
                    return None
        return None

    def look(self, cat, rec, dry, stats):
        """one mod of the index: its result (item ids / a reason)"""
        mid = rec["_idRow"]
        key = "gb:%d" % mid
        st = cat.state.get(key)
        if st and st.get("modified") == rec.get("_tsDateModified") and (isinstance(st.get("result"), list) or time.time() - st.get("at", 0) < RETRY_AFTER):
            stats[st["reason"] if "reason" in st else "ya en el catalogo"] = stats.get(st.get("reason", "ya en el catalogo"), 0) + 1
            return
        if rec.get("_bHasContentRatings"):
            res = "contenido para adultos"
        elif rec.get("_bIsObsolete"):
            res = "obsoleto"
        else:
            res = None
        prof = None
        if res is None:
            try:
                prof = http("%s/Mod/%d/ProfilePage" % (GB, mid))
            except OSError as e:
                res = "sin respuesta de GameBanana (%s)" % (getattr(e, "code", "") or "red")
        if res is None:
            ok, why = license_ok(prof)
            if not ok:
                res = why
        if res is None and adult(prof):
            res = "contenido para adultos"
        files = [f for f in (prof or {}).get("_aFiles") or [] if not f.get("_bIsArchived")] if res is None else []
        if res is None and not files:
            res = "sin archivos"
        if res is None and any(f.get("_sAvResult") not in (None, "clean") for f in files):
            res = "el antivirus de GameBanana lo marco"
        if res is None:
            f = max(files, key=lambda x: x.get("_tsDateAdded", 0))
            try:
                listing = http("%s/File/%d/RawFileList" % (GB, f["_idRow"]), binary=True, limit=4 << 20).decode("utf-8", "replace").split("\n")
            except OSError:
                listing = None
            if listing is not None:
                c = classify([x for x in listing if x.strip()])
                if isinstance(c, str):
                    res = c
            if res is None and dry:
                res = ["seco"]
            elif res is None:
                if f.get("_nFilesize", 0) > MAX_ARCHIVE:
                    res = "archivo demasiado grande"
                else:
                    try:
                        blob = http(f["_sDownloadUrl"], binary=True)
                    except (OSError, ValueError):
                        blob = None
                    if blob is None:
                        res = "no se pudo bajar"
                    elif f.get("_sMd5Checksum") and hashlib.md5(blob).hexdigest() != f["_sMd5Checksum"]:
                        res = "descarga danada"
                    else:
                        sub = prof.get("_aSubmitter") or {}
                        meta = {"name": (prof.get("_sName") or "Skin")[:40], "author": (sub.get("_sName") or "?")[:32],
                                "link": "https://gamebanana.com/mods/%d" % mid,
                                "rarity": rarity_of(prof.get("_nLikeCount") or 0, prof.get("_nDownloadCount") or 0), "license": why}
                        res = import_archive(cat, "gamebanana", mid, f.get("_sFile", ""), blob, meta, self.thumb(rec))
        reason = res if isinstance(res, str) else None
        stats[reason or ("pasa" if dry else "importado")] = stats.get(reason or ("pasa" if dry else "importado"), 0) + 1
        if not dry or reason:
            cat.state[key] = {"at": int(time.time()), "modified": rec.get("_tsDateModified"), "name": rec.get("_sName", "")[:60],
                              **({"reason": reason} if reason else {"result": res})}

    def run(self, cat, dry, limit, stats):
        n = 0
        for rec in self.pages(limit):
            try:
                self.look(cat, rec, dry, stats)
            except Exception as e:                   # noqa: BLE001 (one broken mod never stops the run)
                log("gamebanana %s: %r" % (rec.get("_idRow"), e))
                stats["error"] = stats.get("error", 0) + 1
            n += 1
            if n % 50 == 0:
                cat.save()
                log("gamebanana: %d mods looked at: %s" % (n, summary(stats)))
        cat.save()


class Inbox:
    """~/tienda/entrada/<x>.zip with <x>.txt: "author | link | name" (name optional). Done ones move to entrada/hecho/."""
    name = "inbox"

    def run(self, cat, dry, limit, stats):
        d = os.path.join(cat.root, "entrada")
        for fn in sorted(os.listdir(d)):
            p = os.path.join(d, fn)
            if not os.path.isfile(p) or fn.endswith(".txt") or fn.endswith(".motivo"):
                continue
            base = os.path.splitext(fn)[0]
            try:
                with open(os.path.join(d, base + ".txt"), encoding="utf-8") as f:
                    parts = [x.strip() for x in f.readline().split("|")]
            except OSError:
                parts = []
            if len(parts) < 2 or not parts[0] or not parts[1].startswith("http"):
                res = "falta %s.txt con: autor | link | nombre" % base
            else:
                with open(p, "rb") as f:
                    blob = f.read(MAX_ARCHIVE + 1)
                meta = {"name": (parts[2] if len(parts) > 2 and parts[2] else base)[:40], "author": parts[0][:32], "link": parts[1][:120],
                        "rarity": parts[3] if len(parts) > 3 and parts[3] in ("comun", "rara", "epica", "legendaria") else "rara", "license": "a mano"}
                thumb = None
                for ext in (".jpg", ".jpeg"):
                    if os.path.exists(os.path.join(d, base + ext)):
                        with open(os.path.join(d, base + ext), "rb") as f:
                            thumb = f.read(1 << 20)
                res = "demasiado grande" if len(blob) > MAX_ARCHIVE else ["seco"] if dry else import_archive(cat, "inbox", base, fn, blob, meta, thumb)
            reason = res if isinstance(res, str) else None
            stats[reason or "importado"] = stats.get(reason or "importado", 0) + 1
            if dry:
                continue
            if reason:
                with open(os.path.join(d, base + ".motivo"), "w", encoding="utf-8") as f:
                    f.write(reason + "\n")
                log("inbox %s: %s" % (fn, reason))
            else:
                for x in os.listdir(d):
                    if os.path.splitext(x)[0] == base and os.path.isfile(os.path.join(d, x)):
                        os.replace(os.path.join(d, x), os.path.join(d, "hecho", x))
                log("inbox %s: items %s" % (fn, res))
        cat.save()


SOURCES = {"gamebanana": GameBanana, "inbox": Inbox}


def summary(stats):
    return ", ".join("%s %d" % (k, v) for k, v in sorted(stats.items(), key=lambda x: -x[1]))


def main(argv=None):
    global ROOT
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("cmd", choices=("dry", "run", "inbox", "stats"))
    ap.add_argument("--limit", type=int, default=0, help="at most this many GameBanana mods (0: all)")
    ap.add_argument("--root", default=os.path.expanduser("~/tienda"))
    ap.add_argument("--strict", action="store_true", help="only mods whose checklist says yes to redistributing")
    a = ap.parse_args(argv)
    global STRICT
    ROOT, STRICT = a.root, a.strict
    os.makedirs(ROOT, exist_ok=True)
    cat = Catalog(ROOT)
    if a.cmd == "stats":
        by = {}
        for it in cat.cat["items"]:
            for k in ("fighter", "rarity", "source"):
                by.setdefault(k, {}).setdefault(it.get(k), 0)
                by[k][it.get(k)] += 1
        print("%d items" % len(cat.cat["items"]))
        for k, v in by.items():
            print(k + ":", ", ".join("%s %d" % x for x in sorted(v.items(), key=lambda x: -x[1])))
        reasons = {}
        for s in cat.state.values():
            if "reason" in s:
                reasons[s["reason"]] = reasons.get(s["reason"], 0) + 1
        print("refused:", summary(reasons))
        return 0
    stats = {}
    t0 = time.time()
    names = ["inbox"] if a.cmd == "inbox" else ["gamebanana", "inbox"]
    for n in names:
        SOURCES[n]().run(cat, a.cmd == "dry", a.limit, stats)
    log("%s done in %d s: %s" % (a.cmd, time.time() - t0, summary(stats)))
    if a.cmd == "dry":
        with open(os.path.join(ROOT, "seco.json"), "w", encoding="utf-8") as f:
            json.dump({"at": int(time.time()), "stats": stats}, f, ensure_ascii=False, indent=1)
    return 0


ROOT = os.path.expanduser("~/tienda")
if __name__ == "__main__":
    sys.exit(main())
