#!/bin/sh
# Installs (or updates) the SotoCoins shop's catalog maker on the owner's mini PC (2026-12-10). No sudo needed.
#   sh instalar.sh            from a checkout: copies importer.py, shop.py, sync.sh to ~/tienda/codigo and sets crontab:
#       every 15 min          sync.sh (Oracle <-> mini PC)
#       daily 04:10 UTC       importer.py run --limit 600   (the newest GameBanana skins, then the inbox ~/tienda/entrada)
#       Sunday 05:30 UTC      importer.py run               (all of GameBanana: changed mods looked at again)
#       every 10 min          importer.py inbox             (a zip left in ~/tienda/entrada goes in at once)
#       @reboot               sync.sh after 3 min
# The first time: ssh-keygen -t ed25519 -N "" -f ~/.ssh/tienda_oracle, and its .pub in Oracle's /var/lib/tienda/.ssh/authorized_keys
# as: command="/usr/bin/rrsync /var/lib/ssbu-shop",restrict <key>   (tools/shop/README.md)
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
T="$HOME/tienda"
mkdir -p "$T/codigo" "$T/entrada" "$T/bin"
cp "$HERE/importer.py" "$HERE/sync.sh" "$T/codigo/"
cp "$HERE/../net/shop.py" "$T/codigo/"
if [ ! -x "$T/bin/7zz" ]; then                          # (7-Zip's own Linux program: .7z and .rar mods)
    curl -sL -o "$T/bin/7z.tar.xz" https://github.com/ip7z/7zip/releases/download/26.06/7z2606-linux-x64.tar.xz &&
        (cd "$T/bin" && tar xf 7z.tar.xz 7zz && rm -f 7z.tar.xz) || echo "7zz not installed: .7z / .rar mods are skipped"
fi
PY=python3
L="cd $T/codigo &&"
( crontab -l 2>/dev/null | grep -v '# tienda$' ;
  echo "*/15 * * * * sh $T/codigo/sync.sh >/dev/null 2>&1 # tienda"
  echo "10 4 * * * $L flock -n $T/.import.lock $PY importer.py run --limit 600 >/dev/null 2>&1 # tienda"
  echo "30 5 * * 0 $L flock -n $T/.import.lock $PY importer.py run >/dev/null 2>&1 # tienda"
  echo "*/10 * * * * $L flock -n $T/.import.lock $PY importer.py inbox >/dev/null 2>&1 # tienda"
  echo "@reboot sleep 180 && sh $T/codigo/sync.sh >/dev/null 2>&1 # tienda" ) | crontab -
echo "installed in $T; crontab:"
crontab -l | grep '# tienda$'
