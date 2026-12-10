#!/bin/sh
# The SotoCoins shop: the mini PC -> Oracle (2026-12-10). Run every 15 min by crontab (instalar.sh). Outbound only (the
# house's double NAT is fine), with a key that can only rsync into /var/lib/ssbu-shop on Oracle (rrsync, user tienda).
#   1. wanted.txt from Oracle: the item files the lobby wants (this week's, next week's, ones a player asked for)
#   2. catalog.json, the pictures and those items to Oracle (the lobby deletes old item files itself: 5 GB, 30 days)
#   3. latido.txt: the time, how many items, the importer's last line (the lobby's owner alerts read it)
T="${TIENDA:-$HOME/tienda}"
HOST="${TIENDA_HOST:-tienda@160.34.219.118}"
SSH="ssh -i $HOME/.ssh/tienda_oracle -o BatchMode=yes -o ConnectTimeout=20 -o StrictHostKeyChecking=accept-new"
cd "$T" || exit 1
exec 9>"$T/.sync.lock"
flock -n 9 || exit 0                                    # (one at a time)
ok=1
rsync -e "$SSH" -q "$HOST:wanted.txt" "$T/wanted.txt.new" 2>/dev/null && mv "$T/wanted.txt.new" "$T/wanted.txt"
: > "$T/.lista"
if [ -f "$T/wanted.txt" ]; then
    while read -r id; do
        case "$id" in *[!0-9]*|'') continue ;; esac
        [ -f "$T/items/$id.skn" ] && echo "items/$id.skn" >> "$T/.lista"
    done < "$T/wanted.txt"
fi
rsync -e "$SSH" -q --chmod=F664,D2775 --timeout=600 catalog.json "$HOST:" || ok=0
rsync -e "$SSH" -q -r --chmod=F664,D2775 --timeout=600 thumbs/ "$HOST:thumbs/" || ok=0
[ -s "$T/.lista" ] && { rsync -e "$SSH" -q --chmod=F664,D2775 --timeout=1800 --files-from="$T/.lista" . "$HOST:" || ok=0; }
n=$(grep -c '"id"' catalog.json 2>/dev/null || echo 0)
last=$(tail -n 1 importer.log 2>/dev/null | cut -c1-300)
newest=$(python3 -c "import json;c=json.load(open('catalog.json'));print(max([i.get('added',0) for i in c['items']]+[0]))" 2>/dev/null || echo 0)
printf '%s %s %s %s\n' "$(date +%s)" "$ok" "$n" "$newest" > "$T/latido.txt"
printf '%s\n' "$last" >> "$T/latido.txt"
rsync -e "$SSH" -q --chmod=F664 latido.txt "$HOST:" || ok=0
echo "$(date -u '+%F %T') sync ok=$ok items=$n wanted=$(wc -l < "$T/.lista")" >> "$T/sync.log"
tail -n 2000 "$T/sync.log" > "$T/sync.log.t" && mv "$T/sync.log.t" "$T/sync.log"
