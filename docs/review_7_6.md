# Review 7.6 - what has to change before milestones 8-15

Written 2026-10-26, after milestones 7.1-7.5 (about 20,700 lines of Reborn code outside `third_party`).
The question: what in today's code base will get in the way of the next milestones, and what should be
rewritten first.

## Done in 7.6

* **Talking to the boss (user report).** Under a boss there are no phone calls any more. When Vincenzo wants to
  talk to you (text 0x694db0) he is marked, and his dialog opens when your capo walks up to him (4 m).
  Coming back to him during a job is the report. The phone shows the original's "off" picture and answers
  text 0x68931c. Once you are the boss his jobs end (the original's MissionManager stops the
  missions in boss modes NOBOSS and WAR, FUN_00580360), and the phone works with a leader in your safehouse
  (text 0x689340, FUN_00480570). Chapter 1 is still won by the test
  autopilot (395 s - the capo now walks to Vincenzo for every job).
* **Looking up people by id is O(1).** `World::FindAgent` / `FindCar` used to walk the whole list; they are called
  from about 100 places, many of them every frame. Now an id index (`World::ChangeId` for saved games).

## Must change before the milestone that needs it

### 1. One family system (before milestone 9) - the biggest rewrite

Today a "family" lives in four places that only partly agree:

| Where | What it holds | Used by |
|---|---|---|
| `game/families/family.h` `Family` | the player's money, ammunition, boss mode, boss id | every mode with `[Features] Family` |
| `script/original_api.h` `ScriptFamily` | capo, boss, members, spouse, kills, AI money/ammo, lost/won | conquest mode only |
| `Agent::team` (Player / Enemy / Ally / Civilian) | who fights whom | combat, selection, economy |
| `Economy::FamilyOf` | family id from `Agent::family`, else from the team (every enemy = family 1) | businesses |

Milestone 9 wants 3-4 families of 50-100 people each, with capos, caposottos, alliances and their own AI. That
needs **one** `FamilySystem` (game/families.h): a `Family` object per family with members, leaders (capo + 5
caposottos, FUN_004f7610), boss and boss mode, money and the six ammunition pools, safehouses, spouse and children
(today `Dynasty` is the player's only), relations (war / neutral / allied). Then:

* `Agent::team` becomes a view of the family: hostility comes from the families' relations, not from Team.
  `World::AreEnemies` asks the family system.
* `ScriptFamily` becomes a thin adapter for the Lua API on top of `Family`.
* `Dynasty` is created per family (rival families marry too).
* The leader bar, the "men per capo" limit (8) and income all read the same object.

### 2. Split the two big game modes (before milestone 8)

`modes/tactical/tactical_mode.cpp` (1,600 lines) and `modes/conquest/conquest_mode.cpp` (1,160 lines) hold the HUD, every panel,
the orders, saving and the test autopilots together. Milestone 8 rebuilds the HUD (selected units, leader bar,
function bar in the original's layout), which is very hard in one file. Proposed split:

* `ui/hud/` - leader bar, resource bar, selection panel, messages (one class each, drawn from game state).
* `ui/panels/` - business panel, store manager dialog, hire dialog, weapon shop, proposal, telephone/boss dialog.
* `modes/orders.cpp` - selection and right-click orders (attack, deal, hire, beauty, priest ...).
* `modes/test_autopilot.cpp` - all test-only behaviour, out of the game modes.
* Conquest: `BossJobs` (job driver + boss talk), `WinLoseRules`, the Lua host.

### 3. Speed for hundreds of people (before milestone 9/10)

* Combat looks for enemies by checking every agent against every other one, each with a line-of-sight test,
  every frame (`World::FindVisibleEnemy`). With 400+ agents that is ~160,000 checks a frame. Needs a spatial grid
  (agents per 8 m cell) and target searches a few times a second instead of every frame.
* Same for `AgentAt`, civilians scaring, healer and economy customer searches.
* Rendering draws every agent without frustum culling (check with 400 agents).

### 4. Renderer for OpenGL 4.6 (milestone 14)

The renderer is already separated (`render/`: gl_api, shader, model and texture caches, renderer); shaders are
GLSL 330 strings in `render/shaders/shader_sources.cpp` and `ui/ui.cpp`. Milestone 14 needs: a context request for 4.6 with
a 4.5 fallback (`app/app.cpp`), the shaders moved to files (so FSR and post-processing passes can be added), an
off-screen HDR target, and the UI drawn after the upscaler at full resolution. The UI already scales its
1024 x 768 canvas, so 4K works for the HUD; texts should use bigger font sizes when scaled.

### 5. Buildings and doors (user report)

Some buildings have no visible entrance and people walk behind walls to get in. The door position comes from the
building's model/walk map and the walk grid opens a corridor from it (`game/navigation/nav_grid.cpp` `OpenBuilding`). This
needs a check of every building type in the four cities: draw the door point and the opened cells
(`--dump-nav`) over the model, and compare with the original's door layer. Best done before milestone 8, which
plays mission 1 side by side.

## Can stay as it is

* The INI save files: every system writes its own section; they have handled every feature so far.
* The two script runtimes: Reborn's own mission API (`script/mission_script.*`, hand-written missions and mods)
  and the original's API (`script/original_api.*`, the campaign chapters). Milestone 12 uses the original one;
  the Reborn one stays for mods.
* The `[Features]` switches per scenario: free mode (milestone 10) switches them all on.
* `game/economy.*`, `game/dynasty.*`, `game/boss_graph.*`: self-contained and documented with their
  gangland.exe sources; they only need the family system underneath.

## Done in 7.7 (2026-10-26)

* Item 2: `tactical_mode.cpp` is split into tactical_mode / tactical_hud / tactical_economy / tactical_dynasty /
  tactical_test (shared helpers in tactical_internal.h); the conquest mode got a header (conquest_mode.h) and
  conquest_mode / conquest_rules / conquest_boss / conquest_hud / conquest_test. No behaviour changed. The HUD classes
  for milestone 8 can now be cut out of tactical_hud.cpp / conquest_hud.cpp.
* Item 5: building interiors now come from the original's cost maps (docs/formats.md "Building interiors"), on a
  0.625 m walk grid like the original's; doorsteps are opened to the pavement, and a business opens as one interior
  (the back part's only door leads through the front part). Mission 1 is won in 81 s (161 s before: the guessed
  doors made detours). Chapter 1 is won by the test autopilot with `[Test] PlayerDamageTaken = 0.15` (303 s); at
  normal damage its gang now loses the fight at T-Gun's den (the real 1-cell safehouse door and the walk around
  through the street - combat balance is part of milestone 8).

## Proposed order

1. 7.6 (done): boss talk, id index, this review.
2. Before milestone 8: split the HUD and panels out of the game modes (item 2); check building doors (item 5).
3. Milestone 8: side-by-side HUD test, on top of the new HUD classes.
4. Start of milestone 9: the family system (item 1) and the spatial grid (item 3).
5. Milestone 14: the renderer items (item 4).
