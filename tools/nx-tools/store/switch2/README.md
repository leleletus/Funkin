# Publicación en tiendas de Switch 2 (`hpak` y `BrewStore`)

Esta carpeta guarda la plantilla `package.json` que se sube a cada release de GitHub para las tiendas de **Nintendo Switch 2 (kaiHEN)**.

## Reglas obligatorias en cada release

1. **NO confundir Switch 2 con Switch 1:**
   - **`Funkin-Switch2.nro`** → **Switch 2 (kaiHEN)** — es el ÚNICO binario que usan `hpak` (`ouncebrew/hpak-repo`) y `BrewStore` (`HerXayah/brewstore-repo`).
   - **`Funkin.nro`** → **Switch 1** — lo usa el Homebrew App Store clásico (`tools/nx-tools/store/pkgbuild.json`).
   - Nunca apuntar las tiendas de Switch 2 a `Funkin.nro` ni publicar un release sin el build de Switch 2.

2. **Publicar siempre con `--switch2` (borrador automático hasta terminar):**
   ```bash
   python3 tools/nx-tools/publish_release.py vX.Y.Z --switch2
   ```
   El script `tools/nx-tools/publish_release.py`:
   - Crea el release de GitHub como **`--draft`** primero.
   - Compila y sube **`Funkin-Switch2.nro`** + **`Funkin-Switch2.nro.sha256`**.
   - Genera **`package.json`** desde `tools/nx-tools/store/switch2/package.json` (rellenando `version`, `changelog` y `date` en formato `DD/MM/YYYY HH:MM` UTC) y sube **`package.json`** + **`icon.png`**.
   - Verifica el SHA-256 descargándolo de vuelta de GitHub y **solo entonces** quita el `--draft` y marca el release como `--latest`.

3. **Campos de `package.json` (`tools/nx-tools/store/switch2/package.json`):**
   - Mantener siempre:
     ```json
     "dependencies": {},
     "requiredDeletion": [],
     "userDeletion": [
       "sdmc:/switch/Friday-Night-Funkin"
     ]
     ```
   - `userDeletion` lista la carpeta completa del juego (assets descargados, mods y partidas; `hpak` pregunta al usuario antes de borrarla). `requiredDeletion` queda vacío (`[]`).
