# Modding

Any file you put in `Reborn/mods/` replaces the original file with the same path. The original install is never changed.

Paths are case-insensitive and mirror the virtual paths the game uses:

| You want to change | Put your file at |
|---|---|
| a building or prop list | `mods/data/maps/tileobjects/streetaccessories_italy.ini` |
| the day/night colours of Conquest 1 | `mods/data/text/tileengine/con01.ini` |
| a model | `mods/data/models/buildings/garage_2x2.mmo` |
| a texture | `mods/data/game_textures/…/name.dds` |
| a level's settings (start hour, music, …) | `mods/data/maps/conquest/little_italy/con1/little_italy.ini` |
| a mission script (Milestone 3) | `mods/data/maps/conquest/little_italy/con1/world.lua` (plain-text `.lua` overrides the `.luac`) |

To start from an original file, take a copy out of the archives. A small extractor tool is planned for `tools/`.

Examples:
* Make Little Italy start at night: copy `little_italy.ini` into `mods/…` and set `[Environment] StartHour=22`.
* Recolour the sky: edit the `[Daylight1]` table (hour = R G B).
