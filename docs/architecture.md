# Architecture

How the engine is put together: the rules, the modules, a frame, and where the code does not follow the rules yet.
The build, the command line and the conventions are in [development.md](development.md); the original's file
formats in [formats.md](formats.md); mods in [modding.md](modding.md).

## Principles

* **The game's own data.** The city, the people, the sounds, the texts and the rules come from the player's Gangland installation. Reborn ships no game assets. Reborn's own are only what the original does not have: the weather's effects, the Modern look, sharp text drawn with the system's fonts, its test scenarios and two example mods.
* **Data driven.** Behaviour is configured by the game's own `.ini` files and Lua scripts. The engine provides the systems those files configure.
* **Layers, not edits.** All files are read through the virtual file system. Mods are layers on top, and the installation is never written to.
* **Written from notes.** `gangland.exe` was studied with Ghidra and the results written down ([formats.md](formats.md), the milestone plans). The code is written from those notes; no original code is copied.
* **One direction of dependencies.** A module includes only modules below it (see the next section and its exceptions).

## Modules

A module may include the modules on the lines below its own, never the ones above. Modules on the same line do not
include each other, with the one exception named on the first line.

```
 app/      modes/     the program (window, main loop, menus, saving) and the game modes.
                      modes/ sees app/ only through app/game_mode.h; app/ never includes modes/
 script/   hud/       Lua (the original's scripts, Reborn's missions, the mods' scripts); the original's HUD
 game/                the city, its people, families, economy and campaign
 ui/                  2D drawing, text and widgets
 render/   audio/     the renderer (OpenGL and Vulkan); music and sounds
 formats/             pure decoders: bytes in, structs out
 core/                log, strings, maths, ini, LFM archives, VFS, mods, keys, texts
 third_party/         SDL2, Lua 5.0, stb, glslang; the headers of FSR 3, XeSS and Streamline
```

`script/` and `hud/` sit above `game/` because they read and change the world: the original's script functions
work on `World`, `Economy`, `Family` and `Level`, and the HUD shows a man's weapons and levels. `game/` knows neither.

Only `render/` talks to the graphics API. The game, the interface and the app use `render/gpu.h`,
`render/ui_batch.h` and the `Renderer`. (The window's OpenGL context is still made in `app/app.cpp`.)

Every module has subfolders by topic; includes always name the full path from `src/`
(`#include "game/world/world.h"`). CMake picks up every `.cpp` / `.h` below a module's folder.

| Folder | Files | Responsibility |
|---|---|---|
| `core/` | `vfs` | case-insensitive lookup of virtual paths over archives, loose files and mods |
| | `lfm_archive` | Gangland's `.lfm` archives and their XOR cipher |
| | `ini_file` | the game's ini dialect |
| | `mod_manager` | finds `Reborn/mods/*`, reads `mod.ini` and `enabled.ini`, mounts the mods in priority order |
| | `localization`, `original_text` | the game's texts and Reborn's own (English / German) |
| | `keys` | key bindings |
| | `math_types`, `strings`, `random`, `log`, `frame_probe` | basics |
| `formats/` | `mmo_model`, `dds_image`, `fmp_map`, `vta_animation`, `mmf_font` | one decoder per file format, no graphics API, no engine state |
| | `binary_reader` | the bounds-checked reader the decoders share |
| `render/` | `renderer` | the frame: which passes run, in which order, into which buffers (`Renderer::Draw`) |
| | `renderer_internal` | what the renderer's files share: constants, small helpers, the modern look's numbers |
| | `renderer_vk` | the renderer's programs, targets and sun shadows on Vulkan |
| | `gpu` | all the rest of the engine may ask of the graphics card: textures, the frame (clear, read back), character meshes; `gpu.cpp` sends it to OpenGL or Vulkan |
| | `ui_batch` | the 2D layer's textured triangles |
| | `gfx`, `shader_program` | the passes' draw calls and programs on either API |
| `render/passes/` | `scene_items` | the static scene sorted into items; buildings' parts (closed, cut away, open), shades |
| | `geometry` | drawing the city, the cars and the people; the per-frame uniforms |
| | `shadows`, `lights` | the sun's shadow map; the lamps (the original's chosen lights, the modern light lists, the lamps' shadow cubes) |
| | `effects`, `pictures` | sprites, rain, snow tracks; the HUD's portraits and the shop's model views |
| `render/backend/` | `gpu_backends` | the two implementations behind `gpu.h` and `ui_batch.h` (only `gpu.cpp` includes it) |
| `render/backend/gl/` | `gl_api`, `shader` | OpenGL functions loaded at run time through SDL; GLSL programs |
| | `gpu_gl`, `ui_batch_gl` | `gpu.h` and `ui_batch.h` on OpenGL |
| `render/backend/vk/` | `vk_api`, `vk_device`, `vk_targets`, `vk_program`, `vk_draw` | Vulkan loaded at run time through SDL; the device, its frames, textures and buffers; render targets and their passes; programs and pipelines |
| | `spirv_compiler` | the GLSL compiled to SPIR-V with glslang when the game starts |
| | `vk_raytracing`, `vk_ray_geometry` | the scene's acceleration structures for the shaders' ray queries |
| | `gpu_vk`, `ui_batch_vk` | `gpu.h` and `ui_batch.h` on Vulkan |
| `render/shaders/` | `world/`, `shadow/`, `post/`, `effects/`, `ui/` | the GLSL files (`.vert`, `.frag`, shared `.glsl` with `#include`), built into the exe by `embed_shaders.cmake`; one source for both APIs |
| | `shader_sources` | the C++ names of the shaders, the modern, ray-traced and instanced variants |
| `render/scene/` | `scene_types` | what the game hands to the renderer: `StaticObject`, `DynamicDraw`, `CharacterDraw`; key-frame sampling |
| | `lighting` | sun / moon / haze for an hour of the day, the weather's light |
| | `camera` | the orbiting strategy camera |
| `render/assets/` | `texture_cache`, `model_cache` | DDS → texture, MMO → vertex buffers, cached by path |
| | `texture_pack`, `texture_tools` | the HD texture pack; mipmaps and compression |
| `render/post/` | `post_process` | ambient occlusion, bloom, the modern look's reflections, light in the air, tone curve, temporal anti-aliasing, FSR 1 |
| `render/upscale/` | `upscaler`, `fsr3_upscaler`, `dlss_upscaler`, `xess_upscaler`, `upscalers_unavailable`, `vk_requirements` | an upscaler of a GPU maker in place of the TAA on Vulkan (composite, depth and velocity in, the window's picture out); each DLL is loaded from the exe's folder (Windows only; elsewhere none is offered); what they need from the Vulkan instance and device as it is made |
| `audio/` | `audio` | OGG music stream, WAV/OGG effects, software mixer |
| `ui/` | `ui`, `font_table` | 2D quads, MMF text, buttons and lists on the 1024×768 canvas |
| `game/city/` | `level` | a level ini + its tile map |
| | `tile_catalog` | object ids → model, type, ground cost; buildings and TopGenerator parts |
| | `city_builder` | tile map → placed objects |
| | `daylight_curve` | daylight colour per hour |
| | `building_visibility`, `building_cost_map`, `guard_posts` | buildings open / cut away / closed; each room's cost map (walls, doors, defend spots); where a guard of a building stands |
| `game/navigation/` | `nav_grid` | walkable cells and road tiles from the map, A* and road routing |
| | `cover_map`, `spatial_grid` | cover cells; neighbour lookup |
| `game/world/` | `world`, `balance` | agents and cars that move: orders, wandering, traffic, getting in and out of cars; Reborn's balance rules (Settings: Balance) |
| | `world_combat`, `world_police` | attacks, hits, reloading, cover, wounds, death, civilians fleeing; the police |
| | `vehicles`, `particles`, `weather`, `speech` | vehicle types and driving; effects; rain and snow; voices |
| | `world_driving`, `street_props` | a car driven with the keys as a body: crashes, kerbs, people run over, drive-by (T.6); lamps, trees and hydrants a car knocks over |
| `game/characters/` | `character_library` | character types, morph animations, clothing variants, stats, hand sockets |
| | `character_smooth` | rounder people: the meshes and every key frame subdivided when loading |
| | `character_levels`, `ai_settings` | experience levels; AI tuning |
| | `weapons`, `weapon_upgrades` | weapon types from `weaponproperties/*.ini`; upgrades |
| `game/economy/` | `economy`, `goods`, `business_catalog`, `top_generator` | businesses, rackets and goods; upper floors, window drapes and roofs (rules from `gangland.exe`) |
| `game/families/` | `family`, `family_relations`, `dynasty`, `leaders`, `boss_graph` | the families, their bosses and heirs |
| `game/campaign/` | `campaign` | the original Conquest chapters from `maps/singleplayer.ini`, each run from its level ini (`scenario.h` MakeChapterScenario) |
| | `scenario` | scenario files for the menu |
| | `profiles`, `hall_of_fame` | player profiles (name, portrait, difficulty, campaign progress) in `Reborn/savefiles/`; best results |
| | `save_game` | save file writer / reader, value encoding, the list for the load screen |
| `script/` | `lua_vm` | Lua 5.0 host for the original `.luac` scripts |
| | `original_api`, `original_runtime` | the original's script functions (`charactercmd`, `game`, `world`, `family` ...), bound to the world, the economy and the families |
| | `mission_script` | Reborn's own missions as Lua coroutines, through the `MissionHost` interface |
| | `mod_scripts`, `mod_event` | the mods' `scripts/*.lua`, run in every game; the game events they hear |
| `hud/` | `hud`, `hud_layout`, `minimap`, `city_map`, `npc_dialog`, `splash_screen` | the in-game interface; the map of the whole city (M) |
| `app/` | `app` | window, frame loop, loading (also from a save), input, screen navigation |
| | `settings` | `Settings` (settings.ini), display modes, VSync, frame limiter |
| | `game_mode` | the `GameMode` interface, `GameContext`, and the self-registering registry |
| | `command_line` | options |
| `app/screens/` | `app_screens` | main menu, scenario lists, loading screen, HUD, pause menu, confirmation box, toasts |
| | `app_player_screens`, `app_skirmish_screen` | player selection, new profile, campaign; free mode set-up |
| | `app_settings_screen` | settings and KEYS AND MOUSE screens |
| | `app_save_screens` | saving (thumbnail, `[Save]` header), loading, SAVE GAME / LOAD GAME screens |
| | `app_mods_screen` | the MODS screen; hosts the mods' scripts |
| `app/tools/` | `dev_tools`, `texture_upscale` | `--dump-nav` and other window-less helpers; the HD texture tool |
| `modes/` | `viewer_mode`, `gallery_mode` | free camera; every character and car on display |
| | `shootout_mode` | tactical mode + a cinematic script (camera keys, captions, orders, slow motion) |
| | `mission_mode` | tactical mode + a mission script: splash screens, boss dialogs, objectives, timer, marker, win / lose |
| | `view_helpers` | world ⇄ window ⇄ UI canvas conversions |
| `modes/tactical/` | `tactical_mode` (+ `_hud`, `_economy`, `_police`, `_bombs`, `_dynasty`, `_specials`, `_city_map`, `_orders`, `_roster`, `_alerts`, `_stances`, `_test`, `_internal`) | select, move, drive, fight; the city map and its orders (guard, patrol); the roster of your men and businesses, the idle men key, the game speed (`_roster`); the alert history and the men's stances (T.8); the base for the scripted modes |
| `modes/conquest/` | `conquest_mode` (+ `_ai`, `_boss`, `_hud`, `_rules`, `_test`, `_internal`) | the campaign and free mode: families, jobs, rival AI |

## A frame

```
App::Frame
 ├─ GameMode::Update        simulate; fill the renderer's lists (dynamics, characters, sprites, lights, portraits)
 │                          T.4: GameSpeed() steps a frame (2x / 3x: the whole simulation again, each step at most
 │                          0.1 s; only the last fills the lists); P: one step with ctx.paused if RunsWhilePaused()
 ├─ ModScripts::Update      the mods' scripts get the frame's events, then their turn (each step; not while paused)
 ├─ ComputeLighting         level daylight colour + hour → sun, ambient, haze; ApplyWeather on top
 ├─ Renderer::Draw
 │   ├─ rain map, trails    once per level: what is under a roof; footprints and tyre tracks
 │   ├─ sun shadow map      4096²; the city's part is kept between frames, the movers are drawn on top
 │   ├─ ray scene           Vulkan with ray tracing: this frame's acceleration structures
 │   ├─ scene target        Modern: the world goes into an HDR buffer at the render scale
 │   │                      (4x multisampled, or single-sampled with a velocity buffer for the temporal methods)
 │   ├─ lights              Modern: the light lists per screen tile; shadow cubes of the nearest lamps
 │   ├─ opaque              people, city, cars
 │   ├─ blended             water, alpha objects, alpha dynamics (no depth writes)
 │   ├─ additive            light cones, glows, selection markers; sprites; rain
 │   ├─ post                Modern: occlusion, bloom, reflections, light in the air, tone curve;
 │   │                      then TAA + sharpening, FSR 1 upscaling, or FSR 3 / DLSS / XeSS (Vulkan)
 │   └─ pictures            the HUD's portraits and the shop's model views
 ├─ saving                  if asked for: thumbnail of the world, then the save file
 └─ Ui                      the screen's menu or GameMode::DrawHud, confirmation box, toasts, cursor
```

The passes are written once. They draw through `render/gfx.h` and `ShaderProgram`, which run on OpenGL or Vulkan;
`Renderer::Draw` branches on the API only where the two differ (targets, clears, the shadow map). The shaders are one
set of GLSL files: OpenGL compiles them as they are, Vulkan gets SPIR-V made by glslang at start-up.

What a frame contains depends on the look and the card:

| | Classic | Modern |
|---|---|---|
| Light | the original's: sun, chosen lamps, unlit interiors | linear light, light lists, lit rooms, lamp shadows |
| Scene target and post | none: the world is drawn straight onto the window | HDR buffer; occlusion, bloom, reflections, light in the air, tone curve |
| Edges | 4x multisampling | TAA, or FSR 3 / DLSS / XeSS on Vulkan |
| Ray tracing | no | shadows, reflections, global illumination (Vulkan, a card with ray queries) |

Vulkan is the default renderer; OpenGL runs where Vulkan 1.3 is missing, or by choice.

## Loading a level

```
scenario.ini ──Level=──▶ level ini ──[Maps] TileMap──▶ .fmp ──▶ FmpMap
                              │                                   │
                              └─[TileObjects]──▶ TileCatalog ─────┤
                                                                  ▼
                                                   BuildCity ─▶ LevelObject list
                                                       │            │
                                           GenerateTops (floors,    ├─▶ Renderer::SetStaticScene
                                           roofs, windows)          └─▶ NavGrid::Build (game modes that simulate)
```

## Combat in one paragraph

An armed agent of a fighting team (player, ally, enemy) looks for the nearest enemy it can see (line of sight over the walk grid, so walls and furniture block it). It turns towards it and plays its weapon's attack animation (`AttackState` of the weapon, or `ATTACK`). At each `attackframes` entry of that animation one shot is fired. The hit chance comes from weapon and character accuracy, distance, and whether the target crouches behind furniture, and damage is scaled by the target's armour. After `Cycles` shots the `_RELOAD` animation plays. Wounded agents use `_DETERIORATED` animations, agents with furniture between them and their target use `_SITTING` ones. The dead play `DIE`, and a blood pool spreads at its `bloodframe`. Gunfire scares civilians away and alerts enemies within 20 m. The weapon model is drawn in the hand socket of the current key frame, with its muzzle flash for a moment after each shot.

## Game modes

A game mode is the gameplay that runs inside a loaded level. The App owns the window, the level, the camera and the
renderer; the mode simulates, takes input and draws the HUD. A scenario's `Type =` picks the mode:

| Type | Class | |
|---|---|---|
| `viewer`, `gallery` | `ViewerMode`, `GalleryMode` | no simulation |
| `movement` | `TacticalMode` | the base: your men, orders, combat, businesses, police |
| `shootout`, `mission` | `ShootoutMode`, `MissionMode` | `TacticalMode` + a script |
| `conquest` | `ConquestMode` | `TacticalMode` + families, jobs and rival AI: the campaign, the challenges and skirmish |
| `balance` | `BalanceMode` | `TacticalMode` with duels of every pair of types, measured into the log (development tool, T.5) |

To add one:

1. Create `src/modes/my_mode.cpp`:

   ```cpp
   #include "app/game_mode.h"
   namespace reborn {
   class MyMode : public GameMode {
   public:
       bool Start(GameContext& ctx) override { /* read ctx.scenario.ini */ return true; }
       void Update(GameContext& ctx, float dt) override { /* fill ctx.renderer lists */ }
   };
   REBORN_REGISTER_GAME_MODE("mymode", MyMode);
   }
   ```
2. Build (CMake finds the new file by itself).
3. Add a scenario with `Type = mymode`.

The modes are compiled straight into the executable, not into a static library, because the linker would drop the self-registering objects of an unused library.

## Scripts

Three kinds of Lua run in the engine, all on Lua 5.0:

* **The original's scripts.** The campaign's `.luac` files run unchanged in `LuaVm`. `original_api` gives them the functions the original had (`world`, `family`, `charactercmd`, `game` ...) and works directly on the `World`, the `Economy`, the families and the level. `ConquestMode` owns that state and runs the scripts each chapter's level ini names.
* **Reborn's missions.** A scenario with `Type = mission` names a script (`[Mission] Script = ...`). `MissionScript` starts it as a coroutine and resumes every running coroutine once per frame, so `wait(2)` or `waituntil(function() ... end)` pause only the script. The scheduler and helpers (`wait`, `waituntil`, `splashscreen`, `dialog`, `parallel` …) are Lua code in `kPrelude` (`script/mission_script.cpp`). What touches the game is a C function that calls the `MissionHost` interface, which `modes/mission_mode.cpp` implements. Splash screens and dialogs are modal: the world's time scale drops to 0 and mission time stops until the player clicks.
* **The mods' scripts.** Each enabled mod's `scripts/*.lua` starts when a game begins, in a Lua state of its own without `io` and `os`. The App runs them after the mode's update. They act on the game only through the `GameMode::Mod...` functions (money, healing, spawning, messages) and hear of events the mode collected (`TakeModEvents`). What a script can call is listed in [modding.md](modding.md).

## Saved games

Saving is split between the App and the game mode. The App picks the moment (pause menu, F6, a mission's `autosave`): right after the world of that frame is drawn it grabs a 320×180 thumbnail, writes the `[Save]` header (scenario, profile, clock, camera) and asks the mode for the rest through `GameMode::WriteSave`. Each mode writes its part and calls its base:

* `TacticalMode` stores the gang, enemies, allies and the player's cars with their ids, plus the opened buildings.
* `MissionMode` adds objectives, timer, marker and the Lua side: the current stage and the `state` table, serialised to Lua source text.
* `ConquestMode` adds a `[Conquest]` section: the current and next job and the jobs played, the scripts' world-state tags and keys, contracts, building markers, and in a skirmish the Hall of Fame's statistics so far.

Loading starts the save's scenario as usual and passes the file to `GameMode::Start` as `GameContext::restore`. The mode then rebuilds the saved objects instead of the scenario's `[Units]` (civilians and traffic are spawned fresh, with ids above the saved ones), and a mission script continues at the saved stage: its `setup` is skipped, its `run` starts again. A Lua coroutine itself cannot be saved, which is why missions are written as stages.

## Testing

There are no unit tests. The engine is tested by running it:

* **Automated runs.** `--shot` starts a scenario, a chapter or a menu screen, plays for some seconds without a visible window, saves a screenshot and exits. A scenario's `[Test]` section sets the run up, and an autopilot plays: the scenario's `[Test] Script` for missions, `tactical_test.cpp` and `conquest_test.cpp` for the rest. These files are part of the shipped exe on purpose, so every release can be tested as it is.
* **Checks without a window.** `--lua-test` loads every original script, `--vk-shader-test` compiles every shader to SPIR-V, `--locale-test` and `--report-untranslated` check the texts, `--check-doors` every building's doors.
* **Against the original.** [tools/compare](../tools/compare/README.md) puts Reborn's captures next to footage of the original.

The release workflow builds Windows only, and only when a version tag is pushed.

## Where the code does not follow the rules yet

Known, and to be fixed rather than copied:

* `game/world` draws into the concrete `Renderer` (`World::AppendDraws`, `StampTrails`, `AppendPortrait`), and `character_library` and `vehicles` make GPU resources while loading. The simulation therefore cannot run without a renderer.
* A few OpenGL calls remain in `renderer.cpp` behind `if (!vulkan)`, and the OpenGL context is made in `app/app.cpp`.

What is planned next is in the milestone plans in this folder ([T](milestone_t_tactics_plan.md),
[U](milestone_u_sandbox_plan.md), [V](milestone_v_characters_plan.md)).
