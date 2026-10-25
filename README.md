# Gangland Reborn

Unofficial fan project

Gangland Reborn is an independent, unofficial reimplementation project. It is not affiliated with, endorsed by, or sponsored by the original developers, publisher, or any current rights holder of Gangland.

Gangland and its associated intellectual property remain the property of their respective rights holders. This project does not include the original game's assets or software. Users must obtain and provide their own game files.

A from-scratch engine for **Gangland** (MediaMobsters, 2004), built in C++ with SDL2, OpenGL 3.3 and the original Lua 5.0.
It reads the game's original files at runtime. **No game content is included; you need your own Gangland install.**

The engine is rebuilt, not copied: every format was worked out (with
Ghidra) and documented in `docs/formats.md`. All code here was then written fresh from those notes.


## Original game files

Gangland Reborn does not distribute the original game's archives, executable, scripts, models, textures, maps or other game content. The engine loads supported files from a user's own Gangland installation. Users are responsible for obtaining and using those files lawfully.

## Status

Milestone 1 city viewer · main menu + scenarios · Milestone 2 buildings, characters and cars (see scenarios in the main menu).

### Milestone 1 — City viewer

| Works | Notes |
|---|---|
| All 12 `Data/*.lfm` archives, including the encrypted ones | lua, text, maps, characters, locale |
| MMO models, DXT textures | all 1,070 models load |
| Level loading from the original level `.ini` + `.fmp` tile maps | 52 levels: all Conquests, Challenges, multiplayer maps, plus your `Custom/` maps |
| Streets, ground tiles, accessories, buildings, wall attachments (signs) | from `maps/tileobjects/*.ini` |
| Upper floors, windows and roofs | approximated from the TopGenerator data; exact rules still being reverse-engineered |
| Day/night cycle | uses the game's own `DaylightValues` colour tables |
| Sun/moon shadows, lit windows at night, searchlights, animated water | |
| Original Lua 5.0 scripts | all 167 compiled scripts load (`--lua-test`); running them comes in Milestone 3 |

Known issues: a few objects render as black quads (likely blended shadow decals); upper-floor and roof placement is approximated; no characters or vehicles yet.

Next milestones: **2** characters + VTA animation, **3** Lua game API running the original missions, **4** gameplay (AI, combat, economy).

## Run it

1. The folder should sit inside your Gangland installation, e.g. `G:\gangland\GangLand\Reborn\`.
2. Start `GanglandReborn.exe`. It finds the game's `Data` folder on its own.
   To point it somewhere else, use `GanglandReborn.exe --game "D:\Games\Gangland"`.

| Control | Action |
|---|---|
| WASD / arrow keys / mouse at screen edge | scroll |
| Mouse wheel, `+` / `-` | zoom |
| Right or middle mouse drag, Q / E, R / F | rotate / tilt |
| Shift | faster scrolling |
| PageUp / PageDown | next / previous level |
| T | run time of day (press again to speed up, up to 8×, then stop) |
| N / B | one hour forward / back |
| F2 / F3 / F4 | shadows / building interiors / gameplay helper layers |
| F12 | screenshot |
| Esc | quit |

Command line: `--level <number | data/maps/...ini>`, `--hour <0-24>`, `--list` (prints all levels),
`--lua-test`, `--size 1920x1080`, `--shot file.bmp` (render one frame and exit).

A log is written to `reborn.log` next to the exe.

## Build it yourself (Windows, Visual Studio 2022)

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```
CMake downloads SDL2 automatically (or set `SDL2_DIR` to an SDL2 devel package). Copy the resulting `GanglandReborn.exe` and `SDL2.dll` into this folder.
Linux works too: `cmake -S . -B build && cmake --build build`.

## Layout

```
src/core/      vfs (mods > loose files > .lfm archives), lfm archive reader, ini, log, math
src/formats/   mmo (models), dds (textures), fmp (tile maps)
src/game/      level (level ini + tile map -> world), tileobjects (catalogues)
src/render/    OpenGL loader, resource caches, renderer (shadows, day/night, water), RTS camera
src/script/    Lua 5.0 host (runs the original compiled scripts)
third_party/   Lua 5.0 (MIT) with two small patches, see REBORN_PATCHES.md
docs/          formats.md, architecture.md, modding.md
mods/          your overrides (see docs/modding.md)
```

## Licences
Engine code: written for this project. Lua 5.0 © Tecgraf/PUC-Rio (MIT). SDL2 © Sam Lantinga (zlib), see `third_party/SDL2-LICENSE.txt`.
Gangland and all its content © MediaMobsters; you need an original copy.
