#!/usr/bin/env bash
# Installable version for the 3DS HOME Menu (.cia):
#
#   3ds/tools/build_cia.sh            # -> 3ds/funkin3ds.cia, reads the game's data from sdmc:/3ds/funkin3ds/
#   3ds/tools/build_cia.sh --full     # -> 3ds/funkin3ds-full.cia with all the data inside (RomFS, ~280 MB):
#                                     #    nothing else to copy, only scores / settings / log.txt go to the SD card
#   ... --qr                          # then serve it on the local network with a QR code for FBI
#                                     # (Remote Install > Scan QR Code); Ctrl+C stops the server
#
# Run build_all.sh first (data and engine). Settings in 3ds/cia.rsf (New 3DS: 804 MHz, L2 cache, 124 MB mode,
# second core; an Old 3DS uses its own normal mode). There is no 3D banner on the HOME Menu yet (bannertool is not
# part of devkitPro); the icon is the Homebrew Launcher one. Needs makerom; --qr also needs qrencode and python3.
set -euo pipefail
HERE=$(cd "$(dirname "$0")/.." && pwd)
FULL=0
QR=0
for arg in "$@"; do
  case "$arg" in
    --full) FULL=1 ;;
    --qr) QR=1 ;;
  esac
done
if [ $FULL = 1 ]; then
  # The engine built with ROMFS_DATA reads its data from romfs: (main.c calls romfsInit).
  make -C "$HERE" TARGET=funkin3ds-full BUILD=build-full ROMFS=build-data/funkin3ds EXTRA_CFLAGS=-DROMFS_DATA >/dev/null
  NAME=funkin3ds-full
  RSF=$(mktemp --suffix=.rsf)
  sed "s|^  # No RomFS: everything is read from the SD card.|  RootPath: $HERE/build-data/funkin3ds|" "$HERE/cia.rsf" > "$RSF"
else
  [ -f "$HERE/funkin3ds.elf" ] || make -C "$HERE"
  NAME=funkin3ds
  RSF="$HERE/cia.rsf"
fi
makerom -f cia -o "$HERE/$NAME.cia" -elf "$HERE/$NAME.elf" -rsf "$RSF" -icon "$HERE/$NAME.smdh" -target t -exefslogo
[ $FULL = 1 ] && rm -f "$RSF"
echo "[cia] $HERE/$NAME.cia ($(du -h "$HERE/$NAME.cia" | cut -f1))"
if [ $QR = 1 ]; then
  ip=$(ip -4 -o addr show scope global | awk '$2 !~ /^(wg|tun|docker|virbr)/ {sub(/\/.*/, "", $4); print $4; exit}')
  port=${PORT:-8080}
  # Only the .cia is reachable: a folder holding a link to it (always the current build, no 300 MB copy).
  serve=$(mktemp -d)
  ln -s "$HERE/$NAME.cia" "$serve/$NAME.cia"
  url="http://$ip:$port/$NAME.cia"
  qrencode -s 8 -o "$HERE/$NAME-cia-qr.png" "$url"
  echo "[cia] QR for $url: $HERE/$NAME-cia-qr.png (FBI > Remote Install > Scan QR Code)"
  cd "$serve" && exec python3 -m http.server "$port" --bind "$ip"
fi
