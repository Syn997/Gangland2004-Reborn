# Gangland file formats

These are notes. They come from analysing an installed copy (v1.4.0, exe built Sep 27 2005) with the
[Ghidra](https://github.com/NationalSecurityAgency/ghidra) 12.1.4 and from checking the results against the game's data.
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
The accessories' models face -z at yaw 0, so the game turns them by yaw + 180° (a bench's backrest and the wall side
of `rubbish_wall` / `grass_wall` then point to the tile edge they stand at: 2672 of 2974 placements in the shipped maps,
55 with the yaw as stored). Ground pieces are laid with the yaw as stored.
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
`[AIPlayers]` · `[Sound] DayMusic, NightMusic, BattleMusic` · `[Startup] Splash*, SimulationSteps` ·
`[Misc] CameraBorderSize, ShowPlayersOnMinimap` · `[Hints] File`.
Custom maps use the same keys (see the Map Editor Manual).

* `BattleMusic` plays while your men fight: one of them attacked or was hurt in the last 6 s (0x4f6c30); then the
  day / night music goes on where it was (0x5af8a0; `App::UpdateMusic`, `World::PlayerInBattle`).
* `CameraBorderSize`: the camera stays that many metres inside the map (0x5b0506; the original's default 5 is not
  applied to levels without the key).
* `ShowPlayersOnMinimap = 1`: the minimap marks every rival family's home (its safehouse, else its capo) with the boss
  marker in the family's colour, on the rim when outside; allied families always, not on the hard difficulty
  (0x5b081b, 0x464a5e; `ConquestMode::AppendMinimapMarkers`).
* `[Hints] File` (e.g. `data/text/hints/BeginnerHints.ini`, section `[Hints]`, keys 1..N): the hints the pause menu
  pages through under the current objective (the original's InGameLobby, 0x444370).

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
`crwcampos = x y z` in an animation section is the portrait camera ("character render window") for that state, in model
space with +Z towards the face (e.g. hero_0 WALK `0.002 1.628 1.152`): the HUD's live portrait looks from there at the head.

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

## Playable area (red crosses)
Ground object `ground_general.ini [200]` (`Red_cross.mmo`, `ShowOnEdge = 1`) marks the border of a level's playable
district. The map is larger than the district: outside the crosses is scenery (and a separate, unconnected strip of
pavement and road stubs). The cross has no `Cost`, so its tile is walkable as its ground says (business doors on the
border open onto it, and chapter 2's thief lives in a house behind them; milestones 10.6 / 12, `NavGrid::OpenBorder`).
Cars stay off the crosses. `--dump-nav` shows the result.

## Building interiors: cost maps (.cst) and walk maps (.wmap)

Every building part has two files in `data/maps/buildings/` (businessproperties `BuildingMapFile` / `WalkMapFile`;
buildings outside the business files by their model's name, e.g. `gambling_den_2x2_standard_building.cst`):

* **`_building.cst`** - the cost map, read by `Map::LoadCostMap` (gangland.exe 0x50e2e0): 8 x 8 cells per 5 m tile
  (0.625 m), row by row, 3 bytes per cell: a byte (always 1) and a 16-bit cost word. Bit 1 of the cost is a wall or
  furniture (value 3); 0 and 1 are free floor; higher bits mark spots (9, 65, 129 ...). Row 0 is the back of the
  building, the last row its street front; column 0 is the model's +X side.
* **`_walk.wmap`** - one byte per cell (1 free, 255 blocked), stored tile by tile in 8 x 8 blocks; the same walls.
* Corner tiles (FUN_00526630 = 1 or 2) load the `_corner_` file instead of `_standard_` (FUN_00573040); the mirrored
  corner reads every row backwards (LoadCostMap's mirror flag), unless a `_corner_mirror` file of its own exists.
  The front and back part of a business are loaded into one map (FUN_00574080).
* The street door is the gap in the outline (a 1-cell door in a safehouse front, a cut corner, the side door of a
  speak-easy); the gap between a front and a back part joins the two rooms. Reborn's walk grid uses the same
  0.625 m cells and copies the cost map in when a building is opened (game/city/building_cost_map.h, NavGrid::OpenBuilding).
  All 86 interior models of the shipped levels have one (`--check-doors`).
* **Spots in the cost word** (milestone 8f, checked against the models): bit 2 or 3 (value 4 / 8, e.g. 0x9, 0x5) is the
  one **work spot** of a part - the arms dealer's place behind his counter, the boss's office chair behind his desk
  in the safehouse back part (a blocked cell: the chair; its centre lies 0.2 m off the seat towards the backrest, so Reborn
  seats him on the seat the room model shows there - `Level::OfficeSeat`). Bit 13 (0x2003, back parts) sits on the door to the front
  part. Bits 7-9 (128, 256, 512) appear at tables and seats (gambling dens, casino) - not used yet. Bit 12 (0x1000,
  seen as 4097 = 0x1001) marks the **defend spots**: the safehouse front has four, one behind each window of its front
  wall (also at residential doors); Reborn puts the men of `charactercmd.fortify` there, facing out through the
  nearest wall (milestone Q.11: the original's chapter 1 shows Vincenzo's four henchmen in those windows).

## Building interiors: floors, glass, the boss's chair (milestone 8f)

* **`inside height`** is the walk surface of a room. Sunken rooms exist: the arms dealer's shop floor is 1 m below the
  street (`inside` y -1.01 .. 3.86, `inside height` -1 .. 0, with stairs down from the door). Reborn rasterises the layer
  into its walk cells when a building opens (NavGrid::AddFloorHeights; HeightAt is bilinear between cells, so people
  walk down the stairs), and draws the building's "ground" plate under the lowest floor (it used to cover the shop).
* **Glass**: a material's fifth unknown float is its transparency - "Windows" 0.75 (windows.tga) is 25 % opaque.
  The shop counters' glass is in the `windows` layer; the weapons under it are in `inside`. Reborn draws such batches
  with the blended objects (DrawBatch::opacity).
* **The boss's chair**: `operate` in a safehouse back part is the safe, `workzone` the desk; the chair is the cost
  map's work spot. `charactercmd.inoffice` puts the boss there facing the desk (the IN_OFFICE animation is seated,
  crwcampos y 1.22).
* **Building marker** (`mission.addbuildingmarker`): `models/general/buildings/building_marker/building_marker.mmo`,
  two green arrows 2 - 3.7 m in front of its origin (-Z), 0.6 - 1.5 m above the ground, pointing back at it. Reborn
  puts the origin on the door with -Z pointing to the street (the original's exact placement and scale: Ghidra
  Mission::ShowBuildingMarker).

## Ground marks, cursor icons, dialogs and splash screens (milestone 8g)

| File | What it is |
|---|---|
| `models/general/characters/team_color/team_color.mmo`, `team_color_s.mmo`, `team_color_s2.mmo` | one quad (y 0.02) with a white 32 × 32 ring texture: solid, dashed, other dashes; the game tints it with the family colour. Reborn: solid (the plain one, as the original under a selected man; Q.11), red for the player |
| `models/general/characters/character_selection/character_selection.mmo` | three quads (y 0.04), layers `own` (green), `npc` (yellow), `enemy` (red) corner brackets: the man under the mouse |
| `user_interface/targeticons/*.png` | 32 × 32 cursor icons: attack, talk, hire, marry, bless, mate, entervehicle, steal_car, pickupmoney, placec4 … (what a right click does) |
| `user_interface/telephoneview/dialogbackgroundnew_bg.png` / `_windows.png` | the talk dialog (512 × 256): slate panel / two windows - left an office backdrop (x 12..192, y 22..208) and a black name strip (y 210..234), right a black text window (x 202..499, y 22..234) |
| `user_interface/telephoneview/buttonnew.png` | 256 × 32 grey pill; the original draws it green with green text inside the text window |
| level ini `[Startup]` `SplashImage`, `SplashHeadline`, `SplashText`, `SplashMusic`, `SplashDelay` | the loading screen; `SplashDelay = -1` waits for START. Splash pictures are 1024 × 1024 with the scene in the upper 1024 × 768 (black bars included) |

## Interiors reaching past the walls (8j)

Many building models' `inside` layer reaches far beyond their own walls: `residential_trashy_2x4_front` to z 14.6,
`residential_nice_2x4_front` to 9.3, the 2x2 arms dealer / garage / pawnshop / restaurants to 11.2 (model
coordinates, the building is ±5). Placed in the map those faces land on the street in front of the building - the
original never shows them, and the partner part has its own interior. Reborn's model loader drops every face of
`inside` whose centre lies outside the `ground` floor plate (+0.6 m), see `render/assets/model_cache.cpp`.

## Building rotation
The models are laid with `yaw = 180° + rotation * 90°` (Y up, `Mat4::RotateY`, positive turns +X towards -Z). Two checks agree:
* the anchor tile is then always the same corner of the model, whatever the rotation;
* the shop front (the model's -Z side) faces a street for 1088 of the 1441 2x2 shops in the four districts. The former
  rule `-rotation * 90°` managed only 626: it was right for rotations 1 and 3 but turned every building with rotation 0 or 2
  the wrong way round. That showed most clearly in the 2x4 safehouses, whose two halves turned their door walls
  towards each other and left both ends open.

## Character sockets and combat data
* The character model has a material named `socket` with two small triangles in the rest pose, one per hand
  (x ≈ ±1.15 m, y ≈ 1.5 m). One corner is a right angle: its long edge runs along the arm, its short edge points up.
  They are animated like every vertex, so a weapon drawn in that triangle's frame follows the hand.
  Weapon models (`data/models/general/items/weapons/*.mmo`) have the grip at the origin, the barrel along -Z
  (layer `weapon`) and the muzzle flash in layer `attack`.
* `character.ini` states: `weapon` (the weapon the state shows), `sockets` (hands), `attackframes = a;b;` (frames where a
  shot/blow happens, at the state's `fps`), `cycles`, `startframe`. Name suffixes: `_RELOAD`, `_SITTING` (crouched),
  `_DETERIORATED` (wounded), in that order. Generic characters use `ATTACK` / `ATTACK_RELOAD`.
  `DIE`: `looping = 0`, `bloodframe`, `bloodx`, `bloodz` (blood pool offset in model space).
* `text/characterproperties/<type>.ini`: `HitPoints`, `WalkSpeed`/`RunSpeed` (cm/s), `VisualRange` (m),
  `DeterioationLimit` (sic, % of hit points), `[Levels] Accuracy1..3`, `Armor1..3` (percent; Armor = share of damage taken,
  default 100).
* `text/weaponproperties/<weapon>.ini`: `Damage`, `Range` (decimetres), `Accuracy` (%), `Cycles` (magazine),
  `AttackState`, `WeaponType` (BULLET, HIT ...), `Object` (model under `data/models/general/items/`), `[Sound] File`.

## Buildings: interiors and cut-away
From the original's building setup (`FUN_005208f0`) and its per-frame building pass (`FUN_00533af0`,
called from the map draw `FUN_00531b30` with the visible tile rectangle and the camera).

**Layers a building model is made of**

| Layer | How the original uses it |
|---|---|
| `wall0..19`, tops from the TopGenerator | the exterior (facade variant `wall<N>`, upper floors, roof) |
| `inside` | the furnished room; the original **merges `workzone` and `operate` into it** (counters, gaming tables ...) |
| `ceiling` | the lid of the ground floor, drawn when the building is cut away |
| `door closed` / `door open` | the door (textured) - also loaded untextured as a helper |
| `windows`, `lightfromshop`, `outside shadow`, `misc dropshadow`, `mirror`, `animated object` | visible extras |
| `ground`, `inside physics`, `workzone physics`, `operate physics`, `inside height`, `outside height`, `collision N` | untextured helpers: walk areas, heights, collision - never drawn |

Interiors are drawn without lighting; their textures carry the lamp light.

**Per frame, for every building in view** (flags at element `+0x94/+0x96/+0x97`):
* **Open** when one of the player's units is inside (the player can see the room): exterior, tops and
  ceiling are hidden, `inside` (with `workzone`/`operate`) and the open door are drawn. Also when the building is
  opened for walking (+0x96) and its business passes 0x573ac0 / its vtable +0x38 - chapter 1's safehouse shows open
  at the start with the hero outside (Reborn, Q.2: the player's own opened businesses).
* **Cut away** when it lies between the camera and the point it looks at: the cut line goes through the
  camera target moved 4 m towards the camera, or - for a camera closer than 18 m - through a point 14 m
  in front of the camera. Buildings wholly on the camera's side keep only their ground floor (the test takes a corner
  of the building's tiles, anchor + size - 1, 0x533f1d - from the original's view the far one; Reborn takes the
  footprint corner farthest along the view),
  closed by `ceiling`, so the street behind stays visible. (The original only cuts explored tiles.)
* **Closed** otherwise: the full building.

**Reborn (7.7b, user request):** interiors are always drawn (a closed building's open sides showed the light-blue
background - "blue shapes"); under a cut-open building's rooms the `ground` plate is drawn dark
(where the footprint has no room); the background colour is a dark shade of the fog instead of the sky blue.
A building stays closed (CutAway with its lid when in the way or under the cursor) until one of your men is inside and
closes again when he leaves, as in the original (campaign review 2.4: 7.7b's rule that showed every building your units
had been inside as Open from then on was removed at the player's request).

**Halves nobody can enter (Reborn, user request):** the back halves of the trashy and nice apartments and
`empty_back_2x2` have no walkable floor in their cost map (1 - 2 free cells of 256) and a bare or missing `inside`.
They opened with their front half as an empty room; they now keep their `ceiling` lid (CutAway) instead.

## Businesses and income

`data/text/businessproperties/*.ini` (37 files) describe each business with a `[FRONT]` and a `[BACK]` part
(loader FUN_00579c70). `TileIDStandard` / `TileIDLeftCorner` / `TileIDRightCorner` are `buildings.ini` section
ids: that is how a building of the map finds its business. The two halves stand back to back with touching
footprints (a restaurant and its speak-easy, an arms dealer and its gambling den); several files share a back
(`SPEAK_EASY_1`). Keys: BusinessType, Name, Cost, CivilianEnterProbability, CivilianStayProbability,
CivilianBaseRevenue, MaxHoodlums, TableRecruitSize, Recruit1..3 `(Type=, Cost=, Attraction=)`,
Production `(Type=, Base=, Worker=, CivDependent=)`, LiquorUsage, StoreManagerType, HoodlumType, NPCBuilding.

Business kinds (string table at 0x690b68, Lua `getbusinesskind`): GENERAL, SAFEHOUSE, RESTAURANT, FACTORY,
CHURCH, RESIDENTIAL, ARMSDEALER, DEMOLISHED, POLICESTATION, BANK, MUSEUM, PARKING. Reborn derives the kind
from the BusinessType (FACTORY: heavy store manager or workers).

Income (gangland.exe):
- a civilian inside a business pays every 5000 ms, only if the business has an owner (+0x20) or an
  extortioner (+0x24): `base * ((rand & 0x7f) + 73) / 200`, base = CivilianBaseRevenue of the part he is in
  (FUN_005794e0 picks front or back); the money goes into the business's till (+0x48, FUN_00577df0);
- a unit of the owning or extorting family within 2 m collects the till (FUN_004bc1b0 -> FUN_00577d40 ->
  family money FUN_004f3ed0); an extortioner gets `till * share` (+0x2c, Lua `startextortion(b, p, share)`);
- the earnings statistics restart every 600000 ms (FUN_005776e0).
- The store manager's dialog (data/user_interface/dialogs/dialog_npc_*.png) states the shares: EXTORT
  "gives you 25%", TAKE OVER makes you a partner with half (arms dealer: you can buy weapons there,
  residential: you can fortify the building and cover the street).

## Recruiting, weapons and ammunition

- Men for hire wait at the tables of a business (front and back part each up to `TableRecruitSize`), drawn from
  the part's `Recruit1..3` lists weighted by `Attraction` (business +0x90 back / +0x9c front lists;
  FUN_00578d30 takes one off a table and refuses text 0x6948e0 unless the business is the family's).
  They carry `data/models/general/characters/for_hire/for_hire.mmo`; the hover text is text 0x68905c.
- The price is the character's `RecruitCost` (characterproperties; Lua `getrecruitcost` FUN_00582cf0 reads the
  per-type table at 0x6aa034). `World::RecruitCharacter(type, Business*, Family*, bool)` (0x5bb460) activates the
  character and adds him to the family. How many men a family may have is set by its leaders (next section);
  the "ninth man" limit read earlier from FUN_004f4a80 is the specialists' limit (8, FUN_004f6840).
- Weapons (`text/weaponproperties`): `Cost` (arms dealer price), `AmmoPool` (the family stock: 0 bullets,
  3 medikits, 4 explosives, 5 chemicals; pools 1 and 2 are not used by any weapon), `AmmoUsage` per shot,
  `Cycles` (magazine), `Category`, `[Display] Name / DescName / UsedBy`, a `_ui.mmo` preview. Characters list
  what they can carry in `[AvailableWeapons]`.
- Weapon shop (milestone 9.7): an arms dealer the family owns (its take-over offers weapons), window
  `user_interface/buy_weapons/background.png` (0x406310; drawn by 0x4078d0 / 0x407fe0, buying 0x408490):
  - A man carries one weapon, an index into his type's `[AvailableWeapons]` (Character+0x100, FUN_004a9c90): the
    list is the type's upgrade path. `charactercmd.setweapon` (0x5832c0) picks an entry of it.
  - The window lists the character types of your men there with their number; for the chosen type up to three
    weapons of its list, never those of `[Display] Category = 4` (fists, specials).
  - Price: for every man of the type whose weapon costs less, the new Cost minus his weapon's Cost ("Price: $%d");
    nobody left: "Bought". Red when the family cannot pay.
  - Buying sends `buyweapon` (family command 0x1B) to each man whose list has the weapon after his present one -
    nobody gets a worse weapon.
  - An owned arms dealer also delivers ammunition by the minute ("Deliver: %d / minute"; pools "Normal Bullets /
    Dum-Dum Bullets / Explosive Bullets / Chemicals / Explosives / Medkits - Delivered by the Arms Dealer") - goods,
    milestone 9b: every 60000 ms (0x571cd0) the owner gets 115 / 38 / 8 / 9 / 2 / 25 of pools 0-5 (table 0x694834),
    an extortioner half, ARMS_DEALER_2 double.

## Leaders (milestone 9.3)

The family object (0x6b0068 + family x 0x1B8): capo +0x168 (role 2), an extra leader slot +0x16C (role 3, not
used by Reborn yet), five caposotto slots +0x170 (role 4), soldiers +0x184 (role 5: `family.addsoldier`, hired
men), members +0xD0 (the men the leaders command: `family.addmember`), specialists +0xCC (`addsuperunitmember`).
The role is Character+0x210 (FUN_004ccc30 sets it).

- **Who leads:** characters whose vfunc +0x90 is true - the heroes MARIO, ANGELO, SONNY, ROMANO and the heirs
  FAMILYHENCHMAN, LAWYER, SEDUCTRESS (the grown-up children) and NPCBOSS. Every update a soldier who can lead
  takes a free caposotto slot (0x4ccba0 / 0x4f6020, called from the character update 0x4bc1b0); a caposotto
  becomes capo when the family has none. The leader bar (0x44ff60 / 0x4524c0) shows the capo and caposotto slots
  0-2 in `leaderbar/child_background.png` panels (92 x 116) 94 px apart; each panel: portrait 86 x 70 at 4, 6,
  health bar 80 x 7 at 7, 85, experience bar at 7, 96.
- **Men per leader** (vfunc +0xBC): heroes 2 + leadership level (0x4a6500, level 0-6 -> 2-8 men); heirs as capo
  12 without a boss (NOBOSS), 4 under a boss (ALL), 6 otherwise, as caposotto 2 (0x4bcc10); others 0.
  A hero's leadership level counts how many of his six thresholds his experience (+0xB8) has passed (vfunc
  +0xC8, 0x4a6460). The thresholds are built into the exe (pairs at 0x68a750 ANGELO, 0x68a80c MARIO, 0x68a8ec
  ROMANO, 0x68a97c SONNY; three tables each - combat, leadership, business).

  The thresholds are not copied into Reborn: `game/families/leaders.cpp` reads each hero's table from the player's
  gangland.exe (`OriginalInts`, core/original_text.h).

- **The limit:** a family may add a member while it has fewer than its leaders command (FUN_004f7610 sums the
  capo and the five slots; 0x4f6960). Recruiting (0x4978f0) and `family.addmember` check it, specialists are
  limited to 8 instead (types 0x16-0x23, FUN_0050c770), `family.addsoldier` is not limited. The map setups
  (stdsetup.lua `hireSoldier`) add every man as a soldier, then as a member; men the leaders cannot command
  stay soldiers.
- **Experience** (vfunc +0x60 = 0x4c9d60): the damage a character deals (0x4aa180: at most what the victim had
  left), the recruit's hit points for whoever hires him (0x4978f0). The capo cannot pass his experience at the
  start + the map's `[Logic] MaxCapoXP` (0x4f3f60, default 1,000,000; text 0x68c058). `world.setherocontrollableunits(family, n)` (0x58cb00) sets the capo's experience so that he
  commands n men (at least 2). The hero's experience is kept in the profile (`hero_xp`, 0x509140).
- Reborn: the HERO character (Reborn's stand-in for the player's hero) uses Mario's table; a capo of any other
  type leads like an heir.

## Experience and levels (milestone 9.8)

- **Experience** (Character+0xB8, AddXp = vfunc +0x60 = 0x4c9d60): damage dealt (0x4aa180), the recruit's hit
  points for whoever hires him (0x4978f0), `charactercmd.addcombatxp(c, xp)` for leaders (0x584680). The capo is
  first capped at his start + `[Logic] MaxCapoXP` (0x4f3f60).
- **Level** (Character+0xA0, 0-based, `character.getlevel` 0x582870): only a family's men (Character+0x1AC set)
  level up, at most one level per gain: when the experience reaches the threshold of the current level (vfunc
  +0x5c) the level goes up; at the last level the experience stops at that threshold. Everybody has 3 levels with
  the thresholds of 0x4b0070 (code immediates), the heroes 6 with their combat table (track 0 of the tables at
  0x68a750 ...). Reborn reads both from the player's gangland.exe.
- **Messages** (your family only): a man gained a level (0x68c024), the hero's combat / business / leadership
  levels (0x68c038 / 0x68c000 / 0x68bfdc), each with `data/sound/fx/reward.wav`.
- **Per level** (characterproperties `[Levels]`, N = level + 1, read by 0x4b4de0 into the type table 0x6aa030,
  0x41 values per type: Accuracy at +0x24, Armor at +0x3C, Loyalty at +0x54 ...):
  - ArmorN: percent of a hit's damage that hurts (0x4aa910, times the family's difficulty factor and the
    sitting / standing / fortifying multipliers of `[Balancing]`).
  - AccuracyN: the aim error - see "Bullets" below; lower is better. Melee keeps a hit chance scaled by
    100 / AccuracyN.
  - LoyaltyN: how hard a man is to turn (0x4c0480: chance = power / (LoyaltyN + power)) - used by the specialists'
    abilities, not in Reborn yet. StealthN, RevealStealthN, StaminaIncreaseN / StaminaDecreaseN: not in Reborn yet.
- **HUD** (0x4524c0, 0x409df0): a yellow bar (0xffd200) under the health bar shows the way from the level's start
  to its threshold (full at the top); the level as stars (`leaderbar/staranim.dds`, 16 frames of 16 x 16): one from
  level 2, a second from level 4, white (levels 2, 5, 7), gold (3, 6) or orange (4) - the level numbers here are
  1-based.
- **The campaign hero** (0x509140 / 0x5095c0): the profile keeps the experience the hero earned in each chapter
  (`[level_N_D] hero_xp`); a chapter starts the hero with the sum of the chapters before it. Reborn: the profile's
  `[Campaign] HeroXp`, given to the capo when the map setup makes him (`world.familysetup`).

## The original chapter scripts (milestone 7.4)

* **Families.** The scripts number families from 0 (`fw.stringtouserdata(arg[0])` is the family a script runs for).
  Reborn runs the human player as family 0. Engine lists are 0-based tables without an `n` field.
* **Job events.** `mission.getlastevent(f)` pops the family's events: `StartMission` (the player accepted a job offer,
  `showokclosedialog`), `MissionResponse` (a dialog was closed), `GetMissionStatus` (the player phoned the boss).
* **Building types.** `building.gettype` answers names from the table at 0x690910 (`ARMSDEALER_1`, `RESTAURANT_1` ...).
  Two scripts spell them with the constant's prefix (`BUILDING_TYPE_ARMSDEALER_1`, `BUILDING_TYPE_DISTILLERY`); Reborn
  accepts both.
* **Weapon numbers.** `charactercmd.setweapon(c, n)` takes an index into the name table at 0x68c5d0:
  0 NONE, 1 DYNAMITE, 2 HANDGRENADE, 3 HANDGUN, 4 HANDGUNSCOPE, 5 HANDGUN2X, 6 HANDGUN2XSCOPE, 7 SHOTGUN,
  8 SHOTGUNDOUBLEBARRELED, 9 TOMMYGUN, 10 TOMMYGUNSILENCER, 11 TOMMYGUN2X, 12 TOMMYGUN2XSILENCER, 13 BODYSACK,
  14 PEPPERSPRAY, 15 ACIDSPRAY, 16 SUITCASE, 17 SEMIHANDGUN, 18 SEMIHANDGUNSCOPE, 19 SEMIHANDGUN2X, 20 WOODENBOX,
  21 MEDICKIT, 22 SNIPERRIFLE, 23 SNIPERRIFLESCOPE, 24 SNIPERRIFLESCOPESILENCER, 25 BASEBALLBAT, 26 BASEBALLBAT_STUN,
  27 BASEBALLBATSPIKED, 28 BASEBALLBATSPIKED_STUN, 29-31 NEWSPAPER_MALE/_FEMALE/_NEWSPAPERBOY, 32 SEDUCE, 33 FIST,
  34 FIST_STUN, 35 DERRINGER, 36 BAZOOKA, 37 CALCULATOR, 38 UZI, 39 NINJASAI, 40 NINJAFIST, 41 POISON, 42 GASGRENADE,
  43 BATON, 44 KNIFE.
* **Boss modes.** Family+0x194: 0 NOBOSS, 1 ALL, 2 PARTIAL, 3 WAR (Lua setbossmode 0x586570; getbossmode answers in
  lower case, FUN_00584e90). The mode decides the family's share of collected business income (FUN_004f3ed0):
  NOBOSS all of it, PARTIAL 50% (con4's story says 25%), ALL and WAR nothing - the NPC boss takes it. Script rewards
  (`family.addmoney(f, n, true)`, Give_MoneyAndXP) are paid in full. The engine switches the mode itself:
  the family's boss (its NPCBOSS, type 0x0E) dies -> NOBOSS (0x4a7480); for the player with a living capo
  text 0x68e01c, and the boss's men join the player's group (70% each, while the
  capo can lead more; Family::SetBossMode 0x4f70a0). Hurting a man of your own family who is not in your group
  -> WAR (0x4a7e00 / 0x4bfae3). con1's world.lua loses the chapter on "noboss" (its objective) and
  15 s after "war". `charactercmd.setnpcbosscontrolled` marks a man as working for the NPC boss (lualib's
  hireSoldier sets it for every hire) - it does not make him the boss.
* **Win and lose** (World::UpdateWinningCriteria 0x5bdf00, for every family still in the game): its capo dead ->
  text 0x699ca4 (lost); with `world.winlose_checksafehouselost` (world+0xE5, on by default) no safehouse for
  5 minutes -> text 0x699c84 (the countdown starts with text 0x68dddc,
  family+0x198; taking one back stops it); with `world.winlose_checkotherfamilies` (world+0xE4, on by default)
  the last family standing wins text 0x699c58; allied families text 0x699c74 (alliances: not in
  Reborn yet). con1 switches the last-family rule off.
* **Stun.** Weapon type HIT_PARALYZE (FIST_STUN, BASEBALLBAT_STUN ... the Bouncer's) does its damage and paralyzes
  the victim for 1 s (FUN_004ab520, case 9: character +0x128 miParalyzeUntilTime = now + 1000, after a roll);
  ACIDSPRAY / PEPPERSPRAY 5 s, HIT_POISON 15 s. Explosions stagger everyone near for up to 1 s (FUN_004e7500, not in
  Reborn yet). Stunned men stand under `effects/Stun_star/Stun_stars.mmo`. Reborn: melee hits have no distance
  penalty (a fist either reaches or not).
* **Start weapons.** A new character carries the first entry of its characterproperties `[AvailableWeapons]`
  (level 1): Bouncer FIST_STUN, Streetgirl PEPPERSPRAY, Henchman TOMMYGUNSILENCER, Big Mamma (STOREMANAGER) SHOTGUN;
  the Hero's is `none` - con1's first job gives him his handgun. The character.ini `weaponfire` is only the
  animation's weapon.
* **Medikits.** text 0x6858d0 (FUN_004bf8b0 / FUN_004bff90): one medikit (ammo pool 3) to start, then the
  unit heals 30 HP a second and uses another medikit every second until he is healthy or the medikits are gone.
  Every fighting character has a HEAL animation. Big Mamma healing others (the `Healer` class) is not in Reborn yet.
* **Safehouses** are walkable inside (bosses live there and are stormed). Corner buildings have their door in the
  chamfered corner: the walk grid opens a corridor from the door straight away from the room's middle.
* **Ordered attacks.** A unit walking to a target it cannot hit yet shoots whoever is in reach on the way (Reborn rule;
  without it a gang walked through T-Gun's men without firing).
* **Healer** (class 0x48bc90, given to character type 0x1B STOREMANAGER = Big Mamma): while she is free she
  walks to the nearest wounded member of her family within 20 m and, within 2 m, heals him 1 HP every 100 ms
  (no medikits), then looks for the next (0x48bf20, 0x48c1f0).
* **Gas grenade** (the Thief's): the cloud lasts 8 s; every 700 ms everyone within 6 m is paralyzed for 1-2 s
  (FUN_004e7480 / FUN_004e7500), except THIEF, ROMANO and ANGELO. Blast explosives (hand grenade, dynamite,
  bazooka: 200 damage) still hit one target in Reborn - their radius and falloff are not researched yet.
* **Character type numbers** (name table 0x69048c, numbers 0x690388): e.g. 0x08 ANGELO, 0x0A ROMANO, 0x0E NPCBOSS,
  0x16 ASSASSIN, 0x17 BOMBER, 0x19 THIEF, 0x1B STOREMANAGER, 0x1C SUPERBOUNCER, 0x34 SPOUSE.
* **Standing orders.** `charactercmd.patrolclick(f, c, x, y, run)` is a patrol order (0x1A): back and forth between
  where he stood and x, y. `charactercmd.fortify(f, c, building)` stations a guard in a building of his family; he
  returns to his post after fights. `world.activatecharacter(type, building)` creates the character at the building. `ui.showminimap` does nothing until Reborn has a minimap.
* **Dynasty (milestone 7.5).** World::ActivateCivilian (0x5bb5e0): 80 % prospects; else 63 % ordinary civilians
  (female 25 %), 37 % a Civilian Beauty (class 0x31) with look 0x35 SPOUSESEDUCTIVE / 0x36 SPOUSEINTELLECTUAL /
  0x37 SPOUSESPORTY, 1/3 each. Price (FUN_00492470) = base 8000 / 5000 / 3000 + floor(rand * 80) * 100;
  xpboost (FUN_00492570) = (price - base) / 8000. Proposal dialog FUN_00492620; engagement = family command 0x13
  (FUN_004f4a80: capo within squared distance 16, money >= price, ActivateCharacter SPOUSE 0x34 with her look,
  family +0x7C). Wedding: FUN_004bcc50 (checks), FUN_004bc770 (face the priest), priest update FUN_004964b0
  (end: capo and bride alive within squared 9 -> spouse +0x21C married, else text 0x68a21c).
  Children: FUN_004f66b0 (boss mode must be NOBOSS; no child; capo + leader slots < 3), FUN_0049b3c0 (walk home,
  spouse +0x200 = 0), spouse update FUN_0049a530 (state 2 lasts 50000 ms; child 1/3 BOYENFORCER 0x3A / BOYLAWYER
  0x38 / GIRLSEDUCTRESS 0x39 with XP 6000 x xpboost, + 12000 if it takes after the mother). FUN_0049b540: the
  wife takes no damage while +0x200 >= 0; text 0x68a3e8 every 10 s at most. Growing up FUN_00499dd0:
  > 100000 ms after birth, in the family's safehouse or with the capo dead, into the type of vfunc +0x90:
  FAMILYHENCHMAN 0x0B (0x4999c0), LAWYER 0x0C (0x499a30), SEDUCTRESS 0x0D (0x499aa0), keeping the XP. World::Init
  reads `[Logic] ChildrenGrowUp` (World+0x90) and `WifeEngagement` (World+0x91) from the map ini, both default 1.
  Lua: `family.getspouse(f)` returns spouse, married; `family.getcapochildren(f)` a table of the children;
  `character.getvisualtype(c)` the character type name ("BOYLAWYER").
* **Fonts.** The texts are Windows-1252 (`’` is 0x92); the original's bitmap fonts index those bytes directly.

## Localization (data/locale/, milestone 8c)

* `data/locale/settings.ini` `[Startup] Locale = default` names the language file `data/locale/<Locale>.lcl`.
* `.lcl`: Latin-1 text, blocks of three lines separated by a blank line: category, the English text (the key the
  scripts pass to `fw.localize(text, category)`), the translation. The German copy: 2,995 blocks, one without a
  translation. Categories: ingametalk, preplayui, splashscreen, ingameui, credits, onscreenmessage, mapdescription,
  hint, helptext, charactertype, npcbossdialog, savepoint, ressourcetype, bossname, objective, internationaldialog,
  missionshortdescription, weapontype, vehicletype, **filename**.
* `filename` blocks move files: `data/sound/voice/` -> `data/locale/speech/` (a folder: everything under it) and
  eleven pictures with text in them (winlose/winlarge, loselarge, familygone; dialogs/Dialog_NPC_*; startup/loaderpic,
  gl-logo-loading) -> `data/locale/<name>.png`. Reborn applies them inside the Vfs (`Vfs::SetRedirects`), so every
  load by the original path gets the copy's file. The German copy has both voice sets: `sound/voice` (1,748 files,
  very likely the English originals) and `locale/speech` (1,602, German).
* The scripts' own texts are English literals passed through `fw.localize`; the engine's texts (e.g. text 0x68931c,
  text 0x699ca4) are in the same file (categories onscreenmessage / ingameui), so Reborn
  translates its copies of them with the same lookup (`Tr`).
* `fonts.lfm` ansi set: the .mmf fonts have the Latin-1 glyphs (ä ö ü ß), so the texts are drawn byte by byte.

## Time bombs (milestone 9D.9)

- Bomber (class ctor 0x4a2140, vtable 0x670828, type 0x17): `[Specials] PlaceBombTime / DisarmBombTime` of its
  characterproperties file, in ms (bomber.ini: 10000 each). The ctor reads the same key three times with the
  defaults 5000 / 3000 / 1000 into Character+0x2A4..0x2AC / +0x2B0..0x2B8, one per level - every level gets the
  file's value.
- Orders (0x4a23c0, by what the cursor is over): a building whose owner is not his family -> place a time bomb
  (+0x270: walk to the door, kneel - animation 0xD, place_bomb.vta - for PlaceBombTime, then 0x4f0480 / 0x4f03b0
  take 10 of the family's ammo pool 4, explosives, and a TimeBomb is made with a 10.0 s timer); a bomb item ->
  defuse it (+0x284: DisarmBombTime, then 0x488f00 takes it away). Help texts (table 0x66f144: text, ?, ?):
  "Place timebomb" 0x688fc0, "Disarm bomb" 0x688f58, "Place carbomb" 0x688ea8; cursor icons
  `user_interface/targeticons/placetimebomb.png`, `disarmbomb.png`.
- The car bomb (+0x2BC on a man in a car: a TimeBomb with 1 s) is never switched on: only the ctor writes +0x2BC (0).
- TimeBomb (0x4ecb50, vtable 0x67256c; a thrown object, 0x4e1130 updates it): damage and radius 0 (no blast of
  its own), item TimeBombItem (0x488de0, model `models/general/items/weapons/nitro_bomb.mmo`), bomb_tik.wav.
  Explode (0x4ece80): the item goes, the planter gets experience (Character vfunc +0x60), a BuildingExplosion
  (0x4ecfd0, vtable 0x672518: the house's parts fly, `effect_textures/Shop_explosion` 32 frames and
  `Shop_explosion_01` 15 frames, explosion.wav, building_collapse.wav), event 0x4C for 10 s (0x4946d0), the
  kill tally 0x5aad90. 0x4ecc50, 3 s later: everybody on the building's tiles is taken out of the game.

## Businessman and Lawyer (milestone 9D.10)

- BUSINESSMAN (ctor 0x4a2e80, vtable 0x6708d0, type 0x22) and LAWYER (0x4a69f0, vtable 0x671074, type 0x0C):
  `[Specials] BoostRange` (default 100) / `InOfficeBoost` (0.1) / `InShopBoost` (0.5) / `BribeCost` (0) at
  +0x27C..+0x284 / +0x278 (lawyer +0x2B4..). Both files: 50 / 0.3 / 1.0 / 1000.
- Boost (0x4a3470, every 20 ms; the old values are first taken off again): state 10 (in office) - every building of the
  family's list (+0x1AC -> +0xA4) within BoostRange gets +InOfficeBoost; otherwise the building he stands in gets
  +InShopBoost (speech event 0x35). A building's +0 float multiplies what each customer pays (0x48f808).
- Bribe (0x4a3250 / 0x4a6dc0 orders, 0x4a3040 / 0x4a6bb0 finish): a CIVILIAN_FEMALE (0x2F) / CIVILIAN_MALE (0x30)
  not bribed by the family; walk to 4 m (0x66e770); the civilian waits with chance 0.9 + Family+0x164 x 0.0001
  (0x497ad0); within 5 m (25 squared, 0x670138) 0x4f3d60 takes BribeCost (the low-on-cash message 0x68b52c) and 0x490810
  sets Civilian+0x1D4 = the family (mBribeFamilyID): 0x490860 -> 0x4adc90 uncovers VisualRange / 5 tiles around him
  for that family; 0x4b6830 draws `models/general/effects/bribe_civilian` 2.5 m over him. Text "Bribe civilian - Cost:
  $1000" 0x688f20, cursor `targeticons/bribe.png`; in office `inoffice.png`.
- FAMILYHENCHMAN (0x4a5c00, type 0x0B): MotivationDuration / MinMotivationInterval (+0x2A8 / +0x2AC); command 0x10
  sets +0x2A2 for the duration (0x4a5d10, 0x4a5cd0) - nothing else reads it.
- WorkerReplacement (characterproperties [Properties], type table 0x6aa04c): 0x5773b0 (from 0x494eb0, every 60 s in
  an owned business short of workers) queues that type; 0x579200 brings him; 0x5776e0 turns him into the worker.

## Bullets and combat animations (milestone 9D)

- **Weapon table** (0x6ae420 + id x 0x84, from `text/weaponproperties`): Accuracy +0, Damage +4, Range +8,
  AmmoPool +0xC, AmmoUsage +0x10, Cycles +0x14, WeaponType +0x1C, Cost +0x40, Category +0x80.
- **Aiming** (0x4aaf60 -> 0x4ab520): error = distance x weapon Accuracy x character AccuracyN x 0.0001; the aim point
  moves by a uniform random amount in [-error, +error] in x and in z. Weapon Accuracy is an error too (sniper scope 5,
  tommy gun 80). The bullet flies from the muzzle towards that point; `Map::TestLineOfFire` returns the first
  character on the line, who takes the hit - the target, somebody else or nobody.
- **Cadence**: one shot per `attackframes` entry of the attack animation, as Reborn does.
- **Effects**: `data/effect_textures/particles/bullet.dds` (tracer), `ricochet.dds` (impact), `blood.dds` (a man hit).
- **Animations**: character.ini has no hit-reaction states; `<STATE>_SITTING` are the crouched variants (attack,
  reload, idle, die) and `_DETERIORATED` the wounded ones. The original cuts from one animation to the next; Reborn
  cross-fades over 0.15 s.
- **Seek-cover map** (`[Maps] SeekCoverMap`, `.scm`, loaded by 0x51e380): uint32 0x0FEDEABE, uint32 the map's
  checksum (Map+0x8c), then a uint16 per map cell - tiles row by row, in each tile its 8 x 8 cells of 0.625 m row by
  row. Each value holds four 4-bit cover values (0-15) against shots from one side: bits 0-3 from -z, 4-7 from +x,
  8-11 from +z, 12-15 from -x (checked against the walk grid: the blocked side lies where the bits say); between
  two sides 0x51f450 interpolates by the angle. About 9 % of the cells give cover (Little Italy 01: 10984 of 118272).
- **Taking cover** (AI states 0x59fdc0 / 0x5a0070, search 0x51eac0 -> 0x51f450): a wounded man (below
  `DeterioationLimit`) collects the enemies within 3 tiles, scores every outdoor cell within 30 m by its average cover
  against them (an enemy within 6 m of the cell counts three times with 0) and runs to the best one; then he heals
  with the family's medikits (command 0x14, stop 0x15) while his health is at or below the limit. The gunmen's AI
  (0x5a0070) also steps into cover within 6 m when a fight starts (cells scoring 15 left out), and below 30 % health
  runs for cover within 8 m to heal; it takes cover too when it lost more than 10 % of its health in 20 ticks.

## Animation timing (fixed 2026-10-31)

- A `.vta` frame stores `uint32 number, float time, uint32 count` and the positions. `time` is in seconds at the
  exporter's frame rate (24, 30, 36 ... - it differs between files), not 0..1. The game plays the frame numbers at
  the character.ini `fps`: duration = last frame number / fps. Reborn's key times are frame number / last frame
  number. (Before, Reborn compared seconds with 0..1, so every animation longer than a second only played its first
  second, slowed down - the dying stopped before the man fell.)

## The police (2026-10-31, gangland.exe class StreetCop, vtable 0x6703fc)

- **Wanted level**: one number per family (Family+0x160), 0-999. AddWanted (0x4f6320) adds and caps at 999 (a quarter
  when the family's flag +0x109 is set - not known yet); the getter (0x4f62a0) returns 0 while the family's police
  station relation says so (the Chief of Police bribed). The scripts read it with `getwantedlevel`; Vincenzo's jobs
  fail (the police got involved) when it is above 0.
- **Raised by**: a civilian (vtable 0x670338) or a cop shot at: +20 for the shooter's family (0x49c380, 0x49fae0);
  a civilian hurt: +1000, i.e. at once the highest level (0x49c250).
- **The cop** (update 0x4a0d10, at 0x4a0f0a): every 45 + rand(0..7) ticks - the world ticks every 64 ms of game time,
  so every 2.88 - 3.33 s - he looks at the families' men within 4 tiles; one inside the
  same police station is attacked at once, otherwise with the chance wanted level x 0.0005 ([0x6703f0]; in a car
  x 0.0001, [0x670580]). Hit, he attacks the man who hit him (0x49fc00 -> 0x49f9f0); shot at, only when he is not
  already after somebody (0x49fae0). Each cop keeps his police station (mPoliceStationID) and a partner he follows
  (mFollowCopID). Character type STREETCOP (`streetcop.ini`: 400 hit points, handgun).
- **The cop gives up** (state machine 0x4a02a0, attack state 0x4a07b8): while he is after a man (Character+0x1B8) he
  keeps where and when he last saw him (+0x1C0 position, +0x1C8 tick), updated each think while he has a line of
  sight to him (0x50df60). He drops him (0x4a09f6: the target cleared, he stops) when the man is dead, when he has
  not seen him for 300 ticks (19.2 s; `lastSeenTick < now - 300`), or when he stands within 1 m of the last-seen
  spot and the man is more than 10 m from it. Then he walks his beat again, and the next look may pick a man anew.
- Reborn's choices until more is known: a pair of cops per police station, cops who see a civilian hurt step in at
  once, and the wanted level falls by 1 a second (the user's choice: the original never lowers it - only AddWanted
  changes Family+0x160, no shipped script calls setwantedlevel, paying the chief only takes the money). (Reborn) "Seen" in the chase is the cop's
  VisualRange and the walk grid's line of sight; a cop who does not see his man walks to where he last saw him. Not
  in Reborn yet: the man inside the cop's own police station attacked at once, and the chance for a man in a car
  (Reborn's beat skips men in cars).

## Speech (data/text/speech/NN.ini, 2026-10-31)

- One file per situation; the exe calls `Character::Say(NN, listener)` (0x4b94f0, wrapper 0x4b00e0). `[General]`:
  Priority, Pool (0 battle, 1 ambience, 2 information, 3 answers, 4 dialog - played flat), PlayerOnly, Probability,
  MinInterval (seconds, per man). One section per character type (characters.ini keys) with `SampleN` (a file
  `data/sound/voice/SampleN.ogg`, moved to `data/locale/speech/` by the locale) and `SampleNLength` in ms.
- Character::Say (0x4b94f0) and the man's speech object (Character+0x80; tick 0x4b9450, start 0x4b9250), 2026-12-13:
  1. MinInterval: while the event is on the man's list he does not say it; it goes on the list when a line is made,
     heard or not (0x4b9884), and leaves it MinInterval seconds later (0x4b94a8, x 0.001 at 0x671b1c).
  2. Pool 0..4 (0x4b9586), then the roll: Probability against 0x4f02b0.
  3. Priority: the man keeps his last line object, also after it ended (only Say replaces it, 0x4b9845): the new
     event needs at least its priority (0x4b95bc). So after a high line (hit 6 and taunt 5: 1000, medikit 45: 1050,
     89 / 90: 1200) he never again says a lower one (32 / 33 / 34: 100, 84: 10). Reborn applies the rule only while
     the old line plays, so a man once hit still answers orders. The new line stops the old one's
     sound if it still plays (0x4b97b9, FMOD channel at +0x14).
  4. Pools: a global count of lines not yet over (0x6b1900 + 0x10 + pool x 4): 3 for pool 0, 1 for each other
     (0x50b8a0); +1 when the line is made (0x4b9851), -1 when its SampleNLength has passed (0x4b9450) or it is
     replaced before (0x4b9785). A line holds its place whether it is heard or not.
  5. Within 200 ms the line starts (0x4b9250; later it is dropped): PlayerOnly lines need the speaker or the listener
     (default: the speaker) to be the player's (0x4ad630), else they stay silent (still holding their place). Pool 4:
     a flat 2D sound. Others: a 3D sound at (x, 2.0, z) of the speaker (0x4b9337 / 0x4b934c), not started when it is
     more than 20 m (0x66e788) from where the camera's view ray is 2 m above the ground (0x50a740 -> 0x60df90 with
     2.0; checked only for 3D samples, +0xc of the sample). Not started: only AlwaysText shows the text (0x4b93f6).
- Situations found at their calls: 1 / 3 the boss greets you when his dialog opens (0x57fd00), 5 a taunt when
  attacking (0x4ab2f5), 6 hit (0x4aa910), 7 dying (0x4acf93), 11, 12, 77 the family's orders, 20 a civilian starts to
  run (0x48f412), 21 - 28 store managers, 32 / 33 / 34 your men, 37 / 38 hiring and weapons, 45 healing, 57 / 59 the
  priest, 60 / 87 / 88 the wife.
- Your men: 32 every man given a move order (message 0 of the base command handler 0x4a9250, 0x4a9304; the stop,
  message 0x11, says nothing); 33 every man given an attack order (command 1 of the family member's handler 0x4ca6c0,
  0x4ca8b1); 34 every man who gets a weapon (command 0x1b, 0x4cb450); 37 a man for hire waiting at his recruit
  place, every tick (think 0x4970b0, 0x49725b; listener the player's boss); 38 hired (0x4bc117). No call in the exe
  for 8, 13, 14, 29, 30, 84 (idle chatter), 86, 91, 92, 96 - 99: those lines are never said by the code (only a
  script's character.talk could).
- Sound effects named in the exe: `fx/Ricochet1-8.wav` (bullets off walls), `vehicle/car_leave_last.wav`,
  `ui/health_foley.wav` (medikit), `ui/reload.wav`, `ui/police.wav`, the car engines (`vehicle/<car>.wav`).


## Stamina and the characters' other properties (2026-11-01)

* Type table 0x6aa030, 0x41 values per type (0x4b4de0): HitPoints, RecruitCost, RunSpeed, WalkSpeed,
  WalkDeterioratedSpeed (default 100), VisualRange, Male, VisibleInMinimap (default 1), WorkerReplacement,
  DeterioationLimit (default 50), Accuracy/Armor/Loyalty/RevealStealth/Stealth/StealPercentage 1-6,
  StaminaDecrease 1-6 (defaults 8, 5, 3, 2, 1, 1), StaminaIncrease 1-6 (5, 7, 9, 11, 13, 15).
* Stamina (Character+0xB4, 0..1; 0x4ac8e0 every frame): running (state 2) `-= ms x StaminaDecreaseN x 0.00001`;
  at 0 he walks (state 1). Otherwise `+= ms x StaminaIncreaseN x 0.00001`, halved while walking, up to 1. Walking with
  the run flag (+0x176) and more than 0.3: he runs again. The key "Show Stamina" is Q (DIK 0x10).
* Deteriorated: health x 100 / max <= DeterioationLimit (0x4ac8e0, flag +0x185) - the *_DETERIORATED states.
* VisibleInMinimap = 0 (ninja, superninja): other families do not see them on the minimap (0x463b8d).
* StealthN / RevealStealthN (missing levels repeat the last): a man with stealth hides (Character+0x218, 0x4ca6c0)
  when no hostile family sees his tile; ninjas only with the secondary attack on (Character+0x241, 0x4a3fd0). The
  target search (0x4cc3d0, every 5-8 frames) finds a hidden man with chance reveal / (stealth + reveal); the type
  number (Character+0x88: 0x17 Bomber, 0x19 Thief, 0x1a Infiltrator, 0x20 Ninja, 0x21 Super Ninja) picks the
  finder's line (speech 43 / 44 / 41 / 42). Secondary weapons (vfunc +0x4c): Mario, Sonny, Bomber DYNAMITE; Angelo,
  Romano GASGRENADE; ninjas NINJASAI. Saves: [UnitN] Secondary, PrimaryWeapon, PrimaryAmmo, Hidden.
* Weapon types (0x4cfca0): BULLET 0, BAZOOKA 1, DYNAMITE 2, CLUSTERBOMB 3, GRENADE 4, HIT 8, HIT_PARALYZE 9,
  HIT_POISON 10, ACIDSPRAY 11, PEPPERSPRAY 12, SEDUCE 13, GASGRENADE 15, anything else 0. Blasts (0x4e1c70, thrown
  object +0x58 damage, +0x5c radius): Dynamite 800 / 4, rocket 200 / 7, Grenade 150 / 6, DoorBomb 100;
  (radius - distance) x damage / radius, same building only; survivors pushed at 3 m/s (Character +0x1C / +0x20 =
  direction x 3.0 at 0x66ea08, time stamp +0x24). Ammunition (0x4aaf60): a man with a family (0x4c0410) checks and
  takes AmmoUsage of the weapon's pool per shot (0x4f0480 / 0x4f03b0) - none: he shoots without a stock.
* `text/characterproperties/general.ini [Balancing]` (0x6ae228..0x6ae238): SittingAccuracy 50, SittingArmor 70,
  StandingArmor 70, FortifyingAccuracy 50, FortifyingArmor 70. Damage to a family's man (0x4aa910): x ArmorN x the
  sitting or standing armour, x the fortifying armour while he fortifies. Aim error (0x4ab370): x SittingAccuracy
  when he sits (crouches), x FortifyingAccuracy when he fortifies. Reborn's "fortifying" is a guard post.

## Muscle and respect (2026-11-01, NPCStoreManager / Hoodlum)

* Business type: MaxHoodlums (+0x64 of the part), HoodlumType. Business: its main hoodlum's id (+0x78, a HOODLUM
  0x26 or HOODLUM_LEADER 0x27; Lua `building.gethoodlum`), owner +0x20, extortioner +0x24, extortion share +0x2c.
* Hiring (NPCStoreManager 0x494c40): while the business has no owner and no extortioner, every 60000 ms: count the
  hoodlums and family members inside; fewer than the business's limit (+0x7c of the business; only ever set to 0 in
  the code found - Reborn: one man, which is what the original shows in its first jobs) and no family member:
  `World::ActivateCharacter` - the
  HoodlumType if the business has one, else a HOODLUM_LEADER when there is no main hoodlum, else a HOODLUM.
* The hoodlum (0x493100): every 10000 + rand & 0x7ff ms he looks at the business's tiles: a living family member of
  another family than the extortioner: the first time the main hoodlum warns (speech), next look 30000 ms later;
  still there: attack, next look 50000 ms later. Hit, he fights back; the main hoodlum joins (0x493700).
  The store manager hit: the main hoodlum goes after the attacker (0x495250).
* Dialog (0x4ba5b0): button 0 = never mind (speech 28), 1 = take over (0x495620), 2 = extort with 50 (0x4954f0) -
  or the weapon shop when the family owns an arms dealer.
  - extort: refused (speech 26) when there is a hoodlum and `50 x 0.01 - respect x 0.0005 >= rand x 0.4` (0x66e9f8,
    0x66fba4, 0x66ee40); the hoodlum attacks. Else he pays (speech 23), `startextortion` with share 50 x 0.01.
  - take over: refused (speech 27) with 0.8 when there is a hoodlum, else the family owns it (speech 24).
  - a deal made: the hoodlum leaves (0x5748b0 / 0x574910 -> 0x492e50).
* `character.gettype` returns the exe's type names (table 0x6904dc): GUNMAN ... HOODLUM, HOODLUMLEADER, STREETCOP,
  FBIAGENT, CIVILIAN_FEMALE, CIVILIAN_MALE, MARIO_1, MARIO_2 ... - without the underscores of the folder names.
* Respect (Family+0x164; mNextRespectAddTime): 200 at the start (0x4f2c31). A civilian near a building with an
  owner gives the owner 2 every 5000 + rand & 0x3ff ms (0x48f440 -> 0x4f6370), up to
  `min(999, 200 + (n1 + n2 + n3) x 800 / 50)` (three lists of the family, +0x184/+0x188/+0x18c - not identified;
  Reborn: the businesses it owns or extorts). A civilian hurt there takes the damage off it (0x48f040 -> 0x4f6350).

## Function bar and keys (2026-11-02)

* Function bar (0x428b20), places 0-4: medikit (`med_kit`, help line 0x6858d0), reload (`reload`), crouch / stand
  (`stand` help line 0x685880 / `sit` 0x68589c / `sit_slash_stand` 0x68585c, from Character+0x174), primary /
  secondary attack (`primaryattack` help line 0x68582c / `secondaryattack` / `primary_slash_secondaryattack`,
  from Character+0x241, shown when a man has a secondary attack: vfunc +0x94), auto attack / hold fire (`attack` /
  `hold_fire` / `attack_hold`, Character+0x191). The target button is place 5.
* Key bindings (0x44d170, DirectInput codes): V / B rotate 90 degrees, 1-0 teams, T telephone, Z force select, G boss
  view, X bullet type, P pause, M last action, H main safehouse, W A S D turn the selected men (and drive), Q show
  stamina, E medikit (in a car: free rotation), R reload, C crouch / stand, F secondary attack, Alt rotate camera,
  Space move camera, Ctrl force attack, Shift toggle select.

## Goods (milestone 9b, 2026-11-04)

* Types (0x507340 / 0x507410): FOOD 1, LIQUOR 3, JEWELLERY 4, STOLEN_GOODS 5, VEHICLE_PARTS 6, ANTIQUES 7,
  INFORMATION 8, CLOTHING 9; units (0x507480): PACKETS, GALLONS, PIECES. The stock is Family+0x3C (10 numbers):
  add 0x507840, take 0x507810 (only if there is enough), has 0x507860, get 0x507880.
* The map's goods (0x507890): the types its businesses' parts produce; the resource bar (0x476700) shows only those,
  icons `user_interface/resourcebar/` (q_food, liquor, jewellery, stolen_goods, spare_parts, antiques, information,
  exp_cloth), tooltips 0x688a2c ... 0x688878; `[Logic] NoStoreManagers = 1` hides it.
* Production (0x572370 -> 0x5722d0 every 3000 ms; customers 0x48f440 -> vtable +0x34 = 0x5723e0): Base (+ Worker x
  workers) to the owner, half to the extortioner of a business nobody owns; CivDependent = 1: Base per paid round.
* Workers (0x5776e0, 0x579200, World::RecruitWorker 0x5bb4d0): an owned or extorted business turns prospects into its
  worker type - vtable +0x30: distillery DISTILLER (0x3b), brothels PROSTITUTE (0x40), loan shark LOANSHARK (0x3e) -
  up to its work places (+0x10, the size of the list the building loader fills).
* Liquor (classes of 0x572860: speak-easies, gambling dens): message 0x70 toggles +0xC8 (off at the start; function
  bar, help line 0x6856bc); on, a customer in the back pays double if the owner can
  take 4 liquor (0x572970).
* Thief (0x4a46f0): 15 s (0x3a98 ms) inside a business of another family, then StealPercentageN (type table
  +0x9C) % of that family's liquor and of each ammunition pool; texts 0x68a684 / 0x68a640 / 0x68a698.
* Spare parts repair vehicles (0x4d4280). FoodUpkeep, LiquorCost and LiquorUsage are not read by the exe.

## AI families (milestone 9.4, 2026-11-04)

* AIPlayer: constructor 0x56cf90, update 0x56d200 (every 4th frame per family once the start's SimulationSteps
  are done), settings 0x56d310: `[AIPlayers] DefaultSettings` (default data/text/aisettings/normal.ini) and
  `PlayerN_Modifiers` / `Modifiers`; a value is settings x modifier, each 1.0 when missing (0x58f720 ...).
* Managers and clocks: UnitManager 0x59c080 (needs every 4567 ms, RecruitLimit from the map x the modifier),
  MoneyManager 0x59b4f0 (2009 ms: below MinMoney +MinMoney), ammunition 0x58d650 (1678 ms: below 200 bullets +300,
  below 30 medikits +30), BusinessManager 0x591280 (1678 ms), FamilyManager 0x5937e0 (1234 ms; leaders Idling /
  TakingBiz / Recruiting / Mating / IdlingInSafehouse / InOffice, 0x697e28), ICM simulator 0x596470 / 0x5969d0,
  Attack / Defence / Intelligence (tasks COMBAT_PERSON / BUILDING / VEHICLE / AREA, DefenceBusiness /
  DefenceCharacter, "new exploration team created" / "retracted").
* Family command 0x30 (0x4f4a80): resource type, cost, character type, money, ammo pool, ammo amount: needs a
  safehouse and the goods; the character is recruited at the safehouse (at most 8 specialists).
* BusinessManager: businesses with no owner, kinds restaurant / factory / arms dealer; the nearest to the safehouse
  (restaurants x 0.7); priority (DistToSafehouseCoeff + 1) x BizScale x BaseBizNeed / (distance + coeff), arms dealers
  AmmoScale x BaseArmsNeed; one the family extorts is a take-over when it is rich (money x 2.5, above 40000 x 1.4).
* FamilyManager: the capo (Family+0x168) and the caposottos (+0x170); `[AIPlayers] CapoPassive` keeps the capo out;
  the AI never fills the caposotto places.
* Safehouses (0x4bc450 / 0x4cd420): a man inside another family's safehouse while none of its men are takes it
  (0x574990 frees it, 0x574910 gives it to his family).
* `charactercmd.setavailabletounitmanager(c, on)`: the map setups keep men out of the managers' hands.

## Households of the AI families (milestone 9.5)

* FamilyManager 0x5946a0, task Mating (state 3): the capo (role 2) when FUN_004f66b0 allows a child, the game time is
  past MateMinSeconds x 1000 ms, the family has a spouse (Family+0x7C) and MatePriority is above his task's priority;
  it sends family command 1 (0x56dcc0: start a child), the same as the player's. The grown child joins the family's
  men; a free caposotto place takes him (0x4f6020).
* `[Logic] ChildrenGrowUp = 0` in docks, poor and vegas (chapters 5-16): children do not grow up there.

## Difficulty and crates of the dead (milestone 9D.12, 2026-11-09)

* **Damage factor of a family** (family +0x1B0, 1.0 at the start 0x4f2900, saved 0x4f7f0d): the damage of a hit on a
  family's man (0x4aa910) = damage x ArmorN x character +0xF0 x 0.01 x factor x [Balancing] SittingArmor /
  StandingArmor (+0x174 crouched) x 0.01 [x FortifyingArmor x 0.01 while he fortifies, +0x16C]; a family with
  +0x108 set takes nothing (factor 0, 0x4f7930). 0x4f3f74 gives every family a person plays the factor of the
  profile's `SinglePlayerDifficulty` (1 / 2 / 3): `[Logic] ArmorEasy` 0.3, `ArmorNormal` 1.0, `ArmorHard` 1.5 (the
  defaults in the exe; no shipped ini sets them). Every other family keeps 1.0.
* **Crates** (Character death 0x4ccc40, in the vtables of every character class and of the bosses 0x4bc980): with
  chance 0.4 / 0.2 / 0.1 by SinglePlayerDifficulty (0.3 without a profile; `[Logic] NoCratesOnDeath` = 1 turns them
  off) the dead man leaves an item of type 2 (0x487630, lifetime 30000 ms, World::AddItem) with six stock counts at
  +0x3C..+0x50: one of the stocks 0-4 (random % 5) gets int(random x {40, 35, 25, 20, 7} + 5) - bullets, dumdum
  bullets, explosive bullets, medikits, explosives. Model data/Models/General/Items/Ammo_box/Ammo_box.mmo (0x689980).
  Picking it up is order 4 of the command handler (0x4cad3b: walk to the item, cursor `pickupcrate`); the item
  (0x4877b0) gives a man with a family its counts (0x4f0460) and tells that family's player "YOU GOT %d BULLETS!" /
  DUMDUM BULLETS / EXPLOSIVE BULLETS / MEDKITS / EXPLOSIVES / POISON (0x689a48 ... 0x6899cc) or "YOU FOUND AN EMPTY
  CRATE!" with data/sound/fx/reward.wav.

## Sounds in the world (milestone 9D.13, 2026-11-09)

gangland.exe's sound manager (0x50a620, global at 0x6b1870) takes a sample, a kind, a position, a loop flag and a
cull flag. FMOD 3 plays it in 3D with the listener on the ground where the camera looks.

| Kind | Used for | Same sample again after |
|---|---|---|
| 0 | doors | - |
| 1 | shots, blows, cries, ricochets, explosions | 0.1 s |
| 2 | speech | - |
| 3 | UI (flat: Launcher::PlayUISound 0 click, 1 highlight, 2 health_foley, 3 reload, 4 drop_item, 5 logo_slam2) | 0.05 s |
| 4 | car engines (looped), the engine going off | - |
| 5 | car crashes, burning cars | 1 s |

* Volume: FMOD's rolloff 1, full within the sample's minimum distance (1 m; explosion.wav and bomb_tik.wav 30 m),
  then minimum / distance.
* Cull: not started more than 20 m (0x66e788) from the camera's point on the ground. Without the flag (building
  explosions) a sound is heard everywhere.
* Engines: the vehicle type picks the loop (0x4df710); its frequency is 22050 Hz + |speed| / top speed x 22050 Hz.

## Lights (milestone G.1, 2026-11-09)

gangland.exe's scene renderer keeps a list of lights rebuilt every frame (AddLight 0x5fb6c0; 0x54 bytes each: type
1 = directional, position / direction, colour, attenuation constant / linear / quadratic, range, casts shadows).

| Light | Code | Colour | Attenuation 1 / (c + l d + q d^2) | Range |
|---|---|---|---|---|
| sun / moon | 0x5336d0 | daylight.ini | directional | - (casts the shadows) |
| lamp post, lit | 0x524af0 | white, 3.8 m up | c 0.1, q 0.15 | 13 m |
| headlights | 0x4ddf20 | white, vehicle ini [Visual] LightPosX/Y/Z | c 0.5, q 0.3 | 9 m |
| muzzle flash, car gun | 0x4b3cc0, 0x4ddf20 | white | c 0.5, q 0.5 | 7 m |
| explosion fire | 0x4e6ff0 | the fire's colour | c 0.5, q 0.5 | 7 m |
| burning building | 0x4ea4f0 | the fire's colour, fading | c 0.1, q 0.004 | 79 m |

* Darkness (TileEngine+0x60): 1.5, 1, 0.5, 0, 0, 0, 0, 0, 0, 1, 2, 2 at 0:00 ... 22:00. A lamp is lit when
  (tile x * -0x5efef3 + tile y * -0x4a9eff & 0xffffff) / 2^24 * 0.05 + darkness > 0.4.
* Lamp model layers: post, light (lit head), no_light (dark head), drop_shadow (pool of light, additive, lit only),
  shadow (its shadow volume).
* Character shadows: character.ini `shadowfile` (model) and per animation `shadowfile` (.vta), drawn as stencil
  shadow volumes from the one light that casts shadows (the sun, or the moon with NightShadows = 1).


## Animation playback and movement (milestone G.2, 2026-11-09)

* Character anim state (0x4b1660, 0x4b0a60): +0x64 fps, +0x70 startframe, +0x18 fps / frames, +0x1c startframe / fps
  (s), +0x10 duration (ms), +0x28 looping, +0x0c cycles (default -1).
* Pose (0x4b0770, called from 0x4b35d0): normalised time = (ms since the state began x 0.001 + startframe / fps) x
  +0x18; the previous state is blended in by a weight (0x612ac0). No speed scaling: every state plays at its ini fps.
* Movement (0x4c3b70): velocity = (WalkSpeed / RunSpeed / WalkDeterioratedSpeed by state, Character +0xa4 / +0xac /
  +0xa8, cm/s) x factor x 0.00001 per ms along the facing (+0x150); factor (0x4c4660) = 1 - |turn| x 0.382, at least 0.
* Walk / run foot speeds measured from the .vta (Reborn): walks 0.5-2.1 m/s, runs 1.2-5.9 m/s; e.g. HERO 1.59 / 3.60
  (WalkSpeed 1.65, RunSpeed 5.1), GUNMAN 1.62 / 4.08 (1.75 / 5.3), STREETCOP 0.92 / 2.82 (1.1 / 4.0).

## Sun, moon and ambient light (milestone G.7, 2026-11-11)

* 0x5336d0 (per frame, TileEngine): slot = hour / 2; colour = lerp of the DaylightValues table (bytes, 2-hour keys) of
  table index (0x4efd10: int(StartHour / 24 + seconds / 720)) % tables; ambient = colour x 0.5; sun = colour x 0.5 x
  strength[slot] (1, 1, 0.5, 0, 1, 1, 1, 1, 1, 0, 0.5, 1); returns darkness[slot] (1.5, 1, 0.5, 0, 0, 0, 0, 0, 0, 1, 2, 2).
* Direction (travel): (-sin a, -|cos(slot x pi / 6)| - 0.3, cos a), a = (fmod(slot + 12 - 3, 6) + 3) x pi / 6;
  AddLight(direction, directional, sun, ambient, 1, 0, 0, castShadow = Shadows && (day || NightShadows)).

## Particles (milestone G.9, 2026-11-11)

* Engine ParticleSystem (0x6147c0), update 0x615600 per particle (+0x08 position, +0x14 velocity, +0x20 size, +0x24
  raise time left, +0x3c growth, +0x40 alpha): raise > 0: size += dt x growth; else size (mode +0x2c = 0) or alpha
  -= dt x decay (+0x24 of the system); a = ((r - .5) x spread(+0x28) x gravity(+0x20), -gravity, (r - .5) x spread x
  gravity); v += a dt; p += v dt. Emit 0x6154f0(position, velocity, size 0, raise, growth, RGBA, ...); the game's
  wrapper 0x4e6350 passes the system's raise time (+0x50) and colour (+0x55).
* SmokeParticleSystem (0x4e9190): gravity -3, decay 1, spread 6, texture data/effect_textures/particles/emission_0000.dds.
* Vehicle [Visual] Exhaust* and SmokePos (0x4df710); exhaust puffs per frame = frame ms x 0.016 x rate (0x4ddf20).
* Textures: all DDS files have one mip level; rendererd3d.dll creates textures with Levels = 1 (no mipmaps).
