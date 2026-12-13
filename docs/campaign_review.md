# Campaign review: original vs Reborn

Chapter by chapter, what the original does and Reborn does not (or does differently). Started 2026-12-13, after
milestone T.

## Method

* **Script flow:** each chapter runs automated with the autopilot and `--trainer` (your men take no damage, the
  others three times as much), so the run tests the chapter's scripts and not how well the autopilot fights. The log
  shows the boss's jobs, the dialogs, the news and the chapter's end.
* **Systems:** what the chapter's scripts do not drive (news boys, police, civilians, businesses ...) is checked
  against the original's code (Ghidra) and against the player's own sessions with both games.
* Each finding: what the original does (with the address), what Reborn did, the fix and its commit.

## Chapter 1: Little Italy, "Meeting Vincenzo"

Automated with `--trainer`: won after 429 s. Jobs of the boss graph "Original Missions" (7 jobs, a random path):
Extort armsdealer (mission1), Take over restaurant (mission2_1), First T-gun mission (mission3_3), Main mission
(mission7). Six newspaper boys.

| # | Finding | Status |
|---|---|---|
| 1.1 | **News boys hardly ever heard.** Original (0x4942e4): a boy shouts at random (chance 0.004 a think; a think every world tick of 64 ms, i.e. 15.6 a second - see L.5), always the most urgent item that has not expired; the item stays in the list for its 10 s, so every boy who shouts in that time shouts it. Reborn gave each item to the first free boy and removed it; that boy was usually more than 20 m from the camera, where speech is not played, so the news was lost. | fixed |
| 1.2 | **Speech texts missing.** The original writes every spoken line in white over the speaker's head while it plays (`TextN` in data/text/speech, Times New Roman; the player's screenshot of the garage), translated by the .lcl's "ingametalk"; `AlwaysText` keeps the text when the sound is dropped. Reborn played the voices only. Now: Speech keeps each line's text, the HUD draws it over the man (kept on the screen, overlapping texts a line apart); dialog lines (pool 4) keep their card. | fixed |
| 1.3 | **No battle music.** The level ini's `[Sound] BattleMusic` (data/streams/Conquests/battle.ogg; read at 0x5b1719) was never played: Reborn only switched day / night music. Original (0x5af8a0, every frame): while the player is "in battle" (0x4f6c30: now < Player+0x19c + 6000 ms; the time is set when one of his men attacks, 0x4ab1bf, or is hit, 0x4bf9b0) the battle track plays from its start (0x5af9c4), the day / night track's position kept (0x5af9b1); after it the day / night music starts again at that position (0x5afa3e / 0x5afac7). Now: `World::PlayerInBattle` (6 s after your men last attacked or were hurt), `App::UpdateMusic` plays the battle music, `Audio::PlayMusic(path, keepCurrent, change)` puts the day / night stream aside and resumes it. The battle music cuts in, the day / night music cross-fades back over 4 s (L.2). | fixed |
| 1.4 | **Esc menu without objective and hints.** The original's in-game menu (InGameLobby, 0x444370) shows "Objective:" with the current goal and a "Hints:" box that pages through the level's `[Hints] File` (BeginnerHints.ini in chapter 1, 24 hints, translated by the .lcl) one at a time ("N.  text", 0x444868; starting at the first, wrapping round) with the arrows `preplay/arrowleft.png` / `arrowright.png` (shown only with more than one hint). Reborn's pause menu had buttons only. Now: a panel left of the buttons with the mode's `GameMode::ObjectiveText` (the HUD's info line: the job's description, a mission's open objective) and the hints with the arrows and "3 / 24"; levels without `[Hints]` (and modes without an objective) show only what they have, nothing at all without both. | fixed |
| 1.5 | **Camera reaches the map's edge.** The original keeps the camera `[Misc] CameraBorderSize` metres (default 5, chapter 1: 15) inside the map (0x5b0506: bounds border .. tiles x 5 - border). Reborn let it go to 0 .. the map's size. Now: `App::ApplyOriginalCameraLimits` sets the bounds for levels that have the key (chapter 1: x 15 - 265, z 15 - 150 m in the log); the default 5 is not applied to levels without it. | fixed |
| 1.6 | `[Misc] ShowPlayersOnMinimap` (0x5b081b, flag 0x6a90ef = minimap+0x507; chapter 1: 1) was not read. What it does (0x464a5e): the minimap marks each player's home with the boss marker tinted in the player's colour (an arrow on the rim when outside) - its safehouse at building (5, 10), else its capo (or his car), else the map's centre (0x4f6590); your own only with a safehouse, an allied family's always, every rival's only with the flag (0x464af9); SinglePlayerDifficulty 3 (hard) clears the flag (0x5b085c). Now: `ConquestMode::AppendMinimapMarkers` adds the rivals' (and allies') homes in the original's player colours (L.4; the map's-centre fallback is left out), your own as the original does (L.3). The rim arrows are now drawn over the glass (they were hidden under it). | fixed |

## Chapters 2 - 4: Little Italy

Automated with `--trainer` (chapters 3 and 4 also `[Test] KillBosses = 700`: the autopilot, written for chapter 1,
gathers forever in chapter 3 and attacks with one man in chapter 4 - a limit of the test player, not of the game).
All three run to their epilogue with every splash and objective:

* **Chapter 2** "Streetgirls Missing": Kill Bouncer (mission2), Main mission (mission4); the Vagni boss, then
  Onesto Sabatini; won after 1415 s.
* **Chapter 3** "O'Hara": Deliver package (mission2), Main mission (mission4): the four dirty cops, the bosses in
  the south; won after 710 s.
* **Chapter 4** "Kidnapping!": Main mission (mission2): all enemy bosses, the package, back to Vincenzo; won after
  774 s.

The level inis of all 16 chapters use no key beyond chapter 1's that Reborn misses (`NumChildren` belongs to the
original's skirmish lobby, 0x45dab5; `StartDelay` is not read by the exe at all).

| # | Finding | Status |
|---|---|---|
| 2.1 | Chapters 2 - 4 start with the setup script's warning "Trying to add more soldiers than capo can handle" (2 henchmen of yours in chapters 2 and 3, one per rival in chapter 4) - also with the capo's experience from chapter 1. Whether the original warns too needs a run of the original. | to check |
| 3.1 | **Side jobs behind locked edges never come.** The boss graphs of chapters 3 and 4 put all side jobs (chapter 4: nine of them, Mission3_1 - 3_9) on edges with `Locked = true`; Reborn's BossGraph skips locked edges for good, so only the main missions run. | fixed: the original does the same. Its advance (0x5a1b72) skips locked edges, retreat (0x5a1e35) locks the edge it goes back over, and only `mission.unlockedge` (0x5a3d80) opens one - no shipped script calls it (nor `mission.lockedge`, 0x5a3c20), so chapters 3 and 4 offer no side jobs in the original either. Reborn now has both functions (edges by key name, saved in `[Conquest] GraphLocks`). |
| 3.2 | `mission.injectnode` is a no-op in Reborn; data/lua/npcboss/reactive_1_protect_prospect.lua calls it (a reactive job put into the graph). Belongs with 3.1. | fixed: 0x5a4700 -> EventEngine::injectDynamicNode (0x5a2dc0) adds a node (script, guard, arguments) and an open edge with the weight from the current job; Reborn does the same (job `injected<n>`, saved in `[Conquest] GraphInjections`). No shipped boss graph names the reactive jobs. |

## Leftovers after chapters 1 - 4

| # | Item | Status |
|---|---|---|
| L.1 | **Game-over music.** Original (0x5af8a0, every frame, before the battle check): while the player's capo (Family+0x168, 0x4f2ce0) is missing or has no hit points left (0x4aa530 <= 0), data/streams/gameover.ogg (0x6851a4) plays, looped and cut in (0x5afae8; state 4 keeps it from restarting). Nothing stops it while the capo is dead; should he be alive again, the day / night music comes back (0x5afa78 restarts it from state 4). Reborn had no game-over music. Now: `GameMode::PlayerDefeated` (ConquestMode: the capo dead or gone - no capo before the setup script named one is no defeat; TacticalMode: every man of the gang dead), `App::UpdateMusic` plays gameover.ogg before it asks for the battle. | fixed |
| L.2 | **Music changes.** The stream call 0x6087e0 (path, loop, cross-fade, position): with cross-fade 0 (battle 0x5af9c4, game over 0x5afae8) both stream slots stop and the new stream starts at full volume; with 1 (day / night 0x5afa3e / 0x5afac7) the old stream keeps playing and 0x608670 fades it out while the new one fades in, linearly over 4 s ((now - start) x volume x 0.25, 0x66f290); with nothing playing there is no fade (0x608864). Reborn faded every new stream in over 1.5 s and cut the old one. Now: `Audio::PlayMusic(path, keepCurrent, MusicChange)`: `Cut` for the battle and game-over music, `CrossFade` (4 s, both streams mixed) for the day / night music, Reborn's 1.5 s fade-in stays for the menus. | fixed |
| L.3 | **Your own home on the minimap.** The minimap loop (0x464a5e) draws a player's home only while his capo lives (0x464a60 / 0x464a6f), your own only while you own a safehouse (0x464a8b -> 0x4f6520: a business of type 1). Reborn marked your boss (Vincenzo) with the boss marker. The original shows the boss's wish to talk only in the info line ("I need to talk to you.", 0x694db0, set at 0x57f70d / 0x5a1883). Now: your home as the original (chapters 1 and 4: your family owns a safehouse from the start, so its home is marked there); Reborn keeps the blue ring (favor.png) on the boss on the minimap and the city map while he waits for you, and the 3D marker under him, so that he can be found for his jobs. The rivals' homes also need a living capo now, and every home is the family's first owned safehouse business (0x4f6520 / 0x4f6590 walk the family's businesses); Reborn's code looked at `Family::safehouses`, which only a save fills, so the rivals' homes had been their capos. | fixed |
| L.4 | **Family colours.** The minimap tints boss_marker.png and the rim arrow with Family+0x110 (0x464b07), set at the game's start (0x5bad2e) from the table at 0x699968 by the player slot's colour index (+0x18 of the 0x20-byte slot; -1: the first one no other slot has, 0x5ba660 / 0x5bacf3): red (194, 2, 2), blue (0, 50, 194), orange (193, 104, 11), green (25, 146, 0), light blue (96, 145, 184), purple (64, 0, 98), beige (176, 174, 132), pink (174, 69, 135). Reborn used its own palette. Now: `Minimap::PlayerColour` with that table, by `Family::color` (Reborn: the family's id, i.e. the slot order); every home and every rim arrow is tinted (your own red), also the city map's frames. | fixed |
| L.5 | **News boy rate** (measured). The think (0x4940c0) is slot 0x44 of the news boy's vtable 0x66fa7c, called by the character update 0x4ac8e0 (0x4acb38), which the world runs for every character once per tick (0x5bc081, after the tick count is raised at 0x5bc026). The tick is 64 ms of game time (0x5ba1c8 / 0x556664 set the timer 0x6aff88 to 0x40 ms; 0x4efb80 lets a tick run only when that much time has passed, times the game speed): 15.625 thinks a second, not 30. A boy shouts about every 16 s (1 - 0.996^15.625 = 6.1 % a second), not every 8 s. Now: `World::UpdateNews` uses 1000 / 64 thinks a second. (The same tick drives the cop's "every 45 + rand(8) ticks", formats.md: 2.9 - 3.4 s; Reborn's cops still use their own 0.1 s.) | fixed |

## Process

Agreed with the player (2026-12-13): the main session tests the chapters itself; small differences go to agents in
batches, big ones into a new milestone. After chapters 1 to 4 the list is checked for what got lost.
