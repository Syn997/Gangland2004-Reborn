# Milestone T - command, balance, driving, mods (plan, 2026-12-12)

The original is complete (milestones 8 - 12, Q). T is the first milestone that goes **beyond** it: less
clicking, fairer fights, driving that is fun, and mods that can do more than swap files. Ground rules as for Q:

* Everything new is Reborn's own and **switchable** where it changes how the original plays (Settings, or a
  "Reborn balance" preset next to "Original"). Saved games keep working; new state is saved with the game.
* Check the original's rule in gangland.exe (Ghidra) before changing it, and write it down here.
* Each package is delivered and tested on its own (regression run, the package's own scenario / `[Test]` key).
* No game content in the repo (texts, pictures, sounds stay in the user's installation).

Free mode / sandbox is **not** part of T: it is milestone U (milestone_u_sandbox_plan.md), built after T.

Packages marked **(user)** are the user's own wishes (from a review video of the original's flaws); the others
were added while planning and agreed by the user on 2026-12-12.

## T.1 The city map (user) - done (2026-12-12)

A full-screen map of the whole city on **M** (the original's M, "camera to the last event", moves to
Backspace; both rebindable in Keys and mouse; settings saved before keep their M for the map, the last event
moves to Backspace).

* The districts, streets and buildings drawn from the tile map (the minimap's data, scaled up; obstacles smaller
  than 6 m² such as lamps left out); zoom with the wheel at the mouse, drag to move.
* Markers: your safehouses and businesses (green; extorted by you: a green frame), rivals' businesses in their
  family's colour (only those in parts your men have seen - fog of war), free businesses (grey, seen ones),
  arms dealers and police stations (always), your men and cars, the minimap's alerts (pulsing frames), the
  camera (a cross).
* Hover a building: name, owner, who extorts it, the takings of yours, how many of your men are there. Click: the
  camera goes there (map closes). Guards came with T.2.
* The game runs on behind the map (P still pauses); the HUD is not drawn while it is open.
* Code: `hud/city_map` (picture and view), `modes/tactical/tactical_city_map.cpp` (markers, input).

## T.2 Orders over the map: guards and standing orders (user) - done (2026-12-12)

"These three men defend this shop."

* On the map a left click on one of your men selects him (Shift adds him); a right click opens a menu for the
  selected men: **Go there** (they run; a building: to its door; the selected cars drive), **Guard** (a business
  of yours or one you extort), **Patrol: add a stop** / **last stop, start** / **forget the stops**. (Selecting
  in the roster comes with T.3.)
* **Guard order**: each man takes a post at the business - a free window (the building's defend spots, as the
  scripts' fortify), else a spot inside, else the door (`game/city/guard_posts`). He fights attackers up to
  25 m from his post (`World::kGuardLeash`), not further, and goes back to it after the fight. The business's
  marker shows a dot for each guard.
* The original's rule (charactercmd.fortify, 0x5840a0): a guard returns to his post after fights. Reborn lost the
  post when a guard closed in on a target (`MoveTo` ended the standing order); a guard or a patrol now keeps
  his order through a fight (`World::MoveKeepingOrder`), the scripts' guards too.
* **Patrol**: two or more stops (buildings' doors or points) in a loop, shown dotted on the map for the selected
  men; they fight on the way and go on after.
* **Reinforcements** (Settings, Gameplay; off by default): when a guard of a business is in a fight, up to three
  of your idle men within 250 m run there (once in 45 s per business; not your capo).
* Saved with the game: guard posts and patrols of every man (the scripts' standing orders were not saved
  before), and each business's guards; a dead guard leaves a hole (a red frame next to the dots; the map's
  tooltip: "Guards: 2 of 3") until new guards are posted there.
* Code: `modes/tactical/tactical_orders.cpp`; test clicks can be right clicks (`--click r:x,y@s`).

## T.3 The roster and the empire screen - done (2026-12-13)

The management overview the original never had (Reborn's own; nothing in it changes how the game plays).

* **Roster** (Tab, or MEN on the HUD's new strip under the minimap; Settings, Keys and mouse: "Your men / your
  businesses"): every man of yours - his icon, name, type, level, health (bar and numbers), weapon, bullets (in the
  magazine | the family's stock of his kind, red when he cannot reload), where he is (the business he is in, "Near
  ..." within 30 m of a door, else "Street"), his order (Idle / Guards X / Guard post / Patrol (n stops) / In a car /
  Fighting / Walking / Healing / In the office / Bribing / Bomb job ...). A click selects him (Shift: adds or takes
  him out), a double click sends the camera to him and closes the list. "Only idle men" filters; a click on a
  column's title sorts by it (again: the other way). The wheel, the arrow keys, Page Up / Down, Home / End scroll.
* **Idle men key** (period; the keypad's too): selects the next man without an order (on foot, not walking,
  fighting, healing, guarding, patrolling, getting into a car or on a special's job) and the camera goes to him;
  pressed again, the next one.
* **Empire** (Tab again, or EMPIRE on the HUD): every business you own or extort - what you hold of it (owned,
  extorted (25%), owned and extorted by another family), customers in it now, **income a day**, guards (the map's
  "2 of 3" when guards died), **last attack**, **police**; the totals, your money and the police's wanted level of
  your family. A double click sends the camera there. Tab a third time or Esc closes.
* What the economy tracks and what was added:
  * Income: the economy only kept a 10-minute statistics period (the business panel's "Made (10 min)", reset every
    10 minutes) and an all-time sum. Reborn now counts your share of each credit (`EconomyEvent::business`) in 24
    slots of 30 s of world time: the last game day of the original (its clock runs 1/30 hour a second: a day is 12
    minutes). The day is that fixed length whatever a scenario's clock speed is.
  * Last attack: not tracked before. `World::onHit` now marks a business of yours when one of your men in it or
    within 8 m of its door, its store manager, his muscle or its workers is hit by a man of another family or the
    police; a guard counts for the business he guards wherever he is. "Now" (red) for a minute, then "n min ago".
  * Police: the original keeps no heat per business or district, only the family's wanted level (Family+0x160,
    0-999; `World::Wanted`), shown with the totals. Per business the list shows the Chief of Police's visit
    (P.8): "The chief is coming" / "The chief waits" at your safehouse, "Police raid" at the business he raids.
    (A heat display per district is T.8's.)
* Saved with the game: `[World] Attacked` (business:world time), `Income` (business:24 slots), `IncomeSlot`. Games
  saved before have none (the lists start empty).
* The game runs on behind the lists (P still pauses), the HUD is not drawn meanwhile, as for the city map. The
  Settings' Keys and mouse screen got lower rows (22 general keys now) and its "Fixed:" note moved to the right
  column so it fits at 1600 x 900.
* Code: `modes/tactical/tactical_roster.cpp`; the HUD strip's boxes `SpeedDown`, `SpeedLabel`, `SpeedUp`,
  `RosterButton`, `EmpireButton` in `hud/hud_layout.cpp` (a mod can move them).
* Tested: chapter 1 (empire after the arms dealer's extortion), a 30-man test scenario owning 17 restaurants (the
  roster scrolled, sorted, filtered; click, double click; the idle key three times, the keypad's period; an
  attack at a business's door; income after 3 minutes at 3x; F6 and --load keep income and attacks), 1600 x 900,
  1920 x 1080, 2560 x 1440, German.

## T.4 Game speed and orders while paused - done (2026-12-13)

* **Speeds 1x / 2x / 3x** (+ and -, the keypad's too, and = on a US keyboard while + is bound; Settings: "Game
  faster" / "Game slower"; the HUD strip's - 2x + buttons). The App runs the whole simulation (the mode's update,
  the clock, the mods' scripts) two or three times a frame, each step the same at most 0.1 s as at 1x (Q.4: `App::Run`
  caps dt at 0.1 s, `TacticalMode::Update` scales it by `TimeScale()` and stops it for dialogs), so paths, fights and
  scripts behave as at 1x; only the last step fills the renderer's lists (`GameContext::drawStep`). The mode's real
  time (`mTime`: messages, markers, double clicks) stays real time. During cut scenes and dialogs it runs at 1x; the
  speed is not saved (a loaded game runs at 1x). Before T.4 there was no game speed: `TimeScale()` was only the
  scripted modes' slow motion and modal stop, Ctrl + T only the clock's (a test key).
* **Orders while paused (P)**: nothing blocked the input - the mode got the clicks and keys while P held the game -
  but the App did not update the mode at all while paused, so the picture froze: selection rings, the order marker
  and the highlighted man did not change, and the world under the HUD looked dead. Now a mode that
  `RunsWhilePaused()` (TacticalMode and its derived modes) gets one update a frame with `ctx.paused`: its world
  stands still as behind a dialog (world time 0), the missions' clocks and scripts, the conquest's families and
  scripts, the shootout's script and the balance duels wait; selections, orders (right click, the city map's
  orders, the roster) and the HUD work, and the men carry the orders out when P is pressed again. The mods'
  scripts do not run while paused.
* Tested: P, a man selected in the roster, a right click order while paused (he stays), P again (he walks there);
  chapter 1 and the 30-man scenario at 3x for 60 s (no errors; chapter 1's autopilot loses the restaurant fight
  after 82 s of world time - the same at 1x and with the code before T.3 / T.4, so not the speed).

## T.5 Balance (user) - done (2026-12-12)

One setting switches every rule: Settings, GAMEPLAY, Balance = Reborn (default) | Original. Original is the
original game's numbers exactly. Reborn's numbers come from `data/text/reborn/balance.ini` (through the VFS, so a mod
can ship one; `src/game/world/balance.h` lists the keys).

* **The formulas, checked against gangland.exe with Ghidra**: Reborn's were already right.
  * Aim spread (0x4ab520, BULLET): error = distance x weapon accuracy x the man's Accuracy x 0.0001, then
    x Sitting% / Fortifying%. The shot lands within +-error sideways and (r - 0.8) x 0.5 x error in height, then
    flies as a Ballistic object; Reborn's `AimError` / `AimedShot` do the same (body radius 0.4 m).
  * Damage = weapon damage x the bullet pool factor (dum-dum 1.5, explosive 2) x the shooter's +0xF4 factor
    (1.0), then armour. For the hero with his handgun at 12 m: +-3.8 m spread (about 1 shot in 10 hits), then
    about 10 of the handgun's 20 per hit.
  * The +0xF4 factor is set to 2.0 only by the "Rager" CharacterFunction (vtable 0x66f6c8; until 3,000,000 time
    units or health <= 10). Nothing in the data or the code makes a Rager: it is unused.
  * Stun (0x4ab520): HIT_PARALYZE 1 s, sprays 5 s, HIT_POISON 15 s; every hit sets the time again.
* **Stun lock** (Reborn): a man who is stunned cannot be stunned again, and after the stun ends he cannot be
  stunned again for as long as it lasted, at most `[Stun] Immunity` (3 s; 1.87 s since the campaign review of the Docks - with 3 s a store's shotgun guard shot his way out of the sprays). Sprays stun 3 s, poison 8 s, fists
  and bats 1 s. A flat 3 s after every stun was tried first; it made the bouncer's 1 s fists far too weak (the
  chapter 1 autopilot lost the T-gun mission's fight), so short stuns now give short immunity.
* **Gunfights** (Reborn): guns (WeaponType BULLET) do 2x damage (`[Damage] Guns`). With the original's numbers a
  1:1 gunfight between hired men took 4 to 9 minutes; every gun-against-gun pair of the table was a draw after
  60 s (user decision, 2026-12-12).
* **A hit can be seen and heard**: your own men's shots are heard at full volume up to 4 m away instead of 1 m
  (Reborn); Settings, Damage numbers shows each hit's damage rising over the man (red on your men, white for
  your hits).
* **The balance table**: game mode `balance` (`src/modes/balance_mode.cpp`) fights every pair of types 1:1 at
  15 places in Little Italy, each place's two men a pair of families of their own, and logs wins, damage per
  second and the time each would need to kill the other. The table below is Reborn's rules, 12 m apart, the
  hero with the handgun, 4 rounds of up to 60 s per pair.

Columns: damage per second against all other types (net of healing), the median time it would need to kill
another type at that rate, how long it lives against the average opponent, and wins / losses / draws over all
its duels. Sorted by damage x life.

| Type | Price | HP | Damage/s | Median kill (s) | Lives (s) | Won | Lost | Draw |
|---|--:|--:|--:|--:|--:|--:|--:|--:|
| SUPERBOUNCER | $50,000 | 900 | 12.77 | 38 | 139 | 152 | 14 | 18 |
| SUPERNINJA | $45,000 | 540 | 16.65 | 28 | 91 | 159 | 20 | 5 |
| COLUMBIANBOSS | $4,000 | 600 | 10.72 | 46 | 131 | 115 | 9 | 60 |
| HOODLUM_LEADER | $1,000 | 600 | 9.07 | 56 | 124 | 87 | 8 | 89 |
| CHINESEBOSS | $4,000 | 550 | 8.85 | 61 | 126 | 80 | 11 | 93 |
| HOODLUMLEADER | $1,000 | 600 | 9.32 | 54 | 118 | 97 | 15 | 72 |
| BOUNCER | $8,000 | 600 | 10.33 | 48 | 94 | 117 | 38 | 29 |
| FAMILYHENCHMAN | $1,000 | 720 | 6.03 | 79 | 158 | 50 | 12 | 122 |
| RUSSIANBOSS | $4,000 | 700 | 6.89 | 72 | 138 | 65 | 16 | 103 |
| STOREMANAGER | $30,000 | 432 | 6.33 | 74 | 139 | 63 | 18 | 103 |
| JAPANESEBOSS | $4,000 | 650 | 4.89 | 98 | 176 | 38 | 11 | 135 |
| BLACKWIDOW | $30,000 | 480 | 7.62 | 65 | 108 | 63 | 24 | 97 |
| LOANSHARK | $5,000 | 600 | 6.02 | 81 | 126 | 49 | 35 | 100 |
| SNIPER | $40,000 | 360 | 7.85 | 67 | 94 | 78 | 21 | 85 |
| BLACKBOSS | $4,000 | 350 | 7.37 | 70 | 97 | 61 | 29 | 94 |
| HENCHMAN | $12,000 | 600 | 5.45 | 89 | 128 | 47 | 19 | 118 |
| NINJA | $10,000 | 160 | 16.23 | 30 | 37 | 119 | 63 | 2 |
| SECURITYGUARD | $1,000 | 1500 | 3.79 | 136 | 159 | 17 | 23 | 144 |
| SICILIANBOSS | $4,000 | 450 | 5.09 | 98 | 108 | 36 | 19 | 129 |
| BODYGUARD | $25,000 | 780 | 3.21 | 168 | 164 | 18 | 15 | 151 |
| ANGELO | $1,000 | 840 | 4.70 | 108 | 107 | 28 | 44 | 112 |
| LAWYER | $1,000 | 960 | 4.33 | 116 | 115 | 26 | 38 | 120 |
| ROMANO | $1,000 | 750 | 4.66 | 107 | 101 | 28 | 47 | 109 |
| MARIO | $1,000 | 720 | 4.63 | 101 | 97 | 25 | 47 | 112 |
| MARIO_1 | $1,000 | 720 | 4.67 | 106 | 95 | 25 | 49 | 110 |
| HERO | $1,000 | 300 | 4.49 | 124 | 99 | 33 | 25 | 126 |
| MARIO_2 | $1,000 | 720 | 4.63 | 107 | 95 | 25 | 48 | 111 |
| NPCBOSS | $4,000 | 300 | 4.83 | 103 | 88 | 37 | 28 | 119 |
| GUNMAN | $10,000 | 600 | 3.20 | 170 | 127 | 19 | 20 | 145 |
| SONNY | $1,000 | 600 | 4.57 | 108 | 85 | 25 | 51 | 108 |
| HERO_2 | $1,000 | 300 | 4.61 | 104 | 67 | 22 | 63 | 99 |
| HERO_1 | $1,000 | 300 | 4.56 | 110 | 66 | 22 | 60 | 102 |
| BAZOOKAUNIT | $40,000 | 480 | 3.81 | 130 | 77 | 18 | 59 | 107 |
| DISTILLER | $4,000 | 300 | 2.91 | 164 | 84 | 9 | 36 | 139 |
| PROSTITUTE | $2,500 | 160 | 2.73 | 260 | 55 | 6 | 90 | 88 |
| SEDUCTRESS | $1,000 | 360 | 1.97 | 296 | 75 | 8 | 42 | 134 |
| DANCER | $2,500 | 160 | 2.48 | 274 | 57 | 6 | 87 | 91 |
| HOODLUM | $1,000 | 200 | 2.59 | 228 | 51 | 4 | 94 | 86 |
| INFILTRATOR | $20,000 | 540 | 0.42 | 1929 | 125 | 0 | 25 | 159 |
| JEWISHBOSS | $4,000 | 400 | 0.43 | 2442 | 84 | 1 | 42 | 141 |
| BUSINESSMAN | $50,000 | 240 | 0.45 | 1806 | 56 | 0 | 91 | 93 |
| STREETGIRL | $2,500 | 350 | 0.09 | 4988 | 64 | 0 | 67 | 117 |
| ASSASSIN | $30,000 | 550 | 0.04 | never | 81 | 0 | 54 | 130 |
| BLACKPRIEST | $2,500 | 200 | 0.00 | never | 45 | 0 | 95 | 89 |
| BOMBER | $50,000 | 540 | 0.00 | never | 118 | 0 | 23 | 161 |
| PRIEST | $2,500 | 200 | 0.00 | never | 44 | 0 | 97 | 87 |
| THIEF | $20,000 | 240 | 0.00 | never | 151 | 0 | 36 | 148 |

What the table says (prices are the RecruitCost; the hero and the named men are not hired):

* **Fighters fit their price** at the top: Superbouncer and Superninja ($45-50k) win almost everything; the
  Bouncer ($8,000) is the best buy among the hired men, the Ninja ($10,000) hits as hard as the Superninja but
  dies in 37 s.
* **Gunman ($10,000) is weaker than the Henchman ($12,000)**: 3.2 against 5.5 damage a second at the same 600
  hit points, and below the hero with his handgun. The Bazooka unit ($40,000) does 3.8: 1:1 at 12 m its rocket
  is slow and it is not made for duels.
* **Specialists do not fight 1:1** and the table does not measure what they are for: Assassin (the poison runs
  out), Bomber, Thief, Infiltrator, Businessman, the priests and the street girl (pepper spray: no damage, only
  the stun) do 0 to 0.5 damage a second.
* **Cheap muscle of the city** (hoodlum leaders, the family henchman, the foreign bosses at $1,000-4,000) is as
  strong as hired men costing much more; these are mostly the city's own men (store managers' muscle, bosses).

Open for a later pass, by the user's choice: the Gunman's weapon or price, and the specialists' worth
measured in their own jobs (a raid, a theft) rather than in a duel.

## T.6 Driving that is fun (user) - done (2026-12-13)

Builds on Q.10 "Driving yourself" (W A S D, the [Engine] values) and the car damage of milestone 11.

* **Sidewalks**: with W A S D the car may leave the road (walkable ground, kerbs a small bump); walls and
  buildings still stop it.
* **Running people over**: a person in front at speed is hit (damage by speed, knocked aside, the existing
  death animations); at low speed people still step aside. Hitting civilians raises police heat; your own
  men are not hurt (setting).
* **Crashes**: into cars, trees, lamps, buildings - the hit car is pushed and damaged, a bounce for your car,
  camera shake, sparks / smoke, `car_crash1-3` by force, skidding (`car_wheels.wav`). Trees, lamps and
  hydrants that can be knocked over fall (an animation or a tilt + fade if the model has none).
* **Drive-by**: men in the car shoot at enemies in reach while it drives (the original's men only
  get out).
* The AI's cars keep the original's rules (roads only).

What was built (`game/world/world_driving.cpp`, `game/world/street_props.*`):

* **The car is a body** while you drive it with W A S D, while it rolls out after you let go, and when another
  car pushed it (`Car::physics`): forward and sideways speed and a turn rate (`Vehicle::Handle`), grip from the
  type's `[Steering] Slide`, steering lock that narrows with speed, body lean from `Banking`, the nose dipping
  from `Rolling`, a sprung lift for kerbs. Steps of at most 1/120 s whatever the frame rate (up to 24 a frame),
  so the result is the same from 15 to 144 fps (measured with `--test-fps`, see below) and a car at full speed
  moves a sixth of a walk-grid cell a step (no tunnelling).
* **Sidewalks**: solid is only what the walk grid itself blocks (buildings, walls, water, fixed furniture), not
  the obstacles on top of it; the car may drive over pavement and grass (top speed 80 % off the road). Leaving or
  entering the road bounces the body (`KerbBumps`). The car's outline is tested every 0.3 m. A contact (wall, a
  prop it does not knock over, another car) is resolved where the step left the car (`World::ResolveContacts`,
  up to 4 passes a step for corners): it is moved out along the normal (from the solid cells around the contact)
  by as far as it went in - measured, not a fixed amount - keeping its motion along the surface, and it bounces
  with friction only while it still moves into it. So a car at an angle slides along a wall, a car that brushes
  a pole slides past it, and only a gap narrower than the car sends it back to the step before.
* **Street props** (`StreetProps`): street accessories outside buildings whose model is a lamp, tree, bush,
  hydrant, parking meter, mailbox, bin, newspaper stand or barrel (285 in Little Italy). Hit at or above their
  break speed (bush 1, mailbox / bin etc. 2, lamp 2.5, tree 5 m/s) they fall over in the direction of the hit
  (a tilt about the foot over 0.6 - 1.4 s, then they lie 25 s and sink away in 2 s); the car keeps 40 - 90 % of its
  speed. Slower they are a wall. A broken hydrant spouts water for 15 s, a fallen lamp gives no more light. The
  static object is hidden through `Renderer::SetHiddenObjects` (both renderers; shadows and lights too) and its
  walk-grid cells are freed (`NavGrid::ReleaseAccessory`).
* **The body's box** is measured from the model: the length of the `collisioncar` layer, its middle (the towncar's
  reaches 2.1 m behind the origin and 3.1 m ahead) and the width of the drawn body (`VehicleType::bodyHalfLength`,
  `bodyHalfWidth`, `bodyCentre`). The walk grid and the traffic keep the old box centred on the origin.
* **Crashes**: cars against cars as boxes (separating axes) with an impulse by `[Physics] Mass`, pushed apart by
  their masses (a car of the AI on its way is not shoved; the driven car gives way); the other car is
  pushed and turned and damaged too; an AI car hit hard (more than 2.5 m/s) stands 2 s, then drives on along its
  route. Force = the change of speed that the contacts make within 0.1 s of the first one (`Car::impactSum`,
  `World::FinishImpact`): one crash, however many steps and passes it takes, so its noise and its damage (which
  grows with the square of the force) are the same at any frame rate. `car_crash1/2/3` from 2 / 4 / 7 m/s,
  damage force^2 x 4 x CollisionArmor (milestone 11's crash rule), sparks off metal, dust off trees and walls, the view shakes (`World::CameraShake`,
  applied by the tactical camera) and the car jolts on its springs. Sliding (more than 1 m/s sideways, or braking
  hard) squeals `car_wheels.wav` and smokes at the rear wheels.
* **People**: moving towards a man at 3.5 m/s or more runs him over - damage 15 (v - 2)^2 + 20 v (a man is dead
  from about 6 m/s), the driver is the attacker (experience, the wanted level for a civilian, revenge), he is
  thrown aside and stunned 0.8 s or dies with the existing death animations. Between 1.2 and 3.5 m/s he is pushed
  aside; slower the car stops against him (Q.10). Nobody is left inside the car's body: a man it brushes in
  passing is moved out to its side (with a wall behind him, the car gives way). Idle civilians ahead of a slow
  car step aside; men the setting spares jump out of the way of a fast one.
* **Drive-by**: your men in a car other than the driver shoot at enemies in reach (their weapon's range, at most
  40 m) inside their seat's arc - the type's `[GameLogic] FiringPositionN` (window position, direction and arc),
  else left / right by seat - from the window, at the pace of their attack animation, reloading from the
  family's stock in 1.5 s. Melee weapons and grenades are not used. The aim error grows with the car's speed
  (x (1 + 0.08 |v|)). Hold fire (F5) and the no-auto-attack rule are respected.
* The AI's cars are unchanged (roads only, Q.10's rules); only a car hit by yours moves as a body until it stops.

Switches:

* Settings -> Keys and mouse -> CARS: **Run people over** (`[Controls] RunOver = off | others | all`; default
  `others`: everybody but your own men, who jump aside), **Drive-by shooting** (`[Controls] DriveBy`, default on).
  Everything above applies only to cars driven with W A S D (`CarDriving = keys`); clicked driving is the
  original's.
* Saved with the game: `[World] KnockedDown` (the props knocked over; on loading they are gone - cleared away -
  rather than lying). Old saves have none.
* Tests: `--hold S:KEY:seconds` holds a key in an automated run (e.g. `--hold 4:W:6 --hold 7:D:1`); a scenario's
  `[Units] ParkedCarN = type,x,z,yaw` places cars in the street; `scenarios/16_behind_the_wheel.ini` is the
  package's own scenario (its `[Test]` drives through four hoodlums with `KeyDrive`). Automated runs log the
  driven car twice a second ("autotest: drive ...").

Second round (2026-12-13, after the review): a car whose side brushed a lamp below its break speed froze in
place at full speed (it was put back to the step before and the bounce did nothing, because it was not moving
into the lamp; the same could happen along a wall or another car). Contacts are now resolved by separation as
described above, the crash force is summed over its window, and the body's box was corrected (it reached 0.9 m
behind the towncar's real rear). The same drives at four frame rates (`--test-fps`, Little Italy, the
towncar):

| Drive | Before (15 / 30 fps vs 60 / 144 fps) | After (15 / 30 / 60 / 144 fps) |
| --- | --- | --- |
| wall.ini: right turn onto the pavement, into the parked chrysler | 15/30: tree, then lamp; 60/144: brushes a lamp, frozen 0.5 s at 144.7, 84.0 with 8.1 m/s, then a mailbox | all: tree at 150.4, 87.8 (7.5 m/s), lamp at 159.2, 93.6, against the chrysler; end within 0.5 m; health 909 / 907 / 907 / 907; no overlap of the two cars at any frame end |
| slide.ini: left onto the pavement, into a building at 18 degrees | not measured | all: no prop, the building at 164, 74; ends at 161.6 - 162.1, 76.5 - 77.1; crash 7.7 / 6.7 / 5.9 / 5.9 m/s, health 905 / 927 / 937 / 937 |
| brush.ini: straight along the kerb past a lamp | (the freeze above) | all: past the lamp at full speed; 30 / 60 touch it and turn 2 degrees, 144 misses it by millimetres |
| scenario 16: through four hoodlums | 30: one run over, three seemed to stand in the car | all: the same hoodlum run over at 8.5 m/s, crash at the street's end 5.3 / 6.5 / 6.1 / 6.2 m/s |

At 15 fps the `[Test] KeyDrive` phases switch on whole frames (67 ms, half a metre at full speed), so its drive
starts each phase a little late - not the physics: 30, 60 and 144 fps agree to a few centimetres until a
contact that is decided by millimetres (a corner, a lamp's edge). In scenario 16 the three hoodlums are 0.5 m
beside the car's side at every frame end (their bodies are drawn above the car from the camera's angle); none
was inside it.

Assumptions (not taken from gangland.exe - the original has none of this):

* `[Collision] RoadEnginespeedDampening` / `VehicleEnginespeedDampening` are read as how lively a car bounces off
  walls / cars (restitution 0.1 + 0.3 x the value); `[Steering] Slide` as the loss of grip
  (grip (1.55 - 2.5 Slide) g, 0.6 - 1.6 g); `Banking` / `Rolling` as body lean and nose dip; `[Physics] Mass` in kg.
* `FiringPositionN` exists in the car types but the original never used it (its men get out to shoot); the
  N-th position is taken as the N-th seat's window (seat 0 the driver), `Dir` in degrees from the car's front
  towards its right, `Arc` its width.
* The props' break speeds, fall times and the speed thresholds for people are tuned by hand.

## T.7 Mods that run scripts (user) - done (2026-12-12)

Today a mod replaces files and adds scenarios (modding.md); it cannot run code in a normal game. Test it with
real mods:

* **Mod scripts**: `mods/<id>/scripts/*.lua` run in every game (conquest, skirmish, missions) as a coroutine,
  like mission scripts; events (game start, every second, key pressed, building taken, man killed);
  `bindkey(key, function)`.
* Script calls they need: weather (`world.setweather` rain / snow / clear, `world.settime`), money, heal,
  spawn a man / car, show a message.
* **Mod list** in the main menu: enable / disable, priority, the mod.ini's name and description; a mod that
  fails to load is listed with its error instead of breaking the game.
* **Example mods in `mods/`** (Reborn's own, no game content): *Trainer* (F7 money +10000, F8 heal all your men),
  *Weather* (keys switch rain / snow / clear; a menu option for the start weather). Both are the test.
* modding.md gets the new section and the API list.

Delivered:

* `script/mod_scripts.*`: one Lua 5.0 state per script; the top runs as a coroutine, and so does every event
  handler and bound key (each may `wait`). A load error is found at start-up, a run-time error is logged; both
  are shown in the MODS screen and the game goes on. The game modes report "mankilled" and "buildingtaken"
  (`GameMode::TakeModEvents`); the App is the scripts' host (money, heal, spawn through the mode; weather and
  clock itself). A mod's weather comes before the setting and the day's weather until the game ends.
* MODS screen (main menu): on / off and the load order (after a restart: files are mounted at start-up), the
  mod's options (`[Option.<name>]` in mod.ini, for the next game), its error. The choices are kept in
  `Reborn/mods/enabled.ini`; mod.ini stays as shipped. Texts of mod.ini may be UTF-8 (shown as Latin-1).
* `mods/trainer` (F7 money - the amount is an option, F8 heal, Insert a gunman) and `mods/weather` (F10
  switches clear / fog / rain / snow / the day's own; an option for the start weather). Both ship switched off.
* Tested: chapter 1 with both mods, a probe script using every call, and a mod with a syntax error.
* Seen while testing, not T.7: with snow the floors **inside** rooms are white too (also with `--weather snow`
  and no mods) - to be fixed with the renderer.

## T.8 Smaller wishes - done (2026-12-13)

* **Alert history**: the last 20 minimap alerts as a list (click: go there), so a missed "business under
  attack" can be found.
* **Stances** per man: aggressive (chase) / defensive (stay near) / hold fire (exists, F5); auto-medikit below
  a health level.
* **Hold Alt for all health bars** (enemy and own), as most strategy games.
* **Tooltips** on every HUD button and on enemies (type, weapon).
* **Police heat** visible (a bar per district) - check first what the original tracks.

Delivered (all Reborn's own; none changes a rule of the original unless the player sets it, so no switch):

* **Alert history** (`modes/tactical/tactical_alerts.cpp`): what the original has as alerts are the scripts'
  `ui.addbluealert` (`general/alertxy.lua`, `alertcharacter.lua`: the boss's jobs - family hit, drive-by, kill the
  bouncer, protect a prospect - and the international contracts) and the Chief of Police waiting in your safehouse.
  The original has **no** "business under attack" alert, so Reborn adds one: a business of yours (owned or
  extorted) whose store manager, muscle, guards or your men inside are hit by a man not of your family gives
  "<business> is under attack!" on the message line and a red ring on the minimap (and the city map) for 4 s after
  the last hit. Every alert goes into the list, newest first: how long ago (world time), the message shown with it
  (a message 3 s before or 2 s after names it), "near <business>". The same place within 30 s stays one line.
  Key **L** ("Alert history", Keys and mouse) or the button left under the minimap (the minimap's red ring and the
  number listed) opens it; a click on a line moves the camera there (a red marker), the list stays open. Not saved.
* **Stances** (`modes/tactical/tactical_stances.cpp`, `World::UpdateStance`, `World::UpdateCombat`): key **K**
  ("Stance", group Men) or the HUD's button right of the target button: *normal* (the original's: shoots who comes
  within his weapon's reach, stays; the eye picture), *aggressive* (looks as far as his VisualRange, as the
  computer's men do, and goes after whoever he fights; the skull), *defensive* (goes after attackers up to
  `World::kDefendLeash` = 15 m from his post - where he last stood idle, or where his walk ends - and runs back after
  the fight, as the T.2 guards' 25 m leash; the boarded door of "to the mattresses"). Hold fire stays F5 and beats
  every stance. A guard or patrol (T.2) keeps his own leash. **Medikit by himself**: the button right of it cycles
  off / below 30 % / below 60 % of his health; he then uses a medikit of the family's stock (World::StartHealing).
  The HUD marks the men's pictures (A red / D blue in the corner, a green cross for the medikit); the tooltip of a man
  of yours shows them too. Saved with the game (`[UnitN] Stance`, `AutoMedikit`; older saves: normal, off).
  Tested with fist fighters (a defensive man leaves his post for an attacker 10 m away and goes back after the kill;
  a normal one stays; an aggressive one walks up) and a hurt man with 60 % (he uses the medikit at 355 of 600).
* **All health bars while Alt is held**: the bars of every fighter you can see (not hidden enemies), own and
  enemy. Alt also turns the world while the mouse moves; both work: Reborn now turns the view only after the mouse
  has moved 12 pixels with Alt down (`kKeyRotateDeadZone`, app.cpp), so a hand resting on the mouse while looking at
  the bars does not turn it, and a real drag turns it as before. The key is the "Turn the world, all health bars
  (hold)" row of Keys and mouse (one key for both: a separate row would clash with it on Alt). Alt + right click still
  attacks. Test switch `--hold S:KEY:D` (development.md).
* **Tooltips**: every button of the original HUD has one now (the help line at the bottom left, as the
  original's): the stock column (money, medikits, explosives, chemicals, the three bullets and what a click does),
  the minimap, the boss's portrait, the target button, the new buttons; the leader bar's and the selection's men show
  name and health. **The man under the mouse** (anyone who fights, not hidden enemies) gets a box next to the cursor:
  name, type and family (or "Police", "a business's muscle"), weapon with its magazine, health; your men also stance,
  hold fire and medikit. In tests `--mouse` now also places the in-game cursor (hover, the cursor's action icon).
* **Police heat**: the original (and Reborn, `world_police.cpp`) keeps one wanted level per **family** (0 - 999,
  Family+0x160), not per district: a map is one district, and nothing in the data divides it. Reborn shows your
  family's level as a row under the bullets in the stock column: a street cop's icon, the number (yellow to red) and
  a bar. Its tooltip says what it means (at each look a cop near your men goes after them with level x 0.05 %; it
  falls by 1 a second) and lists the other families' levels. Shown whenever the family's stock is (conquest,
  skirmish, scenarios with [Family]).
* Not done / open: the empire screen of T.3 may show the heat per business later (it is the family's level); the
  list of alerts is not saved; the Keys and mouse screen's general column is full at 1600 x 900 with T.8's row (T.3 /
  T.4 add more keys: the screen needs a second column or a scroll then).

## Order

T.7 first (small, settles the mod question, and gives the trainer for testing the rest) → T.5 balance → T.1
map → T.2 orders → T.6 driving → T.3 / T.4 / T.8. T.1 and T.2 belong together; T.6 can run in parallel with
them (different code: vehicles vs. HUD / orders). Milestone S (Vulkan) is still in progress: T work that
touches rendering (T.1's map, T.6's effects) uses the renderer's existing interfaces only, so it works on both
OpenGL and Vulkan.

## After T: the sandbox milestone

Skirmish (milestone 10) already gives free play on the multiplayer maps with computer families and an
"Endless" victory option. Milestone U (milestone_u_sandbox_plan.md) goes beyond that: every district and the
whole city, start resources, world toggles, rivals and economy, and goals picked at the start.
Built once T is done.
