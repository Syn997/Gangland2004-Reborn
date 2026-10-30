# Architecture

## Principles

* **Original data only.** Everything the player sees and hears comes from the Gangland installation. The engine ships no assets.
* **Data driven.** Behaviour is configured by the game's own `.ini` files and Lua scripts. The engine provides the systems those files configure.
* **Layers, not edits.** All files are read through the virtual file system. Mods are layers on top, and the installation is never written to.
* **Clean room.** Reverse engineering produces format notes ([formats.md](formats.md)). The code is written from the notes.
* **Small modules with one direction of dependencies.** Lower layers never include higher ones.

## Modules

```
           app/            window, main loop, menus, game-mode registry, command line
           modes/          viewer, gallery, movement   (one file per game mode)
             │
           game/           level, city builder, top generator, characters, vehicles, nav grid, world
             │
   ┌─────────┼──────────┬──────────┬──────────┐
 render/    ui/       audio/    script/      (independent of each other, except ui uses render's GL loader)
   │         │          │          │
   └─────────┴────┬─────┴──────────┘
               formats/        pure decoders: bytes in, structs out
                  │
               core/           log, strings, maths, ini, LFM archives, VFS, mods
                  │
               third_party/    SDL2, Lua 5.0, stb
```

| Folder | Files | Responsibility |
|---|---|---|
| `core/` | `vfs` | case-insensitive lookup of virtual paths over archives, loose files and mods |
| | `lfm_archive` | Gangland's `.lfm` archives and their XOR cipher |
| | `ini_file` | the game's ini dialect |
| | `mod_manager` | finds `Reborn/mods/*`, reads `mod.ini`, mounts the mods in priority order |
| | `math_types`, `strings`, `random`, `log` | basics |
| `formats/` | `mmo_model`, `dds_image`, `fmp_map`, `vta_animation`, `mmf_font` | one decoder per file format, no GL, no engine state |
| `render/` | `gl_api` | OpenGL 3.3 functions loaded at run time through SDL |
| | `shader`, `shader_sources` | GLSL programs |
| | `texture_cache`, `model_cache` | DDS → GL texture, MMO → vertex buffers, cached by path |
| | `scene_types` | what the game hands to the renderer: `StaticObject`, `DynamicDraw`, `CharacterDraw`; key-frame sampling |
| | `lighting` | sun / moon / haze for an hour of the day |
| | `renderer` | shadow map + opaque, water, alpha and additive passes |
| | `camera` | the orbiting strategy camera |
| `ui/` | `ui` | 2D quads, MMF text, buttons and lists on the 1024×768 canvas |
| `audio/` | `audio` | OGG music stream, WAV/OGG effects, software mixer |
| `script/` | `lua_vm` | Lua 5.0 host for the original `.luac` scripts |
| | `mission_script` | missions as Lua coroutines; talks to the game only through the `MissionHost` interface |
| `game/` | `level` | a level ini + its tile map |
| | `tile_catalog` | object ids → model, type, ground cost; buildings and TopGenerator parts |
| | `city_builder` | tile map → placed objects |
| | `top_generator` | upper floors, window drapes and roofs (rules from `gangland.exe`) |
| | `daylight_curve` | daylight colour per hour |
| | `scenario` | scenario files for the menu |
| | `profiles` | player profiles (name, portrait, difficulty, campaign progress) in `Reborn/savefiles/` |
| | `campaign` | the original Conquest chapters from `maps/singleplayer.ini`, each run from its level ini (`scenario.h` MakeChapterScenario) |
| | `save_game` | save file writer / reader, value encoding, the list for the load screen |
| | `character_library` | character types, morph animations, clothing variants, stats, hand sockets |
| | `weapons` | weapon types from `weaponproperties/*.ini` |
| | `vehicles` | vehicle types, wheels, lights, bicycle-model driving |
| | `nav_grid` | walkable cells and road tiles from the map, A* and road routing |
| | `world` | agents and cars that move: orders, wandering, traffic, getting in and out of cars |
| | `world_combat` | attacks, hits, reloading, cover, wounds, death, civilians fleeing |
| `app/` | `app` | window, frame loop, loading (also from a save), input, screen navigation |
| | `app_screens` | main menu, scenario lists, loading screen, HUD, pause menu, confirmation box, toasts |
| | `app_player_screens` | player selection, new profile, campaign |
| | `app_settings_screen`, `settings` | settings screen; `Settings` (settings.ini), display modes, VSync, frame limiter |
| | `app_save_screens` | saving (thumbnail, [Save] header), loading, SAVE GAME / LOAD GAME screens |
| | `game_mode` | the `GameMode` interface, `GameContext`, and the self-registering registry |
| | `command_line` | options |
| | `dev_tools` | `--dump-nav` and other window-less helpers |
| `modes/` | `viewer_mode`, `gallery_mode` | free camera; every character and car on display |
| | `tactical_mode` | movement scenarios: select, move, drive, fight (base for scripted modes) |
| | `shootout_mode` | tactical mode + a cinematic script (camera keys, captions, orders, slow motion) |
| | `mission_mode` | tactical mode + a mission script: splash screens, boss dialogs, objectives, timer, marker, win / lose |
| | `view_helpers` | world ⇄ window ⇄ UI canvas conversions |

## A frame

```
App::Frame
 ├─ GameMode::Update      simulate; fill renderer.dynamics / renderer.characters
 ├─ ComputeLighting       level daylight colour + hour → sun, ambient, haze
 ├─ Renderer::Draw
 │   ├─ shadow map        sun view, 4096², opaque + alpha tested
 │   ├─ opaque            city, cars, characters (lit windows glow at night)
 │   ├─ blended           water (scrolling), alpha objects, alpha dynamics
 │   └─ additive          light cones, glows, selection markers
 └─ Ui                    HUD bars, GameMode::DrawHud, menus, cursor
```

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

## Adding a game mode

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
2. Re-run CMake (sources are collected per folder).
3. Add a scenario with `Type = mymode`.

The modes are compiled straight into the executable, not into a static library, because the linker would drop the self-registering objects of an unused library.

## Missions

A mission is a Lua 5.0 script (`[Mission] Script = ...` in a scenario with `Type = mission`). `MissionScript` starts it as a coroutine and resumes every running coroutine once per frame, so `wait(2)` or `waituntil(function() ... end)` pause only the script. The scheduler and helpers (`wait`, `waituntil`, `splashscreen`, `dialog`, `parallel` …) are Lua code in `kPrelude` (`script/mission_script.cpp`); everything that touches the game is a C function that calls the `MissionHost` interface, which `modes/mission_mode.cpp` implements. Splash screens and dialogs are modal: the world's time scale drops to 0 and mission time stops until the player clicks.

Automated test runs (`--shot`) also start the scenario's `[Test] Script`, an autopilot in the same Lua state that plays the mission by reading the mission's globals, and close modals by themselves after a few seconds.

## Saved games

Saving is split between the App and the game mode. The App picks the moment (pause menu, F5, a mission's `autosave`): right after the world of that frame is drawn it grabs a 320×180 thumbnail, writes the `[Save]` header (scenario, profile, clock, camera) and asks the mode for the rest through `GameMode::WriteSave`. `TacticalMode` stores the gang, enemies, allies and the player's cars with their ids, plus the opened buildings; `MissionMode` adds objectives, timer, marker and the Lua side: the current stage and the `state` table, serialised to Lua source text.

Loading starts the save's scenario as usual and passes the file to `GameMode::Start` as `GameContext::restore`. The mode then rebuilds the saved objects instead of the scenario's `[Units]` (civilians and traffic are spawned fresh, with ids above the saved ones), and the mission script continues at the saved stage: its `setup` is skipped, its `run` starts again. A Lua coroutine itself cannot be saved, which is why missions are written as stages.

## Next steps

* The script API the original missions call (`world`, `family`, `charactercmd` …), so that the original `.luac` mission scripts can run next to Reborn's own missions.
* Economy and businesses (the conquest layer): money, recruiting, owning buildings.
