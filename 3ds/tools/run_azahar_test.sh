#!/usr/bin/env bash
# Runs the 3DS build in Azahar with an autotest and always closes the emulator afterwards.
#
#   3ds/tools/run_azahar_test.sh <song> <difficulty> <seconds>
#   3ds/tools/run_azahar_test.sh tour <seconds per screen> <total seconds>
#   SECONDS_LIMIT=900 3ds/tools/run_azahar_test.sh week <week id> <difficulty>
#   SECONDS_LIMIT=120 3ds/tools/run_azahar_test.sh die <song> <difficulty>    (game over, retry)
#   SHOTS=28,48 3ds/tools/run_azahar_test.sh <song> <difficulty> <seconds>   (also captures at those song seconds:
#                                              ref-<song>-<second>.bmp, to compare with the original game)
#
# The game saves its own screenshots (both screens, BMP) during autotests; with SHOT_DIR set they are copied there.
#
# Copies 3ds/funkin3ds.3dsx and 3ds/build-data/funkin3ds/ to Azahar's SD card, writes autotest.txt, closes any
# Azahar left open, starts it, waits for the SUMMARY line in log.txt (or the timeout), prints the log and closes
# every Azahar process again (the emulator and its AppImage launcher).
set -u
SONG=${1:-bopeebo}
DIFF=${2:-hard}
SECONDS_TO_PLAY=${3:-30}
HERE=$(cd "$(dirname "$0")/.." && pwd)
APPIMAGE=$(ls "$HOME"/Applications/azahar*.AppImage 2>/dev/null | head -1)
SD="$HOME/.local/share/azahar-emu/sdmc/3ds"
LOG="$SD/funkin3ds/log.txt"

emulator_pids() {
  # The emulator (/tmp/.mount_azahar*/AppRun.wrapped) and its launcher (~/Applications/azahar*.AppImage), matched by
  # the program name only: shells whose command text mentions Azahar are never touched.
  for p in $(ps -eo pid=); do
    argv0=$( (tr '\0' '\n' < "/proc/$p/cmdline") 2>/dev/null | head -1)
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
echo "$SONG $DIFF $SECONDS_TO_PLAY ${SHOTS:-}" > "$SD/funkin3ds/autotest.txt"
# SETTINGS="downscroll 1" (lines of settings.txt) tests with preferences changed
[ -n "${SETTINGS:-}" ] && printf "%s\n" "$SETTINGS" > "$SD/funkin3ds/settings.txt"
rm -f "$LOG"

APPIMAGELAUNCHER_DISABLE=1 setsid "$APPIMAGE" "$SD/funkin3ds.3dsx" > /dev/null 2>&1 &
START=$(date +%s)
if [ "$SONG" = "week" ] || [ "$SONG" = "die" ] || [ "$SONG" = "notes" ]; then LIMIT=${SECONDS_LIMIT:-900}; else LIMIT=$((SECONDS_TO_PLAY + 40)); fi
while :; do
  sleep 1
  NOW=$(( $(date +%s) - START ))
  grep -q SUMMARY "$LOG" 2>/dev/null && break
  [ $NOW -ge $LIMIT ] && { echo "[azahar-test] TIMEOUT after ${NOW}s"; break; }
done
close_azahar
if [ -d "$SD/funkin3ds/shots" ] && [ -n "${SHOT_DIR:-}" ]; then
  mkdir -p "$SHOT_DIR" && cp "$SD"/funkin3ds/shots/*.bmp "$SHOT_DIR"/ 2>/dev/null
  echo "[azahar-test] in-game screenshots copied to $SHOT_DIR"
fi
cat "$LOG" 2>/dev/null || echo "[azahar-test] no log written"
LEFT=$(emulator_pids | wc -l)
echo "[azahar-test] Azahar processes left: $LEFT"
