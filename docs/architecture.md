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
           modes/          game modes (tactical/, conquest/, mission, shootout, viewer, gallery)
             │
           game/           the city, its people, families, economy and campaign
             │
   ┌─────────┼──────────┬──────────┬──────────┐
 render/    ui/       audio/    script/      (independent of each other, except ui draws through render/ui_batch.h)
   │         │          │          │
   └─────────┴────┬─────┴──────────┘
               formats/        pure decoders: bytes in, structs out
                  │
               core/           log, strings, maths, ini, LFM archives, VFS, mods, keys, texts
                  │
               third_party/    SDL2, Lua 5.0, stb
```

Only `render/` talks to the graphics API: the game, the interface and the app use `render/gpu.h`, `render/ui_batch.h`
and the `Renderer` (only the window's OpenGL context is still made in `app/app.cpp`). Every module has subfolders by topic; includes always name the full path from `src/` (`#include "game/world/world.h"`).
CMake picks up every `.cpp` / `.h` below a module's folder.

| Folder | Files | Responsibility |
|---|---|---|
| `core/` | `vfs` | case-insensitive lookup of virtual paths over archives, loose files and mods |
| | `lfm_archive` | Gangland's `.lfm` archives and their XOR cipher |
| | `ini_file` | the game's ini dialect |
| | `mod_manager` | finds `Reborn/mods/*`, reads `mod.ini`, mounts the mods in priority order |
| | `localization`, `original_text` | the game's texts and Reborn's own (English / German) |
| | `keys` | key bindings |
| | `math_types`, `strings`, `random`, `log`, `frame_probe` | basics |
| `formats/` | `mmo_model`, `dds_image`, `fmp_map`, `vta_animation`, `mmf_font` | one decoder per file format, no GL, no engine state |
| `render/` | `renderer` | the frame: which passes run, in which order, into which buffers (`Renderer::Draw`) |
| | `renderer_internal` | what the renderer's files share: constants, small helpers, the modern look's numbers |
| | `gpu` | all the rest of the engine may ask of the graphics card: textures, the frame (clear, read back), character meshes |
| | `ui_batch` | the 2D layer's textured triangles |
| `render/passes/` | `scene_items` | the static scene sorted into items; buildings' parts (closed, cut away, open), shades |
| | `geometry` | drawing the city, the cars and the people; the per-frame uniforms |
| | `shadows`, `lights` | the sun's shadow map; the lamps (the original's chosen lights, the modern light lists, the lamps' shadow cubes) |
| | `effects`, `pictures` | sprites, rain, snow tracks; the HUD's portraits and the shop's model views |
| `render/backend/gl/` | `gl_api`, `shader` | OpenGL functions loaded at run time through SDL; GLSL programs |
| | `gpu_gl`, `ui_batch_gl` | `gpu.h` and `ui_batch.h` on OpenGL |
| `render/backend/vk/` | `vk_api`, `vk_device`, `vk_targets`, `vk_program`, `vk_draw`, `spirv_compiler`, `vk_raytracing` | Vulkan loaded at run time through SDL; the device, its frames, textures and buffers; render targets and their passes; programs and pipelines; the GLSL compiled to SPIR-V (milestone S.3); the scene's acceleration structures for the shaders' ray queries (S.5) |
| | `gpu_vk`, `ui_batch_vk` | `gpu.h` and `ui_batch.h` on Vulkan |
| `render/` | `gpu.cpp` | sends `gpu.h` and `ui_batch.h` to OpenGL or Vulkan |
| | `gfx`, `shader_program` | the passes' draw calls and programs on either API (milestone S.3b) |
| | `renderer_vk` | the renderer's programs, targets and sun shadows on Vulkan (milestone S.3b) |
| `render/shaders/` | `world/`, `shadow/`, `post/`, `effects/` | the GLSL files (`.vert`, `.frag`, shared `.glsl` with `#include`), built into the exe by `embed_shaders.cmake` |
| | `shader_sources` | the C++ names of the shaders, the modern and instanced variants |
| `render/scene/` | `scene_types` | what the game hands to the renderer: `StaticObject`, `DynamicDraw`, `CharacterDraw`; key-frame sampling |
| | `lighting` | sun / moon / haze for an hour of the day, the weather's light |
| | `camera` | the orbiting strategy camera |
| `render/assets/` | `texture_cache`, `model_cache` | DDS → GL texture, MMO → vertex buffers, cached by path |
| | `texture_pack`, `texture_tools` | the HD texture pack; mipmaps and compression |
| `render/post/` | `post_process` | ambient occlusion, bloom, the modern looks' reflections, light in the air, tone curve, temporal anti-aliasing, FSR 1 |
| `render/upscale/` | `upscaler`, `fsr3_upscaler`, `dlss_upscaler`, `xess_upscaler`, `vk_requirements` | milestone S.4: an upscaler of a GPU maker in place of the TAA on Vulkan (composite, depth and velocity in, the window's picture out); FSR 3.1 through the FidelityFX API, DLSS through NVIDIA's Streamline, XeSS through Intel's API, each DLL loaded from the exe's folder; what they need from the Vulkan instance and device as it is made (XeSS's extensions, Streamline's loader) |
| `ui/` | `ui`, `font_table` | 2D quads, MMF text, buttons and lists on the 1024×768 canvas |
| `ui/hud/` | `hud`, `hud_layout`, `minimap`, `npc_dialog`, `splash_screen` | the in-game interface |
| `audio/` | `audio` | OGG music stream, WAV/OGG effects, software mixer |
| `script/` | `lua_vm` | Lua 5.0 host for the original `.luac` scripts |
| | `mission_script` | missions as Lua coroutines; talks to the game only through the `MissionHost` interface |
| | `original_api`, `original_runtime` | the original's script functions (charactercmd, game, ...) |
| `game/city/` | `level` | a level ini + its tile map |
| | `tile_catalog` | object ids → model, type, ground cost; buildings and TopGenerator parts |
| | `city_builder` | tile map → placed objects |
| | `daylight_curve` | daylight colour per hour |
| | `building_visibility`, `building_cost_map` | buildings open / cut away / closed; each room's cost map (walls, doors, defend spots) |
| `game/navigation/` | `nav_grid` | walkable cells and road tiles from the map, A* and road routing |
| | `cover_map`, `spatial_grid` | cover cells; neighbour lookup |
| `game/world/` | `world` | agents and cars that move: orders, wandering, traffic, getting in and out of cars |
| | `world_combat`, `world_police` | attacks, hits, reloading, cover, wounds, death, civilians fleeing; the police |
| | `vehicles`, `particles`, `weather`, `speech` | vehicle types and driving; effects; rain and snow; voices |
| `game/characters/` | `character_library` | character types, morph animations, clothing variants, stats, hand sockets |
| | `character_levels`, `ai_settings` | experience levels; AI tuning |
| | `weapons`, `weapon_upgrades` | weapon types from `weaponproperties/*.ini`; upgrades |
| `game/economy/` | `economy`, `goods`, `business_catalog`, `top_generator` | businesses, rackets and goods; upper floors, window drapes and roofs (rules from `gangland.exe`) |
| `game/families/` | `family`, `family_relations`, `dynasty`, `leaders`, `boss_graph` | the families, their bosses and heirs |
| `game/campaign/` | `campaign` | the original Conquest chapters from `maps/singleplayer.ini`, each run from its level ini (`scenario.h` MakeChapterScenario) |
| | `scenario` | scenario files for the menu |
| | `profiles`, `hall_of_fame` | player profiles (name, portrait, difficulty, campaign progress) in `Reborn/savefiles/`; best results |
| | `save_game` | save file writer / reader, value encoding, the list for the load screen |
| `app/` | `app` | window, frame loop, loading (also from a save), input, screen navigation |
| | `settings` | `Settings` (settings.ini), display modes, VSync, frame limiter |
| | `game_mode` | the `GameMode` interface, `GameContext`, and the self-registering registry |
| | `command_line` | options |
| `app/screens/` | `app_screens` | main menu, scenario lists, loading screen, HUD, pause menu, confirmation box, toasts |
| | `app_player_screens`, `app_skirmish_screen` | player selection, new profile, campaign; free mode set-up |
| | `app_settings_screen` | settings and KEYS AND MOUSE screens |
| | `app_save_screens` | saving (thumbnail, [Save] header), loading, SAVE GAME / LOAD GAME screens |
| `app/tools/` | `dev_tools`, `texture_upscale` | `--dump-nav` and other window-less helpers; the HD texture tool |
| `modes/` | `viewer_mode`, `gallery_mode` | free camera; every character and car on display |
| | `shootout_mode` | tactical mode + a cinematic script (camera keys, captions, orders, slow motion) |
| | `mission_mode` | tactical mode + a mission script: splash screens, boss dialogs, objectives, timer, marker, win / lose |
| | `view_helpers` | world ⇄ window ⇄ UI canvas conversions |
| `modes/tactical/` | `tactical_mode` (+ `_hud`, `_economy`, `_police`, `_bombs`, `_dynasty`, `_specials`, `_test`) | select, move, drive, fight; the base for scripted modes |
| `modes/conquest/` | `conquest_mode` (+ `_ai`, `_boss`, `_hud`, `_rules`, `_test`) | the campaign and free mode: families, jobs, rival AI |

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

Saving is split between the App and the game mode. The App picks the moment (pause menu, F6, a mission's `autosave`): right after the world of that frame is drawn it grabs a 320×180 thumbnail, writes the `[Save]` header (scenario, profile, clock, camera) and asks the mode for the rest through `GameMode::WriteSave`. `TacticalMode` stores the gang, enemies, allies and the player's cars with their ids, plus the opened buildings; `MissionMode` adds objectives, timer, marker and the Lua side: the current stage and the `state` table, serialised to Lua source text.

Loading starts the save's scenario as usual and passes the file to `GameMode::Start` as `GameContext::restore`. The mode then rebuilds the saved objects instead of the scenario's `[Units]` (civilians and traffic are spawned fresh, with ids above the saved ones), and the mission script continues at the saved stage: its `setup` is skipped, its `run` starts again. A Lua coroutine itself cannot be saved, which is why missions are written as stages.

## Next steps

* The script API the original missions call (`world`, `family`, `charactercmd` …), so that the original `.luac` mission scripts can run next to Reborn's own missions.
* Economy and businesses (the conquest layer): money, recruiting, owning buildings.
