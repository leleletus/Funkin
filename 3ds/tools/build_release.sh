#!/usr/bin/env bash
# Builds the four 3DS files in one go, after updating the code or the game (new assets submodule commit):
#
#   3ds/tools/build_release.sh               # convert the game files, then build all four
#   3ds/tools/build_release.sh --skip-data   # only the code changed: reuse the converted data
#
# Output:
#   3ds/release/public/   funkin3ds.cia, funkin3ds.3dsx
#                         The program alone; it reads the game data from sdmc:/3ds/funkin3ds/. These two go to the
#                         GitHub release (leleletus/Funkin-3DS) and Universal-Updater.
#   3ds/release/private/  funkin3ds-full.cia, funkin3ds-full.3dsx
#                         Everything inside (~330 MB): nothing else to copy to the SD card. They contain The Funkin'
#                         Crew's files, converted: for your own console only, never publish or share them.
#   3ds/release/SHA256SUMS
#
# Needs what build_all.sh and build_cia.sh need (devkitPro 3ds-dev, makerom, Python 3 with Pillow and NumPy, ffmpeg).
set -euo pipefail
HERE=$(cd "$(dirname "$0")/.." && pwd)
OUT="$HERE/release"

if [ "${1:-}" != "--skip-data" ]; then
  python3 -I "$HERE/tools/convert_assets.py" --songs "${SONGS:-weeks}" ${CLEAN:+--clean}
fi
[ -d "$HERE/build-data/funkin3ds" ] || { echo "[release] no converted data: run without --skip-data" >&2; exit 1; }

make -C "$HERE" -j"$(nproc)" >/dev/null
"$HERE/tools/build_cia.sh"
"$HERE/tools/build_cia.sh" --full

mkdir -p "$OUT/public" "$OUT/private"
cp "$HERE/funkin3ds.cia" "$HERE/funkin3ds.3dsx" "$OUT/public/"
cp "$HERE/funkin3ds-full.cia" "$HERE/funkin3ds-full.3dsx" "$OUT/private/"

# The public files must not carry the game data: they are a few hundred KB, the full ones hundreds of MB.
for f in "$OUT"/public/*; do
  size=$(stat -c %s "$f")
  if [ "$size" -gt $((8 * 1024 * 1024)) ]; then
    echo "[release] $f is $size bytes: it contains the game data and must not be published" >&2
    exit 1
  fi
done

(cd "$OUT" && sha256sum public/* private/* > SHA256SUMS)
echo "[release] public (GitHub, Universal-Updater):"
ls -la "$OUT"/public | awk 'NR > 3 {print "  " $5 "  " $9}'
echo "[release] private (your console only, never publish):"
ls -la "$OUT"/private | awk 'NR > 3 {print "  " $5 "  " $9}'
