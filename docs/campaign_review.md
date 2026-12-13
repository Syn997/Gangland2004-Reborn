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

## Process

Agreed with the player (2026-12-13): the main session tests the chapters itself; small differences go to agents in
batches, big ones into a new milestone. After chapters 1 to 4 the list is checked for what got lost.
