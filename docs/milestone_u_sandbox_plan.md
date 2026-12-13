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
