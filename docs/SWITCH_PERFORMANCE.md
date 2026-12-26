# Rendimiento en Switch: método, medidas y cambios

Objetivo: 60 fps estables en portátil **sin overclock** (CPU 1020 MHz, GPU 460,8 MHz), con la misma imagen y la mínima RAM, también en los mods pesados (vs. Sonic.exe). Este documento guarda cómo se mide, el estado inicial y cada cambio con su antes y después. Las incidencias van en `SWITCH_PORT_TRACKER.md` (INC-74).

## 1. Cómo se mide

**Escenario `PERF_SONGS`** (build de pruebas, `autotest.cfg` en `sdmc:/switch/Friday-Night-Funkin/`):

```
PERF_SONGS=triple-trouble,chaos,final-escape,faker,you-cant-run,spaghetti
```

Cada canción entra desde Freeplay, con su música y botplay, y se juega **entera** hasta su final natural (solo se saltan el diálogo y la cinemática de antes; los vídeos durante la canción cuentan). Apaga el contador de FPS/RAM (cuesta tiempo propio) y enciende `nx.NXFrameProfiler`. Una canción admite `cancion:variacion:dificultad`.

**`nx.NXFrameProfiler`** (solo builds de pruebas; también con `frame_profiler=true` en `nx_devtools.cfg`) escribe `logs/frameprof.log` desde un hilo propio (escribir en la SD desde el hilo principal ya daría tirones):

- Una línea `FP [cancion@segundo]` cada 2 s y una `SUMMARY cancion` al terminar cada canción (con percentiles p50/p95/p99).
- Desglose de cada imagen en el hilo principal: `upd` (lógica: `FlxG.signals.preUpdate`→`postUpdate`, scripts, animación), `drw` (listas de dibujo de flixel y flixel-animate), `ren` (OpenFL manda las órdenes a OpenGL), `oth` (resto de eventos de lime), `swp` (cambio de búfer + temporizador de lime: espera), `gpu` (tiempo de GPU del render, consultas `GL_TIME_ELAPSED`). Media y máximo de cada parte.
- Imágenes de más de 18 ms (`slow`) y de más de 34 ms (`miss`), recolecciones del GC vistas (`gc`), y el desglose de la peor imagen de la ventana (`+GC` si coincidió con una).
- Uso de los núcleos 0-2 (un hilo muestreador fijado en cada núcleo lee su contador de tiempo libre; Horizon solo da el del núcleo propio) y CPU del hilo principal por imagen.
- Lecturas de archivo (`fread` enlazado a través del perfilador en las builds de pruebas, `project.hxp` `configureSwitchIoProfile`): ms y MB leídos en el hilo principal, lecturas de más de 1 ms, y ms en los demás hilos.
- Relojes reales (`NXClocks.describe`).

**Condiciones.** Consola en portátil, sin contador en pantalla, la misma build salvo el cambio que se prueba, y relojes de serie comprobados en el registro. La consola del responsable lleva horizon-oc con un perfil global de overclock (CPU 1963, GPU 1152); para medir se añadió en `sdmc:/config/horizon-oc/config.ini` una sección solo para el forwarder de Funkin (`[03DB1CB7CDC72000]`, CPU 1020, GPU 460, MEM 1600; original en `config.ini.antes-funkin`). Sin esa sección, el juego pide 1020/460,8 pero corre a 1963/768.

**Forma de trabajar.** Un cambio cada vez, con interruptor en `nx_devtools.cfg` para apagarlo, y la misma tanda antes y después. Capturas en cada prueba (más fps con la imagen rota no cuenta).

## 2. Estado inicial (2026-12-26, build de pruebas sobre la `v1.2.0`)

Consola Switch 1 en portátil, relojes de serie comprobados en el registro (CPU 1020, GPU 460, MEM 1600), sin contador, cada canción entera desde Freeplay con su música. Registros en `~/switch-builds/perf/base-20261226/`.

| Canción | FPS medios | Imágenes >34 ms | `upd` (lógica) | `drw` | `ren` | GPU | Núcleo 0 / 1 / 2 | p95 |
|---|---|---|---|---|---|---|---|---|
| Triple Trouble (vs. Sonic.exe) | 29,2 | 49 % | 27,4 ms | 1,5 | 4,5 | 2,5 | 94 / 5 / 5 % | 49 ms |
| Final Escape | 22,7 | 65 % | 37,3 ms | 1,2 | 4,6 | 5,4 | 95 / 8 / 10 % | 76 ms |
| Chaos | 38,2 | 3 % | 20,2 ms | 1,2 | 3,9 | 0,4 | 94 / 5 / 5 % | 33 ms |
| Faker | 49,3 | 1 % | 13,5 ms | 1,3 | 4,7 | 6,2 | 95 / 5 / 3 % | 25 ms |
| You Can't Run | 49,8 | 2 % | 13,5 ms | 1,2 | 3,7 | 1,8 | 91 / 5 / 4 % | 32 ms |
| Spaghetti (oficial, control) | 60,1 | 0,5 % | 9,0 ms | 2,1 | 3,8 | 0,2 | 88 / 5 / 4 % | 19 ms |

Triple Trouble por tramos de 20 s: entre 22 y 43 fps en toda la canción (no solo en la fase de Eggman), con `upd` entre 20 y 37 ms.

**Qué limita:** el hilo principal, en la lógica (`upd`). La GPU (0,2-6 ms), el envío a OpenGL (4-5 ms), el dibujado de flixel (1-2 ms) y la espera al presentar (0,3 ms) no. Los núcleos 1 y 2 están casi parados. Las lecturas de la SD en el hilo principal suman ~0,4 s por canción (tirones sueltos de hasta 100 ms al cambiar de fase, no la media).

**Desglose de la lógica** (zonas `sup`/`nts`/`scr`, registros en `zones-20261226/`): en Triple Trouble 25,7 de los 27,4 ms son `scr`, los scripts HScript del mod (todo lo que pasa por `PlayState.dispatchEvent`: módulos, canción, escenario, personajes); las notas, 0,4 ms. En Final Escape, 34,5 de 37. La medida se repite: 29,2 y 29,3 fps en dos tandas.

Con el overclock global de la consola (CPU 1963 MHz) la misma lógica tarda la mitad: por eso se veían 60 fps casi siempre y caídas a 30-48 en los tramos más pesados (fase de Eggman).

## 3. Cambios probados

Todas a relojes de serie, en la misma consola y condiciones. FPS medios de la canción entera.

| Cambio | Interruptor | Triple Trouble | Final Escape | Decisión |
|---|---|---|---|---|
| Base | — | 29,3 fps (`scr` 25,7 ms, >34 ms 49 %) | 22,9 fps (`scr` 34,5 ms) | — |
| 1. HScript sin excepciones para `return`/`break`/`continue` (`NXLibraryPatches.hscriptControlFlow`) | `-Dnx_hscript_exceptions` | 33,2 fps (`scr` 21,8) | la consola se quedó congelada en el segundo 271 (no se repitió con 1+2) | se queda |
| 2. + caché de nombres que no son variables del script (`NXLibraryPatches.hscriptVarMisses`) | `-Dnx_hscript_findvar_scan` | **42,2 fps** (`scr` 15,0, >34 ms 3,3 %, p95 33 ms) | **38,4 fps** (`scr` 17,8, p95 42 ms) | se queda |

## 4. Pendiente

