# Milestone P - polish (the open items of the bugs list, before free mode)

Started 2026-11-12. Each package is checked against the original (gangland.exe through Ghidra) where the original has
the behaviour, and marked Reborn's own where it does not.

| Package | What | State |
|---|---|---|
| P.1 | Men for hire wait at the tables of the business; their price shows only under the cursor (no more labels through closed roofs) | done 2026-11-12 |
| P.2 | Clicking a tall building picks the business on the ground behind its front wall: a ray test against the buildings as they are drawn | done 2026-11-12 |
| P.3 | Customers thin out over time (18 -> 10 within 90 s in the economy test): the original's shopping rule | done 2026-11-13 |
| P.4 | The store manager's dialog, the shop and the hire dialog pause the game; the deal dialog no longer closes when the men walk 6 m away | done 2026-11-16 |
| P.5 | Collection with the original's money carrier, who can be robbed | done 2026-11-16 |
| P.6 | The character info panel; recruitment on / off per business (the original's "Disable / Enable recruitment of %s") | done 2026-11-16 |
| P.7 | Hired men walk to a fight together (formation) instead of one by one | done 2026-11-16 |
| P.8 | The random event "cops come to Vincenzo" (8.8; free mode needs it) | done 2026-11-17 |
| P.9 | The proposal and the wedding as in the original (its dialog art; the capo in the church) | done 2026-11-17 |

## P.1 Men for hire at the tables (2026-11-12, done)

* **The original** (gangland.exe): a character activated for a business (`World::ActivateCharacter` 0x5bb2a0 with a
  Business) is placed somewhere in the city (`SetRandomPos`) and walks (0x4a95c0) to the business's spot - virtual
  slot 0x28 of every Business class (0x578850) answers the tile point (5, 2.5), turned with the building (0x510c30).
  The recruit types (GUNMAN, HENCHMAN, BOUNCER, STREETGIRL ...) have no chair animation (only bosses and heroes have
  IN_OFFICE, only civilians SIT_DOWN); men for hire stand. The price is the hover text "Hire %s - Cost: $%d"
  (0x47efd0, text 0x68905c) - there is no label over their heads, only the turning for_hire model.
* **Reborn before**: a man for hire appeared at a random walkable spot inside, standing anywhere, and Reborn wrote
  "FOR HIRE $..." over every one of them as a screen label - drawn over everything, so it showed through closed roofs.
* **Now**: each business knows its tables - the model's furniture layers `collision N` that are table high (tops 0.6
  - 0.95 m, Level::Tables), without the work places (the boss's desk, a counter, the store manager's desk: the
  `operate` / `workzone` layers and the counter) - and a place on every side of each. A man for hire comes in from the
  street door, walks to a free place (not next to somebody seated), turns to the table and waits there. Restaurants
  and speak-easies have 2 - 4 tables a part, i.e. 8 - 16 places. A part without tables keeps the old random spot.
* The price shows as the original's hover text next to the mouse, only for the man under the cursor (German:
  "%1 anheuern - Kosten: %2").

## P.2 Clicking the building you see (2026-11-12, done)

* **Before**: a click (the business panel), the cursor icons and orders that mean a building (plant a time bomb,
  "into the office" in your safehouse) used the point where the view ray meets the street - behind a tall house that
  is the ground behind its front wall, often another business or nothing.
* **Now** (BuildingVisibility::Pick, TacticalMode::PickAt / PickedBusiness): the view ray is tested against every
  building's box as it is drawn this frame - a closed building up to its top (the renderer's BuildingTops), a cut-away
  or open one up to its ground floor walls (3 m; its upper floors are hidden) - and the first box it enters is the
  building. A building that is no business picks nothing; where the ray meets no box, the street
  point decides as before.
* Checked with a grid of 17 clicks over Little Italy: 6 picks changed - upper walls of tall houses now pick that
  house instead of the business (or the empty street) behind them.
* Tests: `--click` now sends a whole click (button down and up), so world clicks select like a real mouse.

## P.3 Customers the original's way (2026-11-13, done)

* **Why they thinned out**: Reborn's own rule let a civilian walking within 7 m of a door go in with the business's
  CivilianEnterProbability, then think again only after 25 s. At the start every civilian was free to decide at once,
  so the first minute had a burst (26 in the movement scenario) that fell to a steady 12 - 16.
* **The original** (the civilian's update 0x48f440; the game runs in steps of 0x40 = 64 ms, 0x556664):
  * a civilian standing about decides anew with 2 % a step (his wish +0x18c is 0.98 after every choice);
  * he looks at up to 35 random businesses within 50 m of his home spot (+0x1a8, where he first stood) and takes the
    best of the first 4 that have room - a part takes at most 8 customers (0x57c190). The score is
    (workers + 1) x (1 - rand x 0.3) x CivilianEnterProbability / (rand x 8 + distance + 15); the back part is taken
    with its share of the two enter probabilities. No business: he strolls about his home;
  * inside he stays a step with 0.5 ^ (64 ms x 0.01 x factor / CivilianStayProbability): a half-life of stay x 100
    ms (stay 50: 5 s, 90: 9 s); every worker of the business halves the factor (+0x14, the same count production
    uses). When he leaves he goes straight on to his next business;
  * he pays every 5000 ms while inside (as before).
  * Not taken over: a business flag +0x70 that doubles the attraction and keeps customers longer (not identified;
    always off in Reborn), the chats of two civilians who meet, and civilians going home when the city has more than
    it wants.
* **Now** (Economy::UpdateCustomers / ChooseBusiness): exactly that rule. Movement scenario over 240 s: 44 41 31 32 44
  42 42 customers (before: 26 21 14 18 12 14 16) - no decline, the businesses busier; simulation time unchanged
  (1.94 ms average). Regression passes; the chapter 1 autopilot wins after 611 s (565 before: a different city around it).

## P.4 Dialogs pause the game (2026-11-16, done)

* **Why**: in the original the store manager's dialog, the weapon shop and the hire dialog stop the game until you
  answer (bugs list, from play of the original). Reborn ran on, and the deal dialog shut itself when the men stood
  more than 6 m from the store manager.
* **Now**: TacticalMode::DialogOpen() (deal, shop or hire dialog open) stops the world, the economy and world time;
  conquest also holds its scripts, families, jobs and game clock, a mission holds its clock and timer. The camera
  still moves; clicks into the world are swallowed while a dialog is open, so no orders are given meanwhile. The deal
  dialog closes only on its own buttons or when the store manager dies (the 6 m rule is gone).
* **Tests**: automated runs close a dialog after 6 s real time (nobody clicks); the shop test logs "world 4.0 s, real
  10.1 s" when it closes it - the world stood still for 6 s.

## P.5 The collector (2026-11-16, done)

* **The original** (all checked in gangland.exe):
  * the money carrier is the COLLECTER (type 0x3f, the type table 0x690388 / 0x69048c; data/characters/italian/
    collector with its CARRY_MONEY walk and weapon = SUITCASE). His class (0x4a7bf0) has the **Skimmer** ability
    (0x48dfe0 orders, 0x48e220 update, 0x48e980 dropping);
  * the business update (0x5776e0): a business that is owned or extorted, has money in its till, has no collector
    (+0xc0) and whose family has a safehouse (0x4f6520: a building of kind 1) calls a PROSPECT in from the street;
    World::RecruitWorker(COLLECTER, 0x5bb4d0) puts the collector in his place, makes him a family member and sends
    him to the business (order 7);
  * the Skimmer: at the business he empties the family's share of the till (0x577da0 / 0x577d40), walks it to the
    family's nearest safehouse (0x48e870), hands it over (a money popup for your family) and walks back - for good;
    the safehouse lost on the way: back to the business;
  * while he carries money he walks with the briefcase (state 0x15); anything else - hit, stunned, killed - and he
    drops a **MoneyBag** (class 0x4888c0, the briefcase model lying on its side 7.5 cm up, 0x488a40). On his feet
    again where it lies he takes it back (0.3 m); otherwise it is gone after 30 000 ms (0x488a10). Whoever picks it
    up (right click, order "pickupmoney") gets it all for his family: "You found $ %d!" and logo_slam2.wav
    (0x488b90). The business losing its family turns him back into a passer-by who walks off (0x577050);
  * the Burglar (the thief, 0x489ef0 / 0x48afc0) drops stolen money the same way - not taken over yet.
* **Reborn** (Economy::UpdateCollectors / CallCollector, World::DropMoney, TacticalMode::PickUpCrate):
  * exactly that loop for every family (yours and the AI's). The passer-by is a free townsman within 50 m (the
    original's PROSPECTs are not in characters.ini), called every 8 s like the workers; he walks to the door and
    becomes the collector there;
  * money bags are World crates with money: the briefcase on the ground, 30 s, the "pickupmoney" cursor and right
    click for your men wherever there is an economy; family members at the door still collect in person as before
    (collectors do not take part in that);
  * Reborn has no hit state: after a hit the collector stands 1.5 s, then takes the bag back if it lies within 1 m;
    killed or knocked out, it stays for the robbers;
  * saving: what a collector carries goes back into the till; collectors are called again after loading;
  * not done: the AI families do not go for bags yet (only your men pick them up); the 20 000 limit of the original
    (he delivers early) never matters since he always delivers.
* **Test** (movement map, the gang away from its restaurant, $5000 in the till): called at 7 s, takes $5000 at 12 s,
  brings it to the safehouse at 25 s. Hit at 18 s: drops it, stands, takes it back, delivers at 29 s. Killed at
  18 s: the bag lies, your hero fetches it - $5000 for the family. Regression passes; chapter 1 won after 586 s
  (collectors of both families run in the campaign).

## P.6 Character info window and recruitment on / off (2026-11-16, done)

* **The character info window** - the original (0x455370 / 0x455670): the health and experience bars under the
  selected man's portrait say "Health and Skill Level Progress. Left Click For Details."; a click opens the
  "XP PROGRESS" window (stats/top_window.png, middle_window.png, bottom_window.png - 600 wide, the close button
  preplay/profileview/profileclosewindow2.png): Health:, XP:, XP To Next Level:, then COMBAT LEVEL, LEADERSHIP LEVEL
  and BUSINESS LEVEL, each with a 60 x 7 bar per level (0x457fb0).
  **Reborn** (TacticalMode::DrawCharacterInfo): the same window and texts, read from the player's gangland.exe (a
  German copy shows EP-FORTSCHRITT, KAMPF-STUFE ...). Heroes show the three tables of game/families/leaders.h (6 levels
  each), everybody else his combat levels. A second click on the bars or the close button shuts it. Reborn's own:
  his name in the title bar and "Level n" at the end of a row.
* **Recruitment on / off** - the original's function bar for a business (0x428b20): an icon per recruit type of its
  tables with "Disable recruitment of %s" / "Enable recruitment of %s" and the "disabled" overlay
  (functionbar/overlays/disabled.png); the business keeps the switched-off types (0x579190).
  **Reborn**: a "Recruits" row in the business panel of a business you own or extort: the types' 32 x 32 icons,
  a click switches one off (dimmed, the red cross) or on, the original's help text at the bottom. Switched off,
  no man of that type comes to its tables and those waiting leave. Saved with the business (RecruitOff).
* **Tests**: [Test] CharInfo = 2 opens the hero's window (screenshot p6_character_info.png); [Test] RecruitOff =
  37, STREETGIRL: in 150 s only bouncers and henchmen came to the restaurant (p6_recruitment_off.png).

## P.7 Walking together (2026-11-16, done)

* **Why**: every man went his own way at his own speed - a bouncer (RunSpeed 350) fell 25 m behind a street girl
  (600) on a 60 m run, so they reached a fight one after the other.
* **The original**: no formation code was found in gangland.exe (no group movement in the command handler
  0x4ca6c0; the selection's men get the same order each). This is Reborn's own, as the bugs list asks.
* **Reborn** (TacticalMode::StartMarch / UpdateMarches, Agent::paceCap): a move or attack order to two or more men
  starts a march. Every frame the group goes at the pace of its slowest man (walking or running, wounded or
  tired - his speed now); who is more than 3 m ahead of the last man walks at a third of it until the group is
  together. They keep their places of the sunflower spiral at the goal. An attack: from 12 m of the target each
  fights on his own. Any new order to a man takes him out of his march.
* **Test** (movement map, HERO, BOUNCER, STREETGIRL, HENCHMAN running to 141,126): alone at most 25.2 m apart,
  arrived after 25.0 s; as a march at most 2.1 m apart, all together after 35.9 s.

## P.8 The Chief of Police (2026-11-17, done)

* **The original** (gangland.exe): the "random event" is the CHIEFOFPOLICE's daily round (his update 0x49c970):
  * every police station has its chief; World::SetSafeHousePoliceStationRelations (0x5be2c0) links the station to
    the nearest safehouse that has an owner;
  * between 16.9 and 17.3 o'clock he takes four cops (STREETCOP, FBIAGENT at a bigger station) to that safehouse
    and waits there 50 s. A family without a boss above it (Family+0x194 = NOBOSS) hears data/sound/ui/police.wav
    and "Chief of Police is waiting in your safehouse!", 20 s before the end "Chief of Police is getting
    impatient!" (the minimap shows him every 2 s);
  * one of its men in the same building talks to him (0x4bce40 / 0x4ba5b0): the NPC dialog "Chief Of Police",
    "Pay your 'taxes'", "Hello there you old Scoundrel! ... $3000 ...", "Here you are!" / "Forget it!". Paid
    (0x49ea90, 0x4f3d60): he goes home. Refused, not enough money, or nobody came in time: the family's wanted level
    +1000 (999) and the raid: 40 s in each building, then the family's extortion of it ends (0x574860) or he goes
    for its man in the office (+0x70); then the nearest next business of the family (0x49e8d0); home at the end;
  * under a boss (Vincenzo: ALL) he only comes, waits and goes - the screenshot of the cops at Vincenzo's.
* **Reborn** (modes/tactical/tactical_police.cpp): all of that with the original's texts and the NPC dialog (the chief's
  live portrait). The cops are street cops who follow him (they fight when attacked, and at wanted 999 go after
  your men). Reborn's own: one chief at a time per safehouse; his walk to an unreachable spot ends where he is.
  Not yet: the minimap alert, the FBI agents of bigger stations, a visit in a saved game, families of the
  computer paying.
* **Tests** (movement map, your family owns the restaurant and a safehouse, NOBOSS, [Test] ChiefVisit): refuse -
  wanted 999, his cops go after your men, the raid, back home; pay - $20000 -> $17000, he goes home; show - the
  dialog in German from the copy (p8_chief_of_police.png).

## P.9 Proposal and wedding as in the original (2026-11-17, done)

* **The proposal** - the original (FUN_00492620) uses its NPC dialog (0x4424b0 / 0x442b10 / 0x442950, the same as
  the boss's and the Chief of Police's): her live portrait, "Civilian Beauty", her wish with the price, "I'll buy
  it!" / "I'll pay!" and "Forget it baby!". **Reborn** now shows exactly that (it was a Reborn panel) and the game
  waits while it is open (like the other dialogs of P.4). Without the money: the original's "We're low on cash!".
* **The wedding** - the original (0x4bcc50) starts it only when the capo is in the church, in the priest's
  building within 4 m of him; it does not ask where the fiancee is - she walks to her place at the priest.
  **Reborn**: a right click on the priest from anywhere walks the capo into the church first ("To the church!",
  German "Zur Kirche!"); there the ceremony begins (both side by side, the BLESS, married if both are still at the
  priest at its end). The old Reborn rule "your fiancee must be with you" is gone.
* **Test** ([Test] Dynasty = 1, the original chapter map): the beauty's dialog (p9_proposal.png), engaged for
  $15900, into the church, blessed, married, the child, grown up - the whole chain as before.
