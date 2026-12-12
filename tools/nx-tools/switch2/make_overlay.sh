#!/bin/bash
# devkitPro "superpuesto" para Switch 2: compila proyectos hechos para el devkitPro de Switch 1 (libnx) sin tocarlos ni
# tocar /opt/devkitpro, para los que no usan el Makefile de libounce directamente (Funkin con lime/hxcpp).
#   - libnx/ y libounce/ apuntan a libounce de ounce-devkit; libnx.a = libounce_core.a (libounce con el malloc de
#     newlib: Funkin trae su propio heap, NXLargeHeap, que reemplaza malloc y choca con el de la libounce completa)
#   - gcc, g++, cpp y c++ llevan -D__SWITCH2__ (lo piden los encabezados de libounce)
#   - portlibs/switch2 (OunceVK: EGL, GL, Vulkan) sale de la imagen; portlibs/switch y el compilador, de /opt/devkitpro
# libounce y portlibs-switch2 se copian de la imagen ounce-devkit (github.com/ouncebrew/ounce-devkit): rehacer la
# imagen y volver a correr este script actualiza el superpuesto a la última versión publicada.
#   ./make_overlay.sh [destino=~/switch-builds/switch2]     crea <destino>/dkp-ounce y <destino>/devkitpro
# Uso:  export DEVKITPRO=<destino>/devkitpro DEVKITA64=<destino>/devkitpro/devkitA64
#       export PATH=$DEVKITPRO/devkitA64/bin:$DEVKITPRO/tools/bin:$PATH
set -euo pipefail
DEST=${1:-$HOME/switch-builds/switch2}
IMG=${OUNCE_IMAGE:-localhost/ounce-devkit:latest}
SYS=/opt/devkitpro
[ -x "$SYS/devkitA64/bin/aarch64-none-elf-gcc" ] || { echo "falta devkitPro (devkitA64) en $SYS"; exit 1; }
podman image exists "$IMG" || { echo "falta la imagen $IMG: podman build -t ounce-devkit ~/switch-builds/switch2/ounce-devkit"; exit 1; }

O=$DEST/dkp-ounce; D=$DEST/devkitpro
rm -rf "$O.tmp" && mkdir -p "$O.tmp"
c=$(podman create "$IMG")
trap 'podman rm -f "$c" >/dev/null' EXIT
podman cp "$c:/opt/devkitpro/libounce" "$O.tmp/libounce"
podman cp "$c:/opt/devkitpro/portlibs/switch2" "$O.tmp/portlibs-switch2"
podman cp "$c:/opt/devkitpro/switch2vars.sh" "$O.tmp/switch2vars.sh"
rm -rf "$O" && mv "$O.tmp" "$O"

rm -rf "$D" && mkdir -p "$D/devkitA64/bin" "$D/libnx/lib" "$D/libounce/lib" "$D/portlibs"
for f in cmake examples licenses tools; do ln -s "$SYS/$f" "$D/$f"; done
for f in "$SYS"/devkitA64/*; do [ "$(basename "$f")" = bin ] || ln -s "$f" "$D/devkitA64/"; done
for f in "$SYS"/devkitA64/bin/*; do ln -s "$f" "$D/devkitA64/bin/"; done
for t in gcc g++ cpp c++; do
  rm "$D/devkitA64/bin/aarch64-none-elf-$t"
  printf '#!/bin/sh\n# Switch 2 (libounce): the headers need __SWITCH2__\nexec %s/devkitA64/bin/aarch64-none-elf-%s -D__SWITCH2__ "$@"\n' \
    "$SYS" "$t" > "$D/devkitA64/bin/aarch64-none-elf-$t"
  chmod +x "$D/devkitA64/bin/aarch64-none-elf-$t"
done
ln -s "$SYS/portlibs/switch" "$D/portlibs/switch"
ln -s "$O/portlibs-switch2" "$D/portlibs/switch2"
# libounce/: todo de la imagen, menos libnx.a / libnxd.a, que pasan a libounce_core (malloc de newlib)
for f in "$O"/libounce/*; do [ "$(basename "$f")" = lib ] || ln -s "$f" "$D/libounce/"; done
for f in "$O"/libounce/lib/*; do ln -s "$f" "$D/libounce/lib/"; ln -s "$f" "$D/libnx/lib/"; done
for d in "$D/libounce/lib" "$D/libnx/lib"; do
  rm -f "$d/libnx.a" "$d/libnxd.a"
  echo 'INPUT(libounce_core.a)' > "$d/libnx.a"
  echo 'INPUT(libounce_cored.a)' > "$d/libnxd.a"
done
# libnx/: los archivos de libounce con los nombres de libnx; switch_rules incluye las reglas de Switch 2
for f in default_icon.jpg include switch2_cpu.mk switch.ld switch_shared.specs switch.specs; do
  ln -s "$O/libounce/$f" "$D/libnx/$f"
done
printf '# Overlay: a libnx Makefile that includes $(DEVKITPRO)/libnx/switch_rules builds for Switch 2 with libounce\ninclude $(DEVKITPRO)/libounce/switch2_rules\n' \
  > "$D/libnx/switch_rules"
echo "superpuesto listo: DEVKITPRO=$D  (libounce de $IMG)"
