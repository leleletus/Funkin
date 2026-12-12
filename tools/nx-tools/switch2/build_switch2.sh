#!/bin/bash
# Funkin for the Switch 2 (kaiHEN homebrew), next to the Switch 1 build and without touching it. See docs/SWITCH2.md.
#   tools/nx-tools/switch2/build_switch2.sh        -> $SWITCH2_DIR/Funkin-s2/export/release/switch/bin/Funkin-sd.nro
# The asset-less build, as the Switch 1 releases (-DNX_SD_ASSETS + package_sd_build.py): the game reads its assets from
# sdmc:/switch/Friday-Night-Funkin/assets/ and offers to download them when they are missing. No --update-repo, so no
# release.txt and the self-updater never runs (it would fetch the Switch 1 .nro).
#   ASSETS=<folder>  also writes the official assets of this version there (sync_sd_assets.py), to copy to the SD
#   DEV=1            test build (-DNX_DEV_TOOLS): reads nx_devtools.cfg next to the .nro (botplay on R3, test combos)
# The build runs in a separate copy of this repository (Funkin-s2, a reflink copy the first time): lime writes the
# same export/release/switch folder and caches as the Switch 1 build, so building here would replace it. The copy
# follows this repository's committed HEAD (fast-forward only): commit first what the Switch 2 build should have.
# Toolchain: the devkitPro overlay of make_overlay.sh (libounce from the ounce-devkit image, gcc with -D__SWITCH2__,
# libnx.a = libounce_core), and the copy's lime NRO template linking -lounce_core instead of -lnx.
set -eo pipefail
REPO=$(cd "$(dirname "$0")/../../.." && pwd)
S2=${SWITCH2_DIR:-$HOME/switch-builds/switch2}
COPY=$S2/Funkin-s2
BRANCH=$(git -C "$REPO" branch --show-current)
mkdir -p "$S2"

if [ ! -d "$COPY/.git" ]; then
  echo "== first Switch 2 copy: $COPY"
  cp -a --reflink=auto "$REPO" "$COPY"
  rm -rf "$COPY/export"
else
  echo "== $COPY follows $BRANCH of $REPO"
  git -C "$COPY" pull --ff-only "$REPO" "$BRANCH"
  git -C "$COPY" submodule update --init --recursive
fi

T=$COPY/.haxelib/lime/git/templates/switch/MakeFileNRO
# libounce_core = libounce with newlib's malloc, which NXLargeHeap builds on (plain -lounce brings its own malloc)
grep -q -- '-lounce_core' "$T" || sed -i 's/-lbz2 -lnx$/-lbz2 -lounce_core/' "$T"
grep -q -- '-lbz2 -lounce_core' "$T" || { echo "lime's NRO template changed: cannot link libounce_core"; exit 1; }

# hxcpp's garbage collector marks with 2 threads on consoles and 4 on desktop; the Switch 2 has 6 equal cores, so it gets
# the desktop count (same algorithm). Only the copy's hxcpp is changed, the Switch 1 build keeps 2.
for IMMIX in "$COPY"/.haxelib/hxcpp/*/src/hx/gc/Immix.cpp; do
  grep -q '__SWITCH2__' "$IMMIX" || sed -i 's/^  #if defined(HX_MACOS) || defined(HX_WINDOWS) || defined(HX_LINUX)$/  #if defined(HX_MACOS) || defined(HX_WINDOWS) || defined(HX_LINUX) || defined(__SWITCH2__)/' "$IMMIX"
  grep -q 'defined(HX_LINUX) || defined(__SWITCH2__)' "$IMMIX" || { echo "hxcpp's Immix.cpp changed: cannot set the GC threads"; exit 1; }
done

[ -x "$S2/devkitpro/devkitA64/bin/aarch64-none-elf-gcc" ] || bash "$(dirname "$0")/make_overlay.sh" "$S2"
export DEVKITPRO=$S2/devkitpro DEVKITA64=$S2/devkitpro/devkitA64
export PATH=$DEVKITPRO/devkitA64/bin:$DEVKITPRO/tools/bin:$PATH

cd "$COPY"
echo "== lime rebuild switch"; haxelib run lime rebuild switch -release -DHXCPP_COMPILE_THREADS=${JOBS:-4}
echo "== lime build switch";   haxelib run lime build switch -release -DHXCPP_COMPILE_THREADS=${JOBS:-4} -DNX_SD_ASSETS ${DEV:+-DNX_DEV_TOOLS}
echo "== package_sd_build";     python3 tools/nx-tools/package_sd_build.py
NRO=$COPY/export/release/switch/bin/Funkin-sd.nro
[ ! -f "$COPY/export/release/switch/sd-romfs/nx/release.txt" ] || { echo "WRONG: release.txt in the RomFS (self-updater)"; exit 1; }
[ -n "${ASSETS:-}" ] && { echo "== assets -> $ASSETS"; python3 tools/nx-tools/sync_sd_assets.py --dest "$ASSETS"; }
# a Switch 2 NRO draws through OunceVK (Zink over the Switch 2 GPU); nvc0 would mean Switch 1's Mesa got linked
if grep -aq nvc0_ "$NRO" || ! grep -aqi zink "$NRO"; then echo "WRONG: $NRO is not a Switch 2 build"; exit 1; fi
ls -la "$NRO"
echo "FUNKIN_SWITCH2_OK  (on the SD: sdmc:/switch/Friday-Night-Funkin/Funkin.nro + assets/, opened from kaiHEN's hbmenu)"
