import json
import os
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import repair_gustavo as g


class RepairTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.package = self.root / "items/710.skn"
        self.package.parent.mkdir()
        self.catalog = self.root / "catalog.json"
        self.row = dict(id=710, fighter="pikmin", sha256=g.ORIGINAL, size=6114573)
        self.catalog.write_text(json.dumps({"items": [self.row, {"id": 711}]}))

    def test_refuses_modified_package(self):
        self.package.write_bytes(b"other")
        before = self.catalog.read_bytes()
        with self.assertRaises(ValueError):
            g.migrate(self.root, apply=True)
        self.assertEqual(before, self.catalog.read_bytes())
        self.assertEqual(b"other", self.package.read_bytes())

    @unittest.skipUnless(os.getenv("GUSTAVO_SKN"), "requires local original item 710")
    def test_migration(self):
        original = Path(os.environ["GUSTAVO_SKN"]).read_bytes()
        self.package.write_bytes(original)
        before = self.catalog.read_bytes()
        g.migrate(self.root)
        self.assertEqual(before, self.catalog.read_bytes())
        self.assertEqual(original, self.package.read_bytes())
        g.migrate(self.root, apply=True)
        fixed = self.package.read_bytes()
        self.assertEqual(g.sha256_hex(fixed), g.FIXED)
        self.assertEqual(len(g.unpack_files(fixed)), 67)
        self.assertEqual((self.root / "gustavo-710-backup/710.skn").read_bytes(), original)
        self.catalog.write_bytes(before)
        g.migrate(self.root, apply=True)
        item, other = json.loads(self.catalog.read_bytes())["items"]
        self.assertEqual(other, {"id": 711})
        self.assertEqual((item["size"], item["sha256"]), (len(fixed), g.FIXED))
        self.assertEqual(g.migrate(self.root, apply=True), "Already repaired")
