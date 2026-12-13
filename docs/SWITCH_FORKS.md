# Forks del port: qué tienen y qué se hizo con cada cambio

Revisión de los forks de [leleletus/Funkin](https://github.com/leleletus/Funkin) (los que salen en GitHub como forks de
este repositorio). Para cada commit que un fork tiene y el port no: qué hace y la decisión, con el motivo. Así un cambio
ya evaluado no se vuelve a mirar, y uno descartado no se trae por error.

```
python3 tools/nx-tools/review_forks.py               # forks y commits; NEW = sin decisión todavía en este archivo
python3 tools/nx-tools/review_forks.py --patch SHA   # el diff de un commit, para leerlo antes de decidir
```

Traer un commit: `git fetch https://github.com/<dueño>/<repo> <rama>` y `git cherry-pick <sha>`; luego anotarlo aquí.
Las versiones oficiales de V-Slice siguen otro proceso: `tools/nx-tools/update_upstream.py` y
[`SWITCH_UPSTREAM_CHANGES.md`](SWITCH_UPSTREAM_CHANGES.md).

Decisiones: **Adoptado** (está en el port), **Descartado** (con el motivo), **Por evaluar** (idea a estudiar).

## Revisión del 2026-12-12

| Fork | Commit | Qué hace | Decisión |
| :--- | :--- | :--- | :--- |
| TheAJLive/Funkin-NX2 | `3a858981` | Port propio a Switch 2: anula los perfiles de relojes de Switch 1 y el boost de carga en Switch 2; apaga `NXLargeHeap` y la sonda del heap en Switch 2 (usa el malloc de libounce); controles táctiles opcionales en la canción (`NXTouchControls`, opción en Preferencias); autor del NRO con crédito a leleletus y a él. | **Descartado** lo de memoria y relojes: el build de Switch 2 del port (`docs/SWITCH2.md`) mantiene `NXLargeHeap` enlazando `-lounce_core`, añade glthread, 4 hilos de GC y boost opcional, y está al día (el fork va 14 commits por detrás). **Por evaluar** los controles táctiles: ver la sección de abajo. |
| TheAJLive/Funkin-NX2 | `228d64d1` | README para Switch 2 y kaiHEN. | **Descartado**: el README del port ya documenta Switch 2. |
| Mannuubruh1/Funkin | `9b9e6bcc` | `PreciseInputManager`: ZL/ZR (que lime da como ejes analógicos) pasan a ser pulsaciones de nota. | **Descartado**: en Switch el port lee ZL/ZR directamente por su controlador propio (`nx/controls/NXController.hx`, botones de libnx), sin pasar por los ejes de lime. |
| Mannuubruh1/Funkin | `acd1fb20` | `DropShadowShader`: quita `fwidth()` (derivadas) y usa siempre el tamaño de píxel fijo. | **Descartado**: el port lo resolvió en `4ab20289f` activando `GL_OES_standard_derivatives` en Switch, conservando el resultado de PC. |
| SUPERD-EV/Funkin | — | Sin cambios propios (igual que nx-develop del 2026-12-10). | — |

## Switch-Funkin 2.0.0 de Slushi (2026-11-30), revisado el 2026-12-12

Su port de Psych Engine cambió de base: `libhxcpp` (openfl/libhxcpp) sin modificar + [HxNXRuntime](https://github.com/Slushi-Github/HxNXRuntime) (el soporte de Switch para hxcpp como librería aparte: toolchain, `File`/`Sys`/`Socket`, hilos, SSL con los certificados de la consola, `nx_perf_*`, manejador de cierres) + `lime` oficial con una extensión `lime-switch` (no pública: `Slushi-Github/lime-switch` da 404). Comparado con el nuestro:

| Su novedad | Nosotros |
|---|---|
| Se acabaron los cortes de audio (gracias a lime-switch) | Resuelto desde la Build 22 con `NXAudioDriver` (INC-43), probado en consola (HOME, reposo, sesiones largas). |
| Vídeo con `lime.media.VideoSource` (lime nuevo) | Decodificador propio sobre FFmpeg (H.264/HEVC/VP9, hilo aparte, 2 hilos para vídeo pesado, vídeos de mods). `VideoSource` solo interesa cuando pasemos al lime nuevo. |
| Juego base más pequeño, assets descargados o copiados a la SD | Igual desde la Build 42: instalador desde el GitHub oficial con SHA-256 y reanudación (`.nro` de ~80 MB). |
| Arreglos de la hitbox táctil | No tenemos controles táctiles todavía (sección siguiente). |
| Sube relojes al cargar y durante el juego | Subimos la CPU solo al cargar (modo boost de 1785 MHz, permitido por Nintendo) y la GPU al máximo permitido (`NXClocks`); en partida, CPU normal. Overclock por encima de lo permitido: no (calor y batería); como mucho, una opción. |

Lo que sí interesa: **el modelo libhxcpp + HxNXRuntime + lime oficial con extensión** es justo lo que hará falta cuando V-Slice pase a SDL3/miniaudio/BGFX (`docs/SWITCH_UPSTREAM_CHANGES.md`, "Próxima versión"): seguir el lime de FunkinCrew sin mantener un fork entero. Vigilar si publica `lime-switch`; HxNXRuntime exige libhxcpp y FunkinCrew usa su propio fork de hxcpp, así que habría que comprobar que encajan.

## Controles táctiles (por evaluar)

Idea: usar los controles táctiles que el propio V-Slice trae para móviles (`#if mobile` en `PlayState` y los menús:
zonas de toque por carril, *hitbox*) cuando la consola está en modo portátil, con una opción en los ajustes de Switch
para activarlos o no. Así se reutiliza el código oficial en vez de uno propio (el `NXTouchControls` del fork de
TheAJLive es una implementación aparte). Pendiente de estudiar qué del código móvil compila en Switch.
