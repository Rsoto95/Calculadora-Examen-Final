"""One-time repair of the shop's Gustavo package. Run with the importer and sync paused."""
import argparse
import json
from pathlib import Path
import struct
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "net"))
from shop import pack_files, sha256_hex, unpack_files

ORIGINAL = "dfaeacc235b415875a241ae80d4555fff1eb21e22cb237a7d59428607da8f016"
FIXED = "b8ed2f1c4b5f3b34772c8d7c54d5994403f9ae8a2ff93ed42a1cbef1aaaffbab"
BASE = "fighter/pikmin/model"


def records(data, offset, stride):
    relative, count = struct.unpack_from("<QQ", data, offset)
    for n in range(count):
        yield offset + relative + n * stride


def string_at(data, offset):
    return offset + struct.unpack_from("<Q", data, offset)[0]


def repair(blob):
    if sha256_hex(blob) != ORIGINAL:
        raise ValueError("Expected the original Gustavo package")
    files = dict(unpack_files(blob))
    # The loader can serve meshes with the stock model descriptors. Match their
    # case-sensitive names and subindices in the descriptor, mesh and rigging.
    for part in ("b", "body", "dolfin", "r", "v", "w", "y"):
        prefix = f"{BASE}/{part}/c02/model."
        shape = b"gamemodelShape" if part == "w" else b"GamemodelShape"
        index = 1 if part == "dolfin" else 0
        # SSBH MODL 1.7 entries and MESH 1.10 objects / rigging groups.
        for ext, tables in (("numdlb", [(72, 24)]), ("numshb", [(136, 208), (208, 40)])):
            data = bytearray(files[prefix + ext])
            for offset, stride in tables:
                for row in records(data, offset, stride):
                    if data.startswith(b"pikmin_wing_", string_at(data, row)):
                        continue
                    data.extend(bytes(-len(data) % 8))
                    struct.pack_into("<QQ", data, row, len(data) - row, index)
                    data.extend(shape + b"\0")
                    if part == "body" and ext == "numdlb":
                        material = string_at(data, row + 16)
                        data[material:material + 15] = b"def_pikmin_001\0"
            files[prefix + ext] = bytes(data)

    # Body subindex zero uses def_pikmin_001. Keep existing textures intact.
    for suffix in ("col", "nor", "prm"):
        old = f"skin_pikmin_001_{suffix}"
        new = f"def_pikmin_001_{suffix}"
        data = files[f"{BASE}/body/c02/{old}.nutexb"]
        footer = data[-112:].replace(old.encode(), new.encode() + b"\0")
        files[f"{BASE}/body/c02/{new}.nutexb"] = data[:-112] + footer
    result = pack_files(sorted(files.items()))
    if sha256_hex(result) != FIXED:
        raise ValueError("Output differs from the in-game tested package")
    return result


def migrate(root, apply=False):
    catalog = root / "catalog.json"
    package = root / "items/710.skn"
    raw = catalog.read_bytes()
    items = json.loads(raw)
    row, = [item for item in items["items"] if item["id"] == 710]
    if row["fighter"] != "pikmin" or row["sha256"] not in (ORIGINAL, FIXED):
        raise ValueError("Unexpected catalog entry for 710")
    blob = package.read_bytes()
    # Resume if interrupted between replacing the package and the catalog.
    fixed = blob if sha256_hex(blob) == FIXED else repair(blob)
    if blob == fixed and row["sha256"] == FIXED and row["size"] == len(fixed):
        return "Already repaired"
    if not apply:
        return "Verified repair. Pass --apply to update item 710 and catalog.json"
    backup = root / "gustavo-710-backup"
    backup.mkdir(exist_ok=True)
    for path, original in ((package, blob), (catalog, raw)):
        saved = backup / path.name
        if not saved.exists():
            saved.write_bytes(original)
    if sha256_hex((backup / package.name).read_bytes()) != ORIGINAL:
        raise ValueError("Original package backup missing or invalid")
    row.update(size=len(fixed), sha256=FIXED, updated=int(time.time()))
    for path, content in ((package, fixed), (catalog, json.dumps(items, ensure_ascii=False, indent=0).encode())):
        temp = path.with_suffix(".repair.tmp")
        temp.write_bytes(content)
        temp.replace(path)
    return "Repaired item 710"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--apply", action="store_true")
    args = parser.parse_args()
    print(migrate(args.root, args.apply))
