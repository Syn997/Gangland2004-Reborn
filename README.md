# Gangland Reborn

A new engine for **Gangland** (MediaMobsters, 2004), written from scratch in C++17 with SDL2, OpenGL (4.6, with a
3.3 fallback) and the original Lua 5.0.

Reborn contains **no game content**. It reads the files of an installed copy of Gangland (the archives in
`Data/*.lfm`, the music, the levels, the Lua scripts and the texts in `gangland.exe`) and will not start without them.
You need your own copy of the game.

## Unofficial fan project

Gangland Reborn is an independent, unofficial reimplementation project. It is not affiliated with, endorsed by, or
sponsored by the original developers, publisher, or any current rights holder of Gangland.

Gangland and its associated intellectual property remain the property of their respective rights holders. This
project does not include the original game's assets or software. Users must obtain and provide their own game files.

**Original game files.** Gangland Reborn does not distribute the original game's archives, executable, scripts,
models, textures, maps or other game content. The engine loads supported files from a user's own Gangland
installation. Users are responsible for obtaining and using those files lawfully.

**Third-party licenses.** Reborn builds on SDL2, Lua 5.0, stb and AMD FSR 1; their licenses are in
[`src/licenses/`](src/licenses/README.md) and [`docs/third_party_fsr1.txt`](docs/third_party_fsr1.txt) and are
installed next to the program.

## What you can play today

* **The campaign.** The 16 original Conquest chapters and the twelve challenges run from the game's own level files
  and Lua scripts, all playable and tested; wife and children come along into the next chapter. Profiles, saving
  (with pictures), quick save / load and autosaves.
* **Skirmish (free mode).** The original's 16 multiplayer conquest maps against up to seven computer families: pick
  the map, your boss (Mario, Sonny, Romano or Angelo), each slot's computer (weak to hard, or none) and the victory
  rule; the Hall of Fame keeps the best games.
* **Your family.** Vincenzo in his office with his jobs, the capo and up to five caposottos who each lead a number of
  men, character levels and experience (the XP PROGRESS window), hiring at the tables of your businesses, the weapon
  shop with each type's upgrade path, the family's money, ammunition and goods.
* **The Dynasty.** Beauties in the streets, the proposal and the wedding in the church, the wife at home, children who
  grow up into Enforcer, Lawyer or Seductress leaders.
* **Business.** Customers who shop from business to business, store managers to extort or buy out, their muscle,
  production and goods, liquor in the speak-easies, workers, and each business's collector who carries the takings to
  your safehouse - and drops the money bag when he is robbed.
* **Rivals and the law.** AI families with the original's managers and personalities who hire, expand, attack and
  have children; street cops and the wanted level; the Chief of Police who comes for his "taxes" at 5 pm.
* **Fights.** The original's weapons, spread, rate of fire and reloads, cover and crouching, secondary attacks and
  stealth, dynamite, rockets, grenades and time bombs, healing, groups that march together.
* **The original's look and feel.** Its HUD in the four corners, the round minimap with the fog of war, live 3D
  portraits, its dialogs, cursor icons, fonts and speech, in the language of your copy (German or English).
* **Two looks, one switch.** *Classic* is the original's renderer as in 2004 (its colours are being matched to the
  original in milestone Q). *Modern* (OpenGL 4.5+) adds
  everything at once: smooth edges, soft shadows, shading in corners, glow, real-time light with lit rooms and lamp
  shadows, light shafts and reflections on wet streets, sharp text and 4K with AMD FSR 1; *Film look* puts a film grade
  on top. Weather in both: morning fog, rain with wet streets, and snow with footprints and tyre tracks. HD textures
  made on your PC from your own copy (`UpscaleTextures.bat`).

## Status

| Milestone | Content | State |
|---|---|---|
| 1 - 5 | Engine, archives, models, city; menus and scenarios; movement, path finding and traffic; weapons and combat; missions in Lua 5.0 | done |
| 6 | Player profiles, the campaign screen, settings, saving and loading; buildings like the original (closed, cut away, opened) | done |
| 7 | The family layer: money, businesses and the economy, recruiting and the weapon shop, the original chapter scripts, the Dynasty, building interiors from the original's cost maps | done |
| 8 | The original's look: HUD, language, portraits, minimap, interiors, dialogs, cursor icons, fog of war ([plan](docs/milestone8_gui_plan.md)) | done |
| 9 | The family system: leaders, levels, goods, AI families with the original's managers, rival households, speed for hundreds of people ([plan](docs/milestone9_family_plan.md)); 9C original content only ([notes](docs/milestone9c_original_content.md)); 9D combat that feels right ([plan](docs/milestone9d_combat_plan.md)) | done |
| G | Graphics and animations: the original's lights, running without foot sliding, batched people, the remastered look, FSR, particles, weather and snow ([plan](docs/milestone_g_graphics_plan.md)) | done |
| P | Polish: men for hire at the tables, clicks on the building you see, customers, dialogs that pause the game, the collector, the XP PROGRESS window and recruitment on / off, marches, the Chief of Police, the proposal and wedding ([plan](docs/milestone_p_polish_plan.md)) | done |
| 10 | Free mode (the original's SKIRMISH): 16 maps, computer families at four levels, Vincenzo's random jobs, the win / lose window, the Hall of Fame, victory option (defeat all bosses / endless / none) ([plan](docs/milestone10_free_mode_plan.md)) | done |
| 11 | Free mode test and a short trailer; the AI families hire, keep their capos out of the muscle fights, pick up money bags ([plan](docs/milestone11_12_finish_plan.md)) | done |
| 12 | Every campaign chapter and the twelve challenges playable and tested; wife and children carried into the next chapter; polish: the original's start-up logos, car damage, doors ([plan](docs/milestone11_12_finish_plan.md)) | done |
| R | Resolution: Full HD and 4K screens - the screen's own resolution on the first start, Windows display scaling no longer blurs the picture, sharp text drawn from the system's fonts at the screen's pixel size, the world at full resolution unless it runs slow ([plan](docs/milestone_r_resolution.md)) | done |
| M | Modern graphics: the Classic and Modern looks plus the film look (real-time light in linear HDR, lit rooms with their own lamps, light at the doors at night, relief and highlights on every surface, light shafts and lamp halos in fog and rain, reflections on wet streets, shadows of the lamps and the rooms' lamps) and HD textures made on your PC from your own copy with Real-ESRGAN (`UpscaleTextures.bat`) ([plan](docs/milestone_m_modern_graphics.md)) | done |
| **Q** | **A real 2026 Reborn** - quality, measured against the original itself ([tools/compare](tools/compare/README.md)): see the roadmap below ([plan](docs/milestone_q_2026_reborn_plan.md), [comparison](docs/footage_compare_2026_12_10.md)) | **in progress** (Q.0, Q.1 done; Q.2 under way) |
| 15 | Setup program: pick the original game folder, Reborn is installed next to it | planned |

The details of every package - what the original does (with the addresses in `gangland.exe`), what Reborn does and
how it was tested - are in the milestone plans in [`docs/`](docs/).

## Roadmap: a real 2026 Reborn (milestone Q)

Everything of the original is playable; the next milestone is about **quality**. Chapter 1 of the original was
compared frame by frame with Reborn (a 1080p playthrough of the original against Reborn's automated chapter-1 run, in
both looks). Measured on the game area: Reborn shows about **half the original's colour saturation and warmth**, with
a green-grey cast - in both looks - and a few visible bugs. The plan, in order:

| Package | What changes |
|---|---|
| Q.0 Comparison harness | One command renders fixed reference moments and scores them against the original (brightness, contrast, saturation, warmth, colour distance) with side-by-side reports - "better" becomes a number. |
| Q.1 Bugs from the footage | The end-of-chapter story screen (wrong headline, missing text, wrong button), the stun effect drawn as white shards / a blue blob, the default camera turned 34° instead of looking along the streets, story pictures on wide screens. |
| Q.2 Classic, cleaned up | The original's colours, light, fog and night (from the original's Direct3D setup in `gangland.exe`), brighter rooms like the original - plus a clean-up without new effects: smooth edges, anisotropic filtering, clean cut-outs on trees and fences, stable shadows. |
| Q.3 Modern, nice graphics with the original's mood | Colours graded to the original by default (a colour table fitted on your PC; the film look stays optional), no washed-out haze, ambient occlusion and contact shadows, the characters' own shadows, temporal anti-aliasing and better upscaling, materials (glass, metal, wet asphalt, wood), rim light on the men at night, reflections on cars. Target: 60 fps at 1440p and 3440x1440. |
| Q.3b Modern at night | The look of a modern 1920s top-down game at night: cool dark streets against warm, strong lamp light, shop fronts and marquees that light the pavement, damp cobbles that catch long reflections of every lamp, glowing signs and bulbs, headlight cones, a picture with real contrast that stays readable. Measured: Reborn's night lights come out blue and weak today. |
| Q.5 Interface for today's screens | HUD size that follows the screen by default; **ultrawide 21:9 and 32:9** - a wider view instead of a stretched one, HUD in the corners, dialogs centred, story pictures and the minimap correct, edge scrolling across the full width. |
| Q.4 Motion | Animations at display rate, smooth camera, high-refresh-rate screens without jitter - checked against clips of the original. |
| Q.6 Sound | Car engines, doors, explosions, the remaining speech, 3D positional sound. |

Not planned: controller support. Milestone 15 (the setup program) goes on in parallel.

## How it was made

1. **Reverse engineering, clean room.** `gangland.exe` was analysed with
   Ghidra. The results are written down as notes ([docs/formats.md](docs/formats.md) and the milestone plans):
   archive layout and cipher, models, tile maps, animations, fonts, the building generator, and the game's rules. No
   original code was copied. The engine is written from those notes.
2. **Data driven, like the original.** Almost everything in Gangland is configured by its own `.ini` files and Lua
   scripts. Reborn reads the same files, so the game's data still decides how the city looks and behaves. The
   original's texts are read from your `gangland.exe` at run time instead of being copied into the code.
3. **Reborn's own, where the original has nothing.** Weather, snow, marches, the remastered look and a few rules are
   new; each plan says which parts are Reborn's own.
4. **Moddable.** The original game had no mod support. Reborn reads every file through a layered virtual file system,
   so a mod in `Reborn/mods/<Name>/` can replace or add any game file without touching the installation
   ([docs/modding.md](docs/modding.md)).

## Repository layout

```
Reborn/
├── CMakeLists.txt          root build file (just adds src/)
├── CMakePresets.json       ready-made configurations (Visual Studio, MinGW, Linux)
├── README.md
├── docs/
│   ├── architecture.md     modules and how a frame is made
│   ├── formats.md          the original file formats (reverse-engineering notes)
│   ├── modding.md          how mods work
│   └── milestone*.md       one plan per milestone: research, decisions, tests
├── scenarios/              Reborn's own scenarios and missions shown in the menu (*.ini)
├── mods/                   empty; mods go here
└── src/                    the engine - everything needed to compile is in here
    ├── CMakeLists.txt
    ├── main.cpp
    ├── app/                window, main loop, settings, game-mode registry, command line
    │   ├── screens/        the menus
    │   └── tools/          window-less helpers, the HD texture tool
    ├── modes/              game modes: viewer, gallery, mission, shoot-out
    │   ├── tactical/       select, move, drive, fight (family, economy, police, dynasty)
    │   └── conquest/       the campaign and free mode
    ├── game/
    │   ├── city/           levels, tiles, city builder, buildings (open / closed, cost maps)
    │   ├── navigation/     walk grid, cover
    │   ├── world/          people and cars that move, combat, police, vehicles, effects, weather
    │   ├── characters/     character types, weapons, levels
    │   ├── economy/        businesses, goods, upper floors
    │   ├── families/       families, bosses, dynasties
    │   └── campaign/       chapters, scenarios, profiles, saves
    ├── render/             the renderer
    │   ├── backend/gl/     OpenGL loader, shader programs
    │   ├── shaders/        the GLSL files (world, shadow, post, effects), built into the exe
    │   ├── scene/          what the game hands over, camera, lighting
    │   ├── assets/         texture / model caches, HD texture pack
    │   └── post/           occlusion, bloom, reflections, FSR
    ├── ui/                 2D drawing, fonts and widgets on a 1024x768 canvas; the original's HUD, minimap and dialogs
    ├── audio/              music streaming, sound effects, the rain sound
    ├── script/             Lua 5.0 host and the original's script API
    ├── formats/            binary decoders (MMO, DDS, FMP, VTA, MMF) - no engine dependencies
    ├── core/               logging, strings, maths, ini reader, LFM archives, virtual file system, mods, texts
    ├── licenses/           third-party license texts
    └── third_party/        SDL2 2.30, Lua 5.0 (patched), stb_image, stb_vorbis
```

## Building

Requirements: **CMake 3.20+** and a C++17 compiler. SDL2, Lua and stb are included in `src/third_party`, so nothing
has to be downloaded. OpenGL is loaded at run time, so no GL SDK is needed either.

The result is a single executable, `GanglandReborn(.exe)`, with no DLLs beside it. A post-build step copies
`scenarios/` next to it.

### Windows - Visual Studio 2026 / 2022

```powershell
cmake --preset vs2026            # or vs2022
cmake --build --preset vs2026-release
```

Or open the folder in Visual Studio ("Open a local folder") and pick the `vs2022` preset. Without presets:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

The exe is in `build\vs2026\src\Release\` (with a preset) or `build\src\Release\` (without).

### Windows - MinGW / llvm-mingw

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

### Linux

You need the OpenGL/X11/Wayland development headers that SDL2 builds against, e.g. on Debian/Ubuntu:

```sh
sudo apt install build-essential cmake ninja-build libgl-dev libx11-dev libxext-dev libxrandr-dev \
                 libxcursor-dev libxi-dev libxss-dev libwayland-dev libxkbcommon-dev libasound2-dev libpulse-dev
cmake --preset linux-release
cmake --build --preset linux-release
```

To use the SDL2 installed on the system instead of the bundled copy, add `-DREBORN_USE_SYSTEM_SDL2=ON`.
`src/` is self-contained and can also be configured on its own: `cmake -S src -B build`.

## Installing and running

Put the build into a `Reborn` folder **inside** your Gangland installation, next to `Data`:

```
G:\gangland\GangLand\
├── Data\                    original game files (required)
├── gangland.exe             (required: Reborn reads the original's texts from it)
└── Reborn\
    ├── GanglandReborn.exe
    ├── scenarios\
    ├── mods\
    ├── settings.ini         created by the game
    ├── cache\               created by the game: compiled shaders
    └── savefiles\           created by the game: one folder per player profile with its saves
```

`cmake --install build --prefix "G:/gangland/GangLand/Reborn"` creates exactly that. Then start
`GanglandReborn.exe`. It finds the game by searching upwards from its own folder; use `--game <folder>` if it lives
elsewhere. Reborn never writes into the original installation. Every run writes `reborn.log` next to the exe - check
it first when something goes wrong.

### Playing

* **Single player** opens the player selection (the original profile screen): pick or create a profile (name,
  portrait, difficulty). **Campaign** shows the 16 original Conquest chapters with their pictures and story texts;
  a chapter unlocks when the one before it is completed. Completed chapters and the hero's experience are kept in
  the profile. **Skirmish** is the original's free game on a multiplayer map: the map list by area, your boss with
  his weapon, skills and weakness, and per slot *Weak / Local / Normal / Hard Computer* or *NO CPU*.
* **Saving:** Esc → *Save game* (new save or overwrite, with a picture of the moment), **F6** quick save, **F9**
  quick load. Missions also autosave when a new objective begins. *Load game* lists every save with its picture;
  *Continue* loads the newest one of the current player.
* **Settings:** display mode, resolution, VSync, frame limit, FPS counter; HUD size, sharp text, language (your
  copy's or English); Look (*Classic* / *Modern*) and the film look, weather (Off / On / Winter), HD textures, open
  building under cursor, render scale (FSR, modern look); music and effects volume. A new display mode has to be
  confirmed within 15 seconds or it switches back.
* **Keys and mouse** (Settings → *KEYS AND MOUSE*, like the original's KEY CONFIG): click a key to change it (Esc keeps
  the old one; keys that clash are red), *DEFAULT KEYS*; car driving (click / W A S D), W A S D with men selected
  (scroll / turn them), border scroll speed (0 = off), drag and turn speed, inverted drag and turning. The keys below
  are the defaults.

### Controls

| Key / mouse | Action |
|---|---|
| left click / drag | select your men |
| right click (double: run) | walk; on an enemy: attack; on a store manager: deal; on Vincenzo: his job; on a man for hire: hire; on a car: get in; on a money bag or crate: pick it up; on the Chief of Police in your safehouse: talk |
| Ctrl (or Alt) + right click, or the target button | attack anybody who is not of your family (the police will come) |
| Shift + left click | add a man to the selection or take him out |
| W A S D / arrows / screen edge | scroll |
| mouse wheel | zoom |
| right or middle drag, or Alt held + mouse | rotate, tilt |
| Space held + mouse / a tap of Space | drag the world / the view to the selected men |
| W A S D with men selected | turn them up / left / down / right on the screen, if *W A S D with men selected* is *Turn them* (the original's keys; default: scroll) |
| V / B | turn the view a quarter clockwise / counter-clockwise |
| F1 or E / F2 or R / F3 or C / F4 or F | medikit / reload / crouch or stand up / secondary attack |
| Q (held) | the selected men's stamina |
| X, or a click on a bullet row | bullets: normal / dum-dum (x 1.5 damage) / explosive (x 2), from the family's stock |
| F1 with the car selected | everybody out of the car |
| W A S D / arrows with your car selected | drive it yourself, the camera follows (Settings > Keys and mouse: Car driving "W A S D keys"; the right click still drives too) |
| E while you drive | the view turns with the car / stays |
| 0 - 9 / Ctrl + 0 - 9 | select a group (twice: look at it) / make the selected men that group |
| M | camera to the last alert |
| T | the telephone (your boss's jobs) |
| P | pause / go on (no menu) |
| click the bars under the portrait | the selected man's XP PROGRESS window |
| G | the boss's XP PROGRESS window (the original's boss detail view) |
| Ctrl + T, Ctrl + N / B | time speed (off, 1, 2, 4, 8 hours per second); one hour later / earlier (test keys) |
| F6 / F9 | quick save / quick load |
| F5 | hold fire / auto attack (as in the original) |
| H | camera to your safehouse (again: the next one) |
| F11 | Reborn's information bars over the original HUD |
| F12 | screenshot |
| Esc | pause menu (resume, save, load, settings, restart, main menu) |

### Command line

```
--game <folder>            Gangland installation
--scenario <file.ini>      start a scenario directly
--chapter <n>              start campaign chapter n
--level <n | path>         free roam on level n (see --list)
--hour <0-24>              start time
--cam x,z,yaw,pitch,dist   start camera
--load <file.sav>          continue a saved game
--profile <name>           play as this profile (created if missing)
--difficulty easy|normal|hard   override the profile's difficulty (tests)
--size WxH, --fullscreen   window size / borderless fullscreen for this run (settings.ini is the default)
--look classic|modern|film   the look for this run (film = modern with the film look)
--render-scale <percent>   draw the world smaller and upscale with FSR 1
--weather clear|fog|rain|snow   force the weather for this run
--language auto|english    this run in the copy's language or in English
--list                     list all levels
--lua-test                 load every original Lua script and report
--locale-test              the game copy's language file: texts, file moves, a few examples in both languages
--report-untranslated      list Reborn's own texts that have no translation yet
--model-info <model.mmo>   layers and materials of a model
--dump-shaders             write the built-in shaders to shaders/ (edited copies there replace them)
--dump-nav out.bmp         with --level/--scenario: save the walkable grid as an image (1 px = 0.625 m)
--test-path ax,az,bx,bz    with --dump-nav: can somebody walk from a to b?
--check-doors              every building model with an interior: its door layers, cost map and street door
--list-buildings           with --level/--scenario: list every building (id, name, position, rotation)
--shot out.bmp [--screen main|player|newprofile|campaign|skirmish|load|settings|scenarios|freeroam|loading]
               [--seconds S] [--click x,y[@S]] [--key S:F5] [--mouse x,y]
                           automated test: render off-screen, save a screenshot, exit
--screen skirmish:M:B:L,L   with --shot: start skirmish map M (0 = first of the list) as boss B (0 Mario, 1 Sonny,
                           2 Romano, 3 Angelo) with these computer levels (0 none, 1 weak ... 4 hard)
--shot-every S             with --shot: also save numbered frames every S seconds
--pan R,F[@S]              with --shot: move the camera R m right and F m forward at S s (default 0.5)
--no-autopilot             with --shot: an automated chapter run keeps its camera and men (no autopilot)
--no-fog-of-war            the city is not black where your men have not been (comparison captures)
--msaa N                   multisampling in an automated run (normal play always asks for 4x)
```

## Scenarios

Besides the campaign, the menu lists Reborn's own scenarios: views of the city by day and night, a day cycle, the
character and car gallery, movement, a restaurant shoot-out, the mission "Collection Day", taking a car, families at
war and the crowded city (four families among 200 civilians). A scenario is a small ini file in `scenarios/` (or in a
mod's `scenarios/`):

```ini
[Scenario]
Name        = Little Italy by night
Description = Free camera over the first conquest map at 22:00.
Type        = viewer          ; viewer | gallery | movement | shootout | mission
Level       = data/maps/conquest/little_italy/con1/little_italy.ini
Hour        = 22
Camera      = 222,150,0.0,0.85,40
```

The campaign needs no Reborn file: its chapters come from the game's `data/maps/singleplayer.ini`, and each chapter
runs the scripts its level ini names (`[Logic] Setup / WorldScript / BossGraph`). A scenario can start from a chapter
and change parts of it (tests, mods):

```ini
[Scenario]
Chapter = 1            ; the first Conquest map (or a level ini path)

[Test]
PlayerDamageTaken = 0.15
```

New game modes are a single `.cpp` file in `src/modes/` that registers itself; see
[docs/architecture.md](docs/architecture.md).

## Code conventions

* C++17, namespace `reborn`, one class or topic per file, file names in `snake_case`.
* Types and functions `PascalCase`, members `mCamelCase`, constants `kCamelCase`.
* Every file starts with a header comment that says what it is for. Headers document the public API.
* Reborn's own texts get a German entry in `src/core/localization.cpp`; the original's texts are named by their
  address in `gangland.exe` (`src/core/original_text.h`).
* Format with the included `.clang-format`. No warnings with `-Wall -Wextra` or MSVC `/W4`.

## Licenses

* Reborn engine code: chosen by the repository owner.
* Third-party libraries (SDL2: zlib, Lua 5.0: MIT, stb: MIT / public domain, AMD FSR 1: MIT): the license texts are
  in [`src/licenses/`](src/licenses/README.md) and [`docs/third_party_fsr1.txt`](docs/third_party_fsr1.txt); Lua's
  local patches are described in `REBORN_PATCHES.md`.
* Gangland and all its content belong to their respective owners. This repository contains none of it.
