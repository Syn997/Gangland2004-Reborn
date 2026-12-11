# Milestone 9C - Original content only (audit and plan)

Requested 2026-10-30. Rule: Reborn ships no content of the original game. Campaign chapters, texts, story and
data are **loaded from the player's own installation**; Reborn may add **new** content of its own.

## Audit (2026-10-30)

Every file of the repository (except `src/third_party/`) was compared with the original's texts: all English and
German lines of `data/locale/default.lcl`, every text string of `gangland.exe`, the strings of all 167 `.luac`
scripts and every value of the game's `.ini` files (overlapping word runs of 18+ characters, and every string
literal of the code compared exactly).

| Found | Where | What was done |
|---|---|---|
| 27 texts of the game written into the code: the three beauty proposals, their buttons, the Dynasty messages, the phone messages, winning / losing texts, the function bar's help lines, "max XP" | `game/families/dynasty.cpp`, `modes/tactical/tactical_dynasty.cpp`, `modes/conquest_*.cpp`, `modes/tactical/tactical_economy.cpp`, `ui/hud/hud.cpp`, `app/tools/dev_tools.cpp` | **Loaded now:** `core/original_text.h` reads each text from the player's `gangland.exe` by its address and translates it through `data/locale` like the original. One text that exists only in the locale file got Reborn's own wording. |
| ~60 quotes of game texts in comments and documentation | `src/**`, `docs/*.md` | replaced by the text's address in `gangland.exe` (`text 0x68931c`) or a description |
| Reborn's rebuild of the original's first mission: its story, people, objectives and messages written out | `scenarios/10_meeting_vincenzo.ini`, `scenarios/missions/meeting_vincenzo*.lua` | **removed.** The chapter is played by the original's own scripts (scenario 11 / the campaign). |
| Chapter 1's settings typed into a Reborn scenario: script paths, boss name, portrait, people, hour | `scenarios/11_little_italy_original.ini`, `campaign.ini` **removed (9C.2):** the campaign reads them from `data/maps/singleplayer.ini` and the level ini |
| Number tables taken from `gangland.exe` (hero experience thresholds, character type numbers, prices, layouts) | `game/families/leaders.cpp`, `game/*.cpp`, `ui/hud/*` rules and measurements of the engine stay; the hero tables are read from the exe at run time (9C.3) |
| Reborn's own test scenarios on the original maps | `scenarios/01-09, 12, 13` | no copied content (they reference maps by path). 01, 08, 09, 13 named the original's people: Reborn's own names now (9C.4) |
| Names of model layers, ini keys, file paths, script function names | everywhere | stay: they are how the original's files are read |

Not found: copied scripts, maps, models, pictures, sounds or music. Reborn has never contained any.

## Packages

| # | What | Done when |
|---|---|---|
| **9C.1** | **Texts loaded, not copied.** `core/original_text.h`; the copied texts, the rebuilt mission 1 and the quotes are gone; third-party licenses in `src/licenses/`; README disclaimer. | done (2026-10-30) |
| **9C.2** | **The campaign straight from the original files.** A chapter starts from its `singleplayer.ini` entry: the level ini's `[Logic]` (WorldScript, Setup, BossGraph, NumCivilians, NumVehicles, MaxCapoXP), `[Environment] StartHour`, `[Startup]` splash, `[AIPlayers]`, `[Sound]`; the boss's name and picture from the scripts (`setnpcbossscript` / the boss graph) instead of a scenario. `campaign.ini` and scenario 11 go; a chapter is playable when Reborn supports what its scripts call. The challenge maps (Sniper, Big Mamma ...) get the same treatment. | done (2026-10-30) |
| **9C.3** | **Data tables from the exe.** The heroes' experience tables (0x68a750 ...) are read at run time like the texts (`OriginalInts`). Character type names stay in the code: like model layer names and ini keys they are how the original's files are named. | done (2026-10-30) |
| **9C.4** | **Reborn's own scenarios and missions.** Scenario 09's story and names made Reborn's own; a new example mission for the mission framework (`Type = mission`) with Reborn's own story, objectives and texts (also the framework's regression test, replacing the removed mission 1). | done (2026-10-30): scenario 10 "Collection Day" (`missions/collection_day.lua` + autopilot) |

Milestone 9C is done; milestone 9 continues with 9.8.

## 9C.2 notes

* `MakeChapterScenario` (game/campaign/scenario.h) builds a chapter at run time from the player's files: conquest mode, the
  level's `[Logic] Setup / WorldScript / BossGraph`, `NumCivilians` (300 in chapter 1, Reborn's scenario had 45),
  `NumVehicles`, rival families `NumPlayers - 1` (none with `[AIPlayers] Disabled`), the start hour from
  `[Environment]`. The player's family carries the profile's name.
* The boss's name is the one the original scripts give him (`charactercmd.setname` in the map setup).
* All 16 chapters name their scripts, so all are offered; they unlock one after another. Chapter 1 is the tested one.
* Saves of a chapter store `Chapter = <level ini>` instead of a scenario file.
* `--chapter N` starts chapter N like the campaign screen. A scenario with `[Scenario] Chapter = N` starts from it and
  overrides only what it sets (the automated chapter test: `Chapter = 1` + `[Test] PlayerDamageTaken`).
* Removed: `campaign.ini`, `scenarios/11_little_italy_original.ini`.

## Regression

Mission 1 is now Reborn's own "Collection Day" (scenario 10, 150 s); chapter 1 runs with `Chapter = 1`.
