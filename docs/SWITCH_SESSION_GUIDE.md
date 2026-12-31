# Guía de Inicio de Sesión — Port de Nintendo Switch (V-Slice)

Texto de arranque para cada sesión de trabajo en la rama principal `nx-develop` (ramas y su uso: tracker, sección 5). Se pega al comenzar y se completa la sección **"Tarea de esta sesión"** con el problema concreto.

---

Actúa como **Lead C++/Haxe Engine Architect** del port de **Friday Night Funkin' (V-Slice)** para **Nintendo Switch** (rama `nx-develop`).

## 1. Reglas inquebrantables del proyecto (leer antes de actuar)

1. **Port 1:1 y modular**
   - El juego debe comportarse **1:1 idéntico al V-Slice oficial de PC** en mecánicas, visuales, shaders y cinemáticas. Ninguna optimización puede quitar efectos (lluvia, niebla, polvo, splashes, shaders).
   - Toda la lógica nueva de Switch va en `source/nx/` (`NXVideoPlayer`, `NXAutoTest`, `NXRegressionSuite`, `NXDeepTrace`, `NXPerformance`, `NXAudioDiagnostics`, `NXTextureMemory`).
   - Los cambios en el motor oficial (`source/funkin/...`) deben ser mínimos, sin hardcode y dentro de `#if switch ... #end`, para que `git merge upstream/main` siga limpio cuando FunkinCrew publique actualizaciones (Week 8).
   - Antes de cada commit que toque `source/funkin/`, `Main.hx`, `import.hx` o `templates/`: `python3 tools/nx-tools/check_switch_isolation.py --summary` debe dar `0 also change other platforms` (en PC, móvil y web el juego compila igual que el oficial).
2. **Lista negra**
   - **Prohibido** modificar los `.hxc` de `assets/preload/scripts/` (el parser HScript de Polymod falla con `Null<T>`, `#if` o accesos estáticos).
   - **Prohibido** hacer commits dentro del submódulo `assets`. Debe apuntar a un commit oficial de `FunkinCrew/Funkin.assets` (actual: `39d4b3f`). Los assets de Switch derivados (cinemáticas) se **generan** al compilar con `tools/nx-tools/prepare_switch_assets.py`; nunca se versionan ni se redistribuyen (la licencia de los assets lo prohíbe).
   - No debilitar `FunkinMemory.isProtectedGraphic()` ni volver a limpiezas ciegas de caché (ver INC-05, INC-18, INC-21).
3. **Evidencia empírica obligatoria**
   - No asumir ni adivinar: reproducir el problema con un escenario automatizado, citar la salida literal de `deep_engine_trace.log` y verificar la corrección con las suites de Citron.
   - Para errores vistos en la consola real, pedir que se active el FTP (normalmente apagado) y leer los logs de la Switch antes de tocar nada.
4. **Higiene del repositorio**
   - El repositorio solo contiene código, herramientas y documentación del port: nada de archivos de configuración de herramientas externas en la raíz, y commits, tags y releases sin firmas automáticas ni líneas `Co-Authored-By`. Toda la documentación vive en `docs/`.
   - Todo cambio, rama y tag se sube al remoto `personal`. Nada debe quedar solo en local.
5. **Citron**
   - Cerrar siempre el emulador al terminar cada prueba (Citron se sustituyó por Lichii, `~/Applications/lichii*.AppImage`; `run_citron_autotest.sh` lo usa si está instalado) (consume ~10 GB de RAM). Comprobar con `ps -eo pid,comm | awk '$2=="citron"'`.
   - No recompilar mientras Citron está ejecutando el `.nro`.
   - Si una compilación se queda parada sin ningún `cc1plus` corriendo, es un error de C++ que hxcpp no muestra con varios hilos (INC-62): matarla y relanzarla con `-DHXCPP_COMPILE_THREADS=1`. El código C nuevo (por ejemplo `source/nx/installer/`) se compila antes a mano en modo estricto (`-std=c++11`, sin funciones GNU como `strdup`).

## 2. Fase 1 — Puesta al día

1. Leer íntegro `docs/SWITCH_PORT_TRACKER.md`: builds, componentes validados, lista negra, incidencias (`INC-01` en adelante), remotos Git, flujo de trabajo (sección 6) y **protocolo de sesión y bitácora (sección 7)**.
2. Revisar el estado:
   ```bash
   git status -s
   git log -n 6 --oneline
   ls -la source/nx/ source/nx/video/ tools/nx-tools/
   ```
3. Revisar las incidencias **ABIERTAS** y la última entrada de la bitácora del tracker.
4. Novedades de fuera: `python3 tools/nx-tools/update_upstream.py status` (versiones oficiales de V-Slice posteriores a la base del port) y `python3 tools/nx-tools/review_forks.py` (commits de los forks sin decisión en `docs/SWITCH_FORKS.md`). Lo nuevo se anota donde corresponde antes de seguir.
5. Switch 2: `docs/SWITCH2.md` (cómo se compila y sus ajustes) y la sección "Pendientes" de ese documento.
6. Para trabajo de actualización, librerías o pendientes grandes: `docs/SWITCH_TECHNICAL_STATUS.md` (capas del port, librerías frente a las oficiales, SDL3, funciones que no están en Switch, pendientes A-H y procedimiento de actualización) y `docs/SWITCH_UPSTREAM_CHANGES.md` (cambios de cada versión oficial y su efecto en Switch).

## 3. Herramientas disponibles (no hay que crearlas)

| Herramienta | Uso |
| :--- | :--- |
| `haxelib run lime build switch -release -DHXCPP_COMPILE_THREADS=4 -DNX_DEV_TOOLS` | Compilación incremental de pruebas (~45 s; sin `-DNX_DEV_TOOLS` = build pública, sin autotests). No borrar `export/release/switch/obj/` salvo necesidad. |
| `haxelib run lime build switch -release -DHXCPP_COMPILE_THREADS=4 -DNX_SD_ASSETS -DNX_DEV_TOOLS` + `python3 tools/nx-tools/package_sd_build.py` + `./tools/nx-tools/deploy_switch.sh export/release/switch/bin/Funkin-sd.nro` | **Pruebas en la consola.** `.nro` de ~80 MB que lee los assets de la SD (`assets/`, ya instalados; el borrado del deploy no toca `assets/` ni `mods/`). Mismo código que la build pública más las herramientas de pruebas. No subir la build de 1,2 GB con los assets en la RomFS salvo que la prueba lo necesite. |
| `./tools/nx-tools/run_citron_autotest.sh <ESCENARIO> <TIMEOUT>` | Prueba en Citron. Cierra el emulador al terminar y detecta crashes nativos. Variables: `NX_CITRON_BIN` (AppImage; por defecto la más nueva de `~/Applications/citron*.AppImage`), `NX_CITRON_NRO` (otro `.nro`, p. ej. una copia congelada para poder seguir compilando mientras Citron prueba) y `NX_CITRON_SDMC`. Si falta, escribe el `nx_devtools.cfg` de Citron con `video_simd=false` (el HEVC de 2Hot con NEON tumba a Citron). |
| `autotest.cfg` en la SD de la consola (`/switch/Friday-Night-Funkin/autotest.cfg`, una línea con el escenario) | **Pruebas largas en la consola.** La build de pruebas lo lee al arrancar y ejecuta el escenario; el resultado queda en `logs/deep_engine_trace.log`. Borrarlo por FTP al terminar (si no, se repite en cada arranque). Prueba final de una versión: `FULL_GAME` (todo el juego con botplay; ver sección 6 del tracker). |
| `python3 tools/nx-tools/update_upstream.py status/merge <tag>/build/test` | Traer una versión oficial nueva de V-Slice: comprueba, fusiona en una rama nueva, compila, comprueba el aislamiento y prueba en Citron, y se para con instrucciones donde hay que decidir (conflictos, errores de API). Detalle en `SWITCH_TECHNICAL_STATUS.md`, sección 7. |
| `python3 tools/nx-tools/convert_mod_textures.py <carpeta del mod>` | Texturas ASTC para un mod (4 veces menos memoria; `--block 6x6` 9 veces). Escribe un `.astc` junto a cada PNG grande, `--dry-run` solo informa, `--remove` lo deshace. El juego los carga en vez del PNG. Ver "Mods" en el README. |
| `./tools/nx-tools/run_citron_autotest.sh PUBLIC_SMOKE 90` | Prueba de la build pública en Citron: arranca, sigue viva 90 s y no escribe nada en `logs/`. No lanzar Citron a mano: el script pone `APPIMAGELAUNCHER_DISABLE=1` y cierra todo el árbol. |
| `./tools/nx-tools/build_ffmpeg_nx.sh`, `tools/nx-tools/videobench/prepare_bench_videos.sh` y `make -C tools/nx-tools/videobench` | Banco `VIDEO_BENCH` del Paso 3 (NRO aparte, no toca el juego): FFmpeg 7.1 mínimo (LGPL, solo H.264, ~2 MB, en `export/nx-generated/ffmpeg/`), las 7 cinemáticas en MP4 720p (original y `fastdecode`) y el NRO. Citron se cae con la consola de texto de libnx, así que usa una variante sin pantalla y con un solo modo (el comando está al principio de `videobench/source/main.c`): `run_citron_autotest.sh VIDEO_BENCH 300` comprueba en ~1 min que las 7 decodifican enteras (6363 fotogramas); sus tiempos no valen. `CITRON_STDOUT=<archivo>` guarda la salida de Citron (p. ej. su backtrace si se cae); en consola, `deploy_switch.sh --bench`, ejecutarlo desde el menú homebrew (~10 min, consola despierta) y `deploy_switch.sh --logs-only` para traer `logs/videobench.log`. |
| `hmm install` y después `python3 tools/nx-tools/sync_haxelibs.py` | `hmm install` instala lo que falte, pero hmm 3.1.0 deja las librerías git en la cabeza de su rama en vez del `ref`; `sync_haxelibs.py` las pone en el commit exacto de `hmm.json` (y corrige la URL de `origin`). Repetirlo al cambiar entre ramas con distinto `hmm.json` (0.8.1 y 0.8.3). `--check` solo informa. La build avisa con "Some libraries differ" si alguna no coincide. |
| `haxelib run lime rebuild switch` (y `-debug`; en el host, `haxelib run lime rebuild linux -64`) | Recompila `liblime.a`, que no está versionado: hace falta si cambian lime o hxcpp. Si cambia hxcpp, borrar antes `.haxelib/hxcpp/git/hxcpp.n`, que no se regenera solo. |
| Escenarios | `FULL_GAME` (todo el juego entero con botplay: Story Mode en la dificultad más alta, mods incluidos; después cada canción, variante y dificultad más alta que falte, desde Freeplay; y la primera y la última semana otra vez. Un fallo se anota y sigue; cada canción deja una línea `[FULLGAME]` con fps, fotogramas lentos y memoria; en consola son varias horas), `FULL_GAME_QUICK` (la misma lista con 3 s de cada canción, ~1 h en Citron; `WEEKS=<id>+<id>` limita a esas semanas, dos veces; `FREEPLAY=<primera>:<última>` hace solo los charts de Freeplay de ese tramo alfabético, para repartirlo en ejecuciones que quepan en 5 GB: el emulador crece con cada carga y llega a ese tope tras 13 min o antes), `REPEAT_SONG=<canción>:<variante>:<dificultad>:<veces>` (la misma canción una y otra vez: hasta el final, reiniciada y abandonada a la mitad, con la memoria tras cada vuelta; para ver si algo se acumula en minutos), `MEMORY_BUDGET`, `INC49_REPRO`, `PLAYTHROUGH`, `CUTSCENE_SKIP`, `HUD_PANEL` (panel de rendimiento con + y −, y que lo jugado con botplay no se guarda), `CREDITS`, `REFCAPTURE=<canción>:<variante>:<dificultad>:<segundo>,...`, `WEEKEND1_PLAYLIST`, `WEEKEND1_FULL`, `REGRESSION_SUITE`, `REGRESSION_FROM_<n>`, `SOAK`, `CUTSCENE_DARNELL`, `CUTSCENE_2HOT`, `CUTSCENE_UGH`, `BLAZIN`, `AUDIO_TORTURE`, `AUDIO_STARVE`, `AUDIO_DRIVER_STALL`, `AUDIO_DRIVER_STALL_LEGACY`, `HAPTICS` (detalle en la sección 6 del tracker). Sufijos de diagnóstico: `NOTEXMEM`, `NOUPLOADREL`, `NOPOSTREL`. |
| `tools/nx-tools/switch2/build_switch2.sh` (`DEV=1` build de pruebas, `ASSETS=<carpeta>` escribe los assets oficiales) | **Build de Switch 2** (kaiHEN). Compila en una copia aparte (`~/switch-builds/switch2/Funkin-s2`, sigue el HEAD de `nx-develop`: hacer commit antes) para no pisar el build de Switch 1. Resultado: `Funkin-s2/export/release/switch/bin/Funkin-sd.nro`, publicado como `Funkin-Switch2.nro`. Detalle: `docs/SWITCH2.md`. |
| `tools/nx-tools/switch2/make_overlay.sh` | devkitPro superpuesto para Switch 2 a partir de la imagen de podman `ounce-devkit` (no instalar el repositorio `[ounce]` en el sistema: rompe el build de Switch 1). Volver a correrlo tras actualizar la imagen. |
| `python3 tools/nx-tools/review_forks.py` (`--patch <sha>`) | Lo que tienen los forks del repositorio y el port no; las decisiones quedan en `docs/SWITCH_FORKS.md`. |
| `PERF_SONGS=<canción>,...` en `autotest.cfg` + `logs/frameprof.log` | Rendimiento: cada canción entera con su música; desglose por imagen (lógica, dibujado, OpenGL, GPU, espera), por núcleo, lecturas de la SD, GC y perfil por muestreo de funciones (`PROFILE`). Método y resultados en `docs/SWITCH_PERFORMANCE.md`. Medir a relojes de serie: la consola del responsable tiene overclock global en horizon-oc (ver ese documento). |
| `python3 tools/nx-tools/decode_switch_crash.py [log]` | Traduce backtraces nativos (Citron o Atmosphère) a funciones con `aarch64-none-elf-addr2line`. |
| `./tools/nx-tools/check_ogg_overflow.sh` | Verifica que ningún `.ogg` desborde el decodificador de lime-nx (INC-37). |
| `python3 tools/nx-tools/prepare_switch_assets.py` | Genera las cinemáticas de Switch desde los vídeos oficiales (lo ejecuta `project.hxp` automáticamente). |

Rutas clave (las herramientas no las llevan fijas; estas son las de este PC):
- Emulador: la AppImage más nueva de `~/Applications/citron*.AppImage` (o `NX_CITRON_BIN`)
- Traza del motor: `/home/djvemo/.local/share/citron/sdmc/switch/Friday-Night-Funkin/logs/deep_engine_trace.log` (también `crash-*.log`, `citron-native-crash-*.log` y capturas `autotest_*.png`)
- Log del emulador: `/home/djvemo/.local/share/citron/log/citron_log.txt`
- FTP de la consola: `192.168.18.198:5000`, carpeta `/switch/Friday-Night-Funkin/`
- Switch 2: copia de compilación `~/switch-builds/switch2/Funkin-s2`, devkitPro superpuesto `~/switch-builds/switch2/devkitpro`, carpeta para la SD `~/switch-builds/switch2/SD_Switch2`. La consola se lee por MTP con `ounce-mtp` abierto en ella (`kioclient ls "mtp:/Nintendo Switch 2/SD Card/switch/Friday-Night-Funkin"`).

## 4. Fase 2 — Tarea de esta sesión

> Completar antes de pegar: síntoma exacto, dónde ocurre (consola real o Citron, modo, semana, canción, dificultad), pasos para reproducirlo y qué se espera.

Pasos:
1. Localizar en el tracker si la incidencia ya existe (misma causa o síntoma parecido) y qué se intentó.
2. Reproducirla con un escenario existente o crear uno nuevo en `NXAutoTest` / `NXRegressionSuite` que la provoque de forma determinista.
3. Diagnosticar con evidencia: telemetría `[MEMORY]` / `[MEMSAMPLE]` / `[PEAK]` / `[PERF]` / `[AUDIO]`, pila de `END_SONG`, backtrace decodificado y capturas de frame. Hacer pruebas A/B cuando haya varias causas posibles.
4. Presentar el diagnóstico y el plan antes de implementar.

## 5. Fase 3 — Corrección y validación

1. Implementar la corrección en `source/nx/` con cambios mínimos en `source/funkin/` (siempre dentro de `#if switch`).
2. Compilar y validar, como mínimo, con `REGRESSION_SUITE` y el escenario de la incidencia. Si toca memoria, audio o transiciones, añadir `SOAK` y `WEEKEND1_FULL`.
3. Revisar visualmente las capturas `autotest_*.png` cuando el cambio pueda afectar al render.
4. Mostrar la salida literal del log que demuestra la corrección.

## 6. Fase 4 — Cierre de sesión

Seguir la sección 7 del tracker:
1. Fila de la build nueva en la tabla de compilaciones.
2. Fila `INC-XX` por cada incidencia (síntoma, causa raíz demostrada y estado).
3. Entrada en la bitácora de sesiones (fecha, build, trabajo realizado, pendiente).
4. Commit sin trailers de atribución, push a `personal`, tag anotado (`v<versión V-Slice>-nx-preview-N` para las builds de prueba; las versiones estables usan la numeración propia del port, `v1.0.0`, `v1.0.1`, `v1.1.0`..., desde el 2026-10-28; antes `v0.8.x-nx-release-N`) y push del tag.
5. Releases estables con `python3 tools/nx-tools/publish_release.py <tag> --switch2` (`--switch2` compila y sube también `Funkin-Switch2.nro` a la misma release) (tracker, sección 6, "Publicación de una release estable"): llevan adjunto el `.nro` sin assets (no contiene archivos de FunkinCrew; política del 2026-10-20) y notas cortas en `tools/nx-tools/store/release-notes/<tag>.md`, que la tienda usa como changelog y que la consola enseña al ofrecer la actualización (INC-71: el juego se actualiza solo desde la release marcada como Latest; nunca marcar así una build de pruebas). Las builds de prueba se etiquetan sin `.nro`. Toda build validada va a `nx-develop` del fork; las ramas de trabajo se rebasan sobre ella.
6. Despliegue en la consola por FTP si está activo: respaldar `saves/` y `logs/`, limpiar la carpeta y subir el `.nro`.
