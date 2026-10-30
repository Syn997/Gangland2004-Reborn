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
pavement and road stubs). Reborn's navigation treats red-cross tiles as blocked, so units and cars stay inside.
`--dump-nav` shows the result.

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
  0.625 m cells and copies the cost map in when a building is opened (game/building_cost_map.h, NavGrid::OpenBuilding).
  All 86 interior models of the shipped levels have one (`--check-doors`).
* **Spots in the cost word** (milestone 8f, checked against the models): bit 2 or 3 (value 4 / 8, e.g. 0x9, 0x5) is the
  one **work spot** of a part - the arms dealer's place behind his counter, the boss's office chair behind his desk
  in the safehouse back part (a blocked cell: the chair). Bit 13 (0x2003, back parts) sits on the door to the front
  part. Bits 7-9 (128, 256, 512) appear at tables and seats (gambling dens, casino), 4097 at residential doors - not
  used yet.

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
| `models/general/characters/team_color/team_color.mmo`, `team_color_s.mmo`, `team_color_s2.mmo` | one quad (y 0.02) with a white 32 × 32 ring texture: solid, dashed, other dashes; the game tints it with the family colour. Reborn: dashed (`_s`) under the selected men, red for the player |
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
`inside` whose centre lies outside the `ground` floor plate (+0.6 m), see `render/model_cache.cpp`.

## Building rotation
The anchor tile's `rotation` counts quarter turns **clockwise** seen from above. With Y up and a right-handed rotation
matrix that is `yaw = -rotation * 90°`. Getting this wrong mirrors every building turned by 90° or 270°: shop fronts face
the block, and the windowless back of the generated floors faces the street.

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
  ceiling are hidden, `inside` (with `workzone`/`operate`) and the open door are drawn.
* **Cut away** when it lies between the camera and the point it looks at: the cut line goes through the
  camera target moved 4 m towards the camera, or - for a camera closer than 18 m - through a point 14 m
  in front of the camera. Buildings whose centre is on the camera's side keep only their ground floor,
  closed by `ceiling`, so the street behind stays visible. (The original only cuts explored tiles.)
* **Closed** otherwise: the full building.

**Reborn (7.7b, user request):** interiors are always drawn (a closed building's open sides showed the light-blue
background - "blue shapes"); a cut-away building your units have been inside during this session is shown cut open
(Open, with its interior) instead of with its lid; under a cut-open building's rooms the `ground` plate is drawn dark
(where the footprint has no room); the background colour is a dark shade of the fog instead of the sky blue.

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
  "gives you 25%", TAKE OVER "makes you partner, gives you 50%" (arms dealer: "lets you buy weapons",
  residential: "lets you fortify the building and cover the street").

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
- Weapon shop: an arms dealer the family owns ("TAKE OVER - lets you buy weapons"), window
  `user_interface/buy_weapons/background.png` (portrait, info, three weapon cards). Weapons and ammunition are
  delivered in the original (`SupplyAmmo pool=%d, amount=%d`, `spawnammopack`, Ammo_box.mmo); Reborn hands them
  over directly and sells a 50-round box for $1000 (its own price).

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

  The thresholds are not copied into Reborn: `game/leaders.cpp` reads each hero's table from the player's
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
