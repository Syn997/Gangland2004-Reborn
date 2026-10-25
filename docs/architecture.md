# Architecture

```
            +-------------------------- main.cpp (SDL window, input, game loop) ---------------------------+
            |                                                                                              |
   core/vfs ---- mods/ (override)          game/level ---- formats/fmp (tile map)          render/renderer
      |     ---- <game>/ loose files            |     ---- game/tileobjects (ini catalogues)     |  shadow pass (sun/moon)
      |     ---- <game>/Data/*.lfm  <-- core/lfm (archive + cipher)                              |  opaque -> water -> alpha -> additive
      |                                         v                                                |
      +--> core/ini                       LevelInstance list (model, layers, transform, blend) ---+--> render/resources
                                                                                                       (ModelCache: MMO -> GPU,
   script/lua_vm (Lua 5.0, original .luac)  <-- Milestone 3: game API (world, family, charactercmd, ...)   TextureCache: DDS -> GL)
```

## Principles
* **Original data only.** Everything the player sees comes from the install. The engine contains no game assets.
* **Data-driven like the original.** Behaviour lives in the game's own ini files and Lua scripts. The engine supplies the systems those files configure.
* **Override layer.** `mods/` shadows any `data/...` path, so mods never touch the original install.
* **Clean room.** Reverse-engineering produces format notes (`formats.md`). Engine code is written from those notes only.

## Module roles
| Module | Role |
|---|---|
| `core/lfm` | read `.lfm` archives, decrypt directories and files |
| `core/vfs` | case-insensitive path lookup across mods, loose files and archives |
| `core/ini` | the game's ini dialect (`//` comments, numbered sections) |
| `formats/mmo, dds, fmp` | binary decoders, no GL |
| `game/tileobjects` | object id → model/type, buildings, TopGenerator tables |
| `game/level` | level ini + tile map → render instances (buildings, upper floors, roofs, props) |
| `render/*` | OpenGL 3.3 core. All GL entry points are loaded through SDL, so there is no link-time GL dependency |
| `script/lua_vm` | Lua 5.0 host for the original scripts |

## Planned
* `game/characters`, `formats/vta`: skinned/vertex-animated characters (Milestone 2)
* `script/api/*`: re-implementation of the script API the original missions call (Milestone 3)
* `game/sim`, `game/ai`, pathfinding over `.rmp` room maps, `.vis` visibility, combat, economy (Milestone 4)
* `ui/`: HUD, menus, console with the original commands and cheats, built on `.mmf` fonts and `user_interface` PNGs
