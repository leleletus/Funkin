# Friday Night Funkin' V-Slice para Nintendo 3DS (demake)

Rama `feature/3ds-port`, empezada el 2026-12-08. Versión reducida del juego completo para 3DS (objetivo: New 3DS), con todo el contenido generado desde los archivos oficiales de V-Slice por un convertidor: el repositorio no contiene nada de The Funkin' Crew.

## Estado (2026-12-09, probado en Azahar)

**Jugable de principio a fin, con las pantallas del juego reducidas:**
- **Intro:** los textos del juego a ritmo ("The Funkin Crew Inc presents", Newgrounds, una frase de `introText.txt`).
- **Título:** el logo con su pulso y GF bailando.
- **Menú principal:** Story Mode, Freeplay, Options y Credits, con el destello magenta.
- **Story Mode:** las 9 semanas y la colaboración SP. COLLAB 1 (LE SSERAFIM, "Spaghetti"), con sus personajes, título, pistas y dificultad.
- **Freeplay:** el DJ (Boyfriend o Pico) en su tarjeta, el arte de fondo, las cápsulas de canciones en la pantalla de abajo y todas las dificultades de cada canción (Easy, Normal, Hard, Erect, Nightmare).
- **Selección de personaje:** Boyfriend o Pico.
- **Opciones:** downscroll, ghost tapping y offset de notas.
- **Créditos.**
- **Transición de stickers** mientras carga la canción.
- **Juego:**
  - las reglas de V-Slice (PBOT1, ventanas, salud, sostenidas);
  - la cámara con sus eventos, el pulso al ritmo y el zoom;
  - los "Hey!" y "cheer" de los eventos, las salpicaduras de nota;
  - los estilos de nota (pixel en la semana 6);
  - el menú de pausa;
  - los efectos de los scripts de escenario: las ventanas de Philly que cambian de color, el tren de la semana 3 (con el pelo de GF al viento), el coche de la semana 4, los relámpagos de la semana 2 (con los sustos de Boyfriend y GF) y los disparos de Pico en Stress;
  - GF celebra el combo de 50 y llora al perder un combo grande;
  - **el A-Bot de Nene** (`nene.hxc`): el altavoz en el que se sienta en las versiones Pico y Weekend 1, con su golpe en cada baile, los ojos que miran a quien canta (`FocusCamera`) y el visualizador de 7 barras, calculado en el PC a partir del espectro de la canción (bandas logarítmicas de 10 Hz a 22 kHz entre -65 y -25 dB, como el `SpectralAnalyzer` del juego) y guardado como `songs/<id>/viz.bin` (7 bytes por 1/24 s);
  - el "Sick!!" y los números del combo en la cámara del HUD, en las posiciones y con la caída del juego (`PopUpStuff`);
  - **Spaghetti** (`sserafim.hxc` reescrito en C): seis personajes que aparecen y cantan según los eventos `sserafimShow`/`sserafimSing`, la patada de Yunjin a la puerta del camión (con su sonido y la puerta que queda en el suelo), las poses de Sakura con Boyfriend (`sakura-joint`, `-bf1`, `-bf2`), GF "beautiful", los iconos que cambian (`SetHealthIcon`), las luces que laten al ritmo en colores, las luces del camión, el oscurecido, la tapa negra, el destello, el polvo del comienzo que se despeja tras la patada, las bocas sincronizadas con la canción (lip sync a 24 fps) y el final "SEE YOU".
- **Diálogos** de la semana 6 y **cinemáticas en vídeo** de la semana 7 (Ugh, Guns, Stress) y de Weekend 1 (Darnell, 2hot, Blazin).
- **Game Over** como el original (caída, bucle con "RETRY", confirmación) con su música en las 4 versiones.
- **Resultados** con la animación del rango en vídeo, su música y las cuentas una a una.

**Contenido convertido:** 27 canciones con sus 34 variantes (61 versiones), 23 escenarios (con los Erect y sus capas animadas), 46 personajes con sus muertes, 6 cinemáticas, 10 vídeos de resultados, iconos, sonidos y música. Son unos 210 MB en la SD y 78 MB de textura en total, de los que una pantalla carga solo lo suyo.

| | Medida en Azahar (modelo New 3DS) |
| :--- | :--- |
| FPS jugando | 58-59 de media en las 9 semanas |
| CPU del hilo principal | 2-3 ms por cuadro (presupuesto 16,7 ms) |
| Audio (2 flujos Vorbis 32 kHz) | 6 % de un núcleo |
| Texturas de una canción | 2,7-6 MB (escenario + 3 personajes + HUD + iconos) |
| Texturas de un menú | 0,1-1,2 MB |
| Memoria lineal libre | 29,3 MB en reposo, 22,9-26,3 MB jugando (de 32 MB) |
| Fugas | Ninguna: cada pantalla vuelve al mismo valor libre (recorrido, semana completa, Game Over y reintento) |
| Carga de una canción | 1,3-2,5 s (tapada por los stickers) |
| Vídeo (cinemáticas y resultados) | MPEG-1 512x288 a 24 fps en su propio hilo; el bucle principal sigue a 53-60 FPS |

Azahar no reproduce la diferencia de velocidad entre Old y New 3DS ni las esperas de caché reales: los milisegundos son orientativos. La prueba que vale es en la New 3DS real (pendiente).

## Por qué un motor propio y no el código de Switch

- **No existe Haxe/lime/OpenFL para 3DS** (búsqueda en GitHub, diciembre de 2026). En Switch el port funciona gracias a lime-nx (Slushi).
- **Memoria:** una aplicación de 3DS tiene 64 MB (Old 3DS) o 124 MB (New 3DS), y libctru reserva 32 MB de memoria lineal para texturas y audio. La build de Switch usa cientos de MB solo en texturas.
- **CPU y GPU:** ARM11 a 268/804 MHz, GPU PICA200 sin shaders de fragmentos programables, texturas de 1024x1024 como máximo.

De la experiencia de Switch sí sirven:
- no distribuir archivos de FunkinCrew;
- el conocimiento de los formatos de V-Slice (partituras, metadatos, personajes, escenarios, semanas, estilos de notas, variantes);
- las reglas de juego exactas (`Scoring.hx`, `Constants.hx`);
- la forma de trabajar: autotests, registro de rendimiento y emulador que se cierra siempre.

## Otros intentos (investigados el 2026-12-08)

| Proyecto | Qué es |
| :--- | :--- |
| FoamAngel32/FNF-3ds-edition (C, citro2d) | 2 canciones; archivos de FunkinCrew dentro del repositorio |
| Koichive/Funkin3D (C++, citro2d) | Bopeebo; igual |
| GuglioREAL/fnfr-3ds (LÖVE Potion) | Funkin' Rewritten, abandonado en 2022 |

Este es el único que lee los datos oficiales de V-Slice tal cual, así que se regenera entero con cada versión del juego.

## Instalar en la 3DS (resumen)

**Releases públicas:** en el repositorio aparte [leleletus/Funkin-3DS](https://github.com/leleletus/Funkin-3DS) (desde la `v0.1.0`, 2026-12-10), con la CIA ligera y el `.3dsx` sin datos del juego; así Universal-Updater y el actualizador de Switch (que leen la última release de su repositorio) no se mezclan. Se copia desde esta rama con `git archive feature/3ds-port 3ds docs/3DS_PORT.md`. La CIA completa (con los datos dentro) no se publica: la licencia de los archivos oficiales prohíbe distribuirlos.

Los datos del juego **no son los archivos originales copiados tal cual**: la 3DS no puede leer los PNG de 1280x720, los atlas de Adobe Animate, los charts JSON ni el audio del juego de PC. `3ds/tools/convert_assets.py` (lo llama `build_all.sh`) los genera desde el submódulo `assets` oficial: texturas `.t3x` a 1/3 de tamaño para la pantalla de 400x240 agrupadas en atlas `.atl`, personajes de Animate horneados en fotogramas, charts `.chart` binarios, música en Vorbis de 32 kHz (instrumental + voz rival en `music.ogg`, voz del jugador en `voices.ogg`), efectos `.pcm`/`.ogg` y cinemáticas `.mpg`. Son unos 1000 archivos y ~330 MB, no se suben a GitHub (son de The Funkin' Crew) y cada uno los genera en su PC.

Hay dos formas de llevarlo a la consola; las dos usan los mismos datos:

| | Qué es | Cómo se instala | Para qué |
|---|---|---|---|
| **CIA completa** | `3ds/funkin3ds-full.cia` (~330 MB): el programa con los datos dentro | `3ds/tools/build_cia.sh --full`; en la consola, con FBI: *Remote Install > Scan QR Code* (`--qr`), o copiarla por FTP a `sdmc:/cias/` y en FBI *SD > cias > funkin3ds-full.cia > Install and delete CIA* | Jugar: sale en el menú HOME y no necesita nada más en la SD |
| **`.3dsx` + carpeta de datos** | `3ds/funkin3ds.3dsx` (~500 KB) que lee `sdmc:/3ds/funkin3ds/` | `3ds/tools/deploy_3ds.sh ftp <IP>` con *ftpd* abierto en la consola (o `build_all.sh --sd <SD>`); se abre desde el Homebrew Launcher con *title takeover* (mantener R al abrir un juego) | Pruebas: al cambiar algo solo viaja lo que cambió |

- `deploy_3ds.sh ftp` recuerda lo enviado (`3ds/build-data/.ftp-sent`): si se corta, al repetirlo sigue con lo que falta. Por el WiFi de la 3DS la primera copia tarda bastante (unos 1000 archivos).
- Las dos versiones guardan puntuaciones, opciones, favoritas y `log.txt` en `sdmc:/3ds/funkin3ds/` (la CIA solo eso; el `.3dsx` además lee ahí los datos).
- Sonido: hace falta `sdmc:/3ds/dspfirm.cdc` (se vuelca una vez con la app DSP1).

## Cada vez que actualizo: los 4 archivos (`build_release.sh`)

```bash
3ds/tools/build_release.sh               # convierte los archivos del juego y crea los 4
3ds/tools/build_release.sh --skip-data   # si solo cambió el código (más rápido)
```

| Carpeta | Archivos | Para qué |
|---|---|---|
| `3ds/release/public/` | `funkin3ds.cia`, `funkin3ds.3dsx` (~400-500 KB) | Solo el programa; leen los datos de `sdmc:/3ds/funkin3ds/`. Son los que se publican (release de GitHub y Universal-Updater). |
| `3ds/release/private/` | `funkin3ds-full.cia`, `funkin3ds-full.3dsx` (~330 MB) | Todo dentro: no hace falta copiar nada más a la SD. **Solo para tu consola y tus pruebas: nunca se publican ni se comparten** (llevan los archivos de The Funkin' Crew). |

También escribe `3ds/release/SHA256SUMS` y se para si un archivo de `public/` pasa de 8 MB (señal de que lleva los datos dentro). `3ds/release/` está en `.gitignore`.

Publicar una versión nueva (solo los de `public/`), desde el repositorio `leleletus/Funkin-3DS`:

```bash
git -C ~/Funkin-3ds archive feature/3ds-port 3ds docs/3DS_PORT.md | tar -x -C ~/Funkin-3DS
cd ~/Funkin-3DS && git add -A && git commit -m "..." && git push
git tag -a v0.2.0 -m "..." && git push origin v0.2.0
gh release create v0.2.0 ~/Funkin-3ds/3ds/release/public/* --repo leleletus/Funkin-3DS --title "..." --notes-file <notas> --latest
```

Para probar en tu consola: la `funkin3ds-full.cia` por FTP a `sdmc:/cias/` (o `build_cia.sh --full --qr` y FBI *Remote Install*) e instalar con FBI; o el `funkin3ds-full.3dsx` a `sdmc:/3ds/` y abrirlo desde el Homebrew Launcher.

## Cómo se construye (un comando)

```bash
3ds/tools/build_all.sh            # convierte todo desde el submódulo assets y compila
3ds/tools/build_all.sh --test     # ... y recorre todas las pantallas en Azahar
SONGS=tutorial,bopeebo 3ds/tools/build_all.sh   # solo algunas canciones (rápido)
```

- **Resultado:** `3ds/funkin3ds.3dsx` (unos 500 KB) y `3ds/build-data/funkin3ds/` (unos 300 MB con todas las variantes y las copias de personajes con los shaders de cada escenario Erect).
- **En la consola:** `3ds/tools/build_all.sh --sd <raíz de la SD>` copia el ejecutable y los datos a `sdmc:/3ds/` (conserva las puntuaciones y las opciones). Se abre desde el Homebrew Launcher con *title takeover* (mantener R al abrir un juego); si no, el juego tiene menos memoria y lo avisa en el título.
- **Por WiFi, sin sacar la SD** (`3ds/tools/deploy_3ds.sh`): con el homebrew *ftpd* abierto en la consola, `ftp <IP>` copia el ejecutable y los datos (la primera vez unos 240 MB; después solo lo que cambió); con el Homebrew Launcher esperando (botón Y), `run <IP>` lo envía y lo abre con *3dslink*; `test <IP> <canción> <dificultad> <segundos>` deja una prueba automática para la próxima vez que se abra (`notest` la quita); `logs <IP>` trae `log.txt`.
- **Medir en la consola real:** con *Opciones > Performance info* activado, el juego escribe cada segundo en `log.txt` los FPS, el tiempo de CPU y GPU, el uso del decodificador de audio, la textura cargada y la memoria lineal libre, también jugando a mano.
- **Icono:** el convertidor genera el del Homebrew Launcher (`build-data/icon.png`, la cara de Boyfriend), y el Makefile lo usa si existe.
- **Versión instalable (todo dentro, sin copiar datos aparte):** `3ds/tools/build_cia.sh --full` crea `3ds/funkin3ds-full.cia` y `3ds/funkin3ds-full.3dsx` con los datos en su RomFS (~330 MB). `--qr` además la sirve en la red local con un código QR (`3ds/funkin3ds-full-cia-qr.png`) para instalarla con FBI (*Remote Install > Scan QR Code*); el servidor solo expone ese archivo y siempre la build actual. En la SD solo quedan las puntuaciones, las opciones y `log.txt` (`sdmc:/3ds/funkin3ds/`).
- **Subir la versión todo-en-uno por FTP:** `curl -T 3ds/funkin3ds-full.3dsx ftp://<IP>:5000/3ds/`; si se corta, `curl -C - -T ...` sigue donde quedó. Comprobar siempre que el tamaño en la consola es el mismo que en el PC antes de abrirla: un archivo a medias arranca pero sin las texturas del final (notas, iconos).
- **Requisitos del PC:**
  - `sudo pacman -S --needed 3ds-dev 3ds-libvorbisidec 3ds-libogg` (incluye `tex3ds` y `makerom`);
  - Python 3 con Pillow y NumPy (colores de los shaders, barras del A-Bot);
  - ffmpeg;
  - `qrencode` (solo para `--qr`).
- **Audio:** necesita `sdmc:/3ds/dspfirm.cdc` (se vuelca con la app DSP1). En Azahar basta un archivo de relleno en su SD. Sin él, el juego no se cuelga: avisa en el título y las canciones corren en silencio con el reloj del sistema.

Al actualizar el juego (nuevo commit del submódulo `assets`), se vuelve a ejecutar `build_all.sh` y todo se regenera.

## El convertidor (`3ds/tools/convert_assets.py`)

Lee el submódulo `assets` sin modificarlo y escribe en `3ds/build-data/funkin3ds/`:

| Salida | De dónde sale | Reducción |
| :--- | :--- | :--- |
| `songs/<canción>[-variante]/<dificultad>.chart` | `<canción>-chart[-variante].json` | Binario: notas, tempo, velocidad, eventos de cámara |
| `songs/.../music.ogg`, `voices.ogg` | `Inst`, `Voices-<personaje>` | Instrumental + voz rival mezclados; voz del jugador aparte (se silencia al fallar); Vorbis 32 kHz |
| `gfx/char-<id>` | `data/characters/<id>.json` + Animate, Sparrow o packer | Horneado a fotogramas (`animate_atlas.py`, con las máscaras de Animate: capas `Clp` que recortan las capas enlazadas), escala 400/1280, animaciones largas a 12 fps, fotogramas repetidos eliminados, ETC1A4. Los altavoces de GF (símbolo `speakers`) se hornean aparte en tres capas: lo de detrás (su pelo, animación `~~<nombre>`), los altavoces (`~<nombre>`, se repiten y quedan una sola vez) y ella; solo si la composición da la misma imagen. GF pasa de 2,6 a 1,0 MB, gf-christmas de 1,4 a 0,66, gf-dark de 1,25 a 0,56, pico-speaker de 1,1 a 0,59 |
| `gfx/stage-<id>` | `data/stages/<id>.json` | Capas con posición, escala, parallax y orden; colores sólidos; primer fotograma de las capas animadas; trozos de 1024 px; ETC1A4 |
| `gfx/title`, `mainmenu`, `week-<id>`, `storyui`, `charselect`, `icons`, `hud` | Imágenes de cada pantalla, `data/levels/*.json` | Un atlas por pantalla |
| `videos/*.mpg` + `.ogg` | `videos/videos/*.mp4` y `*.mkv` (semana 7 y Weekend 1) | MPEG-1 512x288 24 fps (1,3-10 MB por cinemática) |
| `sfx/*.pcm`, `music/freakyMenu.ogg` | Sonidos del menú, fallos, cuenta atrás | PCM 22 kHz mono (0 CPU al sonar) |
| `gfx/hud-<estilo>` | `data/notestyles/<estilo>.json` (funkin, pixel) | Notas, flechas, sostenidas, salpicaduras, calificaciones, combo y cuenta atrás de cada estilo |
| `gfx/death-<personaje>` | Animaciones de muerte del personaje | Atlas aparte: solo se carga en el Game Over |
| `gfx/freeplay-<jugador>` | DJ, tarjeta y fondo de Freeplay (`data/players`) | DJ a 12 fps, tarjeta ya teñida |
| `gfx/dialogue-<canción>` + `.txt` | `data/dialogue` (conversaciones, cuadros, retratos) | Pixel art a su tamaño, escalado por la GPU |
| `gfx/stickers` | `transitionSwag/stickers-set-1` | Solo durante la transición |
| `videos/results-<jugador>-<rango>.mpg` | Animaciones de resultados (`data/players`, Animate) | Compuestas en el PC y codificadas como vídeo en bucle (0,5-0,9 MB) |
| `songs.txt`, `weeks.txt`, `cutscenes.txt`, `credits.txt`, `introText.txt`, `freeplay.txt` | Metadatos, semanas, scripts de canciones, créditos | Texto simple |

**Reglas de memoria:**
- Cada fotograma se recorta a sus píxeles visibles: las exportaciones dejan márgenes transparentes, y esto ahorra un 11,5 % de textura en todo el juego.
- Los audios y vídeos ya convertidos se reutilizan si son más nuevos que los originales: una reconstrucción tarda unos 2 minutos en vez de 9 (`--clean` lo rehace todo).
- Las texturas se empaquetan probando varios anchos de página y se queda el que menos memoria desperdicia (son potencias de 2 en la GPU).
- El arte que el juego amplía (pixel art a 6x) se guarda a su tamaño original y la GPU lo escala con filtro *nearest*. Por ejemplo, la escuela de la semana 6 bajó de 22,7 MB a 1 MB, y Senpai de 1,8 MB a 448 KB.
- Los personajes se hornean a zoom 1 y el motor aplica el zoom de cada escenario.

## El motor (`3ds/source/`, C con libctru, citro2d y Tremor)

- `main.c`: bucle, despachador de pantallas, pantalla de rendimiento y pruebas automáticas.
- `menus.c`: título con intro, menú principal, Story Mode, Freeplay, selección de personaje, opciones, créditos y resultados. Cada pantalla carga su atlas al entrar y lo libera al salir.
- `play.c`: el juego con las reglas de V-Slice:
  - PBOT1, ventanas de 45/90/135/160 ms, salud;
  - sostenidas, voces silenciadas al fallar, *ghost tapping* opcional;
  - cámara por eventos `FocusCamera` (personaje o punto fijo, con su desplazamiento x/y y su curva: INSTANT, CLASSIC o expo/quad/sine...), cuenta atrás con imágenes y sonidos;
  - hasta 6 personajes (los 3 del escenario y los que añade su script), cada uno con su parallax, visible o no, y cantando con las notas del jugador o del rival;
  - menú de pausa, cinemáticas de Story Mode, rangos de resultados.
- `cutscene.c`: vídeo con pl_mpeg (MIT, en `source/vendor/`) y el conversor YUV→RGB por hardware de la consola (Y2R), que deja cada cuadro directamente como textura. El audio es el reloj, y si el decodificador se atrasa, salta cuadros.
  - **Regla importante:** Y2R convierte cada cuadro **mientras se arma el cuadro siguiente**, después de que `C3D_FrameBegin` espere a la GPU. Si escribe la textura mientras la GPU todavía dibuja el cuadro anterior con ella, el juego se congela dentro de `C3D_FrameEnd`; pasó en Azahar el 2026-12-09.
  - **La misma regla para liberar texturas:** solo con la GPU quieta (`gpuIdle()` antes de que una pantalla libere su arte).
- `dialogue.c`: conversaciones de Story Mode (cuadro, retratos, texto letra por letra, música).
- `stickers.c`: la transición de stickers mientras carga una canción.
- `audio.c`: flujos Vorbis en un hilo, efectos en PCM y música en bucle.
- `atlas.c`: atlas con escalas de dibujo y filtro nearest para el pixel art.
- **Guardado en la SD:** puntuaciones (`scores.txt`, por variante y dificultad) y opciones (`settings.txt`).
- **Controles:** cruceta o Y/B/X/A para las notas (izquierda, abajo, arriba, derecha), START pausa. En Freeplay, X abre la selección de personaje e Y marca o quita la canción de favoritas (el corazón de la cápsula, con los sonidos `fav`/`unfav` del juego; se guardan en `sdmc:/3ds/funkin3ds/favorites.txt` y el filtro "♥" de L/R las lista).

## Pruebas automáticas en Azahar

```bash
3ds/tools/run_azahar_test.sh bopeebo hard 30              # una canción con botplay, registro cada segundo
3ds/tools/run_azahar_test.sh tour 3 160                   # recorre todas las pantallas
SECONDS_LIMIT=300 3ds/tools/run_azahar_test.sh week weekend1 hard   # una semana de Story Mode completa
SETTINGS="downscroll 1" 3ds/tools/run_azahar_test.sh bopeebo hard 12 # con opciones cambiadas
SECONDS_LIMIT=120 3ds/tools/run_azahar_test.sh die bopeebo hard     # pierde a propósito, reintenta y comprueba la recarga
SECONDS_LIMIT=70 3ds/tools/run_azahar_test.sh notes bopeebo hard    # capturas cuando la primera nota llega a su flecha
SHOT_DIR=<carpeta> ...                                    # copia las capturas que guarda el propio juego
```

- **Qué deja cada prueba:**
  - el juego guarda capturas de las dos pantallas (BMP) en `shots/`;
  - el registro va a `log.txt`, con FPS, CPU, GPU, audio, texturas y memoria libre, y un `SUMMARY` al final.
- **Cierre del emulador:** el script cierra siempre Azahar, identificándolo por el nombre del programa y no por el texto de la línea de comandos.

## Qué se reduce o se deja fuera

| Del juego | En 3DS |
| :--- | :--- |
| 1280x720 | 400x240, todo preescalado en el PC |
| Personajes de Adobe Animate | Fotogramas horneados, animaciones largas a 12 fps |
| Shaders (lluvia, oscuridad, efectos de Erect) | Sin shaders: la PICA200 no tiene shaders de fragmentos |
| Capas animadas de los escenarios (público, tren, limusina…) | Su primer fotograma (estáticas) |
| Resultados animados (varios atlas de Animate) | Un vídeo por rango, compuesto en el PC |
| Freeplay (cápsulas, álbumes, rangos animados) | DJ, tarjeta y fondo; la lista en la pantalla de abajo |
| Selección de personaje animada | Retratos de Boyfriend y Pico |
| Fuentes del juego | Fuente del sistema de la consola |
| Mods (Polymod, scripts `.hxc`) | Fuera (no hay intérprete de Haxe) |

## Reglas medidas contra el juego original

Se comprobaron con la build de desarrollo de Switch en Citron: el escenario `REFCAPTURE=<canción>:<variante>:<dificultad>:<segundo>,...` guarda una captura de 1280x720 en `logs/screens/` y escribe en `deep_engine_trace.log` los números reales de cada personaje (`x`, `y`, `width`, `height`, `offset`, `origin`, `scale`, foco de cámara, límites de la línea de tiempo). `3ds/tools/compare_reference.py` superpone esa captura con la de la 3DS en el mismo segundo de la canción (`SHOTS=<segundos>` en `run_azahar_test.sh`). Las reglas, todas en el convertidor y el motor (no hay ajustes a mano), son:

- **Origen de un personaje** (`Stage.addCharacter`): la base centrada de su cuadro. En Sparrow, el cuadro entero con sus márgenes (`frameWidth`, `frameHeight`); en Animate, la caja de toda la línea de tiempo (flixel-animate la usa como cuadro). Esa caja cuenta las máscaras (`Clp`/`Clpb`, recortadas a la máscara) y el desenfoque de los *movie clips* (`F`: `BLF`), como `getWholeBounds`. Coincide con el juego en los 11 personajes medidos.
- **Offsets globales** (`offsets` del JSON del personaje): cuentan dos veces. Primero `Stage.addCharacter` los suma a `x, y` sin escalar, y luego `Bopper.getScreenPosition` resta `(animOffsets − globalOffsets) × escala` al dibujar. El foco de la cámara solo los cuenta una vez: pies + offsets + `cameraOffsets` − media altura del cuadro. Los personajes que añade el script de un escenario (Yunjin, Chaewon, Eunchae) no reciben el primero.
- **Escala del escenario para un personaje** (`scale` en `characters` del escenario; Blazin: 1,75): afecta al cuadro, no a los offsets del primer paso. Por eso el formato de atlas es `FAT3`, con los offsets y la altura del cuadro aparte.
- **Cámara:** `FocusCamera` con punto fijo (`char: -1`), desplazamiento x/y y curva (`INSTANT`, `CLASSIC`, `expo`/`quad`/`sine`...).
- **"Sick!!" y combo** (`PopUpStuff`, en la cámara del HUD): la calificación centrada en (607, 264) y los números centrados en (631 − 36·n, 376). Blazin los desplaza (480, −50) y Spaghetti no los muestra.
- **Iconos:** laten en cada pulso (+20 %, vuelven en `min(2 pasos, 0,175 s)`), a ±49 px de la división de la barra.
- **Voces:** si no existe `Voices-<personaje>`, el juego prueba quitando la última parte del nombre (`bf-car` → `bf`, `pico-playable` → `pico`); el convertidor hace lo mismo.
- **Resultados** (`ResultState`): el vídeo lleva el fondo, el personaje, el equipo de sonido, el título, las etiquetas y la barra superior con sus `zIndex`; el motor dibuja encima los números con los sprites del juego. La puntuación queda en (70 + 65·i, 610) porque el grupo de sprites suma su propia posición otra vez.
- **Bocas de Spaghetti:** como `FlxSpriteElement`, que toma solo la posición del símbolo "mouth" y le suma su rotación; el sprite se dibuja desde la esquina de sus límites, con flipX dentro de su caja, rotado alrededor de su centro y menos su `offset`.
- **Tintes de color:** en Azahar no se ven (solo la transparencia). Por eso los oscurecidos son capas negras, y los colores del polvo y de los números de resultados se aplican al convertir.
- **Animaciones de otro atlas** (personajes `multianimateatlas`: la muerte de Pico y de Boyfriend, `bfFakeOut`...): flixel-animate dibuja la línea de tiempo de la animación que suena desde la esquina de sus propios límites (`FlxAnimateController` cambia `timeline` en cada animación; `applyStageMatrix` es `false`), y con flipX la refleja dentro de su ancho. El convertidor pasa esos cuadros a las unidades del atlas principal: su esquina sobre la del principal (su borde derecho sobre el del principal si está volteado). Sin esto la muerte de Pico salía 170 px más arriba, fuera de cámara. Los props Animate de un escenario se colocan igual (esquina de sus límites en su posición) y, si tienen animación, se hornean animados (el público de Week 5 Erect).
- **A-Bot** (`nene.hxc`, `nene-pixel.hxc`): `abot.x = nene.x − 95 + globalOffsets·escala` (pixel: `+ 296`, `+ 430`), y Nene se dibuja en `x + globalOffsets·escala`, así que el A-Bot queda a (−95, 384) de la esquina de Nene sin volver a sumar sus offsets. No sigue los offsets de las animaciones de Nene.
- **Versiones `-dark`** (Spooky Erect y sus Pico Mix: `bf-dark`, `gf-dark`, `spooky-dark`, `pico-dark`, `nene-dark`): su script guarda detrás una copia normal (`normalChar`) en `setPosition(x + dx, y + dy)` que se ve cuando la oscura no es opaca. El convertidor lee el id y `dx, dy` del `.hxc` y calcula la posición de escenario de la copia con los anchos, altos y offsets globales de ambos (`char-<id>.twin`). El rayo: las oscuras pasan a 0, vuelven a 1 a los 0,06 s, otra vez a 0 a los 0,12 s y se desvanecen en 1,5 s. El A-Bot de `nene-dark` usa la textura de `abot/dark`, el fondo del equipo en `0x616785`, el blanco de los ojos en `0x6F96CE` y las barras con AdjustColor(−12, −26, 0, −45).
- **Shaders de color de los escenarios Erect** (`STAGE_SHADES` en el convertidor, con los valores de cada script): `AdjustColorShader` y la parte de color de `DropShadowShader` (brillo, tono, contraste, saturación, con las mismas curvas y matrices que `adjustColor.frag`) se hornean en las imágenes. Cada personaje tiene su copia por escenario (`char-<id>@<escenario>`, el motor la carga antes que la normal) y los props afectados se tiñen al convertir (tren, Santa, bailarines, coche). Coste en ejecución: cero. El brillo de borde (*rim light*) de `DropShadowShader` no se dibuja.
- **Orden del HUD** (zIndex de `PlayState`): barra de vida (800), popups (900) y líneas de notas (1001: receptores, colas, notas, *splashes*). citro2d escribe profundidad en todo el rectángulo de un sprite, transparente incluido, así que un sprite dibujado antes y más alto borraba lo de debajo (los *splashes* cortaban notas por la mitad y el receptor cortaba las colas al entrar). Ahora el orden de dibujo sigue la profundidad y la prueba alfa descarta los píxeles transparentes (`C3D_AlphaTest`). Blazin y Spaghetti ocultan la línea del rival entera, notas incluidas (`hideOpponentStrumline` oculta todos sus miembros).
- **Muerte** (`GameOverSubState`): la cámara va al centro del personaje más `death.cameraOffsets` de su JSON; los `cameraOffsets` normales (del personaje y del escenario) no cuentan.
- **Porcentaje de resultados** (`ClearPercentCounter`): la imagen "CLEAR %" en (830, 290) y los números una fila más abajo (+72), a 72 px (con un dígito, un lugar a la derecha; con tres, uno a la izquierda), siempre con el dibujo "Right". Termina, parpadea y se desvanece a los 0,75 s; luego sale el pequeño en la barra de arriba, a 60 px de la dificultad, y el nombre de la canción 94 px más allá.
- **Latas de 2hot** (`2hot.hxc`, `SpraycanAtlasSprite.hxc`): la nota `kickcan` de Darnell lanza una lata desde la pila (esquina de la lata en pila − (10, 550)); si el disparo de Pico acierta, "Can Shot" con la explosión desde su 3.er cuadro (+150, −250) y el escenario detrás de los personajes pasa a `0x111111` y vuelve de `0x222222` a blanco en 1,4 s (ni personajes ni latas); si no, "Hit Pico" y la explosión sobre él (+750, −100). Atlas `spraycan`.
- **Escena del doble antes de Pico (Pico Mix)** (`phillyTrainErect.hxc`, `PicoDopplegangerSprite.hxc`): los dos Picos en la esquina del jugador − (402, 144) y del rival − (333, 144,5), con el shader del escenario; quién dispara es 50/50 y solo se cargan los dos atlas de ese resultado (`char-dop-*`, 8 fps). La cámara va al punto medio, al que escupe el cigarro a los 4 s, al que dispara a los 6,3 s y de nuevo al primero a los 8,75 s; a los 13 s empieza la cuenta atrás. Los sonidos (jadeo, cigarro, disparo, giro) son los mismos gane quien gane, así que van mezclados con la música (`music/doppelganger.ogg`). A la salta. El final raro con explosión (8 %) no está.
- **Tanquistas de Stress** (`TankmanSpriteGroup.hxc`, `TankmanSprite.hxc`): 1 de cada 16 notas de la partitura `picospeaker` (`songs/<id>/tankmen.txt`) manda un tanquista 3 s antes, como mucho 4 a la vez, en zIndex 30 (detrás del suelo, que los tapa de cintura para abajo). Notas 2-3 desde la izquierda (volteado), 0-1 desde la derecha; x = 1280·0,02 − fin + (canción − tiempo)·velocidad (o 1280·0,74 + fin − ...), y entre 250 y 300. A su tiempo recibe el disparo ("John Shot 1/2", movido −(300, 200)), parpadea desde su 10.º cuadro 0,3 s cada 0,1 s y 0,3 s cada 0,05 s, y desaparece.
- **Seguimiento de la cámara** (`FlxCamera`): cada cuadro avanza `1 − (1 − followLerp)^(elapsed·60)` hacia su objetivo, con `followLerp` 0,04 en `PlayState` y la mitad en Game Over. Antes se usaba `0,04^t` y la cámara llegaba el doble de rápido, lo que descuadraba las capturas justo después de cada `FocusCamera`.
- **Parallax con zoom** (`FlxCamera`): `pantalla = (pos − scroll·cámara − centro)·zoom + centro`. Como el motor guarda las posiciones ya multiplicadas por el zoom del escenario, una capa con scroll s < 1 se desplaza además `centro·(1 − s)·(1 − zoom)` (en Blazin, 50×28 px de pantalla para el cielo con scroll 0).
- **Props Animate con `atlasSettings.applyStageMatrix`** (público de Week 5 Erect; francotirador y "rando" de Week 7 Erect): en vez de la esquina de los límites, el origen del atlas va en `posición + t/S` (t = la traslación de `AN.STI.MX`, la instancia del símbolo en el escenario de Animate; S = la escala del prop, con `updateHitbox`). Las animaciones de tipo `symbol` dibujan la línea de tiempo de ese símbolo.
- **Baile de los personajes** (`BaseCharacter.dance`): sin forzar el reinicio, así que una animación `idle` más larga que un pulso termina entera antes de volver a empezar (Monster). Los props del escenario sí se reinician en cada pulso (`shouldBop`).
- **Tren de Philly** (`phillyTrain.hxc`): mientras pasa, GF vuelve a `hairBlow` en cada paso (1/24 s) aunque toque bailar, y al terminar hace `hairFall`. El script no mueve la cámara.
- **Pelo, disparos y latas completos:** las animaciones de reacción se recortan a 8 cuadros para ahorrar memoria, salvo las que se ven enteras: `hairBlow`/`hairFall`, `shoot1-4` (el giro del arma de Pico en Stress), `cock`, `shoot`, `shootMISS` y las de la lata de Darnell, que van completas a 12 fps.
- **2hot, Pico** (`pico-playable.hxc`, `CasingSprite.hxc`): `Gun_Prep` al amartillar, uno de `shot1-4` al disparar, `Pico_Bonk` si falla. En el cuadro 3 de "cock" sale un casquillo en su esquina + (250, 100) ("Pop", 24 fps); en el cuadro 40 pasa a la bala suelta, que rueda con velocidad 20·B, freno A·B y giro desde 125,1° a 100°/s hasta pararse (A entre 3 y 10, B entre 1 y 2), y se queda en el suelo.
- **Cielo de Blazin** (`phillyBlazin.hxc`): un `FlxTiledSprite` de `skyBlur` de 4000×495 en (−700, −120), scroll 0, zIndex 10 (tres copias de la imagen en fila; su deriva de 35 px/s no se dibuja). Sin él el cielo quedaba negro hasta el rayo.
- **A-Bot de Otis** (`otis-speaker.hxc`, Stress Pico Mix): el mismo A-Bot que Nene, en su esquina + (170, 455), con el cuerpo, las pupilas y el fondo por AdjustColor(−40, −40, −25, −20) y las barras por (−12, −30, 0, −10).
- **Semáforo de Weekend 1:** `phillyTraffic_lightmap` es una sola imagen con los tres halos (rojo, amarillo y verde), dibujada sumada al 60 % siempre; lo que cambia es el semáforo de debajo. Es así en el original.
- **Mezclas de audio:** el convertidor recuerda con qué archivos hizo cada `music.ogg` y `voices.ogg` (`build-data/.stamps`); si cambia la lista (por ejemplo, una voz que antes no encontraba), la rehace aunque los archivos sean más viejos. Así se recuperaron las voces del rival en Satin Panties, High, MILF, Monster, Spookeez Erect y otras.
- **Datos por escenario que vienen de scripts** (`STAGE_SCRIPTS` en el convertidor): capas que empiezan ocultas, añadidas o en pantalla, y personajes extra. Están Spaghetti, Blazin y Spooky Erect; al actualizar el juego, ahí se añade lo que traiga un script nuevo.

## Hardware real (New 3DS, 2026-12-09)

La prueba de *Opciones → Performance test* (cada canción y versión en botplay) se pasó en la consola del usuario. Resultados de las 61 versiones: media de **59,7 FPS**, mínimo 57,5 (Dadbattle Erect), ninguna por debajo de 55. CPU: 1,2 ms de media y 9,8 ms en el peor cuadro. GPU: 4,4 ms de media (7,6 como máximo). Audio: 6 % de un núcleo. Textura máxima: 13,7 MB (Spaghetti). El registro está en `3ds/build-data/hw-logs/log-real.txt`, que no se versiona.

## Siguientes pasos

1. **Lo que falta de algunos scripts:** el cigarro y el charco de la escena del doble y su final con explosión, el oscurecido de Pico en 2hot (`picoFade`), el brillo de borde de `DropShadowShader` y las luces animadas de los escenarios Erect.
2. **Freeplay:** la cápsula completa (BPM, semana, número de dificultad, rango) y el porcentaje de cada canción.
3. **Old 3DS:** medir; si hace falta, audio DSP-ADPCM (lo decodifica el DSP, 0 CPU) y vídeo a 12 fps.
4. **Distribución:** `.cia` con banner e icono, y el convertidor como herramienta para que cada jugador genere sus archivos desde su copia del juego.

### Freeplay medido contra el original (2026-12-09)

- **Tarjeta:** el rosa `0xFFFFD4E9` solo dura la intro del DJ; al acabar (`BackingCard.introDone`) pasa a amarillo `0xFFFFD863` con la franja naranja `0xFEDA00` (y 440, alto 75). La de Pico es `0xFF98A2F3` y lleva las bandas de imagen de `backcard-pico.hxc` (`lowerLoop` en y 200 al 39 % e invertida y en y 406, `topLoop` en y 80 y `middleLoop` en y 346, con sus velocidades), sin los textos de Boyfriend.
- **Arte de fondo:** `backingImage` a la altura de la pantalla (721) en x = 524 × 0,74; su parte derecha queda fuera de la pantalla, como en el original (antes se veía entera, reducida, con GF en el borde).
- **Favoritas:** `SongMenuItem.favIcon`, último fotograma de "favorite heart", 50x50 en (380, 40) de la cápsula; por canción (las variantes de una canción comparten el corazón, como en el original).
- **Vistas previas:** el log escribe `freeplay preview: <canción>` al empezar cada una (comprobado en Azahar).

### Character Select como el original (2026-12-10)

- `bake_charselect` compone desde los archivos oficiales lo que queda detrás de los personajes (`charSelectBG`, el primer fotograma del público y del escenario, las cortinas y las dos `charLight`) en una sola imagen de 400x240; encima, animados, GF (`gfChill`) y el jugador (`bfChill`/`picoChill`, etiqueta "idle"), y después las bocinas, `foregroundBlur` (multiplicado en la GPU), el letrero CHOOSE (el brillo sumado), la cuadrícula, el cursor y el nombre.
- Matriz de escenario: estas animaciones guardan la posición en Animate como `M3D` (4x4 en columnas) en vez de `MX`; `stage_matrix()` lee las dos y aplica escala y traslación (pixel u del símbolo -> M · u).
- Cuadrícula (`CharSelectSubState`): celdas desde (450, 120) cada 107 x 127; los jugadores en su `charSelect.position` (Pico 3, Boyfriend 4) con el icono pixelado a escala 2 (2,6 y borde blanco el seleccionado) centrado en la celda + (64, 64); en el resto, `Lock` (desplazamiento 230, 110) con su capa "color" teñida con los colores del original por celda; cursor `charSelector` amarillo que se desliza a 110 px por celda desde el centro (-16, -48); nombre en (1008, 100) a escala 0,77.
- Controles: la cruceta recorre toda la cuadrícula; A en un candado hace el sonido de denegado. Comparado con una captura del juego original en Switch.

### Freeplay, segunda pasada contra el original (2026-12-10)

- **Color de los textos:** el teñido de citro2d no aplicaba nada (ni `C2D_TintSolid` ni `C2D_TintMult`): la intensidad le llega por una textura procedural que aquí da 0. `tintMultBegin/End` (`common.c`) deja que citro2d programe el modo multiplicado y hace que su segunda etapa conserve "textura × color"; al terminar, `C2D_Prepare` lo reprograma todo. Los textos de la tarjeta salen ya con sus colores (`0xFFF383`, `0xFF9963`, `0xFEA400`).
- **Corte en diagonal:** el arte de fondo va encima de la tarjeta y de sus textos (como `backingImage` en `FreeplayState`) con el borde de `AngleMask` (transparente a la izquierda de x = 90 · y / alto de su textura) hecho en la imagen.
- **Selector de dificultad:** la imagen a tamaño completo con la esquina en (90, 80), las flechas en (20, 70) y (325, 70); los puntos de `DifficultyDot` (30 px entre ellos, centrados en 260 − 14,7 · (n − 1), y 170) con sus colores por estado; el aviso "Press [ X ] to change characters" (5by7, `0x5F5F5F`, brillo 0,3-0,9).
- Pendiente: el modo sólido de citro2d sigue sin teñir (no se usa en estas pantallas).

