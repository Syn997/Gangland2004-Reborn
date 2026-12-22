# Milestone U - the sandbox (plan, 2026-12-12)

Free play beyond the original's Skirmish (milestone 10). Starts **after milestone T**: it uses T's city map
(T.1), standing orders (T.2), roster / empire screens (T.3), game speed (T.4) and the balance ini (T.5).

## The user's choices (2026-12-12)

* **Where**: the whole city, not only the Skirmish maps.
* **Settings**: start resources; world toggles; rivals and economy. (A trainer is not part of the sandbox;
  T.7's example trainer mod covers that.)
* **Goal**: goals picked at the start, or none.

## What the data gives us (checked 2026-12-12, maps.lfm)

There is no single map of the whole city. Each district has a full map (`base.fmp`) and the smaller
chapter versions (`01` - `04`):

| District | base.fmp | building tiles |
|---|---|---|
| Little Italy | 59 x 57 tiles (295 x 285 m) | 1296 |
| Docks | 65 x 71 tiles (325 x 355 m) | 880 |
| Poor | 77 x 74 tiles (385 x 370 m) | 1392 |
| Vegas | 74 x 76 tiles (370 x 380 m) | 1578 |

Each map's playable district is bordered by red crosses with scenery outside (formats.md "Playable area").
Little Italy, Docks and Poor are one city in the story; Vegas is another. So "the whole city" is built in two
steps: every full district first (cheap, playable early), then the three home districts joined into one map.

## Packages

| # | What | Done when |
|---|---|---|
| U.1 | **District sandbox maps.** Each `base.fmp` as a free-play map: map setup without a chapter (the whole district playable, every business a store manager and type), start points spread over the district when the map has no `StartingPosition` points, computer families placed like Skirmish (stdsetup / noboss rules), civilians and police as in the chapters. Reborn's own map inis (`data/maps/reborn/sandbox/*.ini`), no game content in the repo. | all four districts play 30 min with 3 computer families, no script errors |
| U.2 | **The SANDBOX screen** (next to SKIRMISH, same style): the map (four districts, later the joined city), family slots and boss as Skirmish, and the settings below. Saved as presets in the profile. | a game starts with every setting changed |
| U.3 | **Start resources**: money, men (count and types), bullets and medikits, start businesses (0 - n of each type next to your safehouse), car. | |
| U.4 | **World toggles**: police (off / normal / strong, Chief of Police on/off), civilians (amount), start hour, time speed, weather (clear / rain / snow / changing), fog of war on/off. | |
| U.5 | **Rivals and economy**: number of families and level each (weak ... hard), their recruit limit, start money for them, income multiplier, prices (men, weapons), whether rivals ally with each other. | |
| U.6 | **Goals** chosen on the screen, any combination or none: own N businesses / a whole district / the city; reach $X; survive N days; wipe out every family; a time limit for any of them. Progress in the HUD (and T.3's empire screen); the win screen and the Hall of Fame name the goal; "go on playing" after a win. | each goal won once by the autopilot or a test key |
| U.7 | **The joined city**: Little Italy + Docks + Poor in one map. A Reborn layout file names the three maps and their offsets; the scenery strips outside the red crosses are cut, and connecting streets are built from the districts' own street tiles (roads and pavement that meet at the borders, traffic lanes, the nav grid across). Each district keeps its look (ground and street furniture of its own area). Check in Ghidra whether the original's map code has limits (tile count, ids) that Reborn copied. | men walk and cars drive from Little Italy to Poor; `--dump-nav` shows one connected grid |
| U.8 | **The big city runs well**: ~3x the tiles, buildings, civilians and AI. Culling, shadows, nav grid and path search, civilian count by distance to the camera, the AI families' planning spread over frames; the minimap and T.1's map at city size; save size and load time. Both renderers (OpenGL and Vulkan). | 1440p at 60 fps+ on the user's PC in the busiest spot; 1080p / 4K work; save and load under 3 s |
| U.9 | **AI families across districts**: where they start, how they expand over district borders, that they fight over the city and not only their corner; balance with U.5's levels. | a one-hour autopilot game: every family grows, at least one is wiped out by another |
| U.10 | **Test**: every district map and the joined city one hour with the autopilot and all goals; save / load in the middle; regression for Skirmish and the chapters unchanged. | regression green |

**Milestone X (2026-12-13):** the main menu's FREE MODE tab has the sub-tabs SKIRMISH and SANDBOX; U.2's screen is the SANDBOX sub-tab (drawn disabled until U.1), not a screen of its own next to SKIRMISH. It shares the three panels - 1 MAP, 2 FAMILIES, 3 RULES - and U.3 - U.6's settings are further rows in panel 3 (`docs/milestone_x_menu_and_raytracing.md`).

## Order

U.1 → U.2 - U.6 (the screen and its settings, on the district maps) → U.7 → U.8 → U.9 → U.10.
After U.6 the sandbox is playable on single districts; U.7 - U.9 turn it into the whole city.

## Open questions (for when U starts)

* Vegas in the joined city? Not planned (another city in the story); it stays a district map. Could be reached
  later as a separate "trip".
* The connecting streets need a look the user agrees with: show a screenshot of the borders after U.7's first
  step.

## As built (2026-12-14)

* **Where.** FREE MODE has two sub-tabs, SKIRMISH and SANDBOX, sharing the three panels (app/screens/
  app_skirmish_screen.cpp). The SANDBOX offers one map per district - the district's whole `base.fmp` with the
  most families (the four "Entire Area" skirmish maps) - and **The City**.
* **The City** (U.7, game/city/city_join.cpp) is `data/maps/reborn/city.ini`, a level built into the exe
  (`Vfs::AddBuiltInFile`; a mod may replace it). Its `[City]` section names the district levels (`District1..9`)
  and their layout in rows (`Row1 = 1, 2`, `Row2 = 4, 3`): Little Italy and the Docks in the north, the Strip and
  the Suburbs in the south, 153 x 149 tiles, joined in memory. Between two districts of a row and between two
  rows runs an avenue `Avenue` tiles wide; the first row's districts stand on the avenue south of them, the
  others hang from the one north of them, so every district's streets reach it. The avenue's ground pieces are
  copied "by example" from tiles of district `AvenueDistrict` with the same street pattern around them; the
  borders' red crosses are dropped, what no district covers is grass. Where sunken ground ran out of a
  district's map (the Docks' harbour, the Strip's canal, the Suburbs' freeway trench) and now meets an avenue,
  the border tile takes the pieces of a tile of its own district with land on the same sides - the quay wall,
  the trench's end at a bridge. Each district keeps its own tile catalogues 3 and 6 (renumbered 10 x k + 3 /
  + 6, `TileCatalog::AddArea`), its buildings, map points and helper layers (`FmpMap::pointLayers`).
  `Level::Districts()` / `DistrictAt()` say which district a point is in. No game data is in the repository:
  the level is put together from the player's own maps.
* **The rules** (game/campaign/sandbox.h, the list in sandbox.cpp): sliders, choices and switches in four
  groups. *Your start*: money, men and their type, bullets, medikits, businesses, a car. *The city*: police
  (off / normal / strong), Chief of Police, people, start hour, clock speed, weather, fog of war. *Rivals and
  economy*: rival money, rival men (their hire limit), rivals allied, income, price of men, price of weapons
  (game/economy/price_rules.h). *Goals*: wipe out the rivals, own N businesses, own a district, own the city,
  reach money, survive days, and a time limit. Five presets (Standard, Rich start, Hard times, Businessman,
  Endless); changed rules are "Your own" and are kept in the profile (`[Sandbox] Rules`).
* **In the game.** `MakeSandboxScenario` (game/campaign/scenario.cpp) is a skirmish scenario with a `[Sandbox]`
  section; modes/conquest/conquest_sandbox.cpp gives the start resources, checks the goals twice a second and
  draws them top centre (green when reached, the time left). All goals reached: the win screen, and the game
  goes on; time over: lost. A save keeps the rules (`Sandbox` key). The Hall of Fame counts sandbox games per
  map apart from skirmish games.
* **Checked.** Each district and the city start and run (the city: 8 families, 15 game minutes, simulation
  2.7 ms a frame; drawing at 2560 x 1440 about 4 ms on Vulkan, 14 ms on OpenGL); a goal won; quick save and
  load; skirmish and chapter 1 as before.
* **Left open.** The AI plays the city with its skirmish rules (it takes what is near; no plan for crossing a
  district). The avenues are plain street pieces - no pavements, markings or district signs.
* **After the first play test (2026-12-14).** *Under a boss* is a rule (on by default): the standard setup with
  the skirmish maps' boss graph - jobs from Vincenzo, the telephone once you took his place; off: `noboss.lua`.
  The ground no district covers is a park (grass, trees, bushes). The avenue is laid the way most of its examples
  are, one look along its whole length. Your capo may sit down on his office chair again (click near it in your
  safehouse), and the Chief of Police comes to the boss's desk (both Reborn's reading, not yet read in
  gangland.exe). Found on the way, for every map: the pieces of a ground catalogue that stand on a tile's ground
  piece (canal walls, bridge ends, pier walls, the freeway's blockers) were turned half round, and `Mirror = 1`
  was not read for them - the Strip's canal had both walls in its middle (game/city/city_builder.cpp).
* **Two settings more (2026-12-22).** *Starting style* replaces the switch "Under a boss": **Arrival** (as before: a
  capo with jobs from Vincenzo; a forced attack - Ctrl + right click - on him or his men starts the war for his place,
  in the SANDBOX only), **Be the boss** (own safehouse, two guards, no jobs) and **Take him down** (at war with him from
  the start: eleven experienced men, three times the bullets and medikits, 40 m from his door). At war the household
  is its own side (`FamilyRelations::kBossSide`, `Agent::combatFamily`, saved); once the boss is dead his men are
  yours again. *Fog of war* is a choice: **Default**, **Off** (the whole city in view, also on the minimap) and
  **See everything** (also every rival on the minimap and the city map, and there what his family is doing: a dotted
  line to the place with "Attack", "Defend", "Takeover", "Extort", "Recruit" or "Scout"). Rules saved with the old
  switches are read as the new choices.
* **The whole city runs smoothly (2026-12-22).** Measured with 8 families, a moving camera, 2560 x 1440, Modern look
  with ray tracing: 25.7 ms a frame before (95 %: 28.9), 6.0 ms after (95 %: 9.0). *Only near the camera everything
  moves every frame* (`World::SetFullDetail`, joined city only): people and traffic further away than about 80 m live on in
  steps of up to 0.14 s, with the same time passing; your men and whoever fights, flees or takes cover always move
  fully, and so does a car somebody sits in. *Drawing* looks through 40 m squares instead of every one of the 84000
  things (`Renderer::SeenItems`), rays see 220 m, people outside the view and further than 60 m are dropped first.
  *Found on the way, good for every map:* the check which doors stand open compared every man with every door; the
  connected areas of the walk grid took 12 ms after every change (now 3, stretches of a row instead of cells); and
  the Vulkan device gave upload memory back to the driver every frame, which took 15 - 140 ms now and then - it is
  kept and used again, and a picture of the same size (minimap) is written over instead of made anew.
