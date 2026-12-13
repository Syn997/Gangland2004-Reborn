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
| 1.1 | **News boys hardly ever heard.** Original (0x4942e4): a boy shouts at random (chance 0.004 a think), always the most urgent item that has not expired; the item stays in the list for its 10 s, so every boy who shouts in that time shouts it. Reborn gave each item to the first free boy and removed it; that boy was usually more than 20 m from the camera, where speech is not played, so the news was lost. | fixed |
| 1.2 | **Speech texts missing.** The original writes every spoken line in white over the speaker's head while it plays (`TextN` in data/text/speech, Times New Roman; the player's screenshot of the garage), translated by the .lcl's "ingametalk"; `AlwaysText` keeps the text when the sound is dropped. Reborn played the voices only. Now: Speech keeps each line's text, the HUD draws it over the man (kept on the screen, overlapping texts a line apart); dialog lines (pool 4) keep their card. | fixed |
| 1.3 | **No battle music.** The level ini's `[Sound] BattleMusic` (data/streams/Conquests/battle.ogg; read at 0x5b171a) is never played: Reborn only switches day / night music. When the original switches to it and back is still to be read from the exe. | small (agent) |
| 1.4 | **Esc menu without objective and hints.** The original's in-game menu (InGameLobby, 0x444370) shows "Objective:" with the current goal and a "Hints:" box that pages through the level's `[Hints] File` (BeginnerHints.ini in chapter 1, 24 hints, translated by the .lcl) with the arrows `preplay/arrowleft.png` / `arrowright.png` (shown only with more than one hint). Reborn's pause menu has buttons only. | small (agent) |
| 1.5 | **Camera reaches the map's edge.** The original keeps the camera `[Misc] CameraBorderSize` metres (default 5, chapter 1: 15) inside the map (0x5b0506: bounds border .. tiles x 5 - border). Reborn lets it go to 0 .. the map's size. | small (agent) |
| 1.6 | `[Misc] ShowPlayersOnMinimap` (0x5b081b, flag 0x6a90ef; chapter 1: 1) not read. What it changes on the minimap is still to be read. | to check |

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
| 3.1 | **Side jobs behind locked edges never come.** The boss graphs of chapters 3 and 4 put all side jobs (chapter 4: nine of them, Mission3_1 - 3_9) on edges with `Locked = true`; Reborn's BossGraph skips locked edges for good, so only the main missions run. The original parses `Locked` at 0x5a251f; what unlocks such an edge during play is still to be read. | small (agent) |
| 3.2 | `mission.injectnode` is a no-op in Reborn; data/lua/npcboss/reactive_1_protect_prospect.lua calls it (a reactive job put into the graph). Belongs with 3.1. | small (agent) |

## Process

Agreed with the player (2026-12-13): the main session tests the chapters itself; small differences go to agents in
batches, big ones into a new milestone. After chapters 1 to 4 the list is checked for what got lost.
