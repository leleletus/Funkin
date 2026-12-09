#!/usr/bin/env bash
# Rebuilds the whole 3DS version from the official game files in the assets submodule, in one go:
#
#   3ds/tools/build_all.sh            # convert every week + variations, compile
#   3ds/tools/build_all.sh --test     # ... and run the screen tour in Azahar
#   SONGS=tutorial,bopeebo 3ds/tools/build_all.sh   # a few songs only (faster)
#   CLEAN=1 3ds/tools/build_all.sh    # re-encode all audio and video too (otherwise only what changed)
#
# After updating the game (new assets submodule commit), running this again regenerates everything; nothing of
# The Funkin' Crew's is committed. Output: 3ds/funkin3ds.3dsx and 3ds/build-data/funkin3ds/ (copy both to sdmc:/3ds/).
set -euo pipefail
HERE=$(cd "$(dirname "$0")/.." && pwd)
ROOT=$(cd "$HERE/.." && pwd)
python3 -I "$ROOT/3ds/tools/convert_assets.py" --songs "${SONGS:-weeks}" ${CLEAN:+--clean}
make -C "$HERE" -j"$(nproc)"
echo "[build-all] $(du -sh "$HERE/build-data/funkin3ds" | cut -f1) of data, $(du -h "$HERE/funkin3ds.3dsx" | cut -f1) executable"
if [ "${1:-}" = "--test" ]; then
  "$HERE/tools/run_azahar_test.sh" tour 3 160
fi
