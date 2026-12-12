# Build de Switch 2 (homebrew con kaiHEN)

El build de Switch 1 no cambia: mismos comandos, misma `export/release/switch`, mismas versiones publicadas. El de
Switch 2 es un objetivo aparte, para probar el port en una Switch 2 con kaiHEN (solo firmware 23.0.1). No se publica.

## Compilar

```
tools/nx-tools/switch2/build_switch2.sh
```

Resultado: `~/switch-builds/switch2/Funkin-s2/export/release/switch/bin/Funkin-sd.nro`, el build **sin assets** igual que
las versiones de Switch 1 (`-DNX_SD_ASSETS` + `package_sd_build.py`): lee los assets de
`sdmc:/switch/Friday-Night-Funkin/assets/` y, si faltan, ofrece descargarlos. `ASSETS=<carpeta>` escribe además los assets
oficiales de esta versión en esa carpeta (`sync_sd_assets.py`), para copiarlos a la SD. `SWITCH2_DIR` cambia la carpeta
`~/switch-builds/switch2`; `JOBS`, los hilos de compilación (4 por defecto).

Qué hace:

1. **Copia aparte.** lime escribe en la misma `export/release/switch` y en las mismas cachés de objetos que el build de
   Switch 1, así que el de Switch 2 se compila en una copia del repositorio, `$SWITCH2_DIR/Funkin-s2` (copia reflink la
   primera vez, con `.haxelib` y los submódulos). Después la copia sigue la rama actual del repositorio con
   `git pull --ff-only`: **haz commit antes** de lo que el build de Switch 2 tenga que llevar.
2. **Plantilla de lime.** Solo en la copia, `.haxelib/lime/git/templates/switch/MakeFileNRO` enlaza `-lounce_core` en
   vez de `-lnx`: libounce con el malloc de newlib, sobre el que trabaja `NXLargeHeap` (la `-lounce` completa trae su
   propio malloc y el enlace falla con `multiple definition of _malloc_r`).
3. **Herramientas.** `tools/nx-tools/switch2/make_overlay.sh` crea una vez un devkitPro superpuesto en
   `$SWITCH2_DIR/devkitpro` sin tocar `/opt/devkitpro`: libounce y OunceVK (EGL/GL/Vulkan) copiados de la imagen de
   [ounce-devkit](https://github.com/ouncebrew/ounce-devkit), `gcc`/`g++`/`cpp`/`c++` que añaden `-D__SWITCH2__`,
   `libnx.a` = `libounce_core.a`, y enlaces a devkitPro para el compilador, las herramientas y los demás portlibs.
4. **Comprobación.** El script falla si el NRO no es de Switch 2: tiene que dibujar con Zink (OpenGL sobre la GPU de la
   Switch 2 vía OunceVK) y no llevar nada del Mesa de Switch 1 (`nvc0`).

El build público lleva su versión y el repositorio de actualizaciones (`release.txt`, como el de Switch 1), y se publica
como `Funkin-Switch2.nro`. Su actualizador (`NXUpdater`) descarga solo ese archivo: una Switch 1 nunca baja el build de
Switch 2 ni al revés, y una versión publicada sin `Funkin-Switch2.nro` no ofrece nada en Switch 2. El build de pruebas
(`DEV=1`) no tiene versión y no se actualiza. El ASTC nativo solo se usa si el driver anuncia
`GL_KHR_texture_compression_astc_ldr`; si no, se descomprime como en Switch 1.

## Requisitos

- devkitPro con devkitA64 en `/opt/devkitpro` (igual que para Switch 1).
- podman y la imagen de ounce-devkit: `git clone https://github.com/ouncebrew/ounce-devkit && podman build -t
  ounce-devkit ounce-devkit`. **No** instales el repositorio `[ounce]` de pacman en el sistema: OunceVK reemplaza el
  `switch-mesa` de devkitPro y rompería el build de Switch 1.
- Para actualizar libounce / OunceVK: rehacer la imagen (`podman build --pull --no-cache -t ounce-devkit ounce-devkit`)
  y volver a correr `make_overlay.sh`.

## En la consola

`Funkin-sd.nro` va como `sdmc:/switch/Friday-Night-Funkin/Funkin.nro` y los assets en `sdmc:/switch/Friday-Night-Funkin/assets/`
(igual que en Switch 1). Arranca kaiHEN, abre un juego nativo
manteniendo **R** (desde la segunda vez se abre hbmenu) y elige Funkin.
