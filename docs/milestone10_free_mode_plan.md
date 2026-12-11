# Milestone 10 - free mode (the original's Skirmish)

Started 2026-11-17. "Free mode" is what the original calls **SKIRMISH**: a single player game on one of its
multiplayer maps against computer families. Each package is checked against gangland.exe (Ghidra) and delivered and
tested on its own.

## What the original has (research 2026-11-17)

* **The maps** - `data/maps/multiplayer.ini` lists 20: Little Italy (North / ... four areas, each twice: "Own
  Safehouse" and "Vincenzo Safehouse"), Docks 1-4, Poor 1-3, Vegas 1, and four multiplayer challenges (bazooka,
  ninja, bodyguard, black widow). A map's ini: `[Lobby]` Type = MULTIPLAYER CONQUEST, Area, Name, Setup (the text
  shown), Image; `[Startup]` the splash picture, headline and story; `[Logic]` NumPlayers (2 - 8), NumCivilians,
  CopExtortion, Setup = the setup script; `[AIPlayers]` Modifiers (data/text/aisettings/multiplayer.ini),
  ICMSimulatorSettings, RecruitLimit.
* **The setups** (`data/lua/mapsetup/`): `noboss.lua` / `noboss_strip.lua` ("Own Safehouse": every family is its own
  boss), `stdsetup.lua` (the default when a map names none - gangland.exe 0x694... `data/lua/mapsetup/stdsetup.lua`:
  your family under Vincenzo, boss mode ALL, he sits in the safehouse office), `justcapo.lua`. Each player gets a
  starting point (map points `StartingPosition`), the nearest safehouse and residential building; the computer
  families start with GUNMAN x 2, BOUNCER x 1, a wife and the capo in the office; money and ammunition.
* **The player slots** (World+0x3c, 0x20 bytes each, Lua `family.getplayerinfo` 0x586720): name, the capo's
  character type, AI flag, AI level (+0x14), colour index. The lobby offers per slot PLAYER, "CPU-hard / Hard
  Computer", "CPU-normal", "CPU-local / Local Computer", "CPU-weak / Weak Computer" or "NO CPU"
  (`AutoAddComputerSlots`, config/fw.ini).
* **The AI levels** (0x56d310): when the map's Modifiers is `multiplayer.ini`, a computer family's level picks its
  settings - 0 / 1 `mp_weak.ini`, 2 `mp_nonexpansive.ini`, 3 `mp_normal.ini`, 4 `mp_hard.ini`.
* **Your boss**: the profile's "Selected Multiplayer Boss" - Mario, Sonny, Romano or Angelo, each with the
  profile screen's text, Best Weapon, Primary / Secondary Skill and Weakness (pic_mario.png ...). The setups give
  each his weapon (`setweapon`: SONNY two tommy guns, MARIO ...).
* **Vincenzo maps**: `BossGraph = data/maps/multiplayer/smalltest/Boss.ini` - "Original Missions", a random graph of
  Vincenzo's jobs (extort the arms dealer -> take over the restaurant 0.4 / kill a bouncer 0.6 -> ...), the scripts of
  `data/lua/npcboss/`.
* **Winning** (already in Reborn, `world.winlose_*`): the capo dies - lost; 5 minutes without a safehouse - lost;
  the last family standing wins ("ALLIED VICTORY!" for allies). Hall of Fame / Hall of Shame keep the results in the
  profile (victories, kills, cash peak, take-overs ...).

## What Reborn already does

A multiplayer map started as a chapter (`[Scenario] Chapter = data/maps/multiplayer/...ini`) runs: the city, the
civilians, the AI family with `multiplayer.ini`, the setup script. Missing (test 2026-11-17): `map.getnearestaccessible`;
the player info has no capo type (your family starts without a capo); maps without a Setup run no setup (empty
families, the boss jobs fail: `getnearestmafioso`).

## Packages

| Package | What | State |
|---|---|---|
| 10.1 | Every skirmish map starts like the original: the default setup stdsetup.lua, the player slots behind `family.getplayerinfo` (name, capo type, AI, level, colour), the missing script functions; all 20 maps set up without script errors | done 2026-11-17 |
| 10.2 | The SKIRMISH screen (the original's create-game window: map list with picture, area, setup, families; the slots PLAYER / CPU-hard / normal / local / weak / NO CPU; your boss Mario / Sonny / Romano / Angelo with his description) | done 2026-11-17 |
| 10.3 | The AI levels: mp_weak / mp_nonexpansive / mp_normal / mp_hard per computer family (family colours: not in the original, left out) | done 2026-11-17 |
| 10.4 | The Vincenzo maps: his random jobs from the "Original Missions" graph, one after the other | done 2026-11-18 |
| 10.5 | The end of a game: the original's win / lose screen, the Hall of Fame / Hall of Shame in the profile; saving and loading a skirmish | done 2026-11-18 |
| 10.6 | Test: every map 10 minutes with computer families (no script errors, the families expand and fight), one game to the end with the autopilot | done 2026-11-24 |

## 10.1 - done 2026-11-17

* A map whose `[Lobby] Type` contains MULTIPLAYER runs as a skirmish: no Setup in the map -> `stdsetup.lua` (as
  gangland.exe); `[Players]` gets each family's capo type (slot 0 yours, the others the remaining brothers of
  Mario / Sonny / Romano / Angelo) and AI level 3 (normal) until the SKIRMISH screen (10.2) chooses them.
* `family.getplayerinfo` now returns `type` and `coloridx`; new `family.usemoney` (spends only what the family has)
  and `map.getnearestaccessible` (nearest walkable point).
* Test, 30 s per map: all 16 conquest maps (Little Italy 01-04 and Vincenzo 01-04, Docks 01-04, Poor 01-03,
  Vegas 01-05) start without script errors and every family has its capo. The four challenge maps (Type
  MULTIPLAYER SHOOTOUT) stay out of the skirmish list - their setups kill the computer capos, they are 2-player
  challenges. Commented-out test maps (mapCapo, map_4player ...) are not offered.

## 10.2 - done 2026-11-17

* **Where:** the player screen offers CAMPAIGN and SKIRMISH like the original's single player menu (0x458d20).
* **The screen** (`src/app/screens/app_skirmish_screen.cpp`): left the 16 conquest maps by area (Little Italy split into
  "Vincenzo's Safehouse" / "Own Safehouse"), with the number of families; middle the map's lobby picture with the
  original's arrows, headline, setup and story; right your boss and the computer slots.
* **Your boss** - the four brothers with the profile view's texts from gangland.exe (0x46da40): Best Weapon,
  Primary / Secondary Skill, Weakness; the description when the mouse is over him. He is the profile's hero (the
  original's profile key Hero = the profile picture), so changing him changes the profile picture.
* **The slots** (0x41db00): NO CPU / Weak / Local / Normal / Hard Computer, Normal by default as AutoAddComputerSlots;
  NO CPU leaves the slot empty. START needs at least one computer family. The computer families get the other
  brothers in turn.
* **Test hook:** `--screen skirmish` shows the screen; `--screen skirmish:<map>:<boss 0-3>:<levels>` starts a game
  like START (e.g. `skirmish:3:1:4,0,1,2,3` = Little Italy entire area with Vincenzo, Sonny, five slots of which one
  is empty). Tested: 6 and 8 slot maps with NO CPU slots, no script errors, the right capos.
* Texts: the original's by address (`text::kSkirmish`, `kSlot*`, `kBosses`); Reborn's own lines and the two slot names
  missing in the game's German locale ("Weak / Local Computer") in `localization.cpp`.

## 10.3 - done 2026-11-17

* **The AI levels** (`ConquestMode::StartAiFamilies`, as gangland.exe 0x56d310): when a map's `[AIPlayers] Modifiers`
  is `data/text/aisettings/multiplayer.ini` (the 20 multiplayer maps), each computer family's slot level replaces it:
  Weak (and level 0) `mp_weak.ini`, Local `mp_nonexpansive.ini`, Normal `mp_normal.ini`, Hard `mp_hard.ini`. Campaign
  maps keep their own modifiers. The log names the file per family ("AI family N: data/text/aisettings/mp_hard.ini ...").
* **Family colours:** gangland.exe keeps a colour index per slot (+0x18) but only hands it to the scripts
  (`family.getplayerinfo`); the minimap draws every enemy red and the game has no art for family colours. Reborn
  follows the original and adds none.

## 10.4 - done 2026-11-18

* **What gangland.exe does** (MissionManager 0x580180 / 0x580360, EventEngine 0x5a1a20 advance, 0x5a1da0 retreat,
  0x5a2040 load): every family under a boss has its own graph, but only the player's advances. The first job is the
  graph's root (the job no edge leads to). When a job ends the engine takes the current job's edges that are not
  locked, lead to a job **not played yet in this game** and whose guard script says yes, and picks the one with the
  highest random(0..1) x weight / max weight. If there is none it **retreats** to the job before and tries that one's
  other branches, back to the first job. The history (played jobs) and the current job are saved with the game.
* **Before (Reborn):** the next job was picked by weight (cumulative) and a job without edges ended the chain - on
  "Original Missions" 60 % of the games ended after two jobs (Extort armsdealer -> Kill Bouncer).
* **Now:** as the original - each job once, retreat after a dead end, so a skirmish under Vincenzo goes through all 13
  jobs of the graph in a random order of branches. A job whose guard says no now is tried again later (the original
  would recurse); the chain ends when every reachable job has been played. Saved: `JobPath`, `JobsPlayed`,
  `ChooseNext`. The campaign graphs use the same engine.
* **Test:** Little Italy 03 with Vincenzo, autopilot 600 s: Extort armsdealer -> Kill Bouncer (dead end) -> back to
  Extort armsdealer -> Take over restaurant -> Take over misc; no errors. The campaign regression passes.

## 10.5 - done 2026-11-18

* **The end of a skirmish** (gangland.exe 0x4f7370 -> 0x4823f0 / 0x4827c0 / 0x482910): the win / lose window over the
  running game - the reason (fonts.ini [WinLose] Text, 29 Impact) over winlarge.png / loselarge.png in the middle of the
  screen, logo_slam1.wav after 3 s, logo_slam2.wav after 4 s, gone 10 s later. The game goes on; you leave it with the
  menu. The campaign keeps its chapter screen. (The original also shakes the camera with the slams; Reborn has no camera
  shake yet.)
* **A family that loses is out** (0x4f6cf0): its men die and its businesses are free again - before, a beaten AI
  family's men kept fighting. This applies to the campaign's families too; the regression is unchanged.
* **Statistics** (0x5ab0b0 kills, 0x5aad90 one man's kills, 0x5abf00 unit types): your family's kills, boss and
  underboss kills (the rival capos / caposottos), police and civilian kills, contracts, the best man of every unit type,
  the cash and business peaks, the men and businesses you lost, how your capo died, the first family out. They are
  saved with the game.
* **The Hall of Fame** (Game::StopGame 0x5b1d90 -> 0x5ad210): when a skirmish stops (back to the menu, loading
  another game, quitting) it goes into the profile, per map, with gangland.exe's keys (NumGamesPlayed, NumVictoryWon,
  BestTimesVictory1-4, TotalKills, BossesKilled, Gunman, FirstToDie ...) in `<profile>/halloffame.ini`. A game left
  before it is decided counts as resigned. Two bugs of the original are not copied: it never records best times
  (default 0 instead of -1) and writes 1 instead of the fastest death's time.
* **The SKIRMISH screen** shows it like the original lobby (0x42f4f0) for the chosen map, over all the profiles of
  the computer: tabs COMBAT (Victories, Enemy Kills, Underboss / Boss Kills: RANK NAME WINS/KILLS GAMES),
  KILLS'N'SKILLS (the best man of each family and super unit: kills / seductions), BUSINESS (Cash and Take Overs peak,
  Int. Conn. Offers, Contracts) and HALL OF SHAME (Civilians Killed, First To Die, Fastest Death, Resigned Games,
  Killed By Police / Vincenzo, Men Lost, Businesses Lost, Resources Lost). Clicking a tab again shows the map's
  story. Test hook: `--screen fame:<map>:<tab 0-3>`.
* **Saving a skirmish** now keeps its players (your boss, the computer families' AI levels): before, loading built
  the map's default slots - a game with NO CPU slots came back with too many families.
* Not counted yet (Reborn has no such thing so far): Int. Conn. Offers, Resources Lost, the Favor units; Big Mamma
  is not matched to a character type.
* **Tests:** Little Italy 03 under Vincenzo with the autopilot - the job chain, the capo's death (window, slams), the
  Hall of Fame file and all four tabs with two profiles; Little Italy entire area with Hard / NO CPU / Weak / Normal /
  Normal saved and loaded: the same four families with the same levels; a save after four jobs keeps the job path.
  The campaign regression passes (chapter 1 won after 545 s).

## 10.6 - done 2026-11-24

* **The test** (automated, `--screen skirmish:<map>:<boss>:3,3,3,3,3,3,3 --seconds 600`): all 16 skirmish maps, every
  slot a Normal computer family, 10 minutes each. In automated skirmish runs the log now has a `skirmish report` line
  each game minute (per family: in / OUT / WON, men, businesses owned and extorted, money, kills) and once a
  `skirmish nav check` (the businesses your men cannot walk to from your safehouse).
* **The autopilot plays a game to the end:** on a map without a boss to work for ("Own Safehouse") it hires what it
  can and storms the rival capos one after the other (the capo stays behind his men). Your family won 5 of the 16
  games within the 10 minutes: Little Italy 01 (1 computer family) after 5 - 6 minutes, Docks 01 and 03, and both
  Vincenzo maps Little Italy North 01 / 02 (the computer capos died in their own fights there).
* **Results:** no script errors on any map. The computer families extort and take over (up to 10 deals in 10 minutes),
  attack, defend and collect their takings; 32 of 47 computer families were out after 10 minutes.
* **Fixed:**
  * **The computer families never got the money their businesses made:** their collectors brought it to the safehouse
    and it was thrown away (only your family's share was booked). Now it goes to the family.
  * **A beaten family kept its extortions** (gangland.exe 0x4f6cf0 ends them with 0x574860): they end now.
  * **Business doors on the district border led nowhere:** Reborn blocked the red-cross tiles, but in gangland.exe the
    cross is only a mark (`ground_general.ini [200]` has no Cost) - many doors open onto them. Example: Vincenzo's "Kill
    the thief" job on Little Italy North 02 sent the thief into the distillery at 231, 22, which no man could reach, so
    the job could not be done. Now the border tiles are walkable as their ground says (`NavGrid::OpenBorder`; a first
    version also closed the scenery beyond, dropped in milestone 12: chapter 2's thief lives behind the crosses). Unreachable businesses before / after: Little Italy
    North 01 26 -> 0, North 02 31 -> 1 (the church), Poor 01 36 -> 0, Vegas 9 -> 6 (office buildings).
* **Still open (for the AI work of milestone 11):**
  * The computer families never hire: a man costs his RecruitCost (gunman $10000, henchman $12000) and a Normal family
    has MinMoney $1500 plus its takings (the most after 10 minutes: $2442). gangland.exe's UnitManager (0x59c080) only
    computes needs; the original hires the men waiting in its own businesses - not built yet.
  * The computer capos lead their families' extortions themselves (FamilyManager 0x5937e0) and die there: 19 of 32
    were killed by a store manager's muscle, 4 by the police, 7 by you. Whether the original keeps the capo out of the
    muscle fight is not known yet (the TakingBiz task).
  * On the Poor maps the computer families hardly extort (0 - 2 deals).
  * Not reachable on any map: the churches of Little Italy and Poor 03, six office buildings in Vegas.
* **Regression** (rebuilt after the workspace was lost; scenarios 40 s, Collection Day 150 s, chapter 1 with
  `PlayerDamageTaken = 0.15` 600 s, the 16 skirmish maps 30 s, the Lua self-test): passes; chapter 1 is won after
  494 s (545 s before - the border tiles change the walks).

## After 10.6 (2026-11-24, see docs/milestone11_12_finish_plan.md)

The open points of 10.6 are done: the computer families hire (UnitManager 0x59c080 does not test money), their capos
leave the muscle fights to their men, they pick up money bags; the slams shake the camera; Resources Lost counts the
goods a rival's thief takes; International Connections are used by no shipped map. The red-cross border tiles are
walkable (chapter 2's thief lives behind them). Reborn's own victory option on the SKIRMISH screen: Defeat all
bosses / Endless / No winner.
