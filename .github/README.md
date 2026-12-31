<p align="center">
  <img src="../tools/nx-tools/branding/banner.png" alt="Friday Night Funkin' V-Slice, unofficial Nintendo Switch port" width="820">
</p>

# Friday Night Funkin' V-Slice for Nintendo Switch and Switch 2 (unofficial)

A homebrew port of [Friday Night Funkin'](https://github.com/FunkinCrew/Funkin) **V-Slice 0.8.7**, the official engine by The Funkin' Crew, to the Nintendo Switch, with a separate build for the Nintendo Switch 2 (kaiHEN). The goal is the PC game, 1:1: same songs, charts, stages, shaders, cutscenes and scoring, running natively on the console.

The `.nro` contains **no game assets**. On first launch it downloads the official files straight from The Funkin' Crew's repository ([FunkinCrew/funkin.assets](https://github.com/FunkinCrew/funkin.assets), at the exact commit of the game version), checks every file against its SHA-256 and starts the game. They can also be copied from a computer.

> This project is not affiliated with The Funkin' Crew Inc. or Nintendo. Friday Night Funkin' is © The Funkin' Crew Inc.; its art, music and charts are proprietary and are never redistributed by this project.

---

## Contents

- [Features](#features)
- [Installing](#installing)
- [Mods](#mods)
- [First launch: the game files](#first-launch-the-game-files)
- [Updates](#updates)
- [Building](#building)
- [Testing](#testing)
- [How the port is organized](#how-the-port-is-organized)
- [Status and roadmap](#status-and-roadmap)
- [Licences and credits](#licences-and-credits)

## Features

- **V-Slice 0.8.7** with every week, Weekend 1, the Erect and Pico mixes, Freeplay, Story Mode, Character Select, the results screen and Polymod mods.
- **Self-update**: at launch the game checks this repository's latest release and offers to install it; the new `.nro` is verified before it replaces the old one, and the next launch runs it.
- **Asset installer**: a small `.nro` (about 80 MB) that downloads the official files from GitHub, resumes after a lost connection or a closed game, and verifies every file before keeping it.
- **Cutscenes from the official video files**, decoded on a free CPU core by a minimal LGPL build of FFmpeg (H.264, HEVC and VP9; MP4 and Matroska) and converted on the GPU.
- **Audio driver for Switch** that replaces SDL2's, which can stall for good when its thread runs late; audio recovers after HOME, sleep and long sessions.
- **Memory management for the console's heap**: large-block region, banded texture uploads, single-copy image decoding and per-stage cache purges, tested week by week against the console's memory budget. Native ASTC textures for mods, and a check that stops a song that would not fit instead of closing the game.
- **Clocks** (Switch 1): GPU at 460.8 MHz in handheld and 768 MHz docked (the highest speeds Nintendo allows games), with a CPU boost while loading. On Switch 2 these settings have no effect; its build has its own (below).
- **Switch controls**: Nintendo button layout and names in menus, HD Rumble, a single Joy-Con held sideways, and an options page for Switch settings.
- **Touch mode** in handheld, off by default (Options > Preferences > Nintendo Switch > Touch Controls): menus and songs with the fingers, with the controls of the mobile version. The buttons keep working.
- **Nintendo Switch 2 build** (kaiHEN, [ounce-devkit](https://github.com/ouncebrew/ounce-devkit)): the same game, files and folders; Mesa's glthread for Zink, 4 garbage-collector threads and an optional CPU boost. It updates itself from its own release file. See [Nintendo Switch 2](#nintendo-switch-2).

## Installing

Requirements:

- A Switch running custom firmware with the homebrew menu ([Atmosphère](https://github.com/Atmosphere-NX/Atmosphere)).
- The homebrew menu opened **from a game** (hold R while launching any title), so the game gets the full amount of memory. Applet mode (from the Album) does not have enough memory for the game.
- About 1.1 GB free on the SD card, and internet on the console or a computer to copy the files.

Steps:

1. Download `Funkin.nro` from the [latest release](../../releases).
2. Copy it to `/switch/Friday-Night-Funkin/Funkin.nro` on the SD card.
3. Launch it from the homebrew menu and follow the first-launch screen.

Saves, mods and logs live next to it, in `/switch/Friday-Night-Funkin/` (`saves/`, `mods/`).

The Switch 1 build is also on the [Homebrew App Store](https://hb-app.store/switch/FNFVSliceNX).

### Nintendo Switch 2

A separate build for the Switch 2 running [kaiHEN](https://github.com/ouncebrew/kaihen) (system firmware 23.0.1 only), made with [ounce-devkit](https://github.com/ouncebrew/ounce-devkit). Same game, same files and folders:

1. Download `Funkin-Switch2.nro` from the [release](../../releases) and copy it as `/switch/Friday-Night-Funkin/Funkin.nro`.
2. Open hbmenu by launching a native game while holding **R** (from the second launch on), and start it. The first launch works exactly as on Switch 1: it downloads or checks the game files.

Switch 2 specifics: OpenGL runs through Zink on the Switch 2's Vulkan driver, so the build turns on Mesa's glthread (that work on another core) and lets the garbage collector mark with 4 threads (Switch 1: 2). The CPU boost mode (CPU 1523 MHz instead of 1100, GPU 306 MHz instead of 561) is off by default; `cpu_boost=true` in `/switch/Friday-Night-Funkin/switch2.cfg` turns it on, which helps CPU-heavy songs and can hurt mods with full-screen filters. It updates itself like the Switch 1 build, from the `Funkin-Switch2.nro` of each release (each console only ever downloads its own file). Details: [docs/SWITCH2.md](../docs/SWITCH2.md).

## Mods

Mods use the same format as on PC: copy the mod's folder to `/switch/Friday-Night-Funkin/mods/<mod>/`.

- **Videos** work (`FunkinVideoSprite` in scripts and cutscenes in the mod's `videos/` folder) through the port's own player. 720p plays best; 1080p at 60 fps can skip frames.
- **Memory.** The Switch has about 3 GB for everything, textures included, while a PC has separate video memory. Mods made for PC can load far more textures than that: one song of vs. Sonic.exe needs 1.3 GB of textures. When a song leaves no room after loading (80 % of the memory in use, or a texture that did not fit), the game does not start it and explains why, instead of closing.
- **ASTC textures (4 times less memory).** On a computer, run
  ```bash
  python3 tools/nx-tools/convert_mod_textures.py <mod folder>          # 4x4 blocks: best quality
  python3 tools/nx-tools/convert_mod_textures.py <mod folder> --block 6x6   # 9 times less, for very heavy mods
  ```
  and copy the folder again. It writes a `.astc` file next to each large PNG (the PNGs stay, so the same folder still works on PC) and the Switch loads it instead, in the GPU's native compressed format. `--dry-run` shows the memory before and after without converting anything, `--remove` deletes what it wrote. Menus and UI keep their PNGs. The encoder is [astcenc](https://github.com/ARM-software/astc-encoder) (pass `--astcenc <path>` if it is not installed with the project's haxelibs).

## First launch: the game files

When the official files are missing, the game shows what it needs (size and number of files) and offers to download them:

- Files come only from `raw.githubusercontent.com/FunkinCrew/funkin.assets/<commit>/…`, for the exact version of the game. Nothing else on the console is touched: the files go to `/switch/Friday-Night-Funkin/assets/`.
- Each file is written as `.part`, checked against the SHA-256 listed in the build, and only then renamed. A lost connection is retried automatically; closing the game keeps everything downloaded so far, and the next launch continues from there.
- When everything is in place, the game asks to be closed and opened again, and then loads normally. Later launches skip the check (a few milliseconds).

**Without internet on the console:** the screen shows a QR code and the steps (**Y**) to copy the files from a computer: [docs/GAME_FILES.md](../docs/GAME_FILES.md). The game checks the files on the next launch.

The installer and update screens are in English, or in Spanish when the console is in Spanish.

## Updates

Release builds (Switch 1 and Switch 2) check this repository's latest GitHub release at launch (only when the console is online; at most 5 seconds; with no internet, no answer or nothing new the game just starts, with no screen). When a newer version exists, a screen shows its notes and size:

- **A** downloads it, **B** plays the current version this time, **X** stops asking for that version (saved in `/switch/Friday-Night-Funkin/update.cfg`; a later version asks again).
- The new `Funkin.nro` is written next to the running one as `Funkin.nro.new` and checked against the SHA-256 that GitHub publishes for the release asset. Only then is it swapped in; the previous `.nro` is kept as `Funkin.nro.old` until the next launch, so a failed or interrupted update never leaves the console without a working game.
- The game then asks to be closed (**A**); the next launch is the new version. The game files in `assets/` and the mods are not touched.

The Switch 2 build does the same with `Funkin-Switch2.nro`: each console downloads only its own file, and a release without it offers nothing. Test builds (`-DNX_DEV_TOOLS`) check too, as the version of the last tag; the screen warns that the update is the public build, without the test options. `update_version` and `update_repo` in `nx_devtools.cfg` test the whole flow.

## Building

### Requirements

- [devkitPro](https://devkitpro.org/wiki/Getting_Started) with `devkitA64`, `libnx`, `switch-tools` and these portlibs:

  ```bash
  sudo dkp-pacman -S switch-sdl2 switch-sdl2_image switch-sdl2_gfx switch-sdl2_mixer switch-sdl2_net \
    switch-mesa switch-glad switch-libdrm_nouveau switch-openal-soft switch-freetype switch-harfbuzz \
    switch-libpng switch-libjpeg-turbo switch-libwebp switch-libvorbis switch-libvorbisidec switch-libogg \
    switch-opusfile switch-libopus switch-mpg123 switch-libmodplug switch-flac switch-zlib switch-bzip2 \
    switch-curl switch-pkg-config switch-cmake
  ```

- [Haxe](https://haxe.org/download/) 4.3.7, Git, Python 3, `make`, `curl` and a host C compiler (`gcc`). The first build downloads the FFmpeg 7.1 source from ffmpeg.org.

### Setup

```bash
git clone --recurse-submodules <this repository>
cd Funkin
haxelib --global install hmm
haxelib --global run hmm setup
hmm install                                       # libraries go to ./.haxelib
python3 tools/nx-tools/sync_haxelibs.py           # puts every git library at the commit pinned in hmm.json
haxelib run lime rebuild switch                   # builds liblime.a for Switch
```

The Switch forks of lime, OpenFL, flixel and hxcpp are pinned in `hmm.json`. `sync_haxelibs.py` is needed because hmm checks out the head of a git library's branch instead of its pinned commit.

### Build

```bash
# Public build: the asset-less .nro with the installer
haxelib run lime build switch -release -DNX_SD_ASSETS
python3 tools/nx-tools/package_sd_build.py        # -> export/release/switch/bin/Funkin-sd.nro

# Test build: same, plus logs, telemetry, autotests and test shortcuts
haxelib run lime build switch -release -DNX_SD_ASSETS -DNX_DEV_TOOLS
python3 tools/nx-tools/package_sd_build.py

# Development build with the assets inside the .nro (no installer)
haxelib run lime build switch -release -DNX_DEV_TOOLS
```

Notes:

- The first build compiles FFmpeg (`tools/nx-tools/build_ffmpeg_nx.sh`) into `export/nx-generated/ffmpeg`; later builds reuse it.
- `package_sd_build.py` repacks the `.nro` with a RomFS that only holds lime's asset manifests, the list of official files (with sizes and SHA-256, generated from the `assets` submodule at the official commit) and the code licence. It fails if anything else would end up inside.
- The `assets` submodule must sit at the commit of the official tag; the build checks it.
- `tools/nx-tools/deploy_switch.sh [file.nro]` copies a build to the console over FTP or MTP (after backing up logs and saves).

## Testing

- **Citron** (Switch emulator): `./tools/nx-tools/run_citron_autotest.sh <SCENARIO> <TIMEOUT>` runs a scripted scenario in a test build and checks the game's own trace log. Main scenarios: `REGRESSION_SUITE`, `CUTSCENE_SKIP`, `WEEKEND1_FULL`, `MEMORY_BUDGET`, `AUDIO_DRIVER_STALL`, `SOAK` and, for public builds, `PUBLIC_SMOKE`.
- **Installer on PC**: `tools/nx-tools/installer-test/run_tests.py <manifest>` (verification, repair and state) and `run_download_test.py <manifest>` (a real download from GitHub).
- **Isolation check**: `python3 tools/nx-tools/check_switch_isolation.py` proves that the game files compile on every other platform exactly as the official ones.
- **Console**: test builds write `logs/deep_engine_trace.log` and `logs/installer.log` with timings, memory and audio telemetry.

## How the port is organized

| Path | What it holds |
| --- | --- |
| `source/funkin/`, `assets/` | The official game and its assets submodule. Switch changes in game files only exist inside `#if switch`, so every other platform builds exactly the official code. |
| `source/nx/` | The Switch port: audio driver, video player, asset installer, memory, clocks, input, telemetry and automated tests. |
| `source/nx/macro/` | Compile-time patches applied to lime and OpenFL on Switch, which fail the build if the library code they target changes. |
| `tools/nx-tools/` | Build, packaging, deployment and test tools. |
| `docs/SWITCH_*.md` | Tracker of builds and incidents, technical status, upstream changes per version and session guide (in Spanish). |

Updating to a new V-Slice version is a merge of the official tag plus a check that the isolation checker still reports zero changes outside Switch. `tools/nx-tools/update_upstream.py` runs it step by step (`status`, `merge <tag>`, `build`, `test`) and stops with instructions where a person has to decide; the full procedure is in `docs/SWITCH_TECHNICAL_STATUS.md`. Patches to lime and OpenFL live in this repository (`source/nx/macro/NXLibraryPatches.hx` and `project.hxp`) and fail the build if the library code they target changes.

## Status and roadmap

Done:

- V-Slice 0.8.7 merged and validated in Citron (regression suite, Weekend 1, memory budget, audio stalls, soak).
- Asset-less `.nro` with downloader and verifier.
- Native cutscenes from the official video files.
- Mods with videos, native ASTC textures and the memory check for heavy mods.
- Touch mode in handheld.

In progress / planned:

- Console validation of the installer (with and without internet, interrupted downloads).
- ASTC for the official files, generated on the console after the download, and an automatic converter for mods on the console.
- Performance: internal resolution, garbage collector pauses and animation CPU cost in the heaviest songs.
- Switch 2: measure the build (FPS with and without the CPU boost) and run the full-game test there. Pending list: [docs/SWITCH2.md](../docs/SWITCH2.md#pendientes-y-próximos-pasos-switch-2).
- Heavy mods (Vs. Sonic.exe Triple Trouble drops to ~43 FPS at 1 % lows on both consoles): find whether it is texture uploads on character changes or the full-screen filters.
- Lime 8.3 / SDL3 on Switch (branch `feature/switch-lime83-sdl3`), to follow upstream's newer input and library features.

Known limitations:

- Mods written for APIs added in flixel 6.2 / OpenFL 9.5 (V-Slice 0.8.6+) may not run until the lime 8.3 work lands.
- Editors (chart, stage, animation) are not included, as on mobile.

## Licences and credits

- The game code is © The Funkin' Crew Inc., under the [Apache License 2.0](../LICENSE.md); the Switch port code in this repository uses the same licence. Game assets are proprietary to The Funkin' Crew and are not part of this repository's releases.
- The `.nro` links [FFmpeg](https://ffmpeg.org/) (LGPL 2.1+, minimal build script in `tools/nx-tools/build_ffmpeg_nx.sh`), [OpenAL Soft](https://openal-soft.org/) (LGPL 2.0+), [SDL2](https://libsdl.org/) (zlib), [curl](https://curl.se/) (curl licence), Mesa, FreeType, HarfBuzz and the other devkitPro portlibs under their own licences.
- This port started from the first V-Slice 0.8.1 Switch port by [FunkinNXTeam](https://github.com/FunkinNXTeam) (ヴェン, Andres_Github and the team), which brought the game to the console for the first time. Thank you for that first attempt.
- [Slushi](https://github.com/Slushi-Github) made [lime-nx](https://github.com/Slushi-Github/lime-nx), the Switch backend of lime this port runs on, and [hx_libnx](https://github.com/Slushi-Github/hx_libnx), and also made [Switch Funkin'](https://github.com/Slushi-Github/Switch-Funkin), a Psych Engine port. This project is a separate port of the official V-Slice engine.
- [devkitPro](https://devkitpro.org/) (devkitA64, libnx and the Switch portlibs), [Citron](https://citron-emu.org/) for automated testing, and the HaxeFlixel, OpenFL and lime projects.
- This port is made by djvemo ([leleletus](https://github.com/leleletus)); mtvemo ([serqwjahk](https://github.com/Serqwjahk)) had the idea of making it.
- Friday Night Funkin' by [The Funkin' Crew](https://github.com/FunkinCrew): ninjamuffin99, PhantomArcade, evilsk8r and Kawai Sprite. Please support the official game.
