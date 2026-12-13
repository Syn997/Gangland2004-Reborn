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

Still open for W.1: a man inside the cop's own police station attacked at once, and a man in a car with the chance
wanted level x 0.0001 (Reborn's beat still skips men in cars). Test: `[Test] PoliceChase = seconds, x, z`
(docs/modding.md).

## W.2 The people in the streets

Reborn: the civilians and the traffic in `game/world/world.cpp` / `world_driving.cpp`, the panic and the witnesses in
`world_combat.cpp`, the numbers from `[Logic] NumCivilians` / `NumVehicles`.

To compare: how many walk at once and where (the level's 300 against what is on screen), what they do when shots
fall (event 20 at 0x48f412: who runs, how far, when they come back), who calls the police and how, the traffic's
reaction to shots and to your cars, civilians' cars parking and leaving, day and night.

## W.3 The businesses

Reborn: `game/economy/economy.cpp`, `modes/tactical/tactical_economy.cpp`, `game/economy/goods.cpp`.

Known "Reborn" rules:
* Reborn's pacing constants (economy.cpp "Reborn's pacing (not in the data files)")
* the muscle stops chasing 30 m from the door
* workers: one at a time, the nearest within reach (0x579200 calls a free prospect at once)
* the collector stands 1.5 s after a hit (Reborn has no hit state)
* the people leaving a taken-over business become ordinary passers-by (0x492e50)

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
fixed on its own. Already open from the review: 2.1 (the start soldiers of chapters 2 - 4), whether speech texts
show behind the pause menu.

## Order

W.1 and W.4 first (they decide how hard the chapters play: the wanted level and the rivals' growth), then W.3, then
W.2. After W the campaign review goes on with chapters 5 - 16 (Docks, Poor, Vegas) the same way as chapters 1 - 4.
