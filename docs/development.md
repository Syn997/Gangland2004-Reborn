# Developing Gangland Reborn

Everything a contributor needs beyond the [README](../README.md): the layout of the repository, the command line
for tests, Reborn's own scenarios and the code conventions. How the engine works inside is in
[architecture.md](architecture.md); the original's file formats in [formats.md](formats.md); mods in
[modding.md](modding.md).

## Building (details)

Requirements: **CMake 3.22+** and a C++17 compiler. SDL2, Lua, stb, glslang and the API headers of FSR 3, XeSS and
Streamline are included in `src/third_party`, so nothing has to be downloaded. OpenGL and Vulkan are loaded at run
time, so no GL or Vulkan SDK is needed either.

The result is a single executable, `GanglandReborn(.exe)`, that needs no DLLs beside it (the upscalers' DLLs are
optional, see below). A post-build step copies `scenarios/` next to it.

Every release tag (`v*`) is built by `.github/workflows/build.yml` (or by hand from the Actions tab; not on every push,
to save Actions minutes - build and check locally before pushing): Windows (MSVC) and Linux (gcc), both with
`-DREBORN_WARNINGS_AS_ERRORS=ON`, and `tools/check_includes.py` checks the module rules. A failing build shows the
compiler's messages as annotations of the run. The release workflow builds the Windows package when a tag is pushed.
FSR 3, DLSS and XeSS are built on Windows only; elsewhere `upscalers_unavailable.cpp` offers none of them.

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

### FSR 3 (Vulkan, optional)

The FSR 3 choice needs `amd_fidelityfx_vk.dll` next to the exe. It is built from the MIT source of AMD's FidelityFX
SDK 1.1.4 (git, CMake and Visual Studio 2022 or later):

```powershell
powershell -ExecutionPolicy Bypass -File tools\build_fsr3.ps1 -Out <the exe's folder>
```

The release does this by itself. Intel XeSS and NVIDIA DLSS come only as closed DLLs of their makers: Reborn uses
them when they are put next to the exe, and does not ship them. For XeSS that is `libxess.dll` from Intel's XeSS SDK
(github.com/intel/xess, `bin/`). For DLSS it is `sl.interposer.dll`, `sl.common.dll`, `sl.dlss.dll` and
`nvngx_dlss.dll` from NVIDIA's Streamline release (github.com/NVIDIA-RTX/Streamline, `bin/x64/`); with them there,
Vulkan goes through Streamline's interposer.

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

## Repository layout

```
Reborn/
├── CMakeLists.txt          root build file (just adds src/)
├── CMakePresets.json       ready-made configurations (Visual Studio 2026 / 2022, Ninja, Linux)
├── README.md
├── docs/
│   ├── architecture.md     the layers, the modules, a frame, scripts, saving, testing
│   ├── development.md      this file
│   ├── formats.md          the original file formats (reverse-engineering notes)
│   ├── modding.md          how mods work
│   └── milestone*.md       one plan per milestone: research, decisions, tests
├── scenarios/              Reborn's own scenarios and missions shown in the menu (*.ini)
├── mods/                   mods go here; an example with a script and its own buttons (toolbox)
├── dist/                   files the release puts next to the exe (player README, UpscaleTextures.bat)
├── site/                   the project page (GitHub Pages)
├── tools/                  comparison captures, the icon and the page picture, the archive tool, the FSR 3 build
├── .github/workflows/      the release build and the page
└── src/                    the engine - everything needed to compile is in here
    ├── CMakeLists.txt
    ├── main.cpp
    ├── app/                window, main loop, settings, game-mode registry, command line
    │   ├── screens/        the menus
    │   └── tools/          window-less helpers, the HD texture tool
    ├── modes/              game modes: viewer, gallery, mission, shoot-out
    │   ├── tactical/       select, move, drive, fight (family, economy, police, dynasty); its test autopilot
    │   └── conquest/       the campaign and free mode; its test autopilot
    ├── game/
    │   ├── city/           levels, tiles, city builder, buildings (open / closed, cost maps)
    │   ├── navigation/     walk grid, cover
    │   ├── world/          people and cars that move, combat, police, vehicles, effects, weather
    │   ├── characters/     character types, weapons, levels
    │   ├── economy/        businesses, goods, upper floors
    │   ├── families/       families, bosses, dynasties
    │   └── campaign/       chapters, scenarios, profiles, saves
    ├── render/             the renderer: the frame, and what the rest of the engine may ask of the graphics card
    │   ├── passes/         the frame's passes: scene items, geometry, shadows, lights, effects, pictures
    │   ├── backend/gl/     OpenGL: loader, shader programs
    │   ├── backend/vk/     Vulkan: device, targets, pipelines, SPIR-V compiler, ray tracing
    │   ├── shaders/        the GLSL files (world, shadow, post, effects, ui), built into the exe
    │   ├── scene/          what the game hands over, camera, lighting
    │   ├── assets/         texture / model caches, HD texture pack
    │   ├── post/           occlusion, bloom, reflections, temporal anti-aliasing, FSR 1
    │   └── upscale/        the GPU makers' upscalers on Vulkan (FSR 3, DLSS, XeSS), loaded at run time
    ├── ui/                 2D drawing, fonts and widgets on a 1024x768 canvas
    ├── hud/                the in-game interface: the original's HUD, minimap and dialogs; the city map
    ├── audio/              music streaming, sound effects, the rain sound
    ├── script/             Lua 5.0 host, the original's script API, Reborn's missions, the mods' scripts
    ├── formats/            binary decoders (MMO, DDS, FMP, VTA, MMF) - no engine dependencies
    ├── core/               logging, strings, maths, ini reader, LFM archives, virtual file system, mods, texts
    ├── licenses/           third-party license texts
    └── third_party/        SDL2 2.30, Lua 5.0 (patched), stb, glslang; the API headers of FSR 3, XeSS and
                            Streamline (see its README.md)
```

Which module may include which is in [architecture.md](architecture.md#modules). Check it before adding an include
across modules: `python tools/check_includes.py` checks it, and so does the build of every release tag.

## Command line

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
--render-scale <percent>   draw the world smaller and upscale (FSR 1 after Reborn's TAA, or FSR 3)
--aa temporal|msaa|fsr3|dlss|xess   how the Modern look smooths edges in this run (fsr3 / dlss / xess: Vulkan,
                           with their DLLs next to the exe)
--raytracing on|off|full   ray-traced shadows and reflections in this run; full: also global illumination (Vulkan,
                           Modern look, a card with ray tracing)
--ray-debug N              the ray tracing's debug views: 1 no reflection rays, 2 the lamps / 3 the sun unshadowed,
                           4 only the reflection, 5 what the reflection rays meet (dark grey a miss, green opaque, blue a
                           solid item's glass, cyan a see-through item, yellow a lit window, red a lit lamp, magenta
                           untextured, white an unlit item - a neon sign; black: no ray)
--weather clear|fog|rain|snow   force the weather for this run
--language auto|english    this run in the copy's language or in English
--list                     list all levels
--lua-test                 load every original Lua script and report
--locale-test              the game copy's language file: texts, file moves, a few examples in both languages
--report-untranslated      list Reborn's own texts that have no translation yet
--model-info <model.mmo>   layers and materials of a model
--skeleton-test [TYPE]     recover the skeleton (bones, weights) of one or every character type from its vertex
                           animation, print the errors and store it in cache/skins/ (milestone V.1); exit code 2
                           when a type misses rms <= 5 mm / worst <= 30 mm
--export-character TYPE out.glb  write the character type as glTF 2.0 for Blender (milestone V.3): mesh in its
                           rest pose, the recovered skeleton and weights, every state as an animation, plus
                           out_front.png / out_side.png; the textures go next to it as .png
--embed-textures           with --export-character: put the textures into the .glb instead
--dump-shaders             write the built-in shaders to shaders/ (edited copies there replace them)
--renderer vulkan|opengl   this run's renderer (else settings.ini's Renderer: Vulkan, OpenGL where the PC has no
                           Vulkan 1.3 or the renderer cannot start on it)
--vk-shader-test           compile every shader to SPIR-V for the Vulkan renderer and report it (needs no game files)
--dump-nav out.bmp         with --level/--scenario: save the walkable grid as an image (1 px = 0.625 m)
--test-path ax,az,bx,bz    with --dump-nav: can somebody walk from a to b?
--check-doors              every building model with an interior: its door layers, cost map and street door
--list-buildings           with --level/--scenario: list every building (id, name, position, rotation)
--shot out.bmp [--screen main|player|newprofile|campaign|skirmish|sandbox|load|settings|scenarios|freeroam|mods|loading]
               [--seconds S] [--click [r:]x,y[@S]] [--key S:F5] [--mouse x,y]
                           automated test: render off-screen, save a screenshot, exit
--screen skirmish:M:B:L,L   with --shot: start skirmish map M (0 = first of the list) as boss B (0 Mario, 1 Sonny,
                           2 Romano, 3 Angelo) with these computer levels (0 none, 1 weak ... 4 hard)
--screen sandbox[:M:B:L,L[:P[:rules]]]   with --shot: the SANDBOX tab; with a map number (0 Little Italy, 1 Docks,
                           2 Suburbs, 3 The Strip, 4 the joined city) it starts a game like START: boss, computer
                           levels, preset P (0 Standard ... 4 Endless) and rules over it, e.g.
                           sandbox:4:0:3,3,3:1:goalfamilies=0;goalmoney=80000 (keys: game/campaign/sandbox.cpp)
--shot-every S             with --shot: also save numbered frames every S seconds (also: draw every frame, so a
                           temporal method has its history - a plain --shot draws only the last two)
--shot-from S              with --shot-every: the numbered frames start at S seconds
--hold S:KEY:seconds       with --shot: hold a key from S seconds on for that long (e.g. --hold 4:W:6 drives a
                           car with W A S D, --hold "20:Left Alt:5" shows every health bar; several may overlap)
--test-fps N               with --shot: step the run at N frames a second instead of 30 (frame-rate checks: the
                           same [Test] KeyDrive at 15 / 30 / 60 / 144 fps must tell the same story)
--pan-speed R,F            with --shot: the camera glides R / F metres per second (motion tests)
--pan R,F[@S]              with --shot: move the camera R m right and F m forward at S s (default 0.5)
--no-autopilot             with --shot: an automated chapter run keeps its camera and men (no autopilot)
--no-fog-of-war            the city is not black where your men have not been (comparison captures)
--trainer                  your men take no damage, the others three times as much (also in normal play:
                           rushes through a chapter to check its scripts)
--throughput               test runs: the GPU is not waited for after each frame (as in play); the log's
                           "frame intervals" line then says how fast frames follow each other
--msaa N                   multisampling in an automated run (normal play always asks for 4x)
--upscale-textures         the HD texture tool (what UpscaleTextures.bat starts): makes the HD texture pack, no window
    [--upscaler <exe>]     the realesrgan-ncnn-vulkan program to use
    [--upscale-model <name>]   its model (default realesrgan-x4plus)
    [--upscale-limit N]    only the first N textures (tests)
```

To compare a chapter with the original, `python tools/unlock_chapters.py original <Gangland folder>` and
`python tools/unlock_chapters.py reborn <run folder>/savefiles/<name>/profile.ini` open every chapter and challenge in both
games' profiles with the same hero experience per chapter (3000; a chapter starts with the sum of the ones before it)
and the challenges' super units. Close both games first; each profile is backed up once (`.bak`). The original's
profile checksum is described in the tool.

Set `REBORN_VK_PROFILE=1` to have the Vulkan renderer time each pass on the GPU (and the CPU's submit, acquire,
present and waits, draws and descriptor sets per frame); the totals go into `reborn.log` when the game ends.

Set `REBORN_VK_VALIDATION=1` to run Vulkan under Khronos' validation layer: installed with the Vulkan SDK, or
built from source (Vulkan-ValidationLayers) and found through `VK_LAYER_PATH=<folder with
VkLayer_khronos_validation.json>`. Its reports go into `reborn.log` (each kind the first three times) and a count per
kind is written at the end.

## Scenarios

Besides the campaign, the menu lists Reborn's own scenarios: views of the city by day and night, a day cycle, the
character and car gallery, movement, a restaurant shoot-out, the mission "Collection Day", taking a car, families at
war and the crowded city (four families among 200 civilians). A scenario is a small ini file in `scenarios/` (or in a
mod's `scenarios/`):

```ini
[Scenario]
Name        = Little Italy by night
Description = Free camera over the first conquest map at 22:00.
Type        = viewer          ; viewer | gallery | movement | shootout | mission | conquest | balance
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
[docs/architecture.md](architecture.md).

## Code conventions

* C++17, namespace `reborn`, one class or topic per file, file names in `snake_case`.
* Types and functions `PascalCase`, members `mCamelCase`, constants `kCamelCase`.
* Every file starts with a header comment that says what it is for. Headers document the public API.
* Reborn's own texts get a German entry in `src/core/localization.cpp`; the original's texts are named by their
  address in `gangland.exe` (`src/core/original_text.h`).
* No warnings with `-Wall -Wextra` or MSVC `/W4`. The build does not fail on a warning yet, so read its output.
* There are no unit tests. A change is tested with automated runs (`--shot`, the window-less checks above); see
  "Testing" in [architecture.md](architecture.md#testing).

## Releases

Set the new version in `project(GanglandReborn VERSION ...)` in both `CMakeLists.txt` and `src/CMakeLists.txt` (it
goes into the exe's version information), then push a version tag (`git tag v0.5.0 && git push origin v0.5.0`):
`.github/workflows/release.yml` builds the Windows
zip (the `Reborn` folder with the exe, `amd_fidelityfx_vk.dll` built by `tools/build_fsr3.ps1`, `scenarios/`, `mods/`,
`licenses/` and the files in `dist/`) and publishes it
with its SHA-256 hashes. The project page in `site/` goes to GitHub Pages on every push that changes it
(`.github/workflows/pages.yml`); the icon and the page's desk picture are drawn by `tools/icon/make_icon.py` and
`tools/site/make_hero.py`.
