#!/usr/bin/env bash
# Testing on a real New 3DS over WiFi, without taking the SD card out:
#
#   3ds/tools/deploy_3ds.sh ftp <console IP>    # copy funkin3ds.3dsx and the data with ftpd (FTP server homebrew, port 5000)
#   3ds/tools/deploy_3ds.sh run <console IP>    # send and start the game with 3dslink (Homebrew Launcher: press Y first)
#   3ds/tools/deploy_3ds.sh logs <console IP>   # fetch sdmc:/3ds/funkin3ds/log.txt (fps, CPU, GPU, memory per second)
#   3ds/tools/deploy_3ds.sh notest <console IP> # remove autotest.txt (back to normal play)
#   3ds/tools/deploy_3ds.sh test <console IP> <song> <difficulty> <seconds>
#                                              # write an autotest.txt (the game plays the song by itself and logs it)
#
# "ftp" sends only files whose size changed since the last copy (a list is kept in 3ds/build-data/.ftp-sent), so
# after the first copy (about 240 MB, several minutes over the console's WiFi) only what changed travels. The console
# also needs sdmc:/3ds/dspfirm.cdc (dumped once with DSP1) for sound. Run the game from the Homebrew Launcher opened
# from a game or app (title takeover) so it gets all the memory, not from the Album.
set -euo pipefail
HERE=$(cd "$(dirname "$0")/.." && pwd)
DATA="$HERE/build-data/funkin3ds"
MODE=${1:?usage: deploy_3ds.sh ftp|run|logs|test <console IP> ...}
IP=${2:?console IP (shown by ftpd, or in the Homebrew Launcher after pressing Y)}
FTP="ftp://$IP:5000"

case "$MODE" in
  ftp)
    sent="$HERE/build-data/.ftp-sent"
    touch "$sent"
    curl -sS --ftp-create-dirs -T "$HERE/funkin3ds.3dsx" "$FTP/3ds/funkin3ds.3dsx"
    count=0
    while IFS= read -r -d '' f; do
      rel=${f#"$DATA/"}
      size=$(stat -c %s "$f")
      if grep -qxF "$rel $size" "$sent"; then continue; fi
      curl -sS --ftp-create-dirs -T "$f" "$FTP/3ds/funkin3ds/$rel"
      grep -vF "$rel " "$sent" > "$sent.tmp" || true
      echo "$rel $size" >> "$sent.tmp"
      mv "$sent.tmp" "$sent"
      count=$((count + 1))
    done < <(find "$DATA" -type f ! -name scores.txt ! -name settings.txt ! -name log.txt ! -name autotest.txt -print0)
    echo "[deploy] $count file(s) sent to $IP"
    ;;
  run)
    "${DEVKITPRO:-/opt/devkitpro}/tools/bin/3dslink" -a "$IP" "$HERE/funkin3ds.3dsx"
    ;;
  logs)
    out="$HERE/build-data/log-$(date +%Y%m%d-%H%M%S).txt"
    curl -sS "$FTP/3ds/funkin3ds/log.txt" -o "$out"
    echo "[deploy] $out"
    grep -E "SUMMARY|enter play|game over|cutscene" "$out" | tail -20 || true
    ;;
  test)
    song=${3:?song id (see songs.txt)}
    diff=${4:-hard}
    secs=${5:-60}
    printf '%s %s %s\n' "$song" "$diff" "$secs" > /tmp/funkin3ds-autotest.txt
    curl -sS -T /tmp/funkin3ds-autotest.txt "$FTP/3ds/funkin3ds/autotest.txt"
    echo "[deploy] autotest written: start the game, it plays $song ($diff) for $secs s, then fetch the logs"
    ;;
  notest)
    # The game keeps autotest.txt: remove it to play normally again.
    curl -sS "$FTP/" -Q "DELE /3ds/funkin3ds/autotest.txt" -o /dev/null && echo "[deploy] autotest removed"
    ;;
  *)
    echo "unknown mode $MODE" >&2
    exit 1
    ;;
esac
