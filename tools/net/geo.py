"""(2026-12-10, owner: "solo ips de latam sean permitidas ... y hay que pensar como evitar vpns") who may open an invitation:
an IP of a Latin American country (DB-IP Lite country database, CC BY 4.0: https://db-ip.com) that is not on a VPN or data
centre list (X4BNet lists_vpn, built from the IPLocate ASN database, CC BY-SA 4.0). Commercial VPNs and proxies leave from
data centres; homes and phones do not. A VPN on a home line, or a friend's PC, still gets through: nothing stops that fully.
The files are fetched by geo_update.sh (weekly, on the mini PC) into geo/ beside alta.py and read again when they change.
With no data at all the check lets everyone through (and says so in the log) instead of locking the club out."""
import bisect
import csv
import gzip
import ipaddress
import os
import threading
import time

LATAM = frozenset("MX GT BZ SV HN NI CR PA CU DO HT PR CO VE EC PE BO CL AR UY PY BR GY SR GF".split())
COUNTRY_FILE = "dbip-country-lite.csv.gz"
TAILNET = ipaddress.ip_network("100.64.0.0/10")
BLOCK_FILES = ("vpn-v4.txt", "vpn-v6.txt", "datacenter-v4.txt", "datacenter-v6.txt")
# (2026-12-15, owner: a friend in Norway) countries let in besides Latin America: one two-letter code a line (# comments),
# read with the other files (within the hour; at once when alta starts). An invitation is still needed and VPNs still stop.
ALLOW_FILE = "allow_countries.txt"
# (2026-12-16, a guest in Guatemala was told "Apaga tu VPN" with none on: the list calls his provider's ranges, UFINET
# Guatemala and Infinitum, data centres) ranges of home / business providers the lists get wrong: one network a line
# (181.78.48.0/22, # comments). An address in one is never "vpn"; its country is still checked.
RANGES_FILE = "allow_ranges.txt"


def _ip(s):
    a = ipaddress.ip_address(s.strip())
    if a.version == 6 and a.ipv4_mapped:
        a = a.ipv4_mapped
    return a


class Ranges:
    """sorted, merged intervals [start, end] of one IP version, each with a value; bisect finds an address"""

    def __init__(self):
        self.st, self.en, self.val = [], [], []

    def add(self, a, b, v):
        if self.en and v == self.val[-1] and a <= self.en[-1] + 1:
            self.en[-1] = max(self.en[-1], b)
            return
        self.st.append(a); self.en.append(b); self.val.append(v)

    def find(self, x):
        i = bisect.bisect_right(self.st, x) - 1
        return self.val[i] if i >= 0 and x <= self.en[i] else None


class Geo:
    def __init__(self, folder, log=print):
        self.dir, self.log = folder, log
        self.lock = threading.Lock()
        self.stamp = None
        self.country = {4: Ranges(), 6: Ranges()}
        self.block = {4: Ranges(), 6: Ranges()}
        self.ready = False
        self.allowed = LATAM
        self.homes = []
        self.reload()
        threading.Thread(target=self._keep_fresh, daemon=True).start()

    def _keep_fresh(self):
        """the weekly new files are read here (about 20 s), never while a visitor waits"""
        while True:
            time.sleep(3600)
            try:
                self.reload()
            except Exception as e:      # (never stops alta)
                self.log("geo: reload failed: %r" % (e,))

    def _stamp(self):
        out = []
        for f in (COUNTRY_FILE,) + BLOCK_FILES + (ALLOW_FILE, RANGES_FILE):
            try:
                out.append(os.path.getmtime(os.path.join(self.dir, f)))
            except OSError:
                out.append(None)
        return tuple(out)

    def reload(self):
        st = self._stamp()
        if st == self.stamp:
            return
        extra = set()
        try:
            with open(os.path.join(self.dir, ALLOW_FILE), encoding="utf-8") as f:
                for ln in f:
                    ln = ln.split("#")[0].strip().upper()
                    if len(ln) == 2 and ln.isalpha():
                        extra.add(ln)
        except OSError:
            pass
        allowed = LATAM | frozenset(extra)
        country = {4: Ranges(), 6: Ranges()}
        nrows = 0
        try:        # (DB-IP's file is sorted: IPv4 then IPv6. Only "which Latin American country, or none" is kept: few ranges)
            with gzip.open(os.path.join(self.dir, COUNTRY_FILE), "rt", encoding="utf-8", newline="") as f:
                for r in csv.reader(f):
                    if len(r) >= 3:
                        try:
                            a, b = _ip(r[0]), _ip(r[1])
                        except ValueError:
                            continue
                        c = r[2].strip().upper()
                        country[a.version].add(int(a), int(b), c if c in allowed else "--")
                        nrows += 1
        except OSError:
            nrows = 0
        block = {4: Ranges(), 6: Ranges()}
        nets = []
        for fn in BLOCK_FILES:
            try:
                with open(os.path.join(self.dir, fn), encoding="utf-8") as f:
                    for ln in f:
                        ln = ln.split("#")[0].strip()
                        if ln:
                            try:
                                n = ipaddress.ip_network(ln, strict=False)
                            except ValueError:
                                continue
                            nets.append((n.version, int(n.network_address), int(n.broadcast_address)))
            except OSError:
                pass
        nets.sort()
        for v, a, b in nets:
            block[v].add(a, b, True)
        homes = []
        try:
            with open(os.path.join(self.dir, RANGES_FILE), encoding="utf-8") as f:
                for ln in f:
                    ln = ln.split("#")[0].strip()
                    if ln:
                        try:
                            homes.append(ipaddress.ip_network(ln, strict=False))
                        except ValueError:
                            continue
        except OSError:
            pass
        with self.lock:
            self.country, self.block, self.stamp, self.allowed, self.homes = country, block, st, allowed, homes
            self.ready = nrows > 0
        self.log("geo: %d country ranges, %d VPN / data centre ranges%s%s" % (
            len(country[4].st) + len(country[6].st), len(block[4].st) + len(block[6].st), "" if nrows else " (NO COUNTRY DATA: everyone passes)",
            ("; also let in: " + " ".join(sorted(extra)) if extra else "") + ("; %d provider range(s) never VPN" % len(homes) if homes else "")))

    def check(self, addr):
        """(ok, country, why): why is '' when ok, else 'country' or 'vpn'"""
        try:
            a = _ip(addr)
        except ValueError:
            return (not self.ready), "?", "" if not self.ready else "country"
        if a.is_private or a.is_loopback or (a.version == 4 and a in TAILNET):      # (the owner's own devices: the tailnet)
            return True, "LAN", ""
        with self.lock:
            if not self.ready:
                return True, "?", ""
            c = self.country[a.version].find(int(a)) or "?"          # ("--": a country outside Latin America)
            vpn = bool(self.block[a.version].find(int(a))) and not any(a.version == n.version and a in n for n in self.homes)
        if c not in self.allowed:
            return False, c, "country"
        if vpn:
            return False, c, "vpn"
        return True, c, ""
