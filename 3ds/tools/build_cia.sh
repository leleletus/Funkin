#!/usr/bin/env bash
# Installable version for the 3DS HOME Menu (.cia), from the already compiled 3ds/funkin3ds.elf:
#
#   3ds/tools/build_cia.sh          # -> 3ds/funkin3ds.cia
#   3ds/tools/build_cia.sh --qr     # ... and serve it on the local network with a QR code for FBI
#                                   #     (Remote Install > Scan QR Code); Ctrl+C stops the server
#
# The game's data still goes to the SD card (sdmc:/3ds/funkin3ds/: build_all.sh --sd, or deploy_3ds.sh ftp).
# Settings in 3ds/cia.rsf (New 3DS: 804 MHz, L2 cache, 124 MB mode, second core). There is no 3D banner on the HOME
# Menu yet (bannertool is not part of devkitPro); the icon is the Homebrew Launcher one (funkin3ds.smdh).
# Needs makerom; --qr also needs qrencode and python3.
set -euo pipefail
HERE=$(cd "$(dirname "$0")/.." && pwd)
[ -f "$HERE/funkin3ds.elf" ] || make -C "$HERE"
makerom -f cia -o "$HERE/funkin3ds.cia" -elf "$HERE/funkin3ds.elf" -rsf "$HERE/cia.rsf" -icon "$HERE/funkin3ds.smdh" \
  -target t -exefslogo
echo "[cia] $HERE/funkin3ds.cia ($(du -h "$HERE/funkin3ds.cia" | cut -f1))"
if [ "${1:-}" = "--qr" ]; then
  ip=$(ip -4 -o addr show scope global | awk '$2 !~ /^(wg|tun|docker|virbr)/ {sub(/\/.*/, "", $4); print $4; exit}')
  port=${PORT:-8080}
  serve=$(mktemp -d)
  cp "$HERE/funkin3ds.cia" "$serve/"
  url="http://$ip:$port/funkin3ds.cia"
  qrencode -s 8 -o "$HERE/funkin3ds-cia-qr.png" "$url"
  echo "[cia] QR for $url: $HERE/funkin3ds-cia-qr.png (FBI > Remote Install > Scan QR Code)"
  cd "$serve" && exec python3 -m http.server "$port" --bind "$ip"
fi
