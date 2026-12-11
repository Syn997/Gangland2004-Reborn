# Milestone 9 - The family system (plan)

Requested 2026-10-25 (roadmap), started 2026-10-29. Goal: the original's families as one system - each with a
boss, a capo and up to five caposottos leading the soldiers, money, ammunition, safehouses, a household and an
AI that runs a rival family like the original's managers - and enough speed for 50-100 people per family.

Rules come from the game data and gangland.exe, as for the earlier milestones. Each package ends with the full
regression (all scenarios, chapter 1, Dynasty, Lua self test, save / load, Windows build; mission 1 until 9C removed it).

## Where things are today (review 7.6, item 1)

| Where | What it holds |
|---|---|
| `game/families/family.h` `Family` | the player's money, ammunition, boss mode, boss id (every mode with `[Features] Family`) |
| `script/original_api.h` `ScriptFamily` | capo, boss, members, spouse, kills, AI money / ammo, lost / won (conquest only) |
| `Agent::team` | Player / Ally / Enemy / Civilian - until 9.1 the only thing deciding who fights whom |
| `Economy::FamilyOf` | the family that owns / extorts businesses |
| `Dynasty` | the player's wife and children only |

## The original (what the data says)

* `text/aisettings/*.ini` - one AI personality per file (`normal`, `passive_modifier`, `hunting_modifier` ...),
  each with the managers `AttackManager`, `BusinessManager`, `DefenceManager`, `IntelligenceManager`,
  `UnitManager`, `FamilyManager`, `MoneyManager`: priorities and "superiority" thresholds for attacking buildings,
  soldiers, persons and vehicles; the wanted mix of unit types (`HenchmanNeed = 1.2`, `GunmanNeed = 1` ...);
  `CapoXPPerSecond`, `MatePriority`, `MateMinSeconds`, `TakeBizScale`, `RecruitScale`, `MinMoney = 3000`.
* `text/icmsimulator/*.ini` - the International Connections jobs per nationality (cost in goods, reward).
* `text/characterproperties/*.ini` - `Loyalty1..6` per character type (33 / 50 / 80 ...).
* Lua: `family.setcapo / getcapo / getcaposottos / getcapochildren / addmember / addsoldier / makealliance /
  breakalliance / setbossmode`, `charactercmd.setavailabletounitmanager`, `family.isallied`.
* gangland.exe: the leader structure (capo + 5 caposottos, FUN_004f7610), the managers (to be found by their
  section names), Family+0x194 boss mode.

## Packages

| # | What | Done when |
|---|---|---|
| **9.1** | **Families at war, people in squares.** `game/family_relations.*`: the family a man fights for (`Agent::family`, else his team) and the alliances; `World::AreEnemies` asks it, so rival families fight each other; Lua `family.makealliance / breakalliance`; saved. `game/spatial_grid.*`: everybody in 8 m squares, rebuilt each update; enemy search, personal space, the man under the mouse, alarms, scaring civilians, gas and the healer ask it instead of everybody. | regression green; a 600-person city runs |
| 9.2 | **One family object.** `game/families.*` `FamilySystem` with a `Family` per family (id, name, AI or human, boss, boss mode, capo, caposottos, members, money, six ammunition pools, safehouses, spouse, children); `ScriptFamily` becomes a view of it; the player's `Family` is family 0; `Economy::FamilyOf` and the HUD read it; saved as one `[Family<N>]` section each. | conquest and the other modes run on it unchanged |
| **9.3** | **Leaders.** `game/leaders.*`: capo + five caposotto slots per family; heroes and heirs who join take a free slot by themselves; the leaders together command a number of men (heroes 2 + leadership level, heirs 12 / 4 / 6 as capo by boss mode, 2 as caposotto), specialists up to 8; hiring and `family.addmember` respect it; experience from damage dealt and men hired; `getcaposottos`, `canaddmember`, `canaddsuperunit`, `setherocontrollableunits`, `issuperunit`; the leader bar shows three caposottos in child panels. (Loyalty and `CapoXPPerSecond` belong to the AI families' FamilyManager: 9.4.) | a grown-up child leads men as caposotto; hiring stops at the leaders' limit |
| 9.4 (done) | **AI families.** The managers of `aisettings`: UnitManager hires the wanted mix, BusinessManager extorts / takes over by need, AttackManager / DefenceManager pick targets by "superiority", IntelligenceManager sends scouts, MoneyManager keeps `MinMoney`. One personality per rival family (from the chapter's map setup or `[Families]` in a scenario). 50-100 people per boss. | a rival family grows, takes businesses and attacks without scripts |
| 9.5 (done) | **Households.** `Dynasty` per family (rivals marry and have children: `MatePriority`, `MateMinSeconds`); children become leaders. | an AI capo marries in a test run |
| **9.7** | **Weapons and upgrades** (user request 2026-10-29). All 45 weapon types of `text/weaponproperties` (handguns, 2x / scope / silencer / semi-automatic variants, tommy guns, shotguns, sniper rifles, uzi, bazooka, grenades, melee, the special ones) usable by every character type that may carry them: each type's `[AvailableWeapons]` list is its upgrade path (gunman: HANDGUN2X -> HANDGUN2XSCOPE -> SEMIHANDGUN2X ...). Bought at arms dealers you own or extort (the weapon shop shows the type's next weapons, prices from weaponproperties), kept per man (inventory instead of today's replace), saved. | done (2026-10-30): the original keeps one weapon per man, an index into his upgrade path, so no inventory |
| **9.8** | **Character levels** (user request 2026-10-29). The original's three levels per character (`[Levels]` in characterproperties: Accuracy1-3, Armor1-3, Loyalty1-3, Stealth1-3, RevealStealth1-3, StaminaDecrease1-3) reached through experience: combat XP (Lua `charactercmd.addcombatxp`), leaders' XP per second (`CapoXPPerSecond`), `MaxCapoXP`, the "Upgrade" rule and the XP thresholds from gangland.exe (RE). Shown in the HUD (the original's level stars / character info panel, 7.3b). | done (2026-10-30) |
| 9.6 (done) | **Test and speed.** A scenario with 3-4 families of 50+ men each; frustum culling of the people (review item 3); search intervals for idle men; frame time measured. | 60 FPS-class frame times on the test machine with 400 people |

Milestone 9C (original content only, docs/milestone9c_original_content.md) comes first, (done), then: 9.8 → 9.7 with milestone 9D (combat, docs/milestone9d_combat_plan.md) → 9.4 → 9.5 → 9.6 (levels right after the leaders - a hero's experience decides how many men he leads -, weapons and levels before the AI, which hires and upgrades with them). Milestone 9b (goods) needs 9.2 (goods are per family).

## 9.6 notes (2026-11-04): test and speed

* Scenario 14 "The Crowded City" (Reborn's own): four families of 55 men march from four sides of Little Italy to
  the square and fight it out among 200 civilians and traffic - 424 people. New scenario key
  `GangN = family, men, x, z, radius, TYPE|TYPE, to x, to z`.
* Frame times: every test run ends with a "frame times:" line (simulation and drawing: average, 95 %, worst; people,
  drawn, culled). In the game, Settings - Show FPS adds the simulation and drawing milliseconds and the people drawn.
  Drawing in the test machine is software OpenGL (about 0.9 s a frame) and says nothing; measure on a real GPU.
* Simulation of scenario 14 on the test machine (two slow cores), 95 s, the families fighting from about 40 s:
  | change | average | 95 % |
  |---|---|---|
  | before | 18.7 ms | 37.2 ms |
  | fighters: a new way to the target at most every 0.5 s (1 s after none) | 13.9 ms | 33.5 ms |
  | civilians' strolls and flights search 8000 cells, not 160000 (most fail: unreachable spots) | **5.8 ms** | **12.2 ms** |
  Profiled with gprofng: 42 % of the time was NavGrid::FindPath, 98 % of that civilians' failed searches.
* Frustum culling (review 7.6 item 3): people, their weapons and the dynamic models outside the camera's view (and,
  in the shadow pass, the shadow camera's) are not drawn - in the war's last frame 18 of 425 were drawn.
* Idle men look for enemies every 4th frame, staggered by their id (as the original runs its AI players, 0x56d200);
  measured: no difference after 9.1's spatial grid, kept for the large families.
* The minimap picture is made 20 times a second instead of every frame (it cost 12 % of the frame).
* Second round (the user's screenshot of scenario 14: 77 FPS, simulation 0.5 ms, drawing 13.7 ms - drawing was the
  frame): the FPS line counts draw calls now, 3D + 2D. Scenario 14's view had 18159 + several hundred:
  * the city's static models (buildings, tiles, props) were drawn in every pass whether in view or not: each model
    has a bounding sphere now and is culled like the people;
  * the shadow map (120 x 120 m around the camera) drew everything in it: a model goes into it only if its shadow can
    fall into the camera's view (its sphere swept along the sunlight down to the ground touches the view);
  * the 2D layer drew every quad (every letter, every health bar) with its own upload and draw call: quads are
    collected and drawn together while they share a texture (colour per vertex).
  | scene | draw calls before | after |
  |---|---|---|
  | scenario 14, the square | 18159 + hundreds | 2361 + 2 |
  | scenario 05, poor district at 8:00 | 18804 + 4 | 1056 + 4 |
  The pictures are the same pixel for pixel (compared with culling switched off, three scenes at a low sun).
  Software GL on the test machine draws a frame of scenario 14 in 378 ms instead of 775 ms; a real GPU gains more.
* The FPS line sits at the top in the middle now (it ran into the minimap).

## 9.5 notes (2026-11-04): households of the AI families

* Code: `modes/conquest/conquest_ai.cpp` (AiHousehold), `game/dynasty.*` (one Dynasty per AI family: SetTeams, saved as
  [AiDynastyN]).
* From the original (FamilyManager 0x5946a0, task Mating): only the capo; the family has a wife (Family+0x7C, the
  map setup's family.setspouse); MateMinSeconds into the game (x 1000 ms against the game clock); MatePriority above
  what he does; the rule FUN_004f66b0 (the family's own boss, a safehouse, no child now, fewer than 3 leaders); then
  family command 1 (0x56dcc0) - the same child sequence as yours (home, 50 s "do not disturb", the child, 100 s,
  the grown child). The grown child is a man of the family and takes a caposotto place (game/families/leaders.h), so the
  FamilyManager sends him to take businesses.
* What the data makes of it: MatePriority is 0 in weakpassive and hunting, 1 in passive (x 2 in normal.ini).
  `[Logic] ChildrenGrowUp = 0` in every chapter from 5 on. In single player only chapter 4's third family can have
  a child that grows up; from chapter 5 on rival capos (passive ones) have children who stay children.
* Reborn: the boss leaves his office chair for it and sits down again afterwards (the original's InOffice task);
  rival wives have no beauties to come from (the AI never engages one - only the map setup gives wives).
* Also: a leader whose extortion is refused fights the store manager's muscle with his men and asks again (three
  times at most) - before, he went home and came back for the same refusal.

## 9.4 notes (2026-11-04): AI families

* Code: `modes/conquest/conquest_ai.cpp` (the managers), `game/ai_settings.*` (settings x modifier). The header of
  conquest_ai.cpp lists every rule with its gangland.exe address; docs/formats.md "AI families" has the tables.
* From the original: the settings files and how they combine; the clocks of the managers; money and ammunition
  top-ups (family command 0x30); the ICM simulator; the BusinessManager's formula and choice; the FamilyManager's
  leaders and CapoPassive; RecruitLimit; the exploration priority; safehouse capture.
* Reborn's own (not found in the original, marked in the code): the strength measure behind "superiority"
  (health x weapon damage x level), how a task is staffed (nearest men until the wanted superiority), hiring at the
  safehouse by the boss (the original's leaders recruit at businesses), one hire per 20 s, the 30 s memory of a seen
  man, three waypoints per exploration, the "rich" test before a take-over.
* Found on the way: every single-player chapter sets `CapoPassive = 1` and the AI never names caposottos itself -
  its leaders are heroes and children who join (9.5). Until then the rivals take businesses only where the map
  setup gave them a leader (chapter 5's seductress does).
* Test runs: chapter 5 (three AI families, 400 s): families explore, defend their hurt men, attack men they saw near
  home, one extorts and takes over a restaurant. Chapter 1 with the test's damage is won after 614 s; at full damage
  T-Gun's family now fights back as a family and the autopilot loses all three seeds (275 / 286 / 438 s; before:
  794 lost, 331 lost, 532 won).

## 9b notes (2026-11-04): goods

* Code: `game/goods.*` (types, icons, tooltips, the numbers), `game/economy/economy.cpp` (production, workers, liquor,
  deliveries), `modes/tactical/tactical_economy.cpp` (stocks, business panel, thieves, the weapon shop's "Deliver: %d /
  minute"), `script/original_api.cpp` (family.getresourceamount / useresource / getliquor / addliquor /
  useliquor / getavailableresourcetypes / getworkers, world.getresourceunitdescription).
* Not in the original (checked): FoodUpkeep / LiquorCost of the characters and LiquorUsage of the business files
  are never read by gangland.exe; the speak-easy takes a fixed 4 liquor. The player's International Connections
  jobs (data/lua/international) only appear in the multiplayer test map; in single player only the AI families buy
  from International Connections (9.4).
* Reborn's own: the work places of a worker business are the cost map's cells with bits 6-9 (the original's list
  at business +0x1C is filled by the building loader 0x573040, not decoded); a free passer-by within 50 m is called
  every 8 s (the original calls a free prospect at once); workers are not saved - after loading new ones come.
* Test: a family that owns the distillery, an import/export and an arms dealer in chapter 1's map: food +2 / 3 s,
  liquor 2 + 4 per distiller / 3 s, 115 bullets a minute; the HUD shows food, liquor, jewellery and spare parts
  (chapter 1's four, as in the original's screenshots).

## 9.0 (2026-10-29, user request before 9.2): camera limits and cut-away

* The original's camera (Game::StartGame 0x5afee0, the camera object 0x60d4e0 / 0x60e0d0): 30 m above the ground,
  pitch clamped to `PitchMin 0.5 .. PitchMax 1.5`, zoom = the field of view clamped to `ZoomMin 0.16 .. ZoomMax 0.5`
  (config/user.ini [Camera]; the editor uses 0.1 / 1.57 / 0.16 / 1.2). Reborn keeps its 50 degree view and moves
  the camera instead: 7.2 - 22.9 m (App::ApplyOriginalCameraLimits, game modes with the original HUD only; the
  viewers and tours keep the wide limits).
* Cut-away: besides the original's line rule, Reborn casts rays from the eye to the ground under the lower half of
  the screen and to each of your men; every building whose tiles (1 - 40 m high) are hit is cut to its ground floor
  (Open when explored). The original's fixed 30 m camera did not need that.
* Follow-up (user screenshot: the camera sank between the house fronts at a flat pitch): the game modes now use the
  original's optics - the eye stays 30 m above the ground (`RtsCamera::fixedHeight`) and zooming narrows the view
  (`ViewFov`). `distance` is still the zoom everybody sets (same picture size as before), the haze is measured from
  the old distance. The user's settings.ini had `CutAway = 0`; switched back on.
* F no longer tilts the camera in the game modes (it is "get out of the car" there); R and the right mouse button do.

## 9.7 notes (2026-10-30)

* RE (docs/formats.md, "Recruiting, weapons and ammunition"): one weapon per man, an index into his type's
  `[AvailableWeapons]`; the shop works per character type: all your men of the type there are upgraded at once,
  each paying the difference to his present weapon; only forward along the list; Category 4 is never sold.
* `game/weapon_upgrades.*` (ListIndex, Offers, CanUpgrade, Price); the weapon shop shows your men's types with
  their number, the type's weapons with the price for all of them or "Bought", and upgrades everybody it can.
  The shop serves the men who walked in and the ones selected.
* All weapons the character files name exist (35 of the 45 weapon files are used by characters; the rest are
  items and specials: bazooka, dynamite, medikit, newspapers, boxes ...).
* Weapons were already saved per man; nothing to change there.
* Not done: the ammunition the arms dealer delivers by the minute (9b), the cards' 3D weapon models
  (`[Display] Object`, `_ui.mmo`).
* Test keys: `[Test] BuyWeapon = seconds, WEAPON[, WEAPON ...]`, `[Test] OpenShop = seconds`.

## 9.8 notes (2026-10-30)

* `game/character_levels.*`: AddXp (World::AddXp, World::onLevelUp), 3 levels for everybody and 6 for the heroes,
  thresholds read from gangland.exe; Armor per level is the damage taken, Accuracy per level scales the hit chance
  (100 / AccuracyN - the original's aim error; the real aiming comes with 9D). Experience and level are saved.
* Your men's level-ups are announced with the original's texts and the reward sound.
* HUD: the yellow experience bar and the level stars in the capo's, the caposottos' and the selected man's panels.
* `charactercmd.addcombatxp` and `character.getlevel` work for the original scripts.
* The campaign hero keeps his experience from chapter to chapter in the profile (`[Campaign] HeroXp`), as the
  original; the map's MaxCapoXP still limits what he can learn in one chapter (chapter 1: 4000 - he ends it with
  leadership level 2, 4 men).
* Not done: Loyalty (the specialists' turning abilities), Stealth / RevealStealth, stamina; the original's own
  character info panel (LEADERSHIP / COMBAT / BUSINESS LEVEL, "XP To Next Level") comes with 7.3b.
* Tests: `[Test] AddXp = seconds, xp` (each of your men three times), `[Test] ReportXp = seconds`,
  `[Test] Campaign = 1` (a `Chapter = N` test counts for the profile).

## 9.3 notes (2026-10-30)

* RE (docs/formats.md, "Leaders"): the Lua family table (0x674238 ...) leads to the family object's capo
  (+0x168), the five caposotto slots (+0x170), soldiers (+0x184), members (+0xD0) and specialists (+0xCC). The
  leaders are not picked by the player: a soldier who can lead (heroes, the grown-up children, NPCBOSS) takes a
  free slot by himself every update. Men are not assigned to one leader: the leaders' numbers add up to the
  family's limit (FUN_004f7610), which recruiting and `family.addmember` check. The plan's "8 per capo" was the
  specialists' limit.
* Heroes lead 2 + their leadership level, which comes from their experience (each hero's own six thresholds, read
  from gangland.exe). Experience comes from damage dealt (0x4aa180) and men hired (0x4978f0) - both in now; the other levels
  of 9.8 (accuracy, armour) are not. The map's `[Logic] MaxCapoXP` caps the capo.
* The map setups call `world.setherocontrollableunits(f, n)`: the hero gets just the experience to lead the men
  he starts with (at least 2). Chapter 1 therefore starts with 2 men to hire; the third needs experience.
* Mission 1 (Reborn's rebuild) now starts with the hero alone, as the original (the soldiers around Vincenzo are
  his, not yours): with $20,000 you hire two men, more once Mario has fought. Before, the two henchmen he started
  with filled his 2 places and he could hire nobody.
* Leader bar: `child_background.png` panels 94 px apart right of the capo, the men after them.
* Not done: the extra leader slot +0x16C (role 3), leader-class soldiers the scripts add with `addsoldier` stay
  soldiers in Reborn (the original makes them caposottos), the experience bar in the panels (9.8).

## 9.2 notes (2026-10-29)

* `Family` (game/families/family.h) gained `id`, `ai`, `capo`, `members`, `spouse`, `kills`; `FamilySystem` holds them in a
  deque (stable addresses), family 0 always exists. `TacticalMode::mFamilySystem`, `mFamily` is a reference to its
  family 0, so every mode keeps its code.
* `ScriptFamily` = `id` + `Family* core` + the scripts' own state (events, description, lost / won, job replay
  credits, safehouse timer). Its old copies (capo, boss, npcBossControlled, bossMode as text, money / ammo
  pointers, own money / ammo, kills, spouse, members, name, ai) are gone; `F()` reaches the family. The boss mode is
  now the enum everywhere (Lua `setbossmode` / `getbossmode` convert), so the per-frame copy of the scripts' boss mode
  into the player's family is gone.
* Saves keep their sections ([Family], [ConquestFamily<N>]) - old saves load unchanged.
* Not moved: the economy's family labels (the conquest shows rivals by their boss's name), the Dynasty (9.5).

## 9.1 notes (2026-10-29)

* The family a man fights for: `Agent::family` when the scripts set it (0 = the player's family), else Player / Ally
  = 0, Enemy = 1. Civilians never fight, even when the Dynasty puts a wife into a family.
* Two families are hostile unless allied. Before, every rival family was "Enemy" and they never fought each other.
* Grid queries pad their radius by one 8 m square for people who moved since the grid was built.
