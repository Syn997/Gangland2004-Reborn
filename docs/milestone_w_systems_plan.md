# Milestone W - the game's systems, compared with the original (plan, 2026-12-13)

The campaign review of chapters 1 - 4 ([campaign_review.md](campaign_review.md)) found the chapters' scripts
complete: every chapter runs to its epilogue, the level files have no key Reborn misses, no script function is
missing. What it did not check is how the systems behave that no script drives: the police, the people in the
streets, the businesses and the rival families. Reborn built them in milestones 9 - Q from what was known then; where
the original's rule was not found, Reborn chose its own and marked it in the code ("Reborn: ..."). Milestone W goes
through them system by system against the original's code, as the review did for the news boys.

## Method (the same for every package)

1. **Inventory.** Every rule of the system in Reborn's code, as a table: what it does, the original's address if it
   has one, or "Reborn" if it is Reborn's own choice. The "Reborn" lines are the work list.
2. **The original.** For each "Reborn" line: the original's code (Ghidra), the data files, and where the code
   leaves it open, the player's sessions with the original (it can run beside Reborn).
3. **Fix** what differs; keep a Reborn rule only where the original has none (then say so in the code).
4. **Check** in an automated chapter run (`--trainer`, the log) and with screenshots; the player plays the package's
   chapter in both games at the end.
5. The package's table goes into this file (status per rule); the finding into campaign_review.md if a chapter
   showed it.

Small items go to agents in batches (their own worktrees); the main session reviews, merges, runs the regression and
commits. Packages that change a whole behaviour stay in the main session.

## W.1 The police

Reborn: `game/world/world_police.cpp` (street cops, the wanted level), `modes/tactical/tactical_police.cpp` (the
Chief of Police's visits).

Known "Reborn" rules:
* the wanted level falls by 1 a second - settled: the original never lowers it (only AddWanted 0x4f6320's +20 /
  +1000 change Family+0x160; no shipped script calls setwantedlevel; paying the chief, 0x4f3d60, only takes the
  money). The cops' "losing interest" the user saw is the cop's give-up rule (0x4a07b8, done). The slow fall stays
  as a Reborn extra by the user's choice (2026-12-13)
* a pair of street cops per police station - the number per station (mPoliceStationID / mFollowCopID) is not known
* (fixed 2026-12-13, see the table below) a cop's tick was taken as 0.1 s (the beat: every 45 - 52 ticks) - the original's world tick is a fixed 64 ms
  (timer 0x6aff88 set to 0x40 at 0x5ba1c8 / 0x556664; 0x4efb80 runs a tick after 64 ms x the game speed; every
  character's update 0x4ac8e0 once per tick from 0x5bc081), so the beat is about 2.9 - 3.4 s, not 4.5 - 5.2 s. Every
  other "N ticks" rule Reborn took as 0.1 s needs the same correction (search the code for kTick)
* his partner joins in when he is free (0x49fae0 only names the first cop)
* the chief's escort is always street cops - the original sends FBI agents when the station's value +0xc8 is above 5
  (what that value counts is not known)
* one chief at a time
* the FBI after the sixth dead cop: the original counts per station, Reborn all stations together

Done (2026-12-13):

| Rule | The original's code | Reborn before | Now |
| --- | --- | --- | --- |
| The world tick | 64 ms of game time | a cop's tick taken as 0.1 s | 0.064 s (`kTick`, world_police.cpp) |
| The beat: every 45 + rand(0..7) ticks a look at the families' men within 4 tiles | StreetCop update 0x4a0d10, at 0x4a0f0a | every 4.5 - 5.2 s | every 2.88 - 3.33 s (the first look of a new cop within 0 - 2.88 s) |
| The chase: where and when he last saw his man, updated while he has a line of sight | state machine 0x4a02a0, attack state 0x4a07b8 (+0x1B8 target, +0x1C0 spot, +0x1C8 tick, sight 0x50df60) | an ordered attack: he followed the man until one of them was down | kept per cop (`Agent::chaseSpot` / `chaseSeenAt`); "seen" is his VisualRange and the walk grid's line of sight (Reborn); not seeing him, he walks to the spot (Reborn) |
| He gives up: not seen for 300 ticks | 0x4a07b8 -> 0x4a09f6 | never | after 19.2 s; log "police: <cop> gives up on <man> (not seen 19 s)" |
| He gives up: within 1 m of the last-seen spot and the man more than 10 m from it | 0x4a07b8 -> 0x4a09f6 | never | the same; log "... (lost him)" |
| A dead man | 0x4a07b8 | dropped (UpdateCombat) | the same |

W.1b facts (main session, 2026-12-13, StreetCop beat 0x4a0f0a - 0x4a10de): a cop whose area is of kind 9 (+0x1c,
0x572fc0; Reborn reads it as the police station - the hit also alerts the cop's station) attacks a family man in
that same area at once, no chance (0x4a1159 -> 0x49f9f0) and alerts his station (0x57d080: at most every 30000 ms,
every living cop of the station not in state 4 goes to state 3, +0x1cc). Cars in the beat area (list +0x18) with a
driver of a family: chance wanted x 0.0001 (0x670580), the men on foot wanted x 0.0005 (0x6703f0).
W.1b, done (2026-12-13): the cops in their station and the men in cars (world_police.cpp).
* A cop standing in a police station (the economy's PoliceStation businesses, `World::policeStationAt`) attacks a
  family's man (any CombatFamily, alive, on foot) in the same station at once, no chance, and alerts his station
  (`World::AlertStation`): at most every 30 s per station, every living cop of the station who is not after somebody
  goes after the same man. Logs "police: <cop> finds <man> (family N) in the police station S" and "police: station S
  alerted - N more cops go after <man>".
* The beat: a car with a driver of a family in the beat area is suspected with the chance wanted x 0.0001 (log
  "police: <cop> suspects the driver <man>"), the men on foot keep x 0.0005. The cop goes after the driver.
* Reborn's choices: a cop's station is the one he spawned at (`Agent::policeStation`, the economy's business index),
  else the one he first stands in; any police station counts for the attack, the alarm goes to his own; "at once" is
  a look every world tick (64 ms) while he stands in a station and is after nobody, at the men within 40 m who are in
  the same station; "state 3" is read as "goes after the man" (PoliceEngage); only the driver of a car is looked at
  (the passengers not); a cop after a man in a car runs after it on foot and shoots at the car (World::UpdateCombat's
  car target, an ordered attack), and gives up by the 19 s / lost-him rules. Without an economy there are no stations.
* Tests: `[Test] PoliceChase = seconds, x, z`, `[Test] StationAlarm = seconds` (docs/modding.md).

## W.2 The people in the streets

Reborn: the civilians and the traffic in `game/world/world.cpp` / `world_driving.cpp`, the panic and the witnesses in
`world_combat.cpp`, the numbers from `[Logic] NumCivilians` / `NumVehicles`.

Research (main session, 2026-12-13):
* The start (0x5be550): `[Logic] NumCivilians` (default: map width x height / 4) x a day curve - 50, 75, 95, 100, 75,
  65 % for the six 4-hour slots of the day, blended between the slots - x 0.01 people (World::ActivateCivilian
  0x5bb5e0 each), then one ActivateCharacter type 0x25 per 10 of them (which type is open).
* ActivateCivilian (0x5bb5e0): random >= 0.2 - 80 % - a PROSPECT (type 0x32: the townsman's model, constructor
  0x496d10 on the civilian base with look 0x30); else random < 0.63 an ordinary civilian (25 % female), else a
  Civilian Beauty (1/3 each look). So most people in the streets are men for hire.
* The prospect's hidden type (0x497600, "random prospect chosen"): weights 11 each for the types 0, 1, 2, 3 (GUNMAN,
  HENCHMAN, BOUNCER, STREETGIRL) and 0x3f (the type that becomes a business's COLLECTER, 0x57792f), plus, for each
  business near the spot, the Attraction of its Recruit1..3 types (0x577c40) that are allowed (0x578870).
* The prospect thinks like a civilian (0x48f440 at the end of 0x4970b0): he walks, goes into businesses as a customer
  and pays. Inside a part with room (0x578e20 / 0x578f60, TableRecruitSize) he takes a table; in a business with an
  owner or extortioner he offers himself to that family's boss (speech 37, 0x49725b). Hired or won by a hit he
  becomes his hidden type on the spot (0x497a65: a new character of that type, the prospect goes). Workers and
  collectors are called from them (W.3). A free one of type 0-2 may offer himself at a family's place (W.3c; the
  minimap has data/user_interface/minimap/prospect_notice.png).
* Hit to hire (W.4b) is the prospect's take-damage: in the original it works on every prospect in the street, not
  only on the men at the tables.
* Reborn today: plain townspeople (World::SpawnCivilians, the scenario's [Units] Civilians), beauties 7.4 % (= 20 % x
  37 %, as the original), a new man for hire seated every 20 s, workers / collectors called from townsmen within
  50 m. W.2a turns 80 % of the street people into prospects and lets the tables, workers and hit to hire use them.

W.2a, done (2026-12-13): the prospects.
* People at the start: the scenario's Civilians (= `[Logic] NumCivilians` for the original's maps) x the day curve of
  the start hour x 0.01 (`TacticalMode::StreetPeople`); chapter 1 (300, 10:00) has 293. Of them 80 % prospects,
  12.6 % the scenario's civilian types as before, 7.4 % beauties (`SpawnBeauties`, now of the same 293).
* A prospect is a CIVILIAN_MALE with `Agent::prospectType`, the hidden type picked by `Economy::PickProspectType`
  (0x497600). He shops like a townsman; a customer in a part with room at the tables of a family that hires
  (`SetHires`) whose hidden type is one of the part's Recruit1..3 and switched on there (`RecruitOn`) takes a table place (`Economy::UpdateRecruits`;
  the "new man every 20 s" is gone). Hired (your dialog, `HireOne`, `AiHire`) or won by a hit he becomes his hidden
  type on the spot (`Economy::TakeHired` -> `World::ConvertProspect`, 0x497a65); the price, the hire dialog and the
  leader-room checks use the hidden type (`World::HireType`). Hit to hire works on every prospect, in the street too.
  Not when a car hits him. On the player's wish (2026-12-22, unlike the original's townsman) a prospect shows his hidden
  type's model from the start (`World::SetLook`) and keeps its clothes when he is hired.
  Changed on the player's wish (2026-12-22): only the men in the restaurants and bars can be hired. 10 % of the people
  (`Economy::kProspectShare`, the original 80 %) are prospects; each makes for the nearest free table within 200 m that
  hires his type (`Economy::ChooseTable`), and a new one comes to the street when they get too few (`CrowdArrive`; the men
  at the tables do not count as street people). Hit to hire only works in a business part with recruits and tables
  (`Economy::HirableHere`), for your family and the computer's. 200 s runs fill as many table places as before
  (chapter 1: 7, before 4; chapter 6: 3, before 0; a skirmish: 9 and 9).
* Workers and collectors: the nearest free prospect of the wanted hidden type anywhere in the city first
  (`Economy::NearestProspect`; COLLECTER, a worker type's WorkerReplacement), else Reborn's old call.
* Reborn's choices: prospects only in scenarios with the economy and recruiting; the day curve only for the original's
  maps (Reborn's own scenarios keep their count); the curve blended by (hour - 4 x slot) / 4; "at the level start every
  business" counts for the hidden type (all prospects spawn at the start; Reborn adds none later, so they get fewer as
  they are hired - the original's ActivateCivilian during play: W.2b); the table place needs the type in the part's
  Recruit1..3 list (and as before a part with tables and recruits); no free table place: a
  spot inside as before; a hit hire joins after the agents' update (the conversion spawns); a worker without a
  WorkerReplacement looks for a prospect of the worker type itself; a called prospect has 60 s + 1 s a metre to come.
  The hidden types come from the businesses' Recruit lists, so a few prospects of chapter 1 are STOREMANAGERs.
* Test: `[Test] Prospects = seconds` (street mix, the table places of the next minute, a hit on the nearest street
  prospect until he joins).

During play (main session, 2026-12-13): every world tick (0x5bc0a0) target = NumCivilians x day curve(hour) x 0.01
(0x5bdc90); with the chance (target - count) / count one more person comes (ActivateCivilian, the 80 % mix) at a
queued spot (World +0x64) or a random one. A civilian or prospect too many (0x48fa2f) walks into the nearest
building with the chance (count - target) / count and is gone (+0x1cc). So the crowd follows the day and the men
for hire never run out: W.2b. W.3c: Reborn's favour (Q.7) is the original's prospect offer; it should take a street
prospect and make him his hidden type when he joins.

W.2b, done (2026-12-13): the crowd follows the day (`modes/tactical/tactical_crowd.cpp`).
* Every world tick (64 ms of game time) the target is `[Units] Civilians` (NumCivilians) x the day curve of the hour
  (`TacticalMode::DayCurvePercent`, the start's curve) x 0.01; with the chance (target - count) / count one more person
  comes, with (count - target) / count one person too many walks to the nearest building door and is removed there
  (his door is queued: the next new person comes out of it).
* Reborn's choices: only with prospects (economy + recruiting) on the original's maps; the crowd is the townspeople
  and prospects spawned at the start or by it (mission and other civilians are never touched), alive, on foot,
  customers inside and men at the tables included (left out, chapter 1's crowd would grow by about a hundred at once),
  not the favour's man; only those not stationary are ever sent away; the target loses
  the beauties' 7.4 % (as the start); the beauties keep their start number - a new person is a prospect with 80 / 92.6 %
  (his hidden type for his spot, within 50 m), else a townsman of the scenario's civilian types; "too many" is tried
  once a tick for the whole crowd and sends one person, picked at random among the free ones; people on their way in
  count as gone; a free person is nobody's target, not fleeing, unhurt, never attacked, not bribed, no contract on him,
  not in a dialog / info window / test, not about to join by a hit; who stops being free on his way stays; the door
  queue keeps the last 16; with none, a random pavement spot the camera does not show, else any; the door is the
  nearest of all the map's buildings (Level::BuildingEntrance), he is in within 1.5 m, not there after 90 s he stays.
  Removed people stay in the world's list as removed (as every Remove).
* Test: `[Test] Crowd = seconds` (the clock to 20 h, 12 game hours in 3 minutes, target and count every 30 s).

Panic (main session, 2026-12-13): W.2c.
* The alarm 0x4aa710 (character, kind, radius in m) goes round the character over the grid (0x50dcf0) and calls
  vtable +0x34 of every living character in the cells of the same area (+0x1c) - not through walls into another
  area. Senders: the attack 0x4ab6b0 (kind 2, 20 m at 0x4ab7ee; kind 1, 10 m at 0x4abc7f / 0x4abd36 / 0x4abe79;
  25 m at 0x4abb69), 0x48d3cc (kind 1, 10 m), an explosion 0x4e1cab (kind 2, radius x 5).
* The civilians' +0x34 (0x48f220; the news boy's directly, others through 0x4925e0 / 0x497070 unless busy): a coin
  (0x4f0260 & 1) decides. Run: the spot 20 m away from the alarm (0x66e788) plus a random offset of +-r/2 on each
  axis, r = 20, 25 ... 45 until the spot lies in another area that is not of kind 1; he runs there (0x4a95c0,
  speed 5). Stay: he screams (speech event 20, 0x48f412) and stands in fear: 2 s (state 0xB), 10 s (state 3),
  2 s (state 0xC), then he is calm again (0x48f51d); he does not panic again meanwhile (+0x1d0).
* Reborn (World::ScareCivilians): every civilian in the radius (shots 20 m, explosions 40 / 30 m, cars 20 / 30 m)
  runs 25 m and screams, whatever the walls. W.2c: the same area only, the coin, the original's spot and the
  14 s of fear for those who stay; radii as above (the cars' scare has no counterpart found yet - kept).
* W.2c, done: World::ScareCivilians(noise, radius) returns a PanicCount. The area is World::BuildingTileAt (the
  building on the 5 m tile, -1 the street; without building tiles everything is one area); "outside any building"
  is BuildingTileAt == -1, and the run spot must also be walkable (else the last one tried, NearestWalkable).
  Run: silent, MoveTo running (kShortWalkNodes). Stay: speech::kPanic, path cleared, stands up from a chair, plays
  idle for the 14 s (no fear animation in the data). Agent::panicUntil = Clock() + 14 s either way; `fleeing` stays
  true until then (a runner: until he has also arrived), so the economy keeps skipping him; World::Panicking. Not
  saved: a loaded game starts calm. Radii: shots 20 m, melee 10 m (new), World::Explode blast radius x 5 (at least
  20 m); the building blast 40 m, the burning car 20 m and the exploding car 30 m kept (Reborn's). Test:
  `[Test] Panic = seconds`.

Who calls the police (main session, 2026-12-13): nobody in the original. A civilian hurt sets the family's wanted
level to 1000 at once (0x49c250), shot at +20 (0x49c380); the cops on the beat then attack with wanted x 0.0005 per
look (W.1). Reborn's "cops who see a civilian hurt step in" and his line 55 stay a Reborn extra (formats.md, police).

Talking (main session, 2026-12-13): W.2d. Civilians who pass each other stop and talk for a while.
The original:
- A civilian looks for a partner only when all of these hold:
  - he is walking along a path;
  - he is not talking;
  - he is not running from a panic;
  - the clock has passed his nextTalkCheck;
  - more than 10 s have passed since his last talk ended.
- Each such look rolls a random number; only a roll above 0.98 searches (a 2 % chance). Whether it searched or not,
  the next look is 30 + random(0..15) s later.
- The partner is another character nearby. He must be alive and not busy, also walking a path, and not talking. The
  first one found is taken.
- When a talk starts, both get:
  - talkTarget = the other;
  - talkEnd = now + 5 s + random(0..5 s), the same for both;
  - preTalkDestination = where his walk was heading.
  Then both walk (not run) to the midpoint of their two positions.
- Every tick while talkTarget is set:
  - The talk ends at once if the partner is gone, dead or busy, no longer has him as target, or talkEnd has passed.
  - While not yet talking and within 1.5 m of the partner, he stops, turns to face the partner and starts talking.
  - While talking and farther than 1.5 m, the talk ends.
- They say nothing, and the data has no talk animation, so they stand in idle facing each other.
- When the talk ends, talkTarget is cleared and he walks on to preTalkDestination. A panic scare also ends the talk.
Reborn (W.2d):
- Fields: Agent::talkTarget (an agent id, 0 = none), talkEnd, nextTalkCheck (in World's clock), preTalkDestination
  (Vec3), and talking (bool, true once they stand face to face).
- World::UpdateCivilianTalk runs from the civilian branch of the agent update.
- Who may talk (World::TalkBlocker):
  - Team::Civilian, alive, on foot (not in a vehicle), moving along a path;
  - not stationary, not fleeing or Panicking, no targetId, not in a dialog or info window (TacticalMode's
    World::talkAllowed);
  - no one-shot animation playing, not bribed or about to join;
  - mission civilians included.
- ScareCivilians and any attack on either one end the talk for both, and the partner goes on his way too.
- While talking, the wander timer does not send him off. He stands in idle, not idle_window, so window shopping must
  not take over while talking. The economy does not pick a talker as a customer (he is not standing about).
- Not saved: a loaded game starts with no talks.
- Reborn's choice, because the user asked for more talks:
  - the chance is a World tuning value `talkChance`, default 0.10 (the scenario's `[Units] TalkChance`);
  - the partner may stand anywhere within 6 m, not only on the same 5 m tile (World::BuildingTileAt's tile);
  - the rest stays as in the original: 30-45 s between looks, a 10 s rest after a talk, talks of 5-10 s.
- Further Reborn details (implementation): the partner must be in sight (NavGrid::LineOfSight, not through a wall,
  which the original's single tile gave for free); a meeting point in the road is not taken (no talk then); a talk
  ends at 2 m apart instead of 1.5 m, so the last step or a passer-by's nudge does not end it at once; the economy's
  workers and collectors on their errands, cops and muscle do not talk; arriving at the meeting point is not an
  arrival for the game mode (World::onArrive).
- Test: `[Test] Talk = seconds` (tactical_test.cpp): talkChance 1 for 90 s; each talk's start (the two ids, the
  distance), the men standing face to face (distance, how well they face each other) and its end (why, how long),
  then the summary (started, ended, longest).

Leads for a later pass: the civilian class (field names at 0x689cd4 - 0x689e00, update 0x48f440) keeps mTalkTarget /
mNextTalkCheck / mTalkEnd ("Civilian/Talk": civilians stop and talk to each other), mLastDeadTime /
mLastDeadWatchTile (they react to dead bodies), mIdleProbability, mHomeSpot / mBackBuilding, mDeactivating /
mNextDeactivateCheck (W.2b's leaving). The talking is W.2d (above).

The dead-body watch (main session, 2026-12-13): not in the shipped game. mLastDeadWatchTile (+0x190, a tile x, z)
and mLastDeadTime (+0x198) are only set by the constructor (0x48ee30: -1, -1 and 0) and written / read by the save
code (0x48ebd0, 0x490b91); nothing in the civilian class (0x48e000 - 0x4917ff) uses them. Reborn adds nothing.

The traffic and shots (main session, 2026-12-13): no reaction found. A shot sends only the alarm 0x4aa710
(0x4ab7ee), which reaches the living characters in the grid's lists (vtable +0x34); cars are not characters, the
forwarding handlers (0x4925e0, 0x497070 the priest's) belong to people on foot, and the cars save no fields of their
own. Traffic drives on; Reborn keeps its scare of people near a burning (20 m) or exploding (30 m) car.

The cops and the wives (main session, 2026-12-13): the beat (0x4a0fb1) and the station check (0x4a1159, in the
same loop) look only at family characters of kind 1 (0x4c9b90: the leaders, with experience) and 2 (0x4d08c0: the
men); kind 0 (0x4a82d0, "BloodFamily": the wife and the children) is never suspected - the +0x1a8 the base
constructor 0x4bf500 gets. Reborn's cops shot the rival families' wives (chapters 5 and 8); fixed (world_police.cpp
BloodFamily: SPOUSE, BOYLAWYER, GIRLSEDUCTRESS, BOYENFORCER).

The AI's extortion loop (main session, 2026-12-13): a family's leader went to a business it could not extort (no
money made: one of two "Arms Dealer / Gambling Den" in chapter 8), it "agreed", nothing changed, and the next
round sent him again - 1147 times in 25 minutes. The want list now skips a business CanExtort refuses, and a deal
that comes to nothing waits kRefusedRetrySeconds (8 answers in 10 minutes after the fix).

Still to compare: the traffic's reaction to your cars, civilians' cars parking and leaving.

## W.3 The businesses

Reborn: `game/economy/economy.cpp`, `modes/tactical/tactical_economy.cpp`, `game/economy/goods.cpp`.

Known "Reborn" rules:
* Reborn's pacing constants (economy.cpp "Reborn's pacing (not in the data files)")
* the muscle stops chasing 30 m from the door
* workers: one at a time - a prospect of the wanted type anywhere (W.2a), else the nearest within reach (0x579200
  calls a free prospect at once)
* the collector stands 1.5 s after a hit (Reborn has no hit state)
* the people leaving a taken-over business become ordinary passers-by (0x492e50)

Research (main session, 2026-12-13):
* The store manager (area update 0x574a40, every world tick from 0x5bc17c): a business (not a safehouse) without its
  store manager (0x5784f0) gets him back when random > 0.997 (0x6732c0) - about 21 s on average - and at once in the
  first two ticks; `[Logic] NoStoreManagers` turns it off. A church (business kind 4 of the list at 0x690b68,
  safehouse = 1 is the kind the first test skips) whose manager type is 0x2b / 0x2c uses 0.999 (about 64 s; Reborn:
  every church). Reborn waited a fixed 120 s: W.3a, done.
* The collector (+0xc0 of the business): when he dies or is removed (0x4a7d40 -> 0x577010) the next one is called
  40000 ms later (+0x28, read at 0x5777bf). Reborn called the next one within 8 s: W.3b, done.
* Workers and collectors come from the men for hire (PROSPECT 0x32, a hidden grow-into type +0x8c): 0x579200 runs
  every 32 ms and sends the nearest free one of the wanted type in the whole city (no reach). The men at the tables
  are prospects too: they walk in like customers and sit down when the part has room (0x4970b0 -> 0x578e20 /
  0x578f60, TableRecruitSize). Reborn called townsmen within 50 m and seated a new man for hire every 20 s - since
  W.2a the prospects come first (anywhere) and the tables fill from the prospects who shop there.
* A free prospect may also offer himself to a family (0x497282: random < 0.001 per think, the nearest family place
  0x572b50 whose family has no pending man +0xc8): he walks there and waits (state 1); family command 0x2c takes him
  (state 3, 160 s to join) or sends him off (0x497d70). W.3c, done (2026-12-13): Reborn's favour (Q.7) takes a free
  street prospect of the hidden types GUNMAN, HENCHMAN, BOUNCER (0x497282's types 0 - 2) within 40 m of one of your
  businesses first (a way to your safehouse door, up to 5 picks), and when the favour is done he joins as his hidden
  type (`Economy::TakeHired` -> `World::ConvertProspect`, 0x497a65). Without prospects the old way stays: a man at your
  tables who has the line, else a passer-by who becomes a GUNMAN. Reborn: the favour's own timing (every 60 s a 35 %
  chance) stays instead of 0x497282's 0.001 per think and the family's pending man.

To compare as well: extortion and takeover step by step (the store manager's answers, the muscle's warning and
attack), the income and when it is paid, the businesses' own production (ICM simulator), what a business costs and
gives per kind.

## W.4 The rival families

Reborn: `modes/conquest/conquest_ai.cpp` (on the original's AI settings: `[AIPlayers]`, PlayerN_Modifiers,
CapoPassive, RecruitLimit, Exploration*).

Known "Reborn" rules:
* W.4a done: hiring is the original's Recruiting task (a leader walks to a man for hire and pays his RecruitCost;
  the free man every 30 s is gone). Reborn's parts: a computer family hires only at the tables of businesses it
  owns or extorts (the tables of every owned or extorted business now fill, not only yours; only yours offer
  their men to you, speech 37); the need weighs less per man of the type it has (need x RecruitScale /
  (1 + men of the type)); one Recruiting task per type at a time; the free leaders go to the most urgent of
  TakingBiz and Recruiting first; the only money plan held back is a take-over under way (its price)
* W.4b done: hit to hire for every family (World::onHitForHire: TacticalMode::HitForHire for yours,
  ConquestMode::AiHitForHire for the computer families); a man won so does not count as a hurt civilian
* the money test for "wealthy" is Reborn's reading
* a refused extortion is not tried again at once; a task that ends is not asked again every second
* the capo leaves the fight to his men and sends one of them to the counter
* money bags: within 25 m, the nearest man, one bag at a time

Research so far (main session, 2026-12-13):
* UnitManager (0x59c080) hires nobody itself: it sets a need per man type (its settings x a factor) and sets the factor
  to 0 when the family has [AIPlayers] RecruitLimit x UnitManager RecruitLimit men (0x4f3f40) or its leaders cannot
  command another (0x4f6960).
* FamilyManager (0x5937e0) turns each need > 0 into a leader task "Recruiting" (task 2 of Idling, TakingBiz,
  Recruiting, Mating, IdlingInSafehouse, InOffice; table 0x697e28) with the priority need x RecruitScale
  (0x593cea - 0x593d0b).
* The Recruiting task (0x594115): the leader looks at the men for hire (type 0x32, PROSPECT: constructor 0x496d10,
  think 0x4970b0) in his family's places; one counts when he is alive, nobody's (+0x154 = 0), of a type the task
  wants, the leader can reach him (vtable +0xAC), the family's leaders can command another (0x4f6960) and the
  money test 0x59b5c0 passes: RecruitCost <= money (0x4f3d30) - the money other plans of the same or a higher
  priority hold back (FamilyManager +0x1c8). Then the leader is sent to him (character command 1, builder 0x56dcc0).
* The hire itself is the player's way (0x4bbfea -> 0x4bc0ee): can the family pay RecruitCost (0x4f3d40)? It pays
  (0x497a00 -> 0x4f3d60), the man becomes his hidden type on the spot (0x5bb2a0), joins the family (0x4f3000) and
  the recruiter's command (0x4f6800 / 0x4f68b0 for specialists) and says line 38 (0x26). RecruitCost: unit
  properties (0x4b518c, default 1000; data/text/characterproperties: gunman 10000, henchman 12000, bouncer 8000,
  prostitute 2500). So a computer family pays for every man - with MinMoney ($1500) alone it hires nobody; its
  businesses pay for its men.
* Other paid ways (all 0x497a00 with pay = 1): family commands 0x24 / 0x25 (a debug key, 0x570f9b) and area
  command 7 (0x574772 -> 0x578d30: the first man for hire of a type in an area). Family command 0x2c confirms a
  pending man (+0xc8): state 3 and 160 s to join (0x4f4dbf); 0x497d70 drops an offer, e.g. when the area is lost
  (0x577b21).
* Hit to hire (0x4978f0, the man for hire's take-damage, vtable +0x38): a man of a family who hits him wins him
  for nothing with the chance damage x 0.007 (random 0..1 at 0x4f02b0) when that family's leaders can command
  another (specialists: 0x4f6840); the hitter learns the man's hit points (vtable +0x60), the family's count of
  men recruited goes up (0x5aad90). Reborn: done (W.4b).
* Family command 0x30 (sent only by 0x56e950, handled at 0x4f5dae) is a family transaction: spend an amount from a
  resource account (0x507810: fails without enough), optionally recruit a man type at the family's first SAFEHOUSE
  (World::RecruitCharacter 0x5bb460), optionally add money, optionally capo XP. Its senders: MoneyManager (0x59b4f0,
  every 2009 ms below MinMoney: + MinMoney), the capo's XP per second (0x5937e0, every 1000 ms), the ammunition
  manager (0x58d650) and the ICM simulator (0x5969d0: every 50 s a weighted pick from
  data/text/icmsimulator/multiplayer.ini - Type, Chance, ResourceCost, ResourceType, MoneyGained; types 0x17 / 0x19
  at most 2). None of them hires the ordinary men: Reborn's free man every 30 s has no counterpart there.

To compare as well: when a family attacks you and with how many, what it extorts and takes over first, how
CapoPassive and the modifiers change that, what it does when its boss is under attack.

## W.5 Leftovers and the player's notes

What the player notices while playing chapters 1 - 4 in both games goes here first and is sorted into W.1 - W.4 or
fixed on its own. From the review: 2.1 (the start soldiers of chapters 2 - 4) is the original's own setup script
(include/setuplib logs through mm.cdebug when family.canaddmember says no; the original's check 0x586e50 -> 0x4f6960
is Reborn's), so it stays. The men's speech texts showed through the pause menu's dimming: they are not drawn while
it is open (GameContext::menuOpen).

## Order

W.1 and W.4 first (they decide how hard the chapters play: the wanted level and the rivals' growth), then W.3, then
W.2. After W the campaign review goes on with chapters 5 - 16 (Docks, Poor, Vegas) the same way as chapters 1 - 4.
