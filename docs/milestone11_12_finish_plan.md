# Milestones 11 and 12 - finishing the game (2026-11-24)

The user's request (2026-11-24): "finish all open tasks and present me a stable build with all missions so I can test
it - polish it - only open task should be milestone 15". This plan collects what that took. Each item was checked
against gangland.exe (Ghidra) where the original has a rule.

## Milestone 12 - every chapter and challenge

* **The campaign's missing script calls** (bindings found in gangland.exe's Lua tables 0x673e00 ...):
  `world.activatevehicle` (0x58bcf0, the family owns the car), `family.getvehicles`, `world.setherocontrollableunits`,
  `fw.isvehiclevalid` / `fw.getvehicleposition`, `map.iswatchedby` (0x5892d0), `buildingcmd.hirecop` (0x581d00),
  `building.addbuildingmarker` / `removebuildingmarker` (0x582110), `building.worldtobuilding` (0x581200),
  `character.ismafioso` (0x582db0), `family.setalliedbossscript` (0x586b50: talking to that capo runs the script -
  chapter 5's Igor), `charactercmd.talk`, `fw.addspkey` / `getspkey` / `deletespkey` (0x588670: single player keys,
  kept with the game).
* **The twelve challenges** of singleplayer.ini (Sniper, Big Mamma, Thief, Infiltrator, Assassin, Bomber, Super
  Bouncer, Bodyguard, Ninja, Black Widow, Bazooka, Businessman) - their own tab on the campaign screen and the calls
  they need: `character.getstate` (0x582b90), `character.gethitpoints`, `character.isinstealthmode`,
  `charactercmd.heal`, `charactercmd.useprimaryweapon` (0x583ac0), `map.isvisible` (0x589b00),
  `family.setautoattack` (0x5862a0), `world.spawnammopack` (0x58c090), `world.spawnmagicpack` (0x58c1c0),
  `world.addunlockedsuperunit` (0x58c3f0: the super unit is kept in the profile, 0x508900, and offered in later
  games); `map.getmappoints` sets the table's `n` as the original does; `[Logic] NoStoreManagers`; a rival family whose
  `[AIPlayers] Disabled` only switches its managers off (the challenges' enemy is run by the map's scripts).
* **Wife and children carried into the next chapter** (the original's EndOfLevel 0x5095c0, profile keys spouse_type /
  child_type_N): the wife if she lives and is married, then up to three children - grown ones as they are, small ones
  as the men they grow into. Only into a later chapter (replaying an earlier one starts without them).
* **Chapter 2's thief** lives in a house behind the district's red crosses: the crosses are only a mark in gangland.exe
  (`ground_general.ini [200]` has no Cost), so the border tiles are walkable now. Cars stay off them.
* **Men shut in** (behind the boss's desk, inside the ring of his chair) squeeze out to the nearest cell from which
  the goal can be reached (NavGrid::FindPath).
* **War with your boss** only for a deliberate attack - a stray bullet or a blast in a fight is no rebellion.
* **A chapter names a modifier the files do not have** (passive.ini): the settings alone, as gangland.exe (no error).

## Milestone 10 / 11 - free mode, the AI families

* **Victory option** on the SKIRMISH screen (Reborn's own, as agreed): Defeat all bosses / Endless (beaten families are
  out, the game goes on) / No winner. Saved with the game.
* **The computer families hire** (gangland.exe's UnitManager 0x59c080 weighs the needs and takes the men waiting for
  the family; it does not test money - MoneyManager keeps a family at MinMoney, $1500 on Normal, never enough for a
  $10000 gunman; it needs leaders who can command another man, 0x4f6960): one man every 30 s while it has a safehouse,
  up to its RecruitLimit.
* **A computer capo sends one of his men to the counter** (Reborn): the store manager's muscle attacks the man who
  asks, so the capo waits a little apart and leaves the fight to his men; alone he goes home.
* **They pick up money bags** lying near their free men (the open item of P.5), and skip businesses without a store
  manager or that refused them shortly before.
* **The win / lose slams shake the camera** (0x4827c0): 0.4 s, up to 0.25 m, dying away.
* **Hall of Shame "Resources Lost"**: the goods and ammunition a rival's THIEF steals from your businesses.
* **International Connections** (data/lua/international, `InternationalPool` in a map's [Logic]): only the developers'
  test maps (smalltest, little_italy_test) name a pool; every shipped chapter, challenge and skirmish map has `?` or
  `<none>`. Nothing to build for the released game - the Hall of Fame's "Int. Conn. Offers" stays 0, as in the
  original.

## Polish - the items carried forward

* **The original's start-up** (Launcher::Init 0x485510): the MediaMobsters logo (MM_logo_Classic2.png, in 100 ms,
  6 s, out 200 ms), then the burning GANGLAND lettering (gangland_logo/logo_01..20 with logofire.wav and
  intro_logo.wav, the glow of ShowLightEffect), then the menu; outro_logo.wav when you quit. Any key or click skips.
  Test hook `--screen intro`.
* **Cars take damage** (gangland.exe 0x4d3540 reads [GameLogic] Armor / CollisionArmor; 0x4dc7c0 / 0x4d6aa0 / 0x4dfcd0
  the fire frames, fire.wav, the explosion, car_crash1-3 and car_wheels.wav): enemies shoot at your car when your men
  drive (x its Armor), blasts hit cars, a hard crash costs (x CollisionArmor). Below 400 of Reborn's 1000 hit points it
  smokes from its SmokePos, at 0 it burns (everybody gets out, singed) and 6 s later explodes (5 m, cars close by catch
  fire) and stays as a black wreck (`fw.isvehiclevalid` false - the Thief challenge's "The car was destroyed!").
  Skidding wheels when a driven car turns hard at speed. Saved. Test key `[Test] CarDamage = seconds, amount`.
* **Doors** (dooropening / doorclosing.wav, 0x5776e0 / 0x5788e0): a building's street door stands open while
  somebody is in the doorway (the "door closed" leaf is hidden, the "door open" one shows), with the sounds near the
  camera.
* **Snow**: footprints are 0.28 x 0.11 m (they read as prints at the track map's 0.1 m texels); tree crowns no longer
  show the rain map's squares (cut-out leaves count as under the open sky).
* **Chief of Police**: the minimap alert while he waits, his visit is kept in a saved game; a computer family is let
  off as in the original (0x4f6220). His escort is FBIAGENT when the station's value +0xc8 is above 5 (0x57d450) - no
  shipped station sets it, so street cops, as the original shows.
* **Settled as the original**: the thief steals goods and ammunition, not money (0x4a46f0) - there is no money bag to
  drop; a man keeps one weapon, an index into his upgrade path - there is no inventory (9.7).
* **Trailer** (milestone 11): `trailer/gangland_reborn_trailer.mp4`, 1280 x 720, the original's theme, captured from
  the game with `--shot-every` / `--shot-from` (new: the frame sequence starts there).

## Tests

* **Every chapter** (`[Scenario] Chapter = N`, `[Test] PlayerDamageTaken = 0.15`, 900 - 1500 s): no script error in
  any; chapter 1 won by the autopilot. `[Test] KillBosses = 90` (new: the hostile capos and bosses die once a minute,
  so the chapter's own scripts must see the objective done): chapters 4, 6-12, 14-16 won. Chapters 2, 3 and 5 follow
  Vincenzo's jobs one after the other (the autopilot plays them); 13 is a story chapter (talk to Akimoto, raise
  $1,000,000) - KillBosses kills the boss who must survive.
* **The twelve challenges** 360 s each: no script errors.
* **Skirmish**, every map 10 minutes with Normal computer families: no script errors; the computer families hire
  (11 - 30 men a game; none on the Poor maps and Vegas, where their capo cannot command more yet) and make up to 20
  deals; capos killed by a store's muscle 29 -> 8 of the capo deaths; 31 of 47 computer families still in the game
  after 10 minutes (14 before), with about 7 men each. Before the change the muscle killed most capos within minutes.
* **Chapters with the boss-kill test at the right time**: chapter 2 (`KillBosses = 420`) won after 442 s, chapter 3
  (`KillBosses = 700`, after its last objective) won after 710 s. Chapter 3 waits for the bosses to die after its
  last objective appears - killing them before keeps it waiting (the chapter's own script, as in the original).
* **The autopilot** reads the objective better: a "Talk to ..." replaced at once by the next line is still reported,
  a boss named by the objective comes before contracts left over from an ended job, and out of bullets it gets an
  arms dealer (its deliveries are the family's ammunition).
* **Regression** passes (chapter 1 won by the autopilot).
