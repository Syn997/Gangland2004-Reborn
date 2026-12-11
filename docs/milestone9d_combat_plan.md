# Milestone 9D - Combat that feels right (plan)

Requested 2026-10-30: "the combat system - the animations and weapons are clunky". Goal: fights that look and feel
like the original's (or better), with the original's numbers. Rules come from the game data and gangland.exe, as
everywhere; how it looks may go beyond the original (smooth blending), like the HUD's modern style.

## Where things are today

* `game/world/world_combat.cpp`: one attack = one play of the weapon's attack animation (character.ini `[SHOOTHANDGUN]`,
  `[ATTACK]` ...); a shot at each of its `attackframes`; after `Cycles` shots the `<state>_RELOAD` animation.
* Animations switch from one frame to the next (no blending): walk -> aim -> shoot -> walk pops.
* Hits are instant; no muzzle flash, tracers or impacts worth the name; no hit reactions but death.
* Movement while fighting: a man walks to a spot from where he can shoot, stops, shoots; enemies do the same.
* Balance: the chapter-1 autopilot needs `PlayerDamageTaken` (8.12 was never finished).

## Packages

| # | What | Done when |
|---|---|---|
| 9D.1 | **Side by side.** The same small fight (3 gunmen against 3, handguns and a tommy gun) recorded in the original and in Reborn; a list of what differs (timing, animations, sounds, effects, how long a fight lasts, who wins). Ghidra: the original's attack update (Character attack states, weapon timers), how it aims and when it moves. | the list is in this file and agreed with the user |
| 9D.2 | **Animation blending.** *Done 2026-10-30 (see notes).* Cross-fades between animations (0.1-0.2 s, per bone), upper body aiming while the legs walk where the original does, no pops when a shot, reload or hit starts; turning towards the target before firing. | no visible pop in the side-by-side recording |
| 9D.3 | **Weapons by the numbers.** *Aiming done 2026-10-30.* Each weapon's rate of fire, reload time, spread / accuracy (with the character's `Accuracy` level), range and damage from `weaponproperties` and the exe; bursts for automatic weapons; shotgun pellets; the stun and gas weapons as they are. | the side-by-side fight lasts as long as the original's (within 20 %) |
| 9D.4 | **Effects and sound.** *Tracers and impacts done 2026-10-30.* Muzzle flashes, tracers, bullet impacts (wall, ground, people), shell casings if the original has them, the weapon sounds at the right moment and distance. | each shot can be seen and heard |
| 9D.5 | **Hits and deaths.** Hit reactions (flinch, stagger), death animations by direction and weapon, falling against walls, bodies that stay; the wounded slower. | a hit can be seen before the man dies |
| 9D.6 | **Moving in a fight.** *Crouching between shots and the seek-cover map done 2026-10-30.* Crouching, taking cover behind cars and corners (the map's seek-cover data `*.scm`, gangland.exe), running between shots, melee (fist, knife, bat) when close; the AI uses the same. | men use cover in the side-by-side fight |
| 9D.7 | **Balance and test.** Combat balance (8.12): the chapter-1 autopilot wins at normal damage; scenario 09 and 13 as combat tests; running animations (milestone 13). | regression green without `PlayerDamageTaken` |

Order: after 9.8 (levels: accuracy and armour per level) and together with 9.7 (weapons and upgrades), before the
AI families (9.4), who fight with all of it. 9D.1 can start any time - it needs the user's recording of the original.

## Progress (2026-10-30, from gangland.exe; 9D.1 still waits for the recording)

* **Aimed bullets (9D.3)** - `World::AimedShot`: the original's spread (formats.md "Bullets"), the bullet hits the
  first man on its line within 0.4 m, walls and furniture stop it. Reborn: no friendly fire. (The extra "a crouching target ducks half the
  bullets" of the first pass is gone since men take real cover: the furniture already stops those bullets.)
  Melee keeps its hit chance.
* **Tracers and impacts (9D.4)** - a renderer sprite pass: a 0.07 m tracer beam (`bullet.dds`) for 0.12 s, an impact
  sprite (`ricochet.dds`, `blood.dds` on a man). Muzzle flashes were there already.
* **Blending (9D.2)** - `Agent::SwitchAnimation` keeps the previous animation and its time; the renderer morphs from
  that pose into the new animation over 0.15 s (two vertex streams from two animation buffers). Between shots a
  fighting man holds his last frame instead of dropping to idle, so a burst flows; the next shot fades in from it.
* **Crouching (9D.6)** - a man fighting from behind furniture stays in `IDLE_SITTING` between shots and dies with
  `DIE_SITTING`.
* **Hit reactions (9D.5)** - the original has no hit animations (character.ini); the blood impact shows a hit.
* **Balance (9D.7)** - with aimed bullets the chapter-1 autopilot wins at normal damage (`PlayerDamageTaken = 1`,
  403 s, no man lost); Collection Day takes longer (69 s instead of 16 s) since bullets now miss. With enemies in
  cover about half the bullets hit the furniture in front of them and 6 % hit a man (the original's spread: a tommy
  gun at 10 m misses by up to 8 m at level 1); Collection Day's fight lasts about 2 minutes (test: 240 s).
  Since enemies step into cover and heal there, the chapter-1 autopilot no longer wins at full damage (it loses 7 men
  in 600 s); with `PlayerDamageTaken = 0.15` it wins in 423 s without losses. The autopilot does not use cover or
  medikits itself yet (fixed below).
* **Your men and cover** - `World::TakeCover(agent, heal)` is the same move for anybody. The test autopilot uses it:
  a wounded man in a fight runs for cover and heals there (once), and the autopilot leaves him alone meanwhile.
  At full damage the chapter-1 autopilot wins again: 669 s, 4 men lost (test: `PlayerDamageTaken = 1`, 1000 s);
  with `PlayerDamageTaken = 0.15` it wins in 423 s without losses. 9D.7's goal is met; the fights are long.
  The original has no such order for the player's men; whether Reborn offers one (a "take cover" key) is open.
* **Cover (9D.6)** - `game/navigation/cover_map.h` loads the level's seek-cover map (`.scm`, formats.md). A wounded enemy runs
  once to the best cover within 30 m against the enemies around him, as the original's AI does, and holds it
  There he heals with a medikit until he is no longer wounded (0x59fdc0 states 2-4), then fights on as before
  (state 0). When a fight starts, an enemy first steps into cover within 6 m, leaving out
  cells that cover fully (0x5a0070 state 6). Reborn: a man runs for cover to heal once in his life; the original
  repeats it while his family has medikits (Reborn's enemies have no stock yet). A man whose cell covers 8 of 15 or more against
  his target crouches, besides the furniture check.
* **AmmoPool** - pools 0-2 are the HUD's three bullet kinds; every weapon uses pool 0, so the damage factor
  bullets x (1 + 0.5 x pool) is always 1: nothing to do.
* Not yet: upper-body blending (the original's animations are whole-body vertex morphs without bones - it would need
  a body-height mask; postponed), the AI's own medikit stock, men of the player taking cover by
  themselves (the original does not), the side-by-side comparison (9D.1).

## Bugs from the side-by-side check (2026-10-31), fixed before 9D goes on

* **Death animation** - every animation longer than a second only played its first second, slowed down: the `.vta`
  key times are seconds, Reborn compared them with 0..1 (formats.md, "Animation timing"). The dying men now fall;
  long attack and reload animations play whole, which also makes the fights less clunky.
* **Police station and churches** - they were not opened as interiors (only businesses that make money, shops and
  safehouses were). Your men now walk up the steps into the police station and into the churches.
* **White glow at a shop** - not the job marker: the light a shop throws onto the pavement at night
  (`lightfromshop`) was drawn at full white. The original sets its colour to 0x1e5a5a5a (35 % grey, 12 % alpha).
* **Attacking neutral people** - the HUD's target button, or Alt + right click, attacks whoever is clicked: enemies
  and civilians (not your family or your allies).
* **Street cops** - a pair of cops walks from every police station. Shooting at or hurting civilians raises your
  family's wanted level (the original's rules, formats.md "The police"); cops who see it, and cops on their beat who
  meet your men while you are wanted, attack.
* **Sounds** - the original's speech system (data/text/speech): the boss greets you, men taunt, cry out when hit and
  die with their own voices, civilians scream, store managers answer, the priest speaks at the wedding; bullets
  ricochet off walls; medikit and car door sounds.
* **Shadows (later)** - Reborn's men cast only the sun's shadow (shadow map), which hardly shows on the dark road and
  not at all inside. The original draws each character's own shadow model (`*_shadow.mmo` with a shadow `.vta` per
  animation) as a shadow volume, also from the lamps inside buildings. The dark blob in the screenshot is not the
  man's shadow.


### Bugs, second round (2026-11-01)

* **The dead still stood (the real cause)** - a man who died kept the crossfade from his last pose for good: the
  dead skip the update that runs the crossfade down, so he was drawn in the pose he died in (standing, next to his
  blood). The fade now runs out and the fall plays. In the gallery the die animations were always right.
* **Talking to Vincenzo** - his dialog opens by itself when your capo comes close or walks into his room (the
  business part he sits in); nobody has to click him. Face to face there is only "I'm on it!" - the job starts.
  (The telephone, when you are the boss, keeps LATER.)
* **The arms dealer's muscle** - the original's store managers hire men (HOODLUM_LEADER, then HOODLUMs, up to the
  business's MaxHoodlums, every 60 s, not while a family's man is inside). They warn a family's man in the business
  and attack him at their next look round, defend the store manager and each other, and refuse deals: EXTORT while
  `0.5 - respect x 0.0005 >= random x 0.4` (respect starts at 200: always), TAKE OVER with 80 %. A refusal sets them
  on the man who asked. When a deal is made they leave. Reborn: a stunned or dead man is no muscle - the boss's tip
  for job 1 ("take Tony with you to STUN any muscle"). Respect: +2 for every customer in a business the family owns,
  about every 5 s, at most 200 + 16 per business (formats.md "Muscle and respect").
* **German** - every text Reborn shows is translated on a German copy: the UI translates when it draws, messages
  with values are templates (`TrF`), Reborn's scenarios carry `Name_de` / `Description_de`, mission scripts
  `translate(english, german)`. `--report-untranslated` lists what is still missing.
* **Stamina** - from the original (0x4ac8e0): running uses the type's StaminaDecrease for his level, rest gives
  StaminaIncrease back (half of it while walking); out of breath he walks and runs on at 30 %. Your men's stamina
  shows as a blue bar under their health bar while it is not full (the original shows it on Q, Reborn's camera key).
* **More of the characters' data** - DeterioationLimit default 50 (was 30), WalkDeterioratedSpeed for men who limp,
  VisibleInMinimap (ninjas stay off the minimap), general.ini `[Balancing]`: a family's men take 70 % damage standing
  or crouching and 70 % of that again at a guard post; crouching and guarding halve the aim error.
  Still open: Stealth / RevealStealth (assassins, ninjas, thief - the rule that uses them is not found yet),
  StealPercentage (thief), the Businessman's and Lawyer's boosts and BribeCost, the Bomber's bomb times, the Family
  Henchman's motivation, WorkerReplacement.
* **Enemy medikits** - an AI family's men heal from their family's medikit stock (the map setup's), other enemies
  carry 3 medikits of their own (Reborn); before, they had an endless supply.

## Progress (2026-11-02)

* **Crouching on order (9D.6)** - the original's function key F3 (and C, "Press C to crouch! It boosts accuracy!"):
  the selected men crouch where they are (all of them when one stands, else all stand up). Crouching (Character
  +0x174) they aim with half the error (SittingAccuracyMultiplier) and take SittingArmorMultiplier of the damage, shoot
  and die with the *_SITTING animations and do not walk after targets of their own; any walk order stands them up.
  The function bar is the original's (0x428b20 and the job-1 screenshot): medikit, reload, crouch / stand (icon "stand",
  "sit" or "sit_slash_stand" with the original's help line), primary attack, and the target button. F2 reloads.
* **The AI heals again and again** - a wounded enemy runs for cover and heals there each time he is wounded again, as
  long as his family (or his own pocket) has medikits (0x59fdc0); before, once in his life.
* **Found, not built yet**:
  - The original's key list (0x44d170): rotate 90 degrees V / B, teams 0-9, telephone T, boss view G, bullet type X,
    pause P, last action M, main safehouse H, turn the selected men W / A / S / D, show stamina Q, medikit E,
    reload R, crouch C, secondary attack F, force attack Ctrl, toggle select Shift. Reborn keeps its camera keys
    (WASD, Q / E, R / F) and uses the function keys and C.
  - **Secondary attack (F4 / F)** - a toggle per man (Character+0x241, Lua `usesecondaryweapon`, command 0x1D) for the
    character classes that have one (vfunc +0x94). For the stealthy types it is a sneaking mode: no running, other
    walk states (0x4a3ca0, 0x4a1cb0), and only then their Stealth value counts (0x4a3fd0). What it is for the heroes
    and Tony, and how RevealStealth sees through it, is still to be found.
  - **Hold fire (F5)** - Character+0x191; the job-1 screenshot shows no such button, so Reborn leaves it out for now.
* 9D.1 (the side-by-side recording of the same fight) still waits for a recording of the original.

## The first jobs' enemies (2026-11-03, for the side-by-side recording)

* **One hired man at the arms dealer and the bistro from the start** - in the original a man of the store manager's
  waits in both shops of the first two jobs and attacks when you ask for the money (the user's play; the restaurant
  job's own text: "If all HELL breaks loose, remember to hide behind anything you can find and take COVER!").
  Neither the map setup nor the job scripts create him: the store manager hires him (0x494c40). Reborn hires the
  first one at the start and a new one a minute after he is gone (one man per business; the original's limit,
  business +0x7c, is never filled from the data files as far as found - MaxHoodlums is the most).
  Chapter 1 test: the muscle warns the capo, the store manager refuses, the gang fights him, then the extortion /
  take-over goes through.
* **Type names for the original scripts** - `character.gettype` gives the exe's names (table 0x6904dc:
  HOODLUMLEADER, FBIAGENT ...), so job 1 counts the muscle it subtracts from your kills ("You've been killin'
  INNOCENT people!" is not said for him).
* **The later jobs** load their enemies as the original does: T-Gun's family (18 men) comes from the map setup
  (`_mapsetup.lua`, setupAI), which Reborn runs; the jobs themselves (bossgraph: extort arms dealer, take over the
  restaurant, kill bouncer, take over the factory, the T-Gun missions) only point at them, or at civilians
  ("kill bouncer" picks complainers among the passers-by). Mainevent 2 adds Big Mamma to your group.

## User test 2026-11-03 (the side-by-side comparison is skipped - the user played both)

* **Guns pointed up or backwards** - Reborn put the barrel along the hand triangle's normal. The barrel runs along
  the triangle's arm edge and the grip down along its normal (checked on the hero's revolver, two pistols, the
  tommy gun and the hoodlum leader's shotgun).
* **Upgraded guns were invisible** - an animation names the weapon it shows (`weapon = HANDGUN`) and Reborn drew the
  gun only for exactly that weapon. Every weapon of the same kind (the attack state without its "2": scope and
  silencer versions, two pistols, the semi-automatic, the uzi) now shows in it.
* **Talking to Vincenzo** - as in the original: his new job opens when you talk to him - right click him (the cursor
  shows "talk"), your men walk to him and the dialog opens when one of them is there. Reports stay automatic: your
  capo coming back to him during a job reports, and Vincenzo's answer opens by itself. Nothing new to say: "%1 has
  nothing for you right now".
* **Balance note** - the full-damage chapter-1 autopilot (`PlayerDamageTaken = 1`) depends on the seed: seed 7 and 20
  lose (the hero dies in street fights with T-Gun's roaming men, out of medikits), seed 33 wins in 532 s; the
  standard test wins (487 s). The autopilot sends the capo into every fight; a careful player does not. To look at
  with the AI families (9.4).

## Finishing 9D (schedule 2026-11-05)

After 9D the order is G (graphics and animations), P (polish), then milestone 10 (README).

| # | What |
|---|---|
| 9D.8 | Secondary attack (F4 / F): the per-man toggle (Character+0x241, Lua usesecondaryweapon); sneaking for the stealthy types (0x4a3ca0, 0x4a1cb0, Stealth 0x4a3fd0) and how RevealStealth sees them; what it is for the heroes |
| 9D.9 | Explosives: blast radius and falloff for grenades, dynamite, the bazooka; the bomber's bomb times; gas spreads |
| 9D.10 | The characters' last features: businessman and lawyer boosts, BribeCost, the family henchman's motivation, WorkerReplacement |
| 9D.11 | Enemy ammunition outside the AI families; melee when close where the original does it; health bars only where the original shows them |
| 9D.12 (done) | Chapter 1 at full damage compared with the user's play; chapter 1's slow frames (95 %: 23.6 ms, a 1.3 s autosave stall) |
| 9D.13 (done) | The remaining sounds |

## 9D.8 Secondary attack and stealth (2026-11-05, done)

* **The toggle** - F4 or the function bar's fourth button (Shift+F4 now shows the helper layers), Lua
  `charactercmd.usesecondaryweapon(family, character)` (0x583b80, family command 0x1D; 0x1C turns it off). The
  button shows what the selected men use: "primaryattack" ([F4] Change to secondary attack), "secondaryattack"
  ([F4] Change to primary attack), "primary_slash_secondaryattack" ([F4] Change all to primary attack). With none
  on, all take it; otherwise all go back.
* **Who has one** (vfunc +0x94 0x44fda0, weapon getter +0x4c): Mario / the hero, Sonny and the Bomber - DYNAMITE;
  Angelo and Romano - GASGRENADE; Ninja and Super Ninja - NINJASAI. The switch (0x4ad9b0) changes the weapon and
  magazine; thrown weapons are drawn from the family's stock at the first throw, the primary weapon keeps its rounds.
* **Stealth** (Character+0x218, vfunc +0xa4 0x4ca610: StealthN; ninjas 0x4a3fd0: only with the sai): a man with
  stealth hides (0x4ca6c0 / 0x4cb540) as soon as no man of a hostile family sees him - Bomber, Thief, Assassin,
  Infiltrator and Fake cop always, ninjas with the sai on. Ninjas with the sai walk, they do not run (0x4a3ca0).
  Hidden, he is not chosen as a target and a man after him loses him; his own family sees him drawn darker (Reborn's
  sign), the others do not see him at all (not drawn, not on the minimap, not clickable). An attack or a hit shows
  him again (0x4ca5a0).
* **Revealing** (target search 0x4cc3d0): a hidden man is found only by a man with RevealStealthN (Bouncer 10/25/40,
  Super Bouncer, Goon / Goombah, the Chinese boss), each look with chance reveal / (stealth + reveal); the Bouncer
  says what he found (speech 43 Bomber, 44 Thief, 41 Infiltrator, 42 Ninja - type numbers 0x17 / 0x19 / 0x1a /
  0x20). The AI families' knowledge uses SeeStealthCharacterChance for hidden men (normal.ini 0.01). Not done:
  RevealStealth x 1.5 under Character+0x264 (what sets it is not found).
* **Saved**: Secondary, PrimaryWeapon, PrimaryAmmo, Hidden. Test: `[Test] Secondary = seconds`.
* Dynamite still flies like a bullet until 9D.9 gives it its blast.

## 9D.9 Explosives (2026-11-05, done)

* **What explodes** (0x4ab520 switches on the weapon type, 0x4cfca0 parses it: BULLET 0, BAZOOKA 1, DYNAMITE 2,
  CLUSTERBOMB 3, GRENADE 4, GASGRENADE 15): dynamite is thrown (class Dynamite, 0x4e5610), the bazooka fires a
  rocket (0x4e2170), grenades and cluster bombs a grenade (0x4e7a00). HANDGRENADE is not a type the exe knows - it
  parses as BULLET, so the Goombah's hand grenade stays a shot, as in the original.
* **The blast** (0x4e1c70, called when the thrown object lands): its own numbers, not the weapon's Damage -
  dynamite 800 at the centre, radius 4 m; rocket 200, 7 m; grenade 150, 6 m. Damage = (radius - distance) x damage /
  radius for everybody in the same building (or all outside) - Reborn: not behind a wall. His own family and its
  allies are hurt too, but without the thrower getting the blame or the experience (vfunc +0x30 instead of
  0x4aa910). The survivors are pushed away at 3 m/s (not in Reborn yet), cars are damaged (Reborn's cars have no
  damage).
* **Flight**: thrown 0.2 s per metre, at most the fuse (1.7 - 2.2 s, 0x4e56e0); the rocket 0.05 s per metre
  (0x4e2390). It aims at a point beside the target with the bullet's spread and flies over furniture; one that
  strays behind a wall lands at the target.
* **Seen and heard**: the weapon's model flies on its arc, the original's grenade explosion frames
  (data/effect_textures/grenade, 20 frames) flash, grenade.wav (dynamite, 0x4e5820) or bazooka_explo.wav.
  Civilians run, enemies near the thrower come looking.
* **The Bomber's time bomb** (part 2, modes/tactical/tactical_bombs.cpp; docs/formats.md "Time bombs"): right click a rival's
  business with a Bomber selected (Ctrl + right click: also one nobody owns; the cursor shows the original's
  placetimebomb icon) - he walks to the door, kneels (place_bomb) for PlaceBombTime (10 s), takes 10 explosives and
  leaves the nitro_bomb, which ticks for 10 s. Then the shop_explosion fire ball, explosion.wav and
  building_collapse.wav; everybody inside dies, the business is closed for good (Economy::Destroy: no owner, no
  extortion, no manager, customers or recruits) and the house stays a burnt-out shell (Renderer::SetRuins). A Bomber
  right clicking a bomb defuses it in DisarmBombTime (10 s). Saved games keep ticking bombs and ruins.
  [Test] Bomb = seconds[, x, z] runs it (docs/modding.md).
* **Not in the original**: the car bomb - its switch (Character+0x2BC) is never set. The push of a blast and the
  AI families' bombers: see 9D.11.

## 9D.10 The characters' last features (2026-11-08, done)

* **Income boost** (Businessman 0x4a2e80, Lawyer 0x4a69f0; [Specials] BoostRange 50, InOfficeBoost 0.3,
  InShopBoost 1.0): a business pays `int(pay x boost)` (0x48f808, building +0, 1.0 without them). A businessman or
  lawyer inside a business adds InShopBoost (+100 %: double); one sitting in office adds InOfficeBoost (+30 %) to
  every business of his family within BoostRange metres (0x4a3470, worked out every 20 ms). Reborn: right click on
  your safehouse with them selected (cursor "inoffice") - they take a seat inside; any new order stands them up. The
  business panel shows "Income boost +N%".
* **Bribing** (0x4a3250 / 0x4a3040; BribeCost 1000): right click on a civilian (CIVILIAN_MALE / CIVILIAN_FEMALE,
  cursor "bribe", text "Bribe civilian - Cost: $1000"): he walks up; the civilian stops for him with chance 0.9 +
  respect x 0.0001; within 5 m the family pays ("We're low on cash!" if it cannot) and the civilian is the family's
  eyes (Civilian+0x1D4): the map around him is uncovered and enemies near him show on the minimap; the original's
  bribe_civilian marker floats over him. The original uncovers VisualRange / 5 tiles - 255 m for civilians, the whole
  district - Reborn 30 m, the gangsters' sight. Saved with the game.
* **Motivation** (FAMILYHENCHMAN 0x4a5c00, MinMotivationInterval 30000 / MotivationDuration 10000): the order (0x4a5d10)
  sets a flag for 10 s at most every 30 s, but nothing in the exe reads it - it has no effect in the original, so
  Reborn has nothing to add.
* **WorkerReplacement** ([Properties], 0x4b4de0 -> type table +0xC8): who comes to work in a business - distiller and
  croupier a GUNMAN, dancer and prostitute a STREETGIRL, loan shark a BOUNCER, collector a COLLECTER (0x5773b0 /
  0x579200 send one when a work place is free). Reborn calls the nearest free civilian of that type, else one comes
  along the street.
* **Fixed on the way**: an AI family whose leader was refused asked the same business again every second (log of
  chapter 2: "Enforcer goes to extort the Garage" / "Garage refuses"); a refused business now waits 90 s.
* [Test] Bribe = seconds, Office = seconds (docs/modding.md).

## 9D.11 Cleaning up fights (2026-11-08, done)

* **Health bars** as in the original's screenshots (side by side 7 and 9): only over your selected men and over the
  man the mouse points at - no longer over everybody who fights (the "red wall" of a big street fight). Your selected
  men's stamina bar stays under theirs.
* **Ammunition** (0x4aaf60: a man of a family shoots from its stock, 0x4f0480 / 0x4f03b0; one without a family has
  no stock and shoots on): the rival families' men now pay from their family's stock like yours (before, only your
  family paid); men without a family keep endless bullets as in the original, but Reborn gives them only two
  magazines of explosives and gas (pools 4 and 5) - no endless dynamite or gas grenades ("Romano has no GASGRENADE
  left").
* **Melee**: the original never switches a gunman to his fists at close range (no such code, and the gunmen have no
  fist animations); melee is the weapon's own (FIST, bats, the ninjas', the Bouncer's FIST_STUN), which Reborn already
  does. New: a man with weapon NONE whose character has the HANDS state (the heroes: character.ini `[HANDS]
  weapon = FIST`, hero_0_punch.vta - the HUD calls it "Fist") now fights with his fists instead of not at all.
* **The blast's push** (0x4e1c70): survivors are thrown back at 3 m/s away from the centre, not through walls;
  how long the push lasts is not known yet (Reborn: 0.4 s, about 1.2 m).
* **AI bombers**: the original's AI families do not plant bombs - their only bomber rule is the ICM's "at most one
  thief or bomber" (0x5969d0); no manager or AI setting asks for a bomb. So Reborn adds none.

## 9D.12 Chapter 1 at full damage, slow frames (2026-11-09, done)

* **Slow frames** - a probe (core/frame_probe.h) names the parts of a frame over 100 ms in the test log
  ("slow frame: simulation 1453 ms (frame 1): economy 1426 ms ..."). Almost all of it was path finding
  (NavGrid::FindPath, half the CPU time of a chapter-1 run): the store managers, muscle and customers asking for
  paths into closed buildings searched the whole map each time, every search cleared two arrays of the whole grid,
  and the string pulling of a long path checked every later cell. Now the walkable cells' connected areas are kept
  (worked out again after the grid changes), so an unreachable goal fails at once; the search arrays are kept between
  searches; the string pulling looks 80 cells (50 m) ahead at most; the businesses' spots inside (customer spot,
  random spots) are checked with a flood fill from the door kept for the next candidate (NavGrid::ReachableWithin)
  instead of a path search each. Chapter 1 (130 s, alone on the test machine): simulation 6.2 -> 2.4 ms average,
  95 % 17.8 -> 4.8 ms, worst frame 1453 -> 58 ms (the first frame). Chapter 5: worst 2377 -> 124 ms, and the spikes
  every 60 s (200-260 ms, new muscle for the businesses) are gone. The probe also counts path searches per frame.
* **The autosave's stall** - after every save the save list was read again, each save file parsed whole (a conquest
  save is large); now only its [Save] header is read. The log says how long a save took ("saved ... (N ms with the
  save list)").
* **Difficulty** (0x4f3f74 -> family +0x1B0, used by the damage 0x4aa910): a family a person plays takes damage x
  [Logic] ArmorEasy / ArmorNormal / ArmorHard = 0.3 / 1.0 / 1.5 (the exe's defaults; no shipped ini sets them);
  every other family x 1.0. Reborn had 0.6 / 1.0 / 1.35 for you and 1.25 / 1.0 / 0.85 for the enemies - now the
  original's. Normal is unchanged.
* **Crates of the dead** (0x4ccc40, every character's death): with chance 0.4 / 0.2 / 0.1 (easy / normal / hard) a
  dead man leaves a crate (Ammo_box.mmo, 30 s) with one of the stocks 0-4: random x 40 / 35 / 25 / 20 / 7 + 5 bullets,
  dumdum bullets, explosive bullets, medikits or explosives. A right click on it ("pickupcrate") sends the nearest
  selected man; he takes it (Reborn: within 1.2 m) and the family gets it: "YOU GOT %d MEDKITS!" ... with reward.wav
  (0x4877b0). Not saved (it lies 30 s). The test autopilot fetches crates within 25 m.
* **Chapter 1 at full damage** - the autopilot still loses at normal difficulty: in the T-gun job ("Kill Jimmy's
  henchmen") its three men (hero, bouncer, a hired street girl) attack Jimmy's men head-on and die one after the
  other (377-429 s). With PlayerDamageTaken = 0.15 it wins (656 s). The damage formula now has every factor of the
  original (ArmorN, [Balancing] standing / sitting / fortifying, the family factor); what remains is how a person
  plays (cover, Vincenzo's men, picking fights) - the user's own chapter-1 play is the measure.

## 9D.13 The remaining sounds (2026-11-09, done)

* **Sounds in the world** - the original plays every sound through one manager (0x50a620: sample, kind, position,
  loop, cull). The FMOD listener stands on the ground where the camera looks (0x5bc4d0 -> 0x608c10); the samples
  are 3D with FMOD's defaults (minimum distance 1 m, rolloff 1: full volume within 1 m, then 1 / distance), except
  explosion.wav and bomb_tik.wav (minimum 30 m, 0x4edd40) and the 2D UI sounds (0x608f00). A sound with the cull
  flag is not started more than 20 m from the view (0x50a740, 20.0 at 0x66e788): shots, blows, cries, ricochets,
  grenades, speech, engines. Building explosions and their collapse are heard everywhere. The same sample does not
  start again within its kind's time (0x50a9a0, table at 0x50a450): attacks 0.1 s, UI 0.05 s, wrecks 1 s.
  Reborn: Audio::PlaySoundAt / StartLoop (audio/audio.h), World::PlaySoundAt; before, every shot was flat at the
  same volume and the voices faded linearly to 45 m.
* **Engines** (0x4e0000) - a car's loop runs while somebody drives or it still rolls: TOWNCAR towncar.wav, HUMVEE
  hummer.wav, VIPER, CHRYSLER, TRUCK and POLICE their own, the rest mini.wav (0x4df710). It plays at 22050 Hz
  standing and 44100 Hz at top speed (22050 - |speed| / top speed x -22050). When the engine stops:
  car_leave_last.wav (Reborn played it when the men got out). Reborn drops the loop of a car more than 30 m away and
  starts it again within 20 m (the original keeps it; at 30 m it is 1/30 loud).
* **Gas grenade** - gasgrenade.wav where it lands (0x4e7340). **Reload** - reload.wav when the reload button finds
  ammunition (0x42abf0, Launcher::PlayUISound(3)).
* **What the original does not play** (no reference in the exe): car_horn.wav, lock_pick.wav, the numbered variants
  (uzi2/3, derringer2, fist_hit2/3; semiauto2 and barrel2 belong to the 2x guns), bell.wav outside speech 38. car_enter.wav is
  not named either; Reborn keeps it for getting in.
* **Not yet** - doors (dooropening / doorclosing.wav, 0x5776e0 / 0x5788e0: Reborn has no doors that open), car
  crashes, skidding wheels and burning cars (car_crash1-3, car_wheels, fire, vehicle/explosion.wav: Reborn's cars
  neither collide nor take damage), the logo sounds of the intro (logo_slam, logofire, intro / outro_logo: with the
  intro in P), the Chief of Police's message (ui/police.wav, 0x49c970).
* **Test log** - "sound: N played, N too far, N too soon, N engines running ..." once a minute (counted without an
  audio device too).
