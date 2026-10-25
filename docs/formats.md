# Gangland file formats

These are clean-room notes. They come from analysing an installed copy (v1.4.0, exe built Sep 27 2005) with the
Ghidra decompiler (12.1.4) and from checking the results against the game's data.
They describe file layouts only, no original code. Every structure marked *validated* parses all of the shipped files byte-exact.

## Install layout
| Path | Content |
|---|---|
| `Data/*.lfm` | 12 archives, all game content |
| `Data/streams/**.ogg` | music, loose files |
| `Custom/<map>/map.ini` + `.fmp .vis .scm .rmp` | user maps (from the 1.4 map editor) |
| `config/*.ini`, `Renderers/*.ini` | settings |
| `gangland.exe` | engine; exports ~440 C++ symbols (MM:: engine classes, World, Map, FileManager, …) |
| `Renderers/renderer{d3d,ogl}.dll` | renderer plug-ins |
| `fmod.dll` | FMOD 3.71 |

The VFS mounts archive `Data/<name>.lfm` as `data/<name>/…`, e.g. `models.lfm` → `data/models/…`.

## LFM archive (validated: all 12)
All integers big-endian.
```
u32  dataStart                 absolute offset of the first file's data
u8   flags                     bit2 = directory encrypted, bit1 = entries carry a flag byte, bit0 = (lua.lfm only, unknown)
---- directory: bytes [5, dataStart), XOR-encrypted when flags & 4
u16  count
count x { char name[] '\0'; u32 size; [u8 entryFlags]  (present when flags & 2) }
     entryFlags bit0 = file data encrypted
---- file data, concatenated in directory order starting at dataStart
```
**Cipher** `xor(seed, buf, len)`, u32 arithmetic modulo 2^32:
```
mul = seed*0x10001 + 0x4D3B1949
st  = seed*0x1001  + 0x90F4CB27
add = (seed<<8) ^ seed ^ 0xE08ADA15
for each whole 4-byte block:  b0 ^= st>>4; b1 ^= st>>10; b2 ^= st>>16; b3 ^= st>>22 (low byte each)
                              st = st*mul + add
remaining len%4 bytes:        b ^= st & 0xFF
```
* Directory: `seed = dataStart + 0xE6C2CF`. The keystream runs over `dataStart-1` bytes from offset 5. This matters only for the last 1-3 directory bytes.
* File: `seed = absoluteOffset + 7 * size`.

| Archive | Content | Encrypted |
|---|---|---|
| animation | `.vta` animations (1651) | no |
| characters | character `.ini` (80) | yes |
| effect_textures, game_textures | `.dds` DXT3 (+ `_2`, `_4` low-res variants) | no |
| fonts | `.mmf` bitmap fonts | no |
| locale | `default.lcl` string table, `.png` | yes |
| lua | `.luac` Lua 5.0 bytecode (107) | yes |
| maps | `.fmp .vis .scm .rmp .cst .wmap .ini .luac` | yes |
| models | `.mmo` (1070), `.mmc` | no |
| sound | `.wav`, `.ogg` | no |
| text | game balance / AI / UI `.ini` | yes |
| user_interface | `.png` | no |

## MMO model (validated: all 1070)
Little-endian.
```
"MMO1"
u32 numMaterials
material x N { char name[]; f32 diffuse[3]; f32 alpha; f32 unknown[5]; char texture[] }
u8  numLayers
layer x L { char name[]; u32 nv; nv x { f32 x,y,z, u,v };
                          u32 nf; nf x { u32 materialIndex; u16 a,b,c } }
```
* Normals are not stored. The loader adds the unnormalised face normal (cross product) to each corner vertex, then normalises.
* Texture names end in `.tga`; the archives hold `.dds` with the same base name.
* Units: metres, Y up. One tile = 5 x 5 m.
* Layer names carry meaning:

| Layer | Use |
|---|---|
| `object`, `` (empty) | visible geometry |
| `wall0`…`wall19` | building facade variants; one is shown (`wall<N>`, N = top-wall id) |
| `inside`, `ceiling`, `windows`, `door closed` / `door open` | building interior / doors |
| `ground` | building ground plate |
| `water0`…`water9` | animated water surfaces (world-space UV, see `maps/tileobjects/water.ini`) |
| `shadow`, `outside shadow`, `*shadow` | shadow volumes / projection helpers |
| `collision`, `collision N`, `kerb collision` | collision |
| `path`, `inside height`, `outside height`, `inside physics`, `workzone*` | gameplay helpers |
| `fow` | fog-of-war mask |
| `editoronly` | map-editor markers (red crosses, collision lines) |
| top-generator walls: `1`…`4`, `corner`, `Nnowindow` | wall segments 1–4 tiles long |
| roofs: `2x2`, `2x4`, `4x4`, `1x3`, `…leftcorner/rightcorner` | roof per footprint |
| windows: `1d`…`4d` / `1n`…`4n` | day / night variants |

## FMP tile map (validated on all shipped maps)
Little-endian.
```
u32 len; "FWMP"
u32 len; char editorIni[len]
u32 rows (z); u32 columns (x)
rows*cols x i32 tileClass            0 = street tile, 1 = building tile
W*H x tile record              (row-major, ty*W + tx)
helper section                 (to end of file)
```
**Tile record, common part:**
```
i32 tx, ty, rotation            rotation in quarter turns (building anchor)
f32 x, y, height                the game recomputes x,y as tx*5+2.5, ty*5+2.5
i32 ownerX, ownerY              building tiles: anchor tile of their building (-1 = this tile is the anchor)
i32 n; n x { i32 a, b, c }      per-tile helpers
i32 extra
```
**Street tile (class 0):**
```
i32 n; n x { i32 objectId; f32 dx, dz; f32 yaw }     usually 10 slots: ground + up to 9 accessories, -1 = empty
```
**Building tile (class 1):**
```
i32 bparams[4]
f32 topOffset                   height where generated floors start (= buildings.ini TopOffset/100)
i32 buildingId                  section in maps/tileobjects/buildings.ini (anchor tile only)
i32 top[7]                      TopGenerator settings: [0] top wall id, [1] floor count, [2] roof, [3] windows,
                                [4] stairs, [5] stairs count, [6] shop wall id (facade layer wall<N>)
i32 n; n x { i32 objectId; f32 params[4]; f32 worldMatrix[16] }   wall attachments (signs, …), usually 6
u16 tail[5]
```
The building footprint is every class-1 tile whose owner is the anchor. The model sits centred on the footprint, rotated `rotation * 90°`.

**Object ids** = `catalogue * 1000 + section`:

| Catalogue | File |
|---|---|
| 1 | `tileobjects/topgenerator/misc.ini` (wall accessories) |
| 2 | `tileobjects/streetaccessories_general.ini` |
| 3 | level `[TileObjects] StreetAccessoriesArea` |
| 4 | `tileobjects/water.ini` |
| 5 | `tileobjects/ground_general.ini` |
| 6 | level `[TileObjects] GroundArea` |

Object `Type` (from those inis): `default, street, alpha, additive, dropshadow, shop, streetgrating, laundry, lightpost, tree, water`.

**Helper section:** a sequence of named layers (`StartingPosition`, `ChiefOfPolice`, `NewspaperboyPositions`, blockers, …). Each is `u32 ?; u32 nameLen; name; …` followed by positions/orientations. Not decoded yet.

## Level ini
`maps/singleplayer.ini` and `maps/multiplayer.ini` list `[n] MapFile=…`. Each level ini has:
`[Maps] TileMap, Visibility, SeekCoverMap, RoomMap` · `[TileObjects] GroundArea, StreetAccessoriesArea` ·
`[Environment] StartHour, DaylightValues` · `[Logic] NumPlayers, WorldScript, Setup, BossGraph, NumCivilians, NumVehicles` ·
`[AIPlayers]` · `[Sound] DayMusic, NightMusic, BattleMusic` · `[Startup] Splash*, SimulationSteps` · `[Misc] CameraBorderSize`.
Custom maps use the same keys (see the Map Editor Manual).

## Daylight
`text/tileengine/*.ini`: sections `[Daylight1]`…`[Daylight4]` with keys `0, 2, …, 22` (hour) = `R G B` (0-255).

## Lua
Lua 5.0 bytecode, header `1B 4C 75 61 50 01 04 04 04 06 08 09 09 08` (32-bit `int`/`size_t`/`Instruction`, double numbers).
Scripts refer to `.lua` names; the engine maps those to the shipped `.luac`. Script API namespaces seen so far:
`mm, fw, world, family, character, charactercmd, building, buildingcmd, …` (to be catalogued in Milestone 3).

## TopGenerator (upper floors and roofs) — from the original assembly code
Inputs: building `ShopSize` w x h tiles, `ShopShape` (0 standard, 1 right corner, 2 left corner), tile fields
`top[0]` wall style (walls.ini), `top[1]` floors (clamped to 5), `top[2]` roof (roofs.ini), `top[3]` windows.
If wall and roof are both -1 the building's `DefaultRoofID` is used, otherwise `DefaultWallID` with 3 floors.
Everything is placed in the building's frame raised by `TopOffset`; matrices compose as translate-then-rotate.

| Side (standard) | Layer of the wall model | Position | Yaw |
|---|---|---|---|
| front | `<w>` | (0, f*H, -h*2.5) | 0 |
| back | `<w>nowindow` | (0, f*H, +h*2.5) | 180 |
| right | `<h>` | (+w*2.5, f*H, 0) | -90 |
| left | `<h>` | (-w*2.5, f*H, 0) | +90 |

Corner shapes (s = +1 right, -1 left): front `<w-1>` at (s*2.5, -h*2.5); side `<h-1>` at (-w*s*2.5, 2.5) yaw s*90;
side `<h>` at (w*s*2.5, 0) yaw -s*90; back `<w>nowindow`; plus `corner` at ((2-w)*2.5, (2-h)*2.5) (right) or
((w-2)*2.5, (2-h)*2.5) yaw -90 (left). H = walls.ini `HeightOfWall`/100.
Roof: layer `<min>x<max>[leftcorner|rightcorner]` at y = floors*H, rotated 90 deg when h < w.

## VTA vertex animation (validated on all character animations)
```
f32 scale
frames until EOF: { u32 frameNumber; f32 time (0..1); u32 n; n x i16 x, y, z }   position = value * scale
```
Positions are unique positions; the character's clone file `.mmc` (`u32 n; n x u8 count`) says how many consecutive
model vertices share each one (sum = model vertex count). Same axes as the model. Animation length = last frameNumber / fps
(fps from character.ini). Characters face -Z in model space.

## Characters
`data/characters/characters.ini` maps ids (HERO, SONNY, GUNMAN, ...) to folders holding `character.ini`:
`[GENERAL] objectfile, explodefile (.mmc), animpath, numtextures, numpoortextures, shadowfile` and one section per
animation state (`file, fps, startframe, looping, weapon, sockets, attackframes, ...`). Skin variants replace the
texture name `<name>_.tga` with `<name>_NN_.dds` / `<name>_poor_NN_.dds`. Material `socket` marks weapon sockets.

## Vehicles
`data/text/vehicleproperties/<id>.ini` (`ObjectFile`, `[Engine] MaxEngineSpeed, EngineAcceleration`, `[Steering]`, ...).
Models face +X; layers `day`/`night` (body), `frontwheelleft/right`, `rearwheels`, `light` (headlight cones),
`lightcar` (lamps), `damage`, `exploded`, `fire`, `collisioncar`, `collisiontires`, `collisionbullets`, `selectionlow/high`.

## MMF bitmap font
```
"MMF1"; u32 width; u32 height; f32 averageWidth; f32 pointSize
256 x { f32 u0, v0, u1, v1; i32 ?; f32 advance }
width*height x u8 alpha
```

## Still open
`.lcl` (strings), `.vis/.scm/.rmp/.cst/.wmap`
(visibility, seek-cover, room/path maps, building collision and walk maps), helper section of `.fmp`, exact TopGenerator assembly rules.
