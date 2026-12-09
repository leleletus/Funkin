#!/usr/bin/env bash
# Runs the 3DS build in Azahar with an autotest and always closes the emulator afterwards.
#
#   3ds/tools/run_azahar_test.sh <song> <difficulty> <seconds> [screenshot-at-seconds]
#
# Copies 3ds/funkin3ds.3dsx and 3ds/build-data/funkin3ds/ to Azahar's SD card, writes autotest.txt, closes any
# Azahar left open, starts it, waits for the SUMMARY line in log.txt (or the timeout), prints the log and closes
# every Azahar process again (the emulator and its AppImage launcher).
set -u
SONG=${1:-bopeebo}
DIFF=${2:-hard}
SECONDS_TO_PLAY=${3:-30}
SHOT_AT=${4:-}
HERE=$(cd "$(dirname "$0")/.." && pwd)
APPIMAGE=$(ls "$HOME"/Applications/azahar*.AppImage 2>/dev/null | head -1)
SD="$HOME/.local/share/azahar-emu/sdmc/3ds"
LOG="$SD/funkin3ds/log.txt"

emulator_pids() {
  # The emulator (/tmp/.mount_azahar*/AppRun.wrapped) and its launcher (~/Applications/azahar*.AppImage), matched by
  # the program name only: shells whose command text mentions Azahar are never touched.
  for p in $(ps -eo pid=); do
    argv0=$(tr '\0' '\n' < "/proc/$p/cmdline" 2>/dev/null | head -1)
    case "$argv0" in
      /tmp/.mount_azahar*/AppRun.wrapped | */azahar*.AppImage) echo "$p" ;;
    esac
  done
}

close_azahar() {
  local pids
  pids=$(emulator_pids)
  [ -n "$pids" ] && kill -9 $pids 2>/dev/null
  sleep 1
}

[ -n "$APPIMAGE" ] || { echo "[azahar-test] Azahar AppImage not found in ~/Applications"; exit 1; }
close_azahar
mkdir -p "$SD"
rm -rf "$SD/funkin3ds"
cp -r "$HERE/build-data/funkin3ds" "$SD/" && cp "$HERE/funkin3ds.3dsx" "$SD/" || exit 1
echo "$SONG $DIFF $SECONDS_TO_PLAY" > "$SD/funkin3ds/autotest.txt"
rm -f "$LOG"

APPIMAGELAUNCHER_DISABLE=1 setsid "$APPIMAGE" "$SD/funkin3ds.3dsx" > /dev/null 2>&1 &
START=$(date +%s)
LIMIT=$((SECONDS_TO_PLAY + 40))
SHOT_DONE=0
while :; do
  sleep 1
  NOW=$(( $(date +%s) - START ))
  if [ -n "$SHOT_AT" ] && [ $SHOT_DONE = 0 ] && [ $NOW -ge "$SHOT_AT" ]; then
    spectacle -b -n -f -o "${SHOT_FILE:-/tmp/azahar-shot.png}" >/dev/null 2>&1
    SHOT_DONE=1
  fi
  grep -q SUMMARY "$LOG" 2>/dev/null && break
  [ $NOW -ge $LIMIT ] && { echo "[azahar-test] TIMEOUT after ${NOW}s"; break; }
done
close_azahar
cat "$LOG" 2>/dev/null || echo "[azahar-test] no log written"
LEFT=$(emulator_pids | wc -l)
echo "[azahar-test] Azahar processes left: $LEFT"
