# Gangland Reborn

A new engine for **Gangland** (MediaMobsters, 2004), written from scratch in C++17 with SDL2, OpenGL 3.3 and the original Lua 5.0.

Reborn contains **no game content**. It reads the files of an installed copy of Gangland (the archives in `Data/*.lfm`, the music, the levels, the Lua scripts) and will not start without them. You need your own copy of the game.

# Unofficial fan project

Gangland Reborn is an independent, unofficial reimplementation project. It is not affiliated with, endorsed by, or sponsored by the original developers, publisher, or any current rights holder of Gangland.

Gangland and its associated intellectual property remain the property of their respective rights holders. This project does not include the original game's assets or software. Users must obtain and provide their own game files.

## Original game files

Gangland Reborn does not distribute the original game's archives, executable, scripts, models, textures, maps or other game content. The engine loads supported files from a user's own Gangland installation. Users are responsible for obtaining and using those files lawfully.

## Third-party licenses

Reborn builds on SDL2, Lua 5.0 and stb; their licenses are in [`src/licenses/`](src/licenses/README.md) and are installed next to the program.

| Main menu | Little Italy at night | Character & car gallery |
|---|---|---|
| original artwork, *Reborn* title | lit windows, haze, moon light | every character type and car |

## Status

| Milestone | Content | State |
|---|---|---|
| 1 | Archives, models, textures, tile maps, city rendering, Lua 5.0 loads all original scripts | done |
| 2 | Main menu, test scenarios, generated upper floors and roofs, characters, cars | done |
| 3 | Character and car movement: path finding, traffic, getting in and out of cars | done |
| 4 | Weapons and combat: shooting, cover, wounds, death; open building interiors; cinematic shoot-out scenario | done |
| 5 | Missions in Lua 5.0 (objectives, splash screens, boss dialogs, timers); the first campaign mission rebuilt as a scenario (removed in 9C: the campaign runs the original scripts) | done |
| 6 | Player profiles and the campaign (16 original chapters, chapter 1 playable); settings (window / borderless / fullscreen, VSync, frame limit); saving and loading during missions | done |
| 6.1 | Buildings like the original: closed, cut away in front of the camera, opened when your units walk in, with complete interiors | done |
| 7.1 | The family (money, ammunition, leader bar, resource bar) switched on per scenario; Vincenzo in his office on the phone with his household, like the original's setup | done |
| 7.2 | Businesses like the original: customers who walk in and spend, store managers to extort (25%) or buy out (partner, 50%), money collected by your men, business panel; rival families own businesses | done |
| 7.3 | Recruiting and weapons: men for hire in your businesses, the arms dealer's weapon shop, the family's ammunition stocks | done |
| 7.4 | The boss's telephone and side jobs: the original chapter scripts run in Reborn. Chapter 1 (Little Italy) is played from the campaign through the game's own scripts - Vincenzo's jobs (face to face - the phone only once you are the boss, fixed in 7.6), both T-Gun missions - with stun weapons, medikits (F1), Big Mamma's healing, gas grenades, patrols and guards, the original's boss modes (income share, taking over when the boss dies) and win/lose rules, and saving | done |
| 7.5 | Dynasty: beauties in the streets (engage one with your capo), the wedding at the church, the wife in your safehouse, children (50 s "do not disturb", the original's XP rules) growing into Enforcer / Lawyer / Seductress leaders; saved with the game, Lua `getspouse` / `getcapochildren` | done |
| 7.6 | Review (docs/review_7_6.md): what must be rewritten before the next milestones; the boss talks to you face to face (the phone only once you are the boss); faster lookups for big families | done |
| 7.7 | Before milestone 8 (from the review): building interiors and doors from the original's own cost maps (0.625 m walk grid like the original - no more walking through walls), a business opens as one interior; the game modes split into smaller files (HUD, economy, dynasty, rules, boss, tests); no more light-blue holes in buildings (interiors always drawn, buildings you have been in are shown cut open) | done |
| 8 | Side-by-side test of the first mission in the original and in Reborn: the information shown during the mission (icon sizes, selected units, panels) must look very similar - the selected units in a modern 2026 style; the differences become the next to-dos (plan: docs/milestone8_gui_plan.md) | in progress |
| 8a | The original's HUD in the four corners, placed to the pixel from the original's screenshots: capo and his men top left, money / medikits / explosives / poison / the three bullet stocks in the left column, the goods top right, the selected man (weapon, magazine, kills, function bar, target button) bottom left, Vincenzo's portrait with blinking eyes and the gold objective line bottom right, the phone only while it rings; fonts from the game's fonts.ini (Impact); HUD size setting; Reborn's bars only with F11 | done |
| 8c | Language: Reborn speaks the language of your game copy - the texts of data/locale/*.lcl (scripts, messages, menus) and its voices and pictures (the file moves of the same file); German copy = German, English copy = English; "Language" in the settings switches to the original English | done |
| 8d | Live 3D portraits in the HUD like the original: the capo and the selected man are rendered from the original's own portrait camera (character.ini `crwcampos`) into their frames | done |
| 8e | The original's round minimap top right: the city where your men have been (fog of war), people as dots, the boss as a red cross-hair, alerts and the job's targets pulsing, the camera's view; the rim with "N" turns with the camera; click it to look there | done |
| 8f | Inside buildings like the original: sunken floors and stairs (the arms dealer's shop is 1 m below the street - people walk down), see-through glass counters, the store manager behind his counter and Vincenzo on his office chair (the cost maps' work spots), green arrows at the job's building, the street darkens while your man is inside | done |
| 8g | Dialogs and screens like the original: the boss's talk dialog with his live portrait and the green text 0x694e28 button, the loading / splash screen with the level's story and START, the deal dialog at the HUD's size; the camera as close as the original's; dashed red rings under your selected men, corner brackets under the man the mouse points at, the original's cursor icons (attack, talk, hire, marry, enter vehicle) | done |
| 8h | Bugs from the side-by-side test: the boss on his chair cannot be pushed off it and nobody walks through him (a round wall around his chair); take any car of the traffic (it stops, the driver runs away scared), F lets everybody out; cars measured by their body, not their headlight beams (traffic stopped 10 m before people); new scenario 12 "Take a Car" | done |
| 8i | The original's fog of war on the city: what your men have never seen stays black (the minimap's explored map, saved with the game; `[Scenario] FogOfWar = 0` turns it off); driving explores too; people cannot walk through cars any more (a parked car blocks the walk grid, paths go around it) | done |
| 8b | Numbers from gangland.exe (Ghidra): the talk dialog centred on the screen with the original's portrait window, name and button places (127 x 25 at 353 / 220, y 200) and InformationDialog fonts; START is the original's Main_Button (128 x 32, 140 / 40 px from the corner); cursor icons at (3, 3) under the arrow; the job's green arrows 3 m up and pulsing (sin(5 t) * 0.2 + 1.1); minimap 128 m across its 190 px disc | done |
| 9 | The family system: boss, capos and soldiers like the original, 50-100 men per boss, AI families with the original's managers and personalities (plan: docs/milestone9_family_plan.md) | in progress |
| 9.0 | Camera like the original: the eye stays 30 m above the street and zooming narrows the view (gangland.exe 0x60d4e0); zoom and tilt limits from the game's config/user.ini [Camera] (ZoomMin 0.16 / ZoomMax 0.5 / PitchMin 0.5 / PitchMax 1.5 = 7.2 - 22.9 m, gangland.exe 0x5afee0); buildings standing between the camera and the lower half of the screen or your men are cut down to their ground floor | done |
| 9.7 | Weapons and upgrades like the original: each man carries one weapon from his character type's upgrade path; the arms dealer's shop shows the types of your men there with their number and sells each type's next weapons for all of them at once - the price is what each new weapon costs more than the old one, "Bought" when everybody has it; nobody is given a worse weapon | done |
| 9.8 | Character levels: experience from damage dealt and men hired, 3 levels for everybody and 6 for the heroes (thresholds read from your gangland.exe), each level with the characterproperties' own armour and accuracy; level-ups announced with the original's messages and sound; the yellow experience bar and level stars in the leader bar and the selected man's panel; the campaign hero keeps his experience from chapter to chapter in your profile | done |
| 9.3 | Leaders: every family has a capo and up to five caposottos (heroes and grown-up children take a free place by themselves); together they command a limited number of men - a hero 2 + his leadership level (from experience: damage dealt, men hired), an heir 12 / 4 / 6 as capo, 2 as caposotto - which hiring and the scripts' `addmember` respect; specialists up to 8; the leader bar shows three caposottos; Reborn's mission 1 rebuild started the hero alone, as the original (since removed, 9C) | done |
| 9.2 | One family object: `Family` (game/family.h) holds a family's name, boss, boss mode, capo, members, money, ammunition, safehouses, spouse and kills; `FamilySystem` keeps all families of a game (family 0 = yours); the original scripts' `ScriptFamily` is only a view of it - the player's boss mode is no longer copied between two places | done |
| 9.1 | Families at war: rival families fight each other unless allied (Lua `family.makealliance / breakalliance`, saved); everybody sorted into 8 m squares so enemy searches, crowds and clicks stay fast with hundreds of people; new scenario 13 "Families at War" (two rival families, 500 people) | done |
| 9C | Original content only (audit and notes: docs/milestone9c_original_content.md): the game's texts and the heroes' experience tables are read from your own gangland.exe instead of being written into the code; the campaign starts every chapter straight from the game's level files and scripts (no `campaign.ini`, no chapter scenario; `--chapter N`, `[Scenario] Chapter = N` for tests and mods); Reborn's rebuild of the original mission 1 replaced by Reborn's own mission "Collection Day"; Reborn's scenarios use their own names; third-party licenses in `src/licenses/`, disclaimer above | done |
| 9D | Combat that feels right (user request 2026-10-30: the animations and weapons are clunky; plan: docs/milestone9d_combat_plan.md): side-by-side fights in the original and in Reborn, then smooth animation changes (blending, aim / fire / reload / hit / die without pops), the original's rate of fire, reload times, spread, range and damage per weapon, muzzle flash, tracers and impacts, hit reactions, crouching and cover, melee; includes the combat balance left from milestone 8 (8.12) and milestone 13's running animations | in progress: aimed bullets with the original's spread, tracers and impacts, animation cross-fades, crouching between shots, the maps' seek-cover data (enemies step into cover when a fight starts, the wounded run for cover and heal there); chapter 1 is won at full damage. Side-by-side bugs fixed: animations play at the right speed (the dead fall), police station and churches open, street cops and the wanted level, attacking civilians (target button or Alt + right click), the original's speech and more sounds. Second round: the dead lie down (the crossfade never ended), Vincenzo's dialog opens by itself in his room, the store managers' muscle (hired men who defend the business and refuse deals) and respect, stamina and the characters' [Balancing] data, enemies' medikits limited, every Reborn text in German on a German copy. Crouching on order (F3 / C) with the original's function bar; the AI heals again while it has medikits. The first jobs' shops (arms dealer, bistro) have their hired man from the start, as in the original. Guns sit right in the hands (and upgraded guns show); right click Vincenzo to hear his new job |
| 9b | Goods like the original: every business the family owns makes its `Production` every 3 s (half for an extortioner), customer-dependent ones per paying customer; the distillery calls passers-by in as distillers (+4 liquor each); the HUD's goods column shows the map's goods with the original's tooltips; speak-easies and gambling dens double their back-room takings with 4 liquor when the owner switches liquor on (business panel); arms dealers deliver ammunition every minute (the stand-in ammo box is gone); thieves steal a rival's liquor and ammunition; the original scripts' goods functions | done |
| 9.4 | AI families with the original's managers and personalities (`aisettings` x the map's `PlayerN_Modifiers`): money and ammunition top-ups, International Connections bought with goods, the UnitManager's needs up to `RecruitLimit`, the BusinessManager's wanted business for the leaders (a passive capo stays home), attacks on what their men have seen, defence of hurt men and businesses, exploration teams; safehouses change hands when a rival stands in one nobody defends | done |
| 9.5 | Households of the rival families: a rival capo with a wife (from the map setup) goes home to make a child when his personality's MatePriority allows (task Mating, MateMinSeconds), with the same child sequence as yours; the grown child leads the family's men as caposotto and takes businesses. The chapters' own data decides: children grow up only in Little Italy (`ChildrenGrowUp = 0` from chapter 5) | done |
| 10 | Free mode: the whole original game with rival bot families, random boss missions, take over the safehouse, random encounters, original map and enemy options, win conditions (none / defeat all bosses / endless) | planned |
| 11 | Free mode test and a short trailer | planned |
| 12 | The remaining campaign missions, one at a time, each tested | planned |
| 13 | Better animations (running) - moved into 9D | planned |
| 14 | Graphics: OpenGL 4.6, better lighting, 4K, upgraded textures, textures and shaders prepared before the main menu | planned |
| 15 | Setup program: pick the original game folder, Reborn is installed next to it | planned |

## How it was made

1. **Reverse engineering, clean room.** `gangland.exe` was analysed with Ghidra. The results are written down as **file format notes** ([docs/formats.md](docs/formats.md)): archive layout and cipher, models, tile maps, animations, fonts, building generator rules. No original code was copied. The engine is written from those notes.
2. **Data driven, like the original.** Almost everything in Gangland is configured by its own `.ini` files and Lua scripts. Reborn reads the same files, so the game's data still decides how the city looks and behaves.
3. **Moddable.** The original game had no mod support. Reborn reads every file through a layered virtual file system, so a mod in `Reborn/mods/<Name>/` can replace or add any game file without touching the installation ([docs/modding.md](docs/modding.md)).

## Repository layout

```
Reborn/
├── CMakeLists.txt          root build file (just adds src/)
├── CMakePresets.json       ready-made configurations (Visual Studio, MinGW, Linux)
├── README.md
├── docs/
│   ├── architecture.md     modules and how a frame is made
│   ├── formats.md          the original file formats (reverse-engineering notes)
│   └── modding.md          how mods work
├── scenarios/              Reborn's own test scenarios shown in the menu (*.ini)
├── mods/                   empty; mods go here
└── src/                    the engine - everything needed to compile is in here
    ├── CMakeLists.txt
    ├── main.cpp
    ├── app/                window, main loop, menus, game-mode registry, command line
    ├── modes/              game modes: viewer, gallery, tactical (movement + combat), shoot-out cinematic
    ├── game/               levels, city builder, building tops, characters, weapons, vehicles, navigation, world
    ├── render/             OpenGL loader, shaders, texture/model caches, lighting, renderer
    ├── ui/                 2D drawing, fonts and widgets on a 1024x768 canvas
    ├── audio/              music streaming and sound effects
    ├── script/             Lua 5.0 host
    ├── formats/            binary decoders (MMO, DDS, FMP, VTA, MMF) - no engine dependencies
    ├── core/               logging, strings, maths, ini reader, LFM archives, virtual file system, mods
    └── third_party/        SDL2 2.30, Lua 5.0 (patched), stb_image, stb_vorbis
```

## Building

Requirements: **CMake 3.20+** and a C++17 compiler. SDL2, Lua and stb are included in `src/third_party`, so nothing has to be downloaded. OpenGL is loaded at run time, so no GL SDK is needed either.

The result is a single executable, `GanglandReborn(.exe)`, with no DLLs beside it. A post-build step copies `scenarios/` next to it.

### Windows - Visual Studio 2022

```powershell
cmake --preset vs2022
cmake --build --preset vs2022-release
```

Or open the folder in Visual Studio ("Open a local folder") and pick the `vs2022` preset. Without presets:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

The exe is in `build\src\Release\`.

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

### Building only `src/`

`src/` is self-contained and can be configured on its own: `cmake -S src -B build`.

## Installing and running

Put the build into a `Reborn` folder **inside** your Gangland installation, next to `Data`:

```
G:\gangland\GangLand\
├── Data\                    original game files (required)
├── gangland.exe
└── Reborn\
    ├── GanglandReborn.exe
    ├── scenarios\
    ├── mods\
    ├── settings.ini         created by the game (display, frame rate, graphics, audio)
    └── savefiles\           created by the game: one folder per player profile with its saves
```

Reborn never writes into the original installation; everything it creates stays in its own folder.

### Playing

* **Single player** opens the player selection (the original profile screen): pick or create a profile (name, portrait, difficulty). **Campaign** shows the 16 original Conquest chapters with their pictures and story texts; each is played straight from the game's own level files and scripts, in order (a chapter unlocks when the one before it is completed; chapter 1 is the tested one). Completed chapters are kept in the profile.
* **Saving:** Esc → *Save game* (new save or overwrite, with a picture of the moment), **F5** quick save, **F9** quick load. Missions also autosave when a new objective begins. *Load game* (main menu and pause menu) lists every save with its picture; *Continue* loads the newest one of the current player.
* **Settings:** display mode (windowed, borderless fullscreen, exclusive fullscreen), resolution, VSync (off / on / adaptive), frame limit (unlimited, 30 ... 240 FPS), FPS counter, shadows, building cut-away, music and effects volume. A new display mode has to be confirmed within 15 seconds or it switches back.

`cmake --install build --prefix "G:/gangland/GangLand/Reborn"` creates exactly that. Then start `GanglandReborn.exe`. It finds the game by searching upwards from its own folder. Use `--game <folder>` if it lives elsewhere.

Every run writes `reborn.log` next to the exe. Check it first when something goes wrong.

### Controls

| Key | Action |
|---|---|
| W A S D / arrows / screen edge | scroll |
| mouse wheel | zoom |
| right or middle drag, Q / E, R / F | rotate, tilt |
| T | time speed (off, 1, 2, 4, 8 hours per second) |
| N / B | one hour later / earlier |
| F2 / F3 / F4 | shadows / open every building (debug) / helper layers (in the game modes F2 and F3 are the original's reload and crouch) |
| F11 | Reborn's information bars (scenario, clock, help line, civilians / cars) over the original HUD |
| F5 / F9 | quick save / quick load |
| F12 | screenshot |
| Esc | pause menu (resume, save, load, settings, restart, main menu) |

The scenarios add their own controls; the bottom bar lists them (F11 in the game modes with the original HUD). In the movement and shoot-out scenarios: left click or drag to select, right click to walk (double: run), right click an enemy or a store manager's muscle to attack (Alt + right click, or the target button and a left click, attacks anybody who is not of your family - the police will come), in the original chapters right click Vincenzo to talk to him when he has a job for you, right click a car to get in (a car of the traffic stops, its driver gets out and runs away - the car is yours), F (or X) to get out, F1 medikit, F2 reload, F3 or C crouch / stand up (crouching men aim better and take less damage).

### Command line

```
--game <folder>            Gangland installation
--scenario <file.ini>      start a scenario directly
--level <n | path>         free roam on level n (see --list)
--hour <0-24>              start time
--cam x,z,yaw,pitch,dist   start camera
--load <file.sav>          continue a saved game
--profile <name>           play as this profile (created if missing)
--difficulty easy|normal|hard   override the profile's difficulty (tests)
--size WxH, --fullscreen   window size / borderless fullscreen for this run (settings.ini is the default)
--list                     list all levels
--lua-test                 load every original Lua script and report
--model-info <model.mmo>   layers (faces, heights, materials) and materials of a model
--locale-test              the game copy's language file: texts, file moves, a few examples in both languages
--language auto|english    this run in the copy's language or in English (settings.ini: [Interface] Language)
--dump-nav out.bmp         with --level/--scenario: save the walkable grid as an image (1 px = 0.625 m)
--test-path ax,az,bx,bz    with --dump-nav: can somebody walk from a to b (with the scenario's open buildings)?
--check-doors              every building model with an interior: its door layers, cost map and street door
--list-buildings           with --level/--scenario: list every building (id, name, position, rotation)
--shot out.bmp [--screen main|player|newprofile|campaign|load|settings|scenarios|freeroam|loading]
               [--seconds S] [--click x,y[@S]] [--key S:F5]
                           automated test: render off-screen, save a screenshot, exit
--shot-every S             with --shot: also save numbered frames every S simulated seconds
```

## Scenarios

A scenario is a small ini file in `scenarios/` (or in a mod's `scenarios/`). It names a level and a game mode:

```ini
[Scenario]
Name        = Little Italy by night
Description = Free camera over the first conquest map at 22:00.
Type        = viewer          ; viewer | gallery | movement | shootout | mission
Level       = data/maps/conquest/little_italy/con1/little_italy.ini
Hour        = 22
Camera      = 222,150,0.0,0.85,40
```

New game modes are a single `.cpp` file in `src/modes/` that registers itself; see [docs/architecture.md](docs/architecture.md).

The campaign needs no Reborn file: its chapters come from the game's `data/maps/singleplayer.ini`, and each
chapter runs the scripts its level ini names (`[Logic] Setup / WorldScript / BossGraph`). A scenario can start
from a chapter and change parts of it (tests, mods):

```ini
[Scenario]
Chapter = 1            ; the first Conquest map (or a level ini path)

[Test]
PlayerDamageTaken = 0.15
```

## Code conventions

* C++17, namespace `reborn`, one class or topic per file, file names in `snake_case`.
* Types and functions `PascalCase`, members `mCamelCase`, constants `kCamelCase`.
* Every file starts with a header comment that says what it is for. Headers document the public API.
* Format with the included `.clang-format`.
* No warnings with `-Wall -Wextra` or MSVC `/W4`.

## Licenses

* Reborn engine code: chosen by the repository owner.
* Third-party libraries (SDL2: zlib, Lua 5.0: MIT, stb: MIT / public domain): the license texts are in
  [`src/licenses/`](src/licenses/README.md); Lua's local patches are described in `REBORN_PATCHES.md`.
* Gangland and all its content belong to their respective owners. This repository contains none of it.
