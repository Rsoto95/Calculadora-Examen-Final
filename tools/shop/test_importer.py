#!/usr/bin/env python3
"""tools/shop/importer.py without the network: the checks, an archive to items, the inbox.  python tools/shop/test_importer.py"""
import io
import json
import os
import sys
import tempfile
import unittest
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import importer as I  # noqa: E402
sys.path.insert(0, os.path.join(HERE, "..", "net"))
import shop as S  # noqa: E402

TEX = b"\0" * 0x200 + b" XNT" + b"\0" * 0x64 + b" XET" + b"\1\0\2\0"
MAT = b"HBSS" + b"\0" * 60
UI = b"BNTX" + b"\0" * 60


def zipped(files):
    b = io.BytesIO()
    with zipfile.ZipFile(b, "w") as z:
        for n, d in files.items():
            z.writestr(n, d)
    return b.getvalue()


class ImporterTest(unittest.TestCase):
    def test_classify(self):
        f, slots = I.classify(["My Mod/fighter/mario/model/body/c04/def_mario_001_col.nutexb", "My Mod/ui/replace/chara/chara_0/chara_0_mario_04.bntx",
                               "My Mod/preview.webp", "My Mod/info.toml", "My Mod/config.json"])
        self.assertEqual((f, sorted(slots)), ("mario", [4]))
        self.assertEqual(I.classify(["fighter/mario/model/body/c08/def_mario_001_col.nutexb"])[1].keys(), {8})   # (an added slot)
        self.assertIn(".nusktb", I.classify(["fighter/mario/model/body/c00/model.nusktb"]))
        self.assertIn("no acepta", I.classify(["fighter/sonic/model/body/c01/bounce col.nutexb", "fighter/sonic/model/body/c01/model.numdlb"]))      # (2026-12-17: a space in a name)
        self.assertIn(".nuanmb", I.classify(["fighter/mario/motion/body/c00/a.nuanmb", "fighter/mario/model/body/c00/x.nutexb"]))
        self.assertIn(".prc", I.classify(["fighter/mario/param/vl.prc", "fighter/mario/model/body/c00/x.nutexb"]))
        self.assertEqual(I.classify(["fighter/mario/model/body/c00/x.nutexb", "fighter/luigi/model/body/c00/x.nutexb"]), "mas de un personaje")
        self.assertEqual(I.classify(["ui/replace/chara/chara_0/chara_0_mario_00.bntx"]), "solo imagenes de menu")
        self.assertIn("opciones", I.classify(["A/fighter/mario/model/body/c00/x.nutexb", "B/fighter/mario/model/body/c00/x.nutexb"]))
        # (2026-12-11) a prop alone is no skin; a prop with the body is; Mii outfits and the trainer are the fighter
        self.assertEqual(I.classify(["fighter/captain/model/bluefalcon/c05/def_bluefalcon_001_col.nutexb"]), "solo accesorios (no cambia al personaje)")
        self.assertEqual(I.classify(["fighter/kirby/model/copy_zelda_cap/c00/a.nutexb", "ui/replace/chara/chara_0/chara_0_kirby_00.bntx"]), "solo accesorios (no cambia al personaje)")
        self.assertEqual(sorted(I.classify(["fighter/fox/model/body/c01/a.nutexb", "fighter/fox/model/blaster/c01/b.nutexb", "fighter/fox/model/blaster/c02/b.nutexb"])[1]), [1])
        self.assertEqual(I.classify(["fighter/miigunner/model/b_sans_m/c00/a.nutexb"])[0], "miigunner")
        self.assertEqual(I.classify(["fighter/ptrainer/model/ptrainer/c03/a.nutexb"])[0], "ptrainer")

    def test_license(self):
        cc = '<a href="http://creativecommons.org/licenses/by-nc-nd/4.0/">'
        self.assertEqual(I.license_ok({"_sLicense": cc, "_aLicenseChecklist": {"ask": ["Redistribute this Mod on other sites"]}}), (True, "cc"))
        self.assertFalse(I.license_ok({"_sLicense": cc, "_aLicenseChecklist": {"no": ["Redistribute this Mod on other sites"]}})[0])
        self.assertFalse(I.license_ok({"_sLicense": cc, "_sText": "<b>Please do not reupload</b>", "_aLicenseChecklist": {}})[0])
        self.assertEqual(I.license_ok({"_aLicenseChecklist": {"yes": ["Redistribute this Mod on other sites"]}}), (True, "permiso"))
        I.STRICT = True
        try:
            self.assertFalse(I.license_ok({"_sLicense": cc, "_aLicenseChecklist": {}})[0])
        finally:
            I.STRICT = False

    def test_archive_to_items_and_inbox(self):
        with tempfile.TemporaryDirectory() as root:
            I.ROOT = root
            cat = I.Catalog(root)
            blob = zipped({"x/fighter/mario/model/body/c01/def_mario_001_col.nutexb": TEX, "x/fighter/mario/model/body/c01/model.numatb": MAT,
                           "x/fighter/mario/model/body/c02/def_mario_001_col.nutexb": TEX + b"2"[:0],
                           "x/ui/replace/chara/chara_0/chara_0_mario_01.bntx": UI})
            ids = I.import_archive(cat, "gamebanana", 1, "m.zip", blob, {"name": "Rojo", "author": "a", "link": "https://x", "rarity": "rara"}, b"jpg")
            self.assertEqual(len(ids), 2)
            files = S.unpack_files(open(os.path.join(root, "items", "%d.skn" % ids[0]), "rb").read())
            self.assertEqual(sorted(p for p, _ in files), ["fighter/mario/model/body/c01/def_mario_001_col.nutexb", "fighter/mario/model/body/c01/model.numatb",
                                                            "ui/replace/chara/chara_0/chara_0_mario_01.bntx"])
            self.assertTrue(os.path.exists(os.path.join(root, "thumbs", "%d.jpg" % ids[0])))
            self.assertEqual(I.import_archive(cat, "gamebanana", 2, "m.zip", zipped({"fighter/mario/model/body/c00/x.nutexb": b"junk" * 100}), {"name": "n", "author": "a", "link": "l", "rarity": "comun"}, None),
                             "archivo danado (x.nutexb)")
            cat.save()
            with open(os.path.join(root, "entrada", "verde.zip"), "wb") as f:
                f.write(zipped({"fighter/mario/model/body/c04/def_mario_001_col.nutexb": TEX}))
            with open(os.path.join(root, "entrada", "verde.txt"), "w") as f:
                f.write("Polar_PT | https://gamebanana.com/mods/352802 | Green Mario\n")
            with open(os.path.join(root, "entrada", "sin.zip"), "wb") as f:
                f.write(b"PK")
            st = {}
            I.Inbox().run(cat, False, 0, st)
            self.assertEqual(st.get("importado"), 1)
            self.assertTrue(os.path.exists(os.path.join(root, "entrada", "hecho", "verde.zip")))
            self.assertTrue(os.path.exists(os.path.join(root, "entrada", "sin.motivo")))
            c = json.load(open(os.path.join(root, "catalog.json"), encoding="utf-8"))
            self.assertEqual([(it["name"], it["author"]) for it in c["items"]][-1], ("Green Mario", "Polar_PT"))
            self.assertEqual(c["items"][0]["name"], "Rojo (2)")


if __name__ == "__main__":
    unittest.main()
