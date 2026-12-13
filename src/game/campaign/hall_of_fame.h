// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/campaign/hall_of_fame.h - The Hall of Fame / Hall of Shame of the skirmish maps (milestone 10.5)
// =====================================================================================================
//  gangland.exe keeps a player's results per map in his profile: when a game stops (Game::StopGame 0x5b1d90,
//  0x5ad210) the section named after the map's ini gets this game's statistics - counters (games played,
//  victories, boss kills ...), peaks (cash, take-overs, the best kills of one man of each unit type) and the
//  shame (civilians killed, men lost ...). The lobby of a map shows them for all the profiles of the computer
//  (Server::SendLobbyData 0x5b6750 -> 0x5a6e80 / 0x5a7110 / 0x5a7aa0) on four tabs (0x42f4f0):
//
//      COMBAT          Victories, Enemy Kills, Underboss Kills, Boss Kills    (RANK NAME WINS/KILLS GAMES)  0x43b750
//      KILLS'N'SKILLS  the Family Units and Super Units: who has the best man (kills / seductions)      0x435330
//      BUSINESS        Cash (Peak), Take Overs (Peak), Int. Conn. Offers, Contracts (RANK NAME ... GAMES) 0x430880
//      HALL OF SHAME   Civilians Killed, First To Die, Fastest Death ... (the worst of all profiles)      0x43a300
//
//  The statistics of a game use the original's numbers (0x5abc90: per family, 51 of them, 0x5abf00 maps a unit
//  type to its number). Reborn keeps them per profile in <profile folder>/halloffame.ini:
//
//      [data/maps/multiplayer/little_italy/little_italy_vincenzo_03.ini]
//      NumGamesPlayed = 3
//      NumVictoryWon = 1
//      TotalKills = 41
//      ...                       the keys of gangland.exe (TotalKillsPrGame, BossesKilled, Gunman, FirstToDie ...)
// =====================================================================================================
#pragma once

#include <array>
#include <string>
#include <vector>

namespace reborn {

class ProfileStore;

namespace hof {

/// The original's statistic numbers (gangland.exe 0x5abc90 / 0x5a7aa0). 0 - 3 are only categories of the tables.
enum Stat : int {
    kVictories = 0,
    kEnemyKills = 4,
    kKillsPerGame = 5,
    kPoliceKills = 6,
    kRecruited = 7,
    kBossKills = 8,
    kUnderbossKills = 9,
    kFirstUnit = 10,          // 10 - 0x17 the family units, 0x25 - 0x32 the super units: one man's best
    kCashPeak = 0x18,
    kTakeOversPeak = 0x19,
    kContracts = 0x1a,
    kIcmOffers = 0x1b,
    kCiviliansKilled = 0x1c,  // 0x1c - 0x24: the Hall of Shame
    kFirstToDie = 0x1d,
    kFastestDeath = 0x1e,
    kResigned = 0x1f,
    kKilledByPolice = 0x20,
    kKilledByVincenzo = 0x21,
    kMenLost = 0x22,
    kBusinessesLost = 0x23,
    kResourcesLost = 0x24,
    kStatCount = 0x33
};

/// The statistic of a man of this character type ("GUNMAN" -> 0x13), -1 if the Hall of Fame has none (0x5abf00).
int UnitStat(const std::string& characterType);
/// The profile key of a statistic ("Gunman", "BossesKilled" ...); empty for 1 - 3.
const char* StatKey(int stat);

/// One game of your family, as gangland.exe collects it for 0x5ad210.
struct GameRecord {
    std::array<int, kStatCount> stats{};   // this game's values by the numbers above (units: the best man's kills)
    int totalKills = 0;                    // all kills of the family (TotalKills)
    bool won = false;
    int families = 0;                      // families in the game, yours included
    int seconds = 0;                       // game time at the end
    int deathSeconds = 0;                  // when your capo died (0: alive)
};

/// Adds a game to the profile's statistics of this map (as gangland.exe 0x5ad210).
void RecordGame(const std::string& profileFolder, const std::string& map, const GameRecord& game);

/// A line of a table: a profile and its value (GAMES: its games on the map).
struct Entry {
    std::string profile;
    int value = 0, games = 0;
};
/// The table of a category over all profiles (0x5a7aa0): best first, profiles with nothing left out. Four lines for
/// the counters with GAMES (victories, kills, boss kills, the business ones), one for the others. An empty `map`:
/// over all maps (counters added, peaks the highest, the fastest death the shortest).
std::vector<Entry> Table(const ProfileStore& profiles, const std::string& map, int stat);
/// Whether the category's table has a GAMES column and four lines (0x5a7110).
bool HasGames(int stat);

/// The UIName of a character type (data/text/characterproperties/<type>.ini), for the KILLS'N'SKILLS rows.
std::string UnitName(int stat);

}  // namespace hof
}  // namespace reborn
