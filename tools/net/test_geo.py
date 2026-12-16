"""geo.py (2026-12-10): only Latin America opens an invitation, VPN / data centre ranges refused, no data = everyone passes"""
import gzip
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import geo as G  # noqa: E402


class GeoTest(unittest.TestCase):
    def test_check(self):
        d = tempfile.mkdtemp()
        self.assertEqual(G.Geo(d, log=lambda *_: None).check("8.8.8.8"), (True, "?", ""))      # (no data: nobody is locked out)
        with gzip.open(os.path.join(d, G.COUNTRY_FILE), "wt", encoding="utf-8") as f:
            f.write("1.0.0.0,1.0.0.255,MX\n1.0.1.0,1.0.1.255,US\n2800:100::,2800:100::ffff,BR\n5.0.0.0,5.255.255.255,HN\n")
        with open(os.path.join(d, "vpn-v4.txt"), "w") as f:
            f.write("5.1.0.0/16\n")
        g = G.Geo(d, log=lambda *_: None)
        self.assertEqual(g.check("1.0.0.7"), (True, "MX", ""))
        self.assertEqual(g.check("1.0.1.7"), (False, "--", "country"))
        self.assertEqual(g.check("2800:100::5"), (True, "BR", ""))
        self.assertEqual(g.check("5.1.2.3"), (False, "HN", "vpn"))
        self.assertEqual(g.check("5.2.2.3"), (True, "HN", ""))
        self.assertEqual(g.check("9.9.9.9"), (False, "?", "country"))           # (unknown: refused)
        self.assertEqual(g.check("::ffff:1.0.0.9"), (True, "MX", ""))
        self.assertEqual(g.check("192.168.1.5")[0], True)
        # (2026-12-16) a provider's range the list calls a data centre: never "vpn"; another country in it is still refused
        with open(os.path.join(d, "vpn-v4.txt"), "w") as f:
            f.write("5.1.0.0/16\n1.0.1.0/24\n")
        with open(os.path.join(d, G.RANGES_FILE), "w") as f:
            f.write("# a provider\n5.1.2.0/24  # homes\n1.0.1.0/24\nnot a range\n")
        g = G.Geo(d, log=lambda *_: None)
        self.assertEqual(g.check("5.1.2.3"), (True, "HN", ""))
        self.assertEqual(g.check("5.1.3.3"), (False, "HN", "vpn"))
        self.assertEqual(g.check("1.0.1.7"), (False, "--", "country"))


if __name__ == "__main__":
    unittest.main()
