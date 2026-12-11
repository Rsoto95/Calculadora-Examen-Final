#!/bin/sh
# (2026-12-10) the data of geo.py: DB-IP Lite countries (monthly, CC BY 4.0) and X4BNet's VPN / data centre lists
# (CC BY-SA 4.0), into ./geo beside alta.py. Weekly from cron; a failed download keeps the old file.
set -u
D="$(dirname "$0")/geo"; mkdir -p "$D"; cd "$D" || exit 1
get() { curl -fsSL --max-time 300 -o "$2.new" "$1" && [ -s "$2.new" ] && mv -f "$2.new" "$2" && echo "geo: $2 ok" || { rm -f "$2.new"; echo "geo: $2 FAILED (kept the old one)"; }; }
M=$(date -u +%Y-%m); P=$(date -u -d "$(date -u +%Y-%m-15) -1 month" +%Y-%m 2>/dev/null || echo "$M")
get "https://download.db-ip.com/free/dbip-country-lite-$M.csv.gz" dbip-country-lite.csv.gz || true
[ -s dbip-country-lite.csv.gz ] || get "https://download.db-ip.com/free/dbip-country-lite-$P.csv.gz" dbip-country-lite.csv.gz
B=https://raw.githubusercontent.com/X4BNet/lists_vpn/main/output
get "$B/vpn/ipv4.txt" vpn-v4.txt; get "$B/vpn/ipv6.txt" vpn-v6.txt
get "$B/datacenter/ipv4.txt" datacenter-v4.txt; get "$B/datacenter/ipv6.txt" datacenter-v6.txt
