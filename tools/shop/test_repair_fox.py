import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import importer
import repair_fox as fox
from shop import pack_files, sha256_hex, unpack_files


class FoxTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.package = self.root / "items/3480.skn"
        self.base = self.root / "items/42.skn"
        self.package.parent.mkdir()
        self.catalog = self.root / "catalog.json"

    def prepare(self, original, base):
        self.package.write_bytes(original)
        self.base.write_bytes(base)
        self.catalog.write_text(json.dumps({"items": [
            dict(id=3480, fighter="fox", slot=2, sha256=fox.FOX_3480, size=len(original)),
            dict(id=42, fighter="fox", slot=0, sha256=fox.BASE, size=len(base)),
        ]}))

    def test_rejects_wrong_input(self):
        self.prepare(b"another item", b"wrong mesh")
        before = self.catalog.read_bytes()
        with self.assertRaisesRegex(ValueError, "3480 package"):
            fox.migrate(self.root, apply=True)
        self.assertEqual(self.package.read_bytes(), b"another item")
        self.assertEqual(self.catalog.read_bytes(), before)
        self.assertFalse((self.root / "fox-3480-backup").exists())

    def test_unrelated_skin_unchanged(self):
        files = [("fighter/fox/model/body/c02/model.numdlb", b"HBSS")]
        self.assertEqual(importer.fox_purple_mesh(files, b"unrelated mesh"), files)

    def test_catalog_update_and_recovery(self):
        old, fixed, base = b"old", b"repaired", b"base"
        with patch.multiple(fox, FOX_3480=sha256_hex(old), FIXED=sha256_hex(fixed),
                            BASE=sha256_hex(base)), patch.object(fox, "repair", return_value=fixed):
            self.check_migration(old, base, fixed)

    def check_migration(self, original, base, fixed):
        self.prepare(original, base)
        before = self.catalog.read_bytes()
        fox.migrate(self.root)
        self.assertEqual(self.catalog.read_bytes(), before)
        self.assertEqual(self.package.read_bytes(), original)
        self.assertFalse((self.root / "fox-3480-backup").exists())
        fox.migrate(self.root, apply=True)
        self.assertEqual(self.package.read_bytes(), fixed)
        backup = self.root / "fox-3480-backup"
        self.assertEqual((backup / "3480.skn").read_bytes(), original)
        self.assertEqual((backup / "catalog.json").read_bytes(), before)
        self.catalog.write_bytes(before)  # interrupted between the two replacements
        fox.migrate(self.root, apply=True)
        item, other = json.loads(self.catalog.read_bytes())["items"]
        self.assertEqual((item["size"], item["sha256"]), (len(fixed), sha256_hex(fixed)))
        self.assertEqual(other, json.loads(before)["items"][1])
        self.assertEqual(self.base.read_bytes(), base)
        self.assertEqual(fox.migrate(self.root, apply=True), "Already repaired")

    @unittest.skipUnless(os.getenv("FOX64_ZIP"), "requires local 64fox.zip")
    def test_original_archive(self):
        path = Path(os.environ["FOX64_ZIP"])
        with zipfile.ZipFile(path) as z:
            _, slots = importer.classify(z.namelist())
            packages = {slot: pack_files(sorted((gp, z.read(ap)) for ap, gp in pairs))
                        for slot, pairs in slots.items()}
        cat = importer.Catalog(str(self.root / "fresh"))
        ids = importer.import_archive(cat, "gamebanana", 174537, path.name, path.read_bytes(),
                                      {"name": "64 Fox"}, None)
        self.assertEqual(len(ids), len(slots))
        for slot, iid in zip(sorted(slots), ids):
            result = (self.root / "fresh/items" / ("%d.skn" % iid)).read_bytes()
            if slot == 2:
                fixed = result
                self.assertEqual(sha256_hex(fixed), fox.FIXED)
                self.assertEqual(len(unpack_files(fixed)), 11)
            else:
                self.assertEqual(result, packages[slot])
        self.check_migration(packages[2], packages[0], fixed)
