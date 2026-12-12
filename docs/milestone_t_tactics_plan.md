# Milestone T - command, balance, driving, mods (plan, 2026-12-12)

The original is complete (milestones 8 - 12, Q). T is the first milestone that goes **beyond** it: less
clicking, fairer fights, driving that is fun, and mods that can do more than swap files. Ground rules as for Q:

* Everything new is Reborn's own and **switchable** where it changes how the original plays (Settings, or a
  "Reborn balance" preset next to "Original"). Saved games keep working; new state is saved with the game.
* Check the original's rule in gangland.exe (Ghidra) before changing it, and write it down here.
* Each package is delivered and tested on its own (regression run, the package's own scenario / `[Test]` key).
* No game content in the repo (texts, pictures, sounds stay in the user's installation).

Free mode / sandbox is **not** part of T: it gets its own milestone, planned after T (see the end).

Packages marked **(user)** are the user's own wishes; **(proposed)** ones were added while planning and wait
for the user's yes before an agent starts them.

## T.1 The city map (user)

A full-screen map of the whole city on **M** (the original's M, "camera to the last event", moves to
Backspace; both rebindable in Keys and mouse).

* The districts, streets and buildings drawn from the tile map (the minimap's data, scaled up); zoom and pan.
* Markers: your safehouses and businesses, rivals' businesses (only those your men have seen - fog of war),
  free businesses, shops (arms dealer ...), police stations, your men and cars, minimap alerts.
* Hover a building: name, owner, income, the men guarding it. Click: the camera goes there (map closes).
* The game runs on behind the map (P still pauses).

## T.2 Orders over the map: guards and standing orders (user)

"These three men defend this shop."

* Select men (on the map or in the roster, T.3), right-click a building on the map: they walk / drive there.
* **Guard order**: assigned men stay at the building, fight whoever attacks it, and go back to their post
  after the fight (instead of chasing across the city). The building's marker shows its guards.
* **Patrol**: two or more buildings in a loop.
* **Reinforce**: an attacked business with guards calls the nearest idle men of yours (setting, off by default).
* Assignments are saved; a dead guard leaves a hole the building's panel shows.

## T.3 The roster and the empire screen (proposed)

The management overview the original never had.

* **Roster** (Tab or a HUD button): every man - type, level, health, weapon, bullets, where he is, his order
  (idle / guard of X / in car ...). Click selects, double-click goes there. Filter "idle".
* **Idle men key** (period, as in most strategy games): the next man without an order.
* **Empire**: every business of yours - type, income a day, guards, last attack, police heat; totals. The same
  data as the map's hover, as a list.

## T.4 Game speed and orders while paused (proposed)

* Speeds 1x / 2x / 3x (keys + / -, a HUD indicator); the simulation steps stay at most 0.1 s (Q.4).
* Orders can be given while paused (P): the men carry them out when it runs again.

## T.5 Balance (user)

* **Stun lock**: the street girl's pepper spray paralyzes for 5 s and each hit starts the 5 s again
  (formats.md "Stun"; `world_combat.cpp`), so she can keep a man down for good. Reborn balance: after a stun
  ends the man cannot be stunned again for a short time (start: 3 s), and sprays stop at a shorter time. Same
  rule for FIST_STUN / bats (1 s) and poison (15 s).
* **The hero's gun feels weak**: first measure it. Compare his weapons' damage, rate of fire and accuracy
  with gangland.exe (9D.3's numbers) - a Reborn difference is a bug and gets fixed as such. Then the feel:
  a hit can be seen and heard (impact flash, a hit flinch on every hit, the shot's sound louder for your own
  hero), optional damage numbers. Only then, if still weak, a Reborn balance change.
* A balance pass over every recruit type with a measured table: time to kill each other type 1:1,
  price vs. strength. Write the table here, fix the outliers.
* All Reborn balance numbers in one ini (`data/text/reborn/balance.ini`, read through the VFS) so mods can
  change them.

## T.6 Driving that is fun (user)

Builds on Q.10 "Driving yourself" (W A S D, the [Engine] values) and the car damage of milestone 11.

* **Sidewalks**: with W A S D the car may leave the road (walkable ground, kerbs a small bump); walls and
  buildings still stop it.
* **Running people over**: a person in front at speed is hit (damage by speed, knocked aside, the existing
  death animations); at low speed people still step aside. Hitting civilians raises police heat; your own
  men are not hurt (setting).
* **Crashes**: into cars, trees, lamps, buildings - the hit car is pushed and damaged, a bounce for your car,
  camera shake, sparks / smoke, `car_crash1-3` by force, skidding (`car_wheels.wav`). Trees, lamps and
  hydrants that can be knocked over fall (an animation or a tilt + fade if the model has none).
* **Drive-by** (proposed): men in the car shoot at enemies in reach while it drives (the original's men only
  get out).
* The AI's cars keep the original's rules (roads only).

## T.7 Mods that run scripts (user)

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

## T.8 Smaller wishes (proposed)

* **Alert history**: the last 20 minimap alerts as a list (click: go there), so a missed "business under
  attack" can be found.
* **Stances** per man: aggressive (chase) / defensive (stay near) / hold fire (exists, F5); auto-medikit below
  a health level.
* **Hold Alt for all health bars** (enemy and own), as most strategy games.
* **Tooltips** on every HUD button and on enemies (type, weapon).
* **Police heat** visible (a bar per district) - check first what the original tracks.

## Order

T.7 first (small, settles the mod question, and gives the trainer for testing the rest) → T.5 balance → T.1
map → T.2 orders → T.6 driving → T.3 / T.4 / T.8. T.1 and T.2 belong together; T.6 can run in parallel with
them (different code: vehicles vs. HUD / orders). Milestone S (Vulkan) is still in progress: T work that
touches rendering (T.1's map, T.6's effects) uses the renderer's existing interfaces only, so it works on both
OpenGL and Vulkan.

## After T: the sandbox milestone

Skirmish (milestone 10) already gives free play on the multiplayer maps with computer families and an
"Endless" victory option. The sandbox milestone will plan what goes beyond that: e.g. any district or the whole
city, start money and men to choose, toggles for police / rivals / economy, and the T.7 trainer built in.
Planned once T is done.
