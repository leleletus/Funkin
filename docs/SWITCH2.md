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
(`DEV=1`) lleva la versión de la última etiqueta: también avisa de las versiones nuevas, y la pantalla advierte de que la
actualización es la pública, sin las opciones de pruebas (el botplay sigue si está activado en `nx_devtools.cfg`). El ASTC nativo solo se usa si el driver anuncia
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

## Pendientes y próximos pasos (Switch 2)

Estado al 2026-12-12 (build 49 del tracker, `v1.2.0` + `Funkin-Switch2.nro`):

| Pendiente | Estado | Siguiente paso |
| :--- | :--- | :--- |
| Medir Funkin en Switch 2 | Sin medir. Funciona el juego base y el mod vs-sonicexe; Triple Trouble baja al 1 % a 43 FPS, como en Switch 1. | FPS con y sin `cpu_boost=true` (contador del juego o `[PERF]` de la build de pruebas) en Spaghetti y Triple Trouble; decidir si el boost va por defecto. |
| Bajadas en Triple Trouble (también Switch 1) | Sin causa demostrada. | Ver si coinciden con los cambios de personaje (subida de texturas grandes: precargar al empezar la canción) o con el filtro de pantalla completa (cosa del mod; nota para su autor en `~/switch-builds/mods/vs-sonicexe`). |
| Applet de mandos de 8 casillas (INC-73) | Resuelto y visto en Switch 1; mismo código en Switch 2. | Comprobarlo en la Switch 2 con los Joy-Con quitados y puestos. |
| Controles táctiles en portátil | Por evaluar (`docs/SWITCH_FORKS.md`). | Activar el `FunkinHitbox` oficial de V-Slice (hoy solo `#if mobile`) en Switch portátil con una opción en los ajustes de Switch. Vale para Switch 1 y 2. |
| ASTC en Switch 2 | Sin comprobar si el OpenGL de Zink/NVK anuncia `GL_KHR_texture_compression_astc_ldr`. | Mirarlo en `[PERF]` de la build de pruebas; si no está, el juego descomprime (más memoria, funciona). |
| `FULL_GAME` en Switch 2 | No hecho. | Con la build de pruebas (`DEV=1`) y `autotest.cfg`, como en Switch 1. |
| Renderer Vulkan | No previsto a corto plazo. | OpenGL sobre Zink cuesta CPU; un backend Vulkan nativo sería un proyecto grande en lime/OpenFL. Revisar si FunkinCrew publica su motor `bgfx` (`bgfx/public-playtest`), que tiene backend Vulkan. |

Cómo publicar una versión nueva con Switch 2: `python3 tools/nx-tools/publish_release.py vX.Y.Z --switch2` (sube `Funkin.nro` y `Funkin-Switch2.nro` a la misma release; cada consola descarga solo el suyo).
