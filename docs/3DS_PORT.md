# Friday Night Funkin' V-Slice para Nintendo 3DS (demake)

Rama `feature/3ds-port`, empezada el 2026-12-08. Versión reducida del juego completo para 3DS (objetivo: New 3DS), con todo el contenido generado desde los archivos oficiales de V-Slice por un convertidor: el repositorio no contiene nada de The Funkin' Crew.

## Estado (2026-12-09, probado en Azahar)

**Jugable de principio a fin:**
- **Pantallas:** intro y pantalla de título, menú principal (Story Mode, Freeplay, Options, Credits), Story Mode con las 9 semanas, Freeplay, selección de personaje, opciones, créditos, pausa, game over y resultados.
- **Contenido:** 26 canciones con sus 34 variantes (Erect y Nightmare, remixes de Pico, Weekend 1 con Boyfriend), 12 escenarios más sus versiones Erect, 27 personajes, cinemáticas en vídeo de Weekend 1, música y sonidos del menú, la cuenta atrás y los fallos.

| | Medida en Azahar (modelo New 3DS) |
| :--- | :--- |
| FPS jugando | 58-59 de media en todas las semanas |
| CPU del hilo principal | 2-3 ms por cuadro (presupuesto 16,7 ms) |
| Audio (2 flujos Vorbis 32 kHz) | 6 % de un núcleo |
| Texturas de una canción | 2,9-6 MB (escenario + 3 personajes + HUD + iconos) |
| Texturas de un menú | 0,1-1 MB; la memoria vuelve exactamente al mismo valor al salir de cada pantalla |
| Memoria lineal libre | 29,4 MB en reposo, 23-26 MB jugando (de 32 MB) |
| Carga de una canción | 1,3-2,4 s |
| Cinemática | MPEG-1 512x288 a 24 fps, imagen y audio sincronizados |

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

## Cómo se construye (un comando)

```bash
3ds/tools/build_all.sh            # convierte todo desde el submódulo assets y compila
3ds/tools/build_all.sh --test     # ... y recorre todas las pantallas en Azahar
SONGS=tutorial,bopeebo 3ds/tools/build_all.sh   # solo algunas canciones (rápido)
```

- **Resultado:** `3ds/funkin3ds.3dsx` (unos 400 KB) y `3ds/build-data/funkin3ds/` (unos 140 MB con todas las variantes).
- **En la consola:** copiar ambos a `sdmc:/3ds/` y abrir desde el Homebrew Launcher, mejor con *title takeover* (mantener R al abrir un juego).
- **Requisitos del PC:**
  - `sudo pacman -S --needed 3ds-dev 3ds-libvorbisidec 3ds-libogg`;
  - Python 3 con Pillow;
  - ffmpeg.
- **Audio:** necesita `sdmc:/3ds/dspfirm.cdc` (se vuelca con la app DSP1). En Azahar basta un archivo de relleno en su SD.

Al actualizar el juego (nuevo commit del submódulo `assets`), se vuelve a ejecutar `build_all.sh` y todo se regenera.

## El convertidor (`3ds/tools/convert_assets.py`)

Lee el submódulo `assets` sin modificarlo y escribe en `3ds/build-data/funkin3ds/`:

| Salida | De dónde sale | Reducción |
| :--- | :--- | :--- |
| `songs/<canción>[-variante]/<dificultad>.chart` | `<canción>-chart[-variante].json` | Binario: notas, tempo, velocidad, eventos de cámara |
| `songs/.../music.ogg`, `voices.ogg` | `Inst`, `Voices-<personaje>` | Instrumental + voz rival mezclados; voz del jugador aparte (se silencia al fallar); Vorbis 32 kHz |
| `gfx/char-<id>` | `data/characters/<id>.json` + Animate, Sparrow o packer | Horneado a fotogramas (`animate_atlas.py`), escala 400/1280, animaciones largas a 12 fps, fotogramas repetidos eliminados, ETC1A4 |
| `gfx/stage-<id>` | `data/stages/<id>.json` | Capas con posición, escala, parallax y orden; colores sólidos; primer fotograma de las capas animadas; trozos de 1024 px; ETC1A4 |
| `gfx/title`, `mainmenu`, `week-<id>`, `storyui`, `charselect`, `icons`, `hud` | Imágenes de cada pantalla, `data/levels/*.json` | Un atlas por pantalla |
| `videos/*.mpg` + `.ogg` | `videos/videos/*.mp4` (Weekend 1) | MPEG-1 512x288 24 fps (2,5-10 MB por cinemática) |
| `sfx/*.pcm`, `music/freakyMenu.ogg` | Sonidos del menú, fallos, cuenta atrás | PCM 22 kHz mono (0 CPU al sonar) |
| `songs.txt`, `weeks.txt`, `cutscenes.txt`, `credits.txt`, `introText.txt` | Metadatos, semanas, scripts de canciones, créditos | Texto simple |

**Reglas de memoria:**
- Las texturas se empaquetan probando varios anchos de página y se queda el que menos memoria desperdicia (son potencias de 2 en la GPU).
- El arte que el juego amplía (pixel art a 6x) se guarda a su tamaño original y la GPU lo escala con filtro *nearest*. Por ejemplo, la escuela de la semana 6 bajó de 22,7 MB a 1 MB, y Senpai de 1,8 MB a 448 KB.
- Los personajes se hornean a zoom 1 y el motor aplica el zoom de cada escenario.

## El motor (`3ds/source/`, C con libctru, citro2d y Tremor)

- `main.c`: bucle, despachador de pantallas, pantalla de rendimiento y pruebas automáticas.
- `menus.c`: título con intro, menú principal, Story Mode, Freeplay, selección de personaje, opciones, créditos y resultados. Cada pantalla carga su atlas al entrar y lo libera al salir.
- `play.c`: el juego con las reglas de V-Slice:
  - PBOT1, ventanas de 45/90/135/160 ms, salud;
  - sostenidas, voces silenciadas al fallar, *ghost tapping* opcional;
  - cámara por eventos `FocusCamera`, cuenta atrás con imágenes y sonidos;
  - menú de pausa, cinemáticas de Story Mode, rangos de resultados.
- `cutscene.c`: vídeo con pl_mpeg (MIT, en `source/vendor/`) y el conversor YUV→RGB por hardware de la consola (Y2R), que deja cada cuadro directamente como textura. El audio es el reloj, y si el decodificador se atrasa, salta cuadros.
- `audio.c`: flujos Vorbis en un hilo, efectos en PCM y música en bucle.
- `atlas.c`: atlas con escalas de dibujo y filtro nearest para el pixel art.
- **Guardado en la SD:** puntuaciones (`scores.txt`, por variante y dificultad) y opciones (`settings.txt`).
- **Controles:** cruceta o Y/B/X/A para las notas (izquierda, abajo, arriba, derecha), START pausa. En Freeplay, X abre la selección de personaje.

## Pruebas automáticas en Azahar

```bash
3ds/tools/run_azahar_test.sh bopeebo hard 30              # una canción con botplay, registro cada segundo
3ds/tools/run_azahar_test.sh tour 3 160                   # recorre todas las pantallas
SECONDS_LIMIT=300 3ds/tools/run_azahar_test.sh week weekend1 hard   # una semana de Story Mode completa
SETTINGS="downscroll 1" 3ds/tools/run_azahar_test.sh bopeebo hard 12 # con opciones cambiadas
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
| Cinemáticas de la semana 7 (animadas en el motor) | Fuera; las de Weekend 1 en vídeo sí |
| Freeplay animado con el DJ, resultados animados | Versiones reducidas con texto e iconos |
| Fuentes del juego | Fuente del sistema de la consola |
| Mods (Polymod, scripts `.hxc`) | Fuera (no hay intérprete de Haxe) |

## Siguientes pasos

1. **Prueba en la New 3DS real**, con el registro de una canción y de una semana, para medir la CPU y el vídeo de verdad. Si el vídeo va justo, moverlo a un hilo en el núcleo 2 de la New 3DS, o usar el decodificador H.264 por hardware (MVD).
2. **Capas animadas de los escenarios** con sus animaciones reducidas (el público de la semana 4 y del centro comercial, el tren, las luces), dentro del presupuesto de memoria.
3. **Freeplay más fiel:** cápsulas y el DJ horneado a pocos fotogramas.
4. **Old 3DS:** medir; si hace falta, audio DSP-ADPCM (lo decodifica el DSP, 0 CPU) y vídeo a 12 fps.
5. **Distribución:** `.cia` con banner e icono, y el convertidor como herramienta para que cada jugador genere sus archivos desde su copia del juego.
