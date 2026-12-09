# Friday Night Funkin' V-Slice para Nintendo 3DS (prototipo)

Rama `feature/3ds-port`. Experimento para medir si V-Slice puede funcionar en una 3DS (objetivo: New 3DS) y qué hay que reducir. Empezado el 2026-12-08.

## Resultado en una línea

**Viable.** Un motor nativo pequeño que juega con las partituras, el audio y el arte oficiales, convertidos en el PC, corre en Azahar a 59-60 FPS con 2,1 ms de CPU por cuadro (de 16,7 ms) y 6 % de un núcleo para el audio, con 11,7 MB de texturas para una canción de la semana 1. Falta confirmarlo en una New 3DS real.

## Por qué no se porta el código de Switch tal cual

- **No existe Haxe/lime/OpenFL para 3DS.** En Switch el port funciona porque existe lime-nx (Slushi) sobre libnx; para 3DS no hay nada equivalente (búsqueda en GitHub, diciembre de 2026: "lime 3ds", "haxe 3ds", "hxcpp 3ds", "openfl 3ds", "haxeflixel 3ds": sin resultados).
- **Memoria:** la build de Switch usa cientos de MB solo de texturas y el heap de hxcpp; una aplicación de 3DS tiene 64 MB (Old 3DS) o 124 MB (New 3DS; hasta 178 MB con memoria extendida en un `.cia`).
- **CPU y GPU:** ARM11 a 268 MHz (Old) u 804 MHz (New), GPU PICA200 de función fija, texturas de 1024x1024 como máximo. Flixel + OpenFL + el recolector de basura de hxcpp no caben en ese presupuesto.

Lo que sí sirve de la experiencia de Switch: el modelo "el binario no lleva archivos de FunkinCrew, se generan o descargan aparte", los conocimientos de los formatos de V-Slice (partituras, metadatos, personajes, escenarios, estilos de notas), las reglas de juego exactas y la forma de trabajar (autotests en emulador, registro de rendimiento, scripts que cierran el emulador siempre).

## Otros intentos que existen (investigados el 2026-12-08)

| Proyecto | Qué es | Diferencia con este |
| :--- | :--- | :--- |
| FoamAngel32/FNF-3ds-edition (C, citro2d, Tremor; MIT) | Port nativo, 2 canciones (Tutorial, Darnell) | Archivos de FunkinCrew dentro del repositorio; partituras propias convertidas a mano |
| Koichive/Funkin3D (C++, citro2d) | Demake, Bopeebo | Igual: assets en el repositorio, una semana |
| GuglioREAL/fnfr-3ds (Lua, LÖVE Potion) | Port de Funkin' Rewritten, abandonado en 2022 | No es V-Slice; LÖVE Potion en 3DS va justo de rendimiento |

Este prototipo es el primero que **lee los datos oficiales de V-Slice tal cual** (partituras con varias dificultades, metadatos, personajes de Adobe Animate, escenarios, estilo de notas) mediante un convertidor, así que cualquier canción del juego se puede añadir sin trabajo manual, y el repositorio no contiene archivos de FunkinCrew.

## Arquitectura

```
assets/ (submódulo oficial) --> 3ds/tools/convert_assets.py (PC) --> sdmc:/3ds/funkin3ds/  <-- funkin3ds.3dsx (motor en C)
```

**Convertidor (`3ds/tools/`, Python + Pillow + ffmpeg + tex3ds):**
- `animate_atlas.py`: hornea los personajes de Adobe Animate (formato BTA de V-Slice: símbolos anidados con matrices) en fotogramas planos. En 0.8.7 Boyfriend, GF y Dad son todos de Animate; sin esto no hay personajes en 3DS.
- `convert_assets.py`:
  - **Escala** todo al mundo de la pantalla superior: 400/1280 (mismo campo de visión horizontal que el juego) por el zoom del escenario; nada se escala en la consola.
  - **Personajes:** idle/danza, las 4 direcciones, fallos, hey/cheer; animaciones largas a 12 fps (la mitad de memoria; apenas se nota a 240p); fotogramas duplicados eliminados; offsets, cámara y `singTime` del JSON del personaje.
  - **Escenario:** las capas del JSON del escenario con su posición, escala, scroll (parallax) y orden; las de más de 1024 px se parten en trozos.
  - **HUD:** notas, línea de flechas (estático, pulsado, confirmación), sostenidas (cuerpo y final), calificaciones, números de combo, barra de vida e iconos.
  - **Texturas:** páginas de 1024x1024 como máximo, RGBA4444 (personajes y escenario) y RGBA8 (HUD), con `tex3ds`.
  - **Partituras:** de `<canción>-chart.json` a binario: notas (tiempo, carril, duración), cambios de tempo, velocidad por dificultad y eventos de cámara.
  - **Audio:** instrumental mezclado con la voz del rival en `music.ogg`, voz del jugador aparte (`voices.ogg`, se silencia al fallar como en el juego), Vorbis a 32 kHz.
- `run_azahar_test.sh`: copia todo a la SD de Azahar, lanza la prueba automática, espera el resumen y **cierra siempre el emulador** (lo identifica por el nombre del programa, nunca por texto de la línea de comandos).

**Motor (`3ds/source/`, C, libctru + citro2d + Tremor):**
- `atlas.c`: carga los atlas (`.atl` + páginas `.t3x`).
- `audio.c`: 2 flujos Vorbis decodificados en un hilo aparte hacia NDSP; la posición de la música es el reloj del juego.
- `chart.c`: partituras y tempo.
- `main.c`:
  - menú Freeplay con dificultad;
  - juego con las reglas de V-Slice: PBOT1 (puntos por precisión), ventanas de 45/90/135/160 ms, salud (+1,5 %, +0,75 %, 0, -1 %, fallo -4 %), sostenidas (+250 puntos/s, +6 % de salud/s), voces silenciadas al fallar, *ghost tapping*;
  - rival automático; personajes que bailan al compás y cantan;
  - cámara con eventos `FocusCamera`; cuenta atrás, pausa, game over, fin de canción;
  - pantalla inferior con puntuación y medidores de rendimiento;
  - modo de prueba automática.
- **Controles:** cruceta o A/B/X/Y para las notas (Y izquierda, B abajo, X arriba, A derecha), START pausa, SELECT salta al final (pruebas).

## Medidas (Azahar 2126.0, modelo New 3DS, Bopeebo y Tutorial en difícil con botplay)

| Medida | Valor |
| :--- | :--- |
| FPS | 59,4 de media, mínimo 55 (el primer segundo) |
| CPU del hilo principal | 2,0-2,2 ms por cuadro (presupuesto: 16,7 ms) |
| GPU | 0,5 ms por cuadro |
| Decodificación de audio (2 flujos Vorbis 32 kHz) | 6 % de un núcleo |
| Texturas (Bopeebo: escenario + 3 personajes + HUD) | 11,7 MB; quedan 17,9 MB de memoria lineal libre |
| Carga de una canción | 3,5 s (casi todo, leer texturas de la SD) |
| Precisión con botplay | 0 fallos |
| Ejecutable | 365 KB; datos de 4 canciones: 16,7 MB |

Limitación de la medida: Azahar no reproduce la diferencia de velocidad entre Old y New 3DS (con el modelo Old da lo mismo) ni las esperas de caché de la consola real, así que los milisegundos son orientativos. Sí confirma que todo cabe en la memoria de una Old 3DS. El margen es grande (2 ms de 16,7), pero la prueba que vale es en la New 3DS.

## Qué se reduce, se limita o se deja fuera

| Del juego original | En 3DS | Motivo |
| :--- | :--- | :--- |
| 1280x720, texturas originales | 400x240, todo preescalado en el PC (~1/3) | Pantalla y memoria |
| Personajes de Adobe Animate (cientos de piezas por fotograma) | Fotogramas horneados, animaciones largas a 12 fps | CPU y memoria (GF pasó de 8,7 a 4,6 MB) |
| Texturas RGBA8 | RGBA4444 (personajes, escenario) | Mitad de memoria; siguiente paso, ETC1A4 (un cuarto) |
| 3 pistas de audio (instrumental, voz rival, voz jugador) a 44,1 kHz | 2 pistas Vorbis a 32 kHz (instrumental + rival juntos) | CPU de decodificación |
| Shaders, efectos de cámara, zoom al compás | Sin shaders; cámara con desplazamiento suave | La GPU PICA200 no tiene shaders de fragmentos programables |
| Cinemáticas en vídeo | Fuera (como mucho, más adelante, vídeo muy reducido) | Memoria y CPU |
| Fuentes del juego | Fuente del sistema de la consola | Simplicidad (más adelante, fuente del juego convertida) |
| Freeplay animado, Character Select, Story Mode con sus menús | Menú Freeplay de texto | Pendiente: se pueden hacer reducidos |
| Splashes de notas, popups de combo completos | Calificación y combo sencillos | Pendiente |
| Modding (Polymod, scripts `.hxc`) | Fuera | No hay intérprete de Haxe; solo canciones nuevas con el convertidor |

## Cómo compilar y probar

Requisitos del PC (una vez): `sudo pacman -S --needed 3ds-dev 3ds-libvorbisidec 3ds-libogg` (devkitPro), Python 3 con Pillow y ffmpeg.

```bash
python3 3ds/tools/convert_assets.py                      # tutorial + semana 1 -> 3ds/build-data/funkin3ds
python3 3ds/tools/convert_assets.py --songs bopeebo,fresh,dadbattle,tutorial,spookeez
make -C 3ds                                              # -> 3ds/funkin3ds.3dsx
3ds/tools/run_azahar_test.sh bopeebo hard 30             # prueba automática en Azahar, se cierra sola
```

- **Azahar:** el audio de homebrew necesita `sdmc:/3ds/dspfirm.cdc`. En el emulador el DSP es simulado y basta un archivo de relleno en su SD (`~/.local/share/azahar-emu/sdmc/3ds/`); en una consola real hay que volcar el firmware con la app **DSP1** (lo normal al instalar el CFW).
- **Consola real (New 3DS con Luma3DS):** copiar `funkin3ds.3dsx` a `sdmc:/3ds/` y la carpeta `funkin3ds` a `sdmc:/3ds/funkin3ds/`, y abrirlo desde el Homebrew Launcher, mejor por *title takeover* (mantener R al abrir un juego) para tener toda la memoria.
- **Prueba automática:** `sdmc:/3ds/funkin3ds/autotest.txt` con `<canción> <dificultad> <segundos>`: juega con botplay y escribe `log.txt` (FPS, CPU, GPU, audio, puntuación cada segundo y un `SUMMARY` al final).

## Siguientes pasos (en orden)

1. **Prueba en la New 3DS real** con el registro de `autotest.txt`: FPS, CPU y audio de verdad; probar también sin `osSetSpeedupEnable` para estimar la Old 3DS.
2. **Más canciones:** semanas 2-7 con el convertidor. Hay que añadir props animados de escenarios (Sparrow) y comprobar memoria por semana.
3. **Menús como el juego, reducidos:** pantalla de título (logo y GF bailando, "Press A"), menú principal, Story Mode con semanas, Freeplay con cápsulas, resultados.
4. **Memoria:** ETC1A4 para escenarios, carga de personajes por canción, y caché de texturas entre canciones de la misma semana.
5. **Old 3DS:** audio con DSP-ADPCM (lo decodifica el DSP, 0 % de CPU) si Vorbis no alcanza.
6. **Distribución:** `.cia` con banner e icono, y el convertidor como herramienta para que cada jugador genere sus archivos desde su copia del juego (los de FunkinCrew no se distribuyen).
