# Milestone 8 – GUI plan: 1:1 HUD, fonts, language, phone, minimap and the shop/safehouse bugs

Written 2026-10-26 after the side-by-side screenshots (project files `sidedbysided/*.png`). This is a plan only.
Nothing here is implemented yet. Work through it top to bottom; each section has a **Done when** check.

Order (the user's priorities):

1. HUD layout 1:1 with the original: icon and text placement, fonts (§1, §2)
2. Language: the copy's own language by default, switcher in the settings (§3)
3. Phone: hidden unless it rings (§4)
4. Minimap at the top right (§5)
5. Shop interior and safehouse floor heights (§6, §7)
6. The smaller differences from the screenshots (§8)

Project rule for every step: list the files you need, read them in one pass, make all edits, then run the tests once.

---

## Status

**8a done (2026-10-28)** – `src/ui/hud/` (hud_layout, hud), `src/ui/font_table`:

* The four corners are drawn in the original's layout and pixel size. The positions were measured by matching the
  game's own pictures (ammobar/*, resourcebar/*, kill.png, functionbar/*, vincenzo.png) against screenshot 4, and
  Reborn's screenshot at 1600 × 1196 matches to within 1 px. They are the defaults in `hud_layout.cpp` and can be
  moved with `data/reborn/hud_layout.ini`. **The Ghidra pass (§1.5) is not needed for the positions any more.** It is
  still needed for the phone timeout, the building marker and the minimap.
* Found while matching: the left column is money, medikits (pool 3), explosives (4), **poison = `cyanide.png`** (5),
  then the bullet pools 0 / 1 / 2 drawn with **`bullethi` / `bulletmid` / `bulletlo`** (pool 0 = the 100 starting
  rounds). This fills the "ammo pools 1 and 2 unknown" gap for the HUD (100 / 25 / 0 = pools 0 / 1 / 2). The weapon
  picture next to the selected man is the weapon's `AmmoIcon` (weaponproperties) from `characterinfo/`.
* Fonts come from `fonts.ini` everywhere in the game modes (Palatino is gone from the dialogs; the menus use Impact).
* Reborn's bars (scenario name, clock, help line, "civilians · cars") are shown only with F11. The phone shows only
  while it rings. Under a boss, clicking his portrait is the phone (text 0x68931c).
* Function bar: medikit (F1), reload (what is left goes back into the stock), stand (stop), primary attack (no
  secondary attacks yet), target button (the next left click names the target).
* Settings: "HUD size" 75–200 % (`[Interface] HudScale`).
* Men get a kill count (saved).

**For 8d (portraits): the original's portrait camera is in every character.ini.** Each animation section has
`crwcampos = x y z` (e.g. hero_0 WALK: `0.002 1.628 1.152`): a camera position in the character's model space,
about head height and 1.15 m in front. That is the "character render window" camera. Render the man's current
animation frame from there into the portrait. Until then the portrait window stays empty for types without a
32 × 32 icon (the hero has none; the game's `default.png` is a red "not allowed" sign, so it is not used).

Still open from §1: the 3D portraits (8d), the minimap (8e), red selection circles (8.10), the cursor action icons.

**8c done (2026-10-28)** – `src/core/localization` (§3 as planned):

* `auto` (default) = the copy's language: the .lcl texts for `fw.localize` (with the category), the engine's own
  messages, the HUD tooltips (now the original's help texts: text 0x6858d0 ...), dialog buttons, menus and
  settings (case-insensitive lookup, keeping the English label's casing). Pictures and voices come through the
  .lcl's file moves in the Vfs. `english` = no translation, no moves.
* Reborn's own texts that the original lacks (menu entries, settings values, a few HUD messages) have their German in
  `localization.cpp`.
* Settings: "Language" row (only shown when the copy has a translation); switching reloads the pictures.
  `--language auto|english` for one run, `--locale-test` checks the file (German copy: 2,995 entries, 12 moves).
* The test autopilot reads the objective through `Localization::English()`, so automated runs work in both
  languages.
* Not yet: Reborn's own scenario texts (the loading screen's description, Reborn missions) stay English; the voices are
  ready (moved) but Reborn plays no speech yet.

**8d done (2026-10-28)** – live portraits:

* `crwcampos` (every animation section of a character.ini) is the original's portrait camera in model space with +Z
  towards the face; Reborn's models face -Z, so z is negated. The camera looks straight ahead (target 2 cm lower),
  field of view 0.56 rad: head and shoulders like the original's frame. The current animation is drawn, so the
  portrait moves with the man (the original does the same).
* `Renderer::portraits` (render/scene/scene_types.h `PortraitDraw`) are drawn after the world into 256² textures with a
  fixed light from the front; `World::AppendPortrait`; the HUD draws them into the frames' blue windows. Only the
  capo and the first selected man get one; the men next to the capo keep their 32 × 32 icons (as in the original).
* Phone and boss corner were already done in 8a.

**8e done (2026-10-28)** – minimap (`src/ui/hud/minimap`, `TacticalMode::UpdateMinimap`):

* Composed on the CPU every frame into one 256² texture: map disc (walk grid: pavements light, roads darker, building
  footprints black), fog of war (2.5 m cells, lifted 18 m around your men, soft edge), the camera's view outline
  (window corners on the ground), dots (your men green, other people white, enemies within 30 m of your men red), the
  boss (red square + boss_marker.png, a rim dot when outside), pulses (alert.png attacks and contracts, favor.png the
  boss wants to talk, prospect_notice.png the job's buildings), then minimap_bottom.png turned by the camera yaw and
  minimap.png (glass) on top.
* Scale 0.75 m per pixel and the reveal radius are judged from the screenshots, not from the exe (Ghidra: Minimap::Update*
  for the exact numbers, and what the blue rim dot in the original's screenshots is).
* `ui.showminimap(false)` hides it; a click on it moves the camera there.

**8f done (2026-10-28)** – inside buildings (§6, §7, 8.1 - 8.3):

* The shop: all three causes were real - the dark "ground" plate covered the sunken floor (now drawn under the lowest
  floor), the counters' glass was drawn opaque (now 25 % see-through, from the material), and nobody stood behind the
  counter (now the cost map's work spot). See docs/formats.md "Building interiors: floors, glass, the boss's chair".
* Floor heights: `NavGrid::AddFloorHeights` from "inside height" for every opened building; people walk down the
  arms dealer's stairs. (The safehouses' floors are flat at 0 in the data.)
* Vincenzo sits on his chair behind the desk (the safehouse back part's work spot), facing the desk.
* The job's building: the original's green arrows (Building_marker.mmo) at the door, bobbing.
* While the selected man is inside an opened building, everything outside it fades to 35 % (0.4 s) - characters, cars
  and props outside too; markers stay bright; portraits are never darkened.
* New dev tool: `--model-info <model.mmo>` (layers with height ranges, materials with all their values).
* Still open: the original's exact marker size (its arrows look bigger), the back room lit as the shop (partner part).
* Test autopilot of mission 1 (`missions/meeting_vincenzo_autopilot.lua`): T-Gun's den was won only with lucky
  seeds (seeds 6-8 lost before 8f as well). It now hires the men waiting in Big Mamma's restaurant with Vincenzo's
  $20,000 before the fight (new mission command `hire()`, as the HIRE button; `TacticalMode::HireOne`, shared with the
  conquest autopilot) and does not wait for slow Big Mamma: seeds 5-8 all win.

**8g done (2026-10-28)** – dialogs, screens, camera, ground marks (8.4, 8.5, 8.7, 8.9 - 8.11):

* Talk dialog (`ui/hud/npc_dialog.h`): the original's telephone view - slate panel (`dialogbackgroundnew_bg.png`),
  the windows with the office backdrop (`dialogbackgroundnew_windows.png`), the speaker's **live portrait** in front
  of the backdrop (the boss in conquest, the script's speaker in a mission - found by name or character type, the
  script's picture otherwise), his name in the black strip, the text in the right window (fonts.ini NPCDialog, measured
  at 3/4 of the file's size, 17 px lines) and green pill buttons (`buttonnew.png`) inside it: text 0x694e28 / "LATER".
  512 × 256 at the HUD's scale, top at y 515 (HUD box `NpcDialog`). Used by the boss's calls and the mission dialogs.
* Store manager's deal dialog: same HUD scale (box `DealDialog`) instead of 1.5 x the canvas.
* Splash screen (`ui/hud/splash_screen.h`): the picture fills the screen (the upper 1024 × 768 of the texture with the
  black bars), orange headline at (173, 824), white story text from (173, 867), 1230 wide, a small START button in
  the bottom right corner ("LOADING..." while loading). The loading screen uses the level's `[Startup]` texts
  (translated); mission and chapter splashes use the same screen. Meeting Vincenzo no longer repeats the level's
  splash after loading (it only starts the splash music).
* Camera: 17 m at pitch 1.0 (was 30 m / 0.9): a man is ~95 px of 1200 like the original. Default for all levels,
  scenarios 10 and 11 and the mission script.
* Ground marks: the selected men stand in the original's dashed ring (`team_color_s.mmo`, white texture tinted with
  the family colour - red for yours) instead of the turning green ring; the man under the mouse gets the corner
  brackets of `character_selection.mmo` (layer own green / npc yellow / enemy red).
* Cursor icons (`user_interface/targeticons/`): what a right click would do, next to the cursor - attack (enemy, or
  the target button), talk (store manager), hire, marry / bless / mate (Dynasty, with the capo), entervehicle.
* Still open (8b): the dialog's exact y on other window heights (the original keeps 512 × 256 pixels), the START
  button's own art (drawn as a rim), the cursor icon's offset.

**8h done (2026-10-29)** – the user's bug screenshots bug1 / bug2:

* Vincenzo could be pushed off his chair (bug1: the men's "personal space" push). A seated man (`Agent::seated`,
  `World::SitDown` from `charactercmd.inoffice` and the mission API) is no longer pushed, and a round wall of 0.7 m
  (`NavGrid::AddObstacle`, kept apart from the map's cells so opening a building does not clear it) makes everybody
  walk around his chair. Any `MoveTo` stands him up again (scripts, or your own men in office). Saved games put him
  back on his chair. The mission 1 autopilot now walks the gang straight at him and logs how far he moved (0).
* Cars (bug2): **F** lets everybody out of the selected car (X still works), the car panel shows "[F] Get out".
  Right click a car of the **traffic**: it stops, your men walk to it, and when the first gets in its driver
  (`Car::npcDriver`) is thrown out and runs away scared; the car is yours. Cursor icon `steal_car`. Men reaching a car
  that was still rolling walk after it (up to 3 times).
* Found on the way: vehicle lengths came from the model's bounds, which hold the headlight beams - a yellow cab was
  "10.5 m" long from its centre, so every car stopped for people 14 m ahead and was clickable far in front of it.
  Now from the `collisioncar` footprint (2-4 m).
* New scenario `12_take_a_car.ini` (`[Test] StealCar = 1`).

**8i done (2026-10-29)** – fog of war and cars:

* The minimap's fog did not lift while driving (men in a car were skipped): a man in a car explores like on foot.
* The city view has the original's fog of war: `Renderer::SetExploration` uploads the minimap's fog cells (2.5 m,
  soft edges) and the lit shader multiplies everything by it - what your men have never seen is black, also the
  people there (no health bars, labels or cursor icons for them either). Glowing marks (job arrows, rings, the order
  marker) stay visible. On only while men of yours are in the city; `[Scenario] FogOfWar = 0` turns it off. Saved
  with the game (`[World] Explored`, 16 levels, run-length coded).
* Cars are solid: nobody walks through a car's body (`World::OnCar`), and a car standing still for 1.5 s blocks its
  footprint in the walk grid (`NavGrid::AddObstacleBox`), so paths go around parked cars; it frees it when it drives.

**8b done (2026-10-29)** – the Ghidra pass (gangland.exe, Ghidra + objdump of the constructors' immediates):

| What | Address | Numbers | Reborn |
|---|---|---|---|
| Talk dialog ("InformationDialog", DialogBackgroundNew + buttonnew) | 0x441ad0 | 512 x 256, **centred** on the screen (0x442263); character render window 178 x 186 at (13, 23) (field of view 0x3ea0d97c = 0.314); name label (Headlines) at (13, 210); title label at (231, 11); buttons 127 x 25 (globals 0x685d6c / 0x685d70, margin 0x685d74 = 20) at (353, 200) and (220, 200), text green (0, 255, 0) | `ui/hud/npc_dialog.cpp`, HUD box `NpcDialog` anchor `Centre` (new) |
| Splash START | 0x47c270 | `preplay/Main_Button_Normal.png` (Over on hover), 128 x 32 at (-140, -40) from the bottom right, PrePlayMenu*Buttons | `ui/hud/splash_screen.cpp` |
| Cursor | 0x466910 | 64 x 64 holder; arrow 32 x 32 at (0, 0); target icon 32 x 32 at (3, 3) | `TacticalMode::DrawCursorAction` |
| Building marker | 0x4e3310 | translate (x, **3.0**, z), RotateY(building rotation * pi/2 + pi, or 3pi/4 / 5pi/4), scale **sin(time * 5) * 0.2 + 1.1** | `ConquestMode::QueueMarkers` |
| Minimap | 0x461100, 0x4644d0 | map texture 1 px per metre (next power of two of 5 x tiles); the 190 x 190 disc window at (33, 33) shows 128 texels -> **0.674 m per pixel** (was 0.75); boss arrow at radius 98 outside 94 | `Minimap::kMetresPerPixel`, `kMapRadius` 95 |

The phone has **no ring timeout**: its ringing flag (0x6a9834) is only cleared by answering it (0x480570, the one
write to it besides the reset) - Reborn's phone rings until answered as well. Still open: the exact place of the
dialog's text (set per text, not in the constructor; measured from screenshots).

## 0. What the screenshots show (summary)

| # | Screenshot | Original | Reborn today |
|---|---|---|---|
| 1 | loading | splash art, progress bar, START button | Reborn loading text |
| 2 | spawn | clean screen, the HUD only in the four corners | title bar, "48 civilians · 6 cars", help line, text selection list |
| 3 | talking | Vincenzo **sits** in his office; small boss dialog with the button inside it | Vincenzo stands; large Reborn dialog |
| 4 | group icons | leader portrait + child slots top left, resources + ammo in the left column | money/ammo top right as one text row |
| 5 | selected + mission info | selected unit panel bottom left, objective line bottom right in gold Impact, Vincenzo portrait | text list "Hero standing 300 hp Revolver 6/6" |
| 6 | mission target | **green 3D arrows** point at the target building | a gold marker disk at the door; a phone icon floats at the top |
| 7 | arms dealer | glass counters, stairs, store manager + shop girl; the **outside is darkened** | flat grey floor, untextured counter blocks, no stairs, no store manager visible |
| 8 | objective | German text of the objective | English text |
| 9 | random event | cops come to Vincenzo | – |
| 10 | mission complete | dialog leading to the next mission | – |

Biggest gap: the Reborn HUD is a 2005-style debug overlay, not the original layout. The original keeps the centre of
the screen empty and puts small 32 px icons in the four corners.

---

## 1. HUD layout 1:1 with the original

### 1.1 How to lay it out

The original draws its HUD at **fixed pixel size**: the icons do not scale with the resolution. The screenshots are
1600 × 1196 client pixels (window 1602 × 1227 minus the 31 px title bar). Reborn draws on a 1024 × 768 canvas that is
stretched, which is why everything looks big and in the wrong place.

New rule (`ui/hud/hud_layout.h`):

* Every element has an **anchor** (TopLeft, TopRight, BottomLeft, BottomRight) and an offset in *reference pixels*.
  Reference = the original at 1600 × 1200.
* `scale = clientHeight / 1200 × Settings.UiScale` (UiScale default 1.0, range 0.75–2.0). At 4K this gives 1.8×,
  so the icons look the same as in the original at 1600 × 1200. Milestone 14 needs this too.
* Fonts are picked by `pixelSize × scale`. `Ui::Font` already picks the closest .mmf size. Above the largest
  .mmf size we scale the glyph quads.
* All numbers live in one table (`data/reborn/hud_layout.ini`, moddable) and are not scattered through the code.

### 1.2 Measured positions (reference pixels, client area 1600 × 1196)

Measured from `4_groupIcons_notSelected_orginal.png`, `5_selected…`, `7_enemyIsHighlighted…`. The numbers are ±2 px.
Before coding, confirm them with Ghidra (§1.5).

**Top left – leader bar** (`user_interface/leaderbar/`)

| Element | Asset | Position (x, y) | Size |
|---|---|---|---|
| Capo portrait frame | `boss_background.png` / `boss_selected.png` (selected = light-blue frame) | (4, 2) | 92 × 92 |
| Capo health bar | green bar on a dark strip under the portrait | (8, 97) | 84 × 6 |
| Lower frame / status strip | part of the frame (statusicons: do-not-disturb etc.) | (4, 104) | 92 × 22 |
| Leader slot 1..n (caposottos / children) | `child_*.png` 32 × 32 + green health bar | (108, 2), then +36 px to the right | 32 × 32 + 4 px bar |
| Empty slot | black box | under the slot | 32 × 32 |

The portrait is a **3D head render** of the character (lit, transparent background). It is not a texture. See §1.4.

**Left column – resources and ammo** (`resourcebar/`, `ammobar/`), Impact 19, white, shadow 1 px

| Row | Icon | Icon (x, y) | Text (x, y) | Note |
|---|---|---|---|---|
| Money | `resourcebar` money (banknotes) | (4, 150) | (44, 158) | "$1000" |
| Medkits | `ammobar/medkit.png` | (4, 207) | (44, 210) | |
| Dynamite / time bomb | `ammobar/timebomb.png` | (4, 241) | (44, 244) | |
| Gas grenades | `ammobar/gasgrenade.png` | (4, 274) | (44, 277) | |
| Bullets low / mid / high | `bulletlo/mid/hi.png` in a 32 px box | (4, 316 / 350 / 384) | (44, 324 / 358 / 392) | the pool of the selected weapon gets a white frame (`ammomarker.png`); empty pools: **red** number and red frame |

Only the pools the player has unlocked are shown (grenade, frags, cyanide appear later in the campaign).

**Top right – minimap and goods**

| Element | Asset | Position | Size |
|---|---|---|---|
| Minimap disc | `minimap/minimap.png` (glass disc) over the map texture | centre (1482, 122) | 210 Ø (outer ring) |
| Ring with N and the four arrows | `minimap/minimap_bottom.png` | same centre | 256 × 256 |
| Goods column: food, liquor, jewellery, spare parts | `resourcebar/q_food, liquor, jewellery, spare_parts.png` 32 × 32 | icon x 1566, y 267 / 307 / 347 / 387 | numbers right-aligned to x 1546 |

The goods icons appear only for the goods the family holds or the chapter uses (chapter 1: these four). The others
(antiques, exp_cloth, stolen_goods, info) are added further down in the same column.

**Bottom left – selected unit** (`characterinfo/`, `functionbar/`)

| Element | Asset | Position | Size |
|---|---|---|---|
| Portrait of the selected unit | as the leader portrait (3D head), frame light blue | (4, 1017) | 92 × 92 (+ health bar, + strip = 92 × 126) |
| Weapon icon | `characterinfo/icon_<weapon>.png` (fist, bat, knife, revolver …) on `weaponbg` | (100, 1018) | 32 × 32 |
| Ammo text | "12/12" (magazine/clip), Impact 19 | (133, 1026) | |
| Kills | `characterinfo/kill.png` (skull) + number | (100, 1052) / (133, 1060) | 32 × 32 |
| Function bar | `functionbar/med_kit, primaryattack…, stand, details` 32 × 32 with `frame.png` | y 1143, x 4 / 37 / 70 / 103 | 32 × 32, step 33 |
| Target button | `functionbar` target (crosshair) | (170, 1143) | 32 × 32 |
| Tooltip | name of the button under the mouse, Impact 17, above the bar | | |

With several units selected: one 32 × 32 icon per unit (`character_icons_32x32/<type>.png`) in a row next to the
portrait (`selectionhub/frame.png`). The big portrait belongs to the first unit.

**Bottom right – boss portrait and info line** (`telephoneview/`)

| Element | Asset | Position | Size |
|---|---|---|---|
| Boss portrait | `telephoneview/vincenzo.png` + `vincenzoparts l1-4 / r1-4` (eyes blink every 3–6 s) | (1472, 1068), clipped by the screen edge | 128 × 128 |
| Info line (objective, text 0x694db0) | Impact 17 (`TelephoneView InfoLine`), gold (≈ #E8B23C) with a 1 px black shadow, **right-aligned** | right edge x 1582, y 1024 | |

**Centre / world**

* On-screen messages (`OnScreenMessageList`, Impact 29) centred in the upper third, fade after ~4 s.
* Health bars over the units: green, 32 × 4 px. Red selection circles on the ground under selected units (today Reborn
  uses green triangle marks).
* Cursor: `cursor_default` plus the action icon from `targeticons/` (talk, attack, marry, hire, bless …) next to it.
  This replaces the "right click: …" help line.

### 1.3 Remove the Reborn-only clutter

* The top title strip ("Little Italy (original chapter)", "48 civilians · 6 cars"). Move it to a debug overlay (F11).
* The help line at the bottom. It becomes the cursor icons plus the function-bar tooltip.
* The text selection list ("Hero standing 300 hp Revolver 6/6"). It becomes the selected-unit panel.
* The "$1000 / 100 40 0 0" row at the top right. It becomes the left column.
* The "CAPO Hero" box at the top right. It becomes the leader bar at the top left.
* The clock "11:00": the original shows no clock. Keep it only in the debug overlay.

### 1.4 Code structure

The split from 7.7 makes this possible. Create:

```
src/ui/hud/hud_layout.h/.cpp      anchors, scale, the ini table (§1.1)
src/ui/hud/leader_bar.*           top left
src/ui/hud/resource_column.*      money, consumables, ammo pools (left) + goods (right)
src/ui/hud/selection_panel.*      bottom left: portrait, weapon, kills, function bar, target button, tooltip
src/ui/hud/boss_corner.*          bottom right: boss portrait with blinking eyes + info line (+ phone, §4)
src/ui/hud/minimap.*              §5
src/ui/hud/portrait_renderer.*    3D head portraits into a texture atlas
src/ui/hud/hud.*                  owns the parts; Draw(ctx, HudState)
```

* `HudState` is filled by the mode (tactical / conquest). The HUD classes do not know the modes, so the code in
  tactical_hud.cpp and conquest_hud.cpp shrinks to "fill the state".
* **Portraits:** render the character's head into a 128 × 128 offscreen target: camera at head height, ¾ front view,
  fixed light. Cache it per character; re-render on a change of weapon or clothes. The `character_icons_32x32` files are
  the fallback and the small slots. Look up in the exe how the original does it (it renders the head live; the
  `boss_background` is the backdrop).
* Mouse: the HUD parts get `HitTest(x, y)` so that clicks on the HUD do not reach the world (today a click on a
  portrait also selects or moves in the world below).

### 1.5 Exact numbers from the exe (Ghidra, before coding)

Open gangland.exe in Ghidra. Then use the xrefs of these strings to find
the constructors of the HUD widgets. The positions are immediate values right next to the texture loads:

* `data/user_interface/leaderbar/boss_background.png` → LeaderBar
* `data/user_interface/ammobar/ammomarker.png` → AmmoBar
* `data/user_interface/minimap/minimap.png`, `<gMiniMap->mTexMiniMap>`, `Minimap::UpdateBuildings` → Minimap
* `data/user_interface/telephoneview/` (vincenzo, phone_00) → TelephoneView
* `data/user_interface/targeticons/` → cursor icons
* `user_interface/fonts.ini` keys → which widget uses which font

Write the numbers into `hud_layout.ini` with the address in a comment, as done for the other rules.

**Done when:** screenshots of Reborn and the original at 1600 × 1200 overlay with < 4 px error for every corner
element (contact sheet, `/tmp/claude-0/sheet.py`), and nothing else is drawn in the centre.

---

## 2. Fonts

The original uses **Impact almost everywhere** (fonts.ini). Reborn uses Palatino in dialogs and its own sizes.

| Element (fonts.ini) | Font | Size | Reborn today |
|---|---|---|---|
| HUD HelpBar, TelephoneView InfoLine | Impact | 17 | 21 |
| ResourceBar, AmmoBar, CharacterInfo, VisualTimer | Impact | 19 | 19 (ok) |
| OnScreenMessageList, WinLose | Impact | 29 | |
| NPCDialog Texts / Buttons | Impact | 19 / 20 | Palatino |
| SplashScreen Headline / Text / StatusText / Unlocked | Impact | 26 / 21 / 17 / 50 | |
| BuyWeapons Headline / Buttons / Prices… | Impact | 50 / 20 / 17 | |
| BusinessInfo Buttons, Text / TextBig / BigButtons | Times New Roman / TNR / Impact | 12 / 18 / 19 | |
| Options Texts / Buttons | Impact | 19 / 17 | |
| InformationDialog | Impact | 17 / 21 / 17 | |
| PropertySheet | Arial | 15 / 14 | |
| PrePlayMenu Buttons / Text / Titles | Impact | 17 / 20 / 50 | |

Plan:

* `ui/font_table.*` reads `user_interface/fonts.ini` at start (from the game data, not copied). Code asks
  `Fonts().Get("NPCDialog", "Texts")` instead of `Font("impact", 19)`. Mods can change fonts.ini.
* The character set comes from `fonts.lfm` (ansi / easteurope / russian / greek / turkish / chinesebig5). It is
  picked by the language (§3): German = ansi; Polish or Czech would be easteurope.
* Colours from the screenshots: info line gold #E8B23C, numbers white, empty pools red #E01010, headlines gold.
  Every HUD text has a 1 px black shadow (offset +1, +1).
* Text is drawn in **Latin-1** (the .lcl files are Latin-1, ä ö ü ß). Check that `Ui::Text` maps bytes 0xC0–0xFF to
  the .mmf glyphs (today only ASCII is tested).

**Done when:** chapter 1's first objective renders with the umlaut, in Impact 17, at the measured place.

---

## 3. Language: the game speaks the language of the user's own copy

**Rule (user, 2026-10-26):** Reborn uses the language of the installed original game: a German copy gives German,
an English copy gives English. Only **English and German** are supported. The language comes from the user's game
files, never from files shipped with Reborn, which also keeps the original files required.

### How a localized copy works (found in the data)

* `data/locale/settings.ini` → `[Startup] Locale=default` names the locale file: `data/locale/<Locale>.lcl`.
* `<Locale>.lcl` (Latin-1; in the German copy 11,980 lines, 2,996 entries): blocks of 3 lines separated by a blank
  line: `category`, `English source text`, `translation`. Categories: ingametalk 1473, preplayui 306,
  splashscreen 209, ingameui 100, credits 94, onscreenmessage 93, mapdescription 87, hint 87, helptext 81,
  charactertype 78, npcbossdialog 68, savepoint 58, ressourcetype 49, bossname 49, objective 44,
  internationaldialog 43, missionshortdescription 33, weapontype 18, vehicletype 13, **filename 12**.
* **The `filename` category redirects files.** The original game's text is English, and a localized copy swaps files
  by path:
  * art with text in it: `data/user_interface/winlose/winlarge.png → data/locale/winlarge.png`, `loselarge`,
    `familygone`, the five `dialogs/Dialog_NPC_*.png` (extort, takeover …), `startup/loaderpic.png`,
    `startup/gl-logo-loading.png`;
  * **voices: `data/sound/voice/` → `data/locale/speech/`**. The German copy has both: `sound/voice` (1,748 files,
    very likely the original English recordings) and `locale/speech` (1,602 files, German; 1,601 file names match,
    and the contents differ).
* `data/text/speech/NN.ini` lists the samples per speaker (`Sample1 = 01-01-01`, `Sample1Length` in ms). The lengths
  are those of the English recordings, so play the real file length and do not trust the ini.
* `data/fonts/fonts.lfm`: both languages use the `ansi` character set (Latin-1, ä ö ü ß).
* The exe has `data/locale/`, `Locale`, `getAvailableLocales`: the original scans this folder.
* Lua calls `fw.localize(text, category, args…)` with the **English** text as key. Reborn's `FwLocalize` today only
  replaces %1, %2 … and never translates. That is why Reborn shows English on a German copy.

### What each copy gets

| User's copy | `locale/settings.ini` / .lcl | Reborn shows | Voices | Art with text |
|---|---|---|---|---|
| German (yours) | `default.lcl` with German translations | German | `locale/speech` (German) | `locale/*.png` |
| English (mate) | no .lcl, or one without translations | English (the source column / the scripts' own text) | `sound/voice` | `user_interface/...` |

**Decision (user, 2026-10-26):** go with the original's mechanism, the `filename` redirects applied to every file
load (below). Build and test with the German copy, and with the same copy with `locale/` hidden (= an English copy).

### Design

* `core/localization.h/.cpp`:
  * `bool Load(gameDir)`: reads `locale/settings.ini`, then `locale/<Locale>.lcl`. A missing file means English and
    is not an error.
  * `Get(category, english)` looks up by `category + '\n' + english`, then by English alone, then returns the
    English text. Empty translations count as missing.
  * `MapFile(path)`: the `filename` redirects, applied **inside the VFS** (`GetVfs().Read` asks the localization
    first, prefix match for folders such as `data/sound/voice/`). Every image and sound lookup is then localized at
    once, as in the original.
  * `LanguageName()` for the options screen: "Deutsch" if the .lcl has German translations, else "English".
  * Strings stay Latin-1 because the .mmf fonts use it. `Ui::Text` must map bytes 0x80–0xFF (ä ö ü ß).
* **Default = the copy's own language** (`[Game] Language = auto`). Nothing to set up: the German copy plays German,
  the English copy English.
* **Switcher in the options** (`Language: ◀ Deutsch ▶`), mainly for testing and for players who prefer the
  original English: entries are **auto (the copy's language)**, **English** (source text, `sound/voice`,
  `user_interface` art, no redirects) and **Deutsch** (only when the copy has the German .lcl). "English voices" only works if
  `sound/voice` holds them (true in the German copy); otherwise the voices stay in the copy's language and only the text
  changes.
* Where it applies:
  1. `fw.localize`, `fw.setobjective`, `fw.onscreenmessage`, `mission.show*dialog`, splash screens (check per call
     whether the scripts pass raw English or already-localized text; translate only once).
  2. Reborn's own UI strings: `Tr("ingameui", "…")`, keyed by the same English text as the .lcl where it exists
     (text 0x68931c, text 0x694db0 …). Strings the original lacks go into
     `data/reborn/strings/german.lcl` (same format, English + German, written by us).
  3. Names: charactertype, weapontype, vehicletype, ressourcetype, bossname.
  4. Voices and art: through `MapFile` (above).
* Switching at runtime: texts are looked up when shown, so a change takes effect at once. Text already on screen stays
  as it is until it changes. Sounds that are already loaded are reloaded.
* Save games store no texts, only keys, so a save works in both languages.

**Tests:** parser test (German copy: 2,996 blocks, 12 redirects); `--lua-test` checks
`fw.localize(<an objective of chapter 1>, "objective")` gives the German text with `auto` and the English text with
`english`; a German .lcl with a few entries removed falls back to English for those; with no `locale` folder (an
English copy) everything is English and the original voices/art are used. Plus screenshots in both
languages.

**Done when:** your copy starts in German without any setting (German objectives, German voices, German
dialog art), the switch to English works, and an English copy needs no change in Reborn.

---

## 4. Phone – visible only while it rings

The original (screenshots 4–8): there is **no phone** in the HUD. The bottom-right corner holds only the boss portrait
and the info line. The phone (`telephoneview/phone_00-02`, animated) appears only while a call comes in. Reborn draws a
phone icon at the top all the time (screenshot 6: floating phone at the top centre).

Plan (`ui/hud/boss_corner`):

* State `PhoneState { Hidden, Ringing, Talking }`. Hidden = nothing drawn.
* Ringing: `phone_00 → 01 → 02` at 6 fps next to the portrait (left of it, at about x 1400, y 1110), ring sound,
  click → TelephoneView dialog. Stops after the original's timeout (find it via `phone_00` xrefs; else 20 s → a missed
  call message).
* Under a boss (boss mode ALL/PARTIAL) there are no calls (7.6), so the phone never shows. The "Only Vincenzo can use
  the phone!!" message appears only when the player presses the phone hotkey.
* `phoneoff.dds` is not shown in the HUD any more. It is used only inside the telephone dialog.
* The portrait stays always visible (screenshots show it all the time). text 0x694db0 goes in the info line.

**Done when:** in chapter 1 no phone is visible; in a NOBOSS scenario with a leader in the office it shows and rings when
a call comes.

---

## 5. Minimap (top right, prepared now, finished in milestone 8)

The exe has `Minimap::UpdateBuildings`, `UpdateCharacters`, `UpdateBuildingTexture`, `UpdateFOWTexture`,
`UpdateCharacterTexture`, textures `mTexMiniMap`, `mTexMiniMapCharacter`, `mTexMiniMapFOW`, `mTexAlert`, flags
`VisibleInMinimap`, `ShowPlayersOnMinimap`, and Lua `ui.showminimap` (Reborn: UiShowMinimap stub).

Look (screenshots 4, 7): a round glass disc (`minimap.png`), the world in grey (streets light, buildings dark), the
player's buildings outlined, units as dots (own green, enemies red, the boss as `boss_marker` + arrow when off the disc),
`alert.png` for attacks, `favor.png` / `prospect_notice.png` for job targets. The map **turns with the camera**: the
"N" sits on the ring where north is.

Plan:

* `ui/hud/minimap.*`. Three layers like the original:
  1. **Building texture** (once per level and on ownership change): 1 px = 1 cell (0.625 m) from the NavGrid /
     `.wmap` (walkable = street grey, blocked = building dark), the tile ground from `minimap/tiles.png`, water/woods
     from `woods.dds`. A 1024² texture for a 640 m city.
  2. **FOW texture**: optional; the original has fog of war on the minimap (`mTexMiniMapFOW`). Off for now, but keep the
     hook.
  3. **Characters**: dots drawn as quads every frame (no texture upload).
* Shown radius about 60 m around the camera target. Draw as a circle with a stencil or an alpha mask from
  `minimap.png`, then the ring `minimap_bottom.png` rotated by the camera yaw.
* Click on the minimap → camera jumps there (the original does this). Right-click → move order (check in the original).
* Markers outside the radius stick to the ring edge with `boss_marker_arrow.png` (boss) or `alert`.

**Done when:** the minimap matches screenshot 7 in position and size and turns with the camera.

---

## 6. Bug: the shop (arms dealer) interior is broken

**Seen** (screenshot 7 Reborn vs original): Reborn's shop floor is a flat dark grey, the glass display counters are
untextured grey/teal blocks, the **stairs** to the back are missing, and the **store manager** and the shop girl behind
the counter are not visible. The back room (roulette, gambling den) is lit as brightly as the shop; the original keeps
the neighbouring rooms dark.

**Model data** (`models/buildings/arms_dealer_2x2.mmo`) has the layers: `ceiling, collision 0-3, door closed,
door open, door_restaurant, ground, inside, inside height, inside physics, lightfromshop, neonsign_*, neontube_*,
outside shadow, sign_sides, tremmer down, tremmer tvaers, wall0…wall17, windows, workzone, workzone physics`
(the 4x2 adds `step`, `wall5_grade…`).

**Root-cause hypotheses (check in this order):**

1. **Floor = the "ground" underlay drawn over the "inside" floor.** 7.7b draws `ground` as `Part::Underlay` 4 cm
   lower with shade 0.22. If the arms dealer's `inside` floor sits at y ≈ 0 and its `ground` plate at y ≈ +0.0x
   (model-dependent), the dark plate covers the wooden floor. Check: `--viewer models/buildings/arms_dealer_2x2.mmo`
   with only `inside` vs `inside + ground`, and print each layer's min/max Y. Fix: draw the underlay only **outside**
   the `inside physics` footprint, or with a depth bias that always loses; or draw it before the interior with depth
   writes off.
2. **Glass counters: blended materials sorted wrongly or drawn opaque.** The counters are alpha materials (glass) with
   the weapons as opaque meshes inside. Check the material alpha and `unknown[]` fields. Fix: draw interior layers in two
   passes (opaque, then blended back-to-front) as the outside already does.
3. **Missing textures:** some interior materials point to `.tga` names in subfolders (`game_textures/...`). Log every
   texture lookup that fails while the shop is on screen (`--log-missing-textures`, new). The grey shading
   suggests a missing diffuse texture with the white fallback × shade.
4. **Stairs:** `tremmer down` / `tremmer tvaers` (Danish: steps down / across) are drawn as `Always` today. Check
   that they are not culled by the cut-away (they may count as the facade part). The 4x2 `step` too.
5. **Store manager not placed:** the business spawns its store manager at the `workzone` / cost-map work spot (cost
   bits above bit 1, "work spots"). Reborn puts him somewhere else, or he is the man in the brown coat who walks to the
   capo. The original keeps him behind the counter and the shop girl (`game_textures/italian/characters/store_manager`)
   at the counter. Fix: read the work spots from the cost map (`cost & 0xFFFC`, RE `Map::LoadCostMap` 0x50e2e0 users)
   and spawn and park the business staff there.
6. **Back room lit:** the original lights only the room the units are in (`lightfromshop`, interior lighting per
   part). Reborn opens both parts of a business (7.7) and lights them alike. Fix: shade the part without units 0.35
   (as the outside darkening, §8.3).

Also check the **weapon shop UI** (buy_weapons): it shows text only (old bug). It needs the `buy_weapons/` art,
`weaponmarker.png` and Impact 50/20/17.

**Done when:** a screenshot of the arms dealer from the camera position of screenshot 7 shows the wooden floor, glass
counters with weapons, stairs, the store manager behind the counter; side by side with the original.

---

## 7. Bug: safehouse floor does not follow the steps

**Seen:** inside the safehouse the characters walk at one height. On the steps and the raised floor parts they sink in
or float.

**Why:** `NavGrid::HeightAt` returns **one height per 5 m tile** (`mTileHeight`). Interiors have more than one floor
level: the safehouse models (`safehouse_level_0_2x4_front.mmo` …) have the layers `inside height`,
`outside height`, `stairs`, `inside physics`. `inside height` is the walk surface the original uses for the Y of
characters inside (the name says it; `outside height` is the same for the pavement in front).

**Solution:**

1. When a building loads (`Level::Load`), build a **height field** per building from its `inside height` layer (fall
   back to `inside`'s up-facing triangles): rasterise the triangles into a grid of 0.3125 m (½ cost-map cell, enough
   for steps of 2 cells). For each cell keep the highest walkable Y below 2.2 m (above that is a ceiling/upper floor).
   Transform it with the building's yaw, mirror and position, like the cost map.
2. Store it in the NavGrid as a sparse map `building id → HeightField`. `HeightAt(p)` looks up the building under p
   (the NavGrid already knows which building owns a cell after OpenBuilding) and samples the field **bilinearly**, so
   steps become a smooth ramp (the original's characters glide up steps as well; no climbing animation).
3. Do the same with `outside height` for stoops and pavement steps in front of doors.
4. Agents: `Agent::position.y = HeightAt(position)` already happens every frame, so nothing changes there. Cars keep
   the tile height.
5. Camera and picking: the ground pick (`ScreenToGround`) should use the same field inside buildings, else clicks on
   raised floor parts land 30 cm off.

Check with a debug view `--dump-heights <building>` (PNG, grey = height) and a scenario that walks a unit across the
safehouse steps (assert |y − field| < 2 cm and no jump > 0.25 m between frames).

**Done when:** the capo walks up the safehouse steps and stands on the raised part with his feet on the floor.

---

## 8. Further differences from the screenshots

| # | Difference | Plan |
|---|---|---|
| 8.1 | **Vincenzo does not sit** (3) | Lua `charactercmd.sitdown` is a stub (`CmdNothing`). Implement: walk to the nearest `sit`/chair work spot (cost-map work spot or the `in_office` helper), play the sit animation (`.mca` "sit" / "in_office" clips), hold it. The boss should spawn sitting in his office (check where con1's scripts call `charactercmd.sitdown`; if they don't, the exe sets it for the boss character). |
| 8.2 | **Green 3D arrows at the mission target** (6) | `mission.addbuildingmarker` loads `Data/Models/General/Buildings/Building_marker/Building_marker.mmo` in the original (string "INITIALIZING UI MARKERS…", `Mission::HideBuildingMarker`). Reborn draws a gold disc at the door. Load that model, place it at the building (find the transform via the string xref; probably the door point + the building's facing, bobbing up and down), green emissive. `models/general/characters/arrow/arrow.mmo` is the arrow over characters (talk targets). |
| 8.3 | **Darken the outside while inside a building** (7) | When the selected unit is inside an Open building: shade every other object 0.35 and the interior 1.0 (renderer `Item::shade`, smooth over 0.4 s). The original also makes the street dark. |
| 8.4 | **Camera closer / bigger** (all) | The original's default height is lower: characters are ~1.6× bigger on screen. Read the camera ini (`text/tileengine/*` or the camera block in the exe) for the default distance/pitch/zoom range and use it. |
| 8.5 | **Deal dialog** | Use the `dialogs/dialog_npc_*` art (extort, takeover, alreadyextorted …) with the store manager's portrait (`store_manager_128*.dds`), Impact 19/20, localized. |
| 8.6 | **Boss dialog look** (3) | Smaller dialog (`telephoneview/dialogbackgroundnew`, `buttonnew`), the button **inside** the frame, Vincenzo's portrait with blinking eyes on the left, NPCDialog fonts. |
| 8.7 | **Loading / splash screen** (1) | `locale/loaderpic.png` / `gl-logo-loading.png`, `splashscreens/` art; mission text (SplashScreen Headline 26 / Text 21), progress bar, then a START button (the original waits for a click). |
| 8.8 | **Random event: cops come to Vincenzo** (9) | The boss graph / EventEngine (FUN_005a1a20) has random events. Find which `_bossgraph.ini` node or `lua/international/*` script spawns cops at the boss; run it through the original API. Milestone 10 needs it too. |
| 8.9 | **Mission complete → next mission** (10) | WinLose dialog (`winlose/`, `locale/winlarge.png`, Impact 29) with "next mission" leading to the campaign's next chapter. |
| 8.10 | **Selection marks** | Red ground circles under selected units (original) instead of the green triangles. |
| 8.11 | **Enemy highlight / shoot icon** (7) | The original outlines the enemy under the cursor and shows the attack icon from `targeticons/`. |
| 8.12 | **Combat balance** | Chapter-1 autopilot loses T-Gun's den at normal damage since 7.7. Compare damage and accuracy with the original's `weaponproperties` / `characterproperties` while doing the HUD test. |

---

## 9. Suggested work packages for the next sessions

1. **8a – HUD skeleton** (§1.1, §1.3, §1.4, §2): hud_layout + font table + remove the clutter + the four corners with
   static numbers from §1.2. Test: screenshot overlays.
2. **8b – Ghidra pass** (§1.5): exact positions, phone timeout, building-marker transform, minimap radius, camera
   defaults. Update `hud_layout.ini`.
3. **8c – Language** (§3): the redirects in the VFS + text lookup; tested with the German copy and fake locales.
4. **8d – Phone + boss corner + portraits** (§4, §1.4 portraits, 8.6).
5. **8e – Minimap** (§5).
6. **8f – Interiors**: shop (§6), heights (§7), sitting (8.1), darkening (8.3), markers (8.2).
7. **8g – Dialogs and screens** (8.5, 8.7, 8.9) + camera (8.4) + side-by-side screenshot set again with the user.

Regression for each package: all `scenarios/*.ini` 40 s, mission 1 240 s, chapter 1 600 s (full.ini), Dynasty
330 s, `--lua-test`, the Windows build. New: `--hud-shot <name>` writes a 1600 × 1200 screenshot without the debug
overlay, for the side-by-side sheets.
