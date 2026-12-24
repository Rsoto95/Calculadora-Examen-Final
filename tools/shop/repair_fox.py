"""Repair shop item 3480 on the catalog host while import and sync are paused."""
import argparse
import json
from pathlib import Path
import time

from importer import FOX_3480, FOX_MESH, fox_purple_mesh, pack_files, sha256_hex
from shop import unpack_files

BASE = "2d100fc2de42454f7c0a1bff6ac596722fda5bdb73aad1df3ed1029b950bf538"
FIXED = "c5c5283964c9e033c02288452ff1acda74f3ea8a815211d157c16dffe945e068"


def repair(root, rows, original):
    # Locate the matching c00 package by content, independent of shop numbering.
    base = next((r for r in rows if r["sha256"] == BASE), None)
    if base is None:
        raise ValueError("Matching 64 Fox c00 package missing from catalog")
    blob = (root / "items" / ("%d.skn" % base["id"])).read_bytes()
    if sha256_hex(blob) != BASE:
        raise ValueError("Unexpected c00 package contents")
    mesh = dict(unpack_files(blob))[FOX_MESH]
    files = fox_purple_mesh(unpack_files(original), mesh)
    fixed = pack_files(sorted(files))
    if sha256_hex(fixed) != FIXED:
        raise ValueError("Output differs from the verified purple costume")
    return fixed


def migrate(root, apply=False):
    catalog = root / "catalog.json"
    package = root / "items/3480.skn"
    raw = catalog.read_bytes()
    data = json.loads(raw)
    rows = data["items"]
    row, = [r for r in rows if r["id"] == 3480]
    if row["fighter"] != "fox" or row["slot"] != 2 or row["sha256"] not in (FOX_3480, FIXED):
        raise ValueError("Unexpected catalog entry for item 3480")
    blob = package.read_bytes()
    digest = sha256_hex(blob)
    if digest == FIXED:
        if row["sha256"] == FIXED and row["size"] == len(blob):
            return "Already repaired"
        fixed = blob  # Resume after replacing the package but before catalog.json.
    elif digest == FOX_3480:
        fixed = repair(root, rows, blob)
    else:
        raise ValueError("Unexpected item 3480 package contents")
    if not apply:
        return "Verified 64 Fox repair. Pass --apply to update item 3480 and catalog.json"

    backup = root / "fox-3480-backup"
    backup.mkdir(exist_ok=True)
    for path, content, expected in ((package, blob, FOX_3480), (catalog, raw, sha256_hex(raw))):
        saved = backup / path.name
        if not saved.exists() and sha256_hex(content) == expected:
            saved.write_bytes(content)
        if not saved.exists() or sha256_hex(saved.read_bytes()) != expected:
            raise ValueError("Missing or conflicting backup: %s" % saved)

    row.update(size=len(fixed), sha256=FIXED, updated=int(time.time()))
    for path, content in ((package, fixed), (catalog, json.dumps(data, ensure_ascii=False, indent=0).encode())):
        temp = path.with_suffix(".repair.tmp")
        temp.write_bytes(content)
        temp.replace(path)
    return "Repaired item 3480"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--apply", action="store_true")
    args = parser.parse_args()
    print(migrate(args.root, args.apply))
