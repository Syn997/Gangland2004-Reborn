// SPDX-License-Identifier: GPL-3.0-or-later
// game/campaign/hall_of_fame.cpp - see hall_of_fame.h
#include "game/campaign/hall_of_fame.h"

#include "core/ini_file.h"
#include "core/log.h"
#include "core/original_text.h"
#include "core/strings.h"
#include "game/campaign/profiles.h"

#include <algorithm>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace fs = std::filesystem;

namespace reborn {
namespace hof {

namespace {

const char* const kFile = "halloffame.ini";

// the profile keys of gangland.exe by statistic number (0x5ad210 writes them, 0x5a7aa0 reads them)
const char* const kKeys[kStatCount] = {
    "NumVictoryWon", "", "", "", "TotalKills", "TotalKillsPrGame", "PoliceKills", "FamilyMembersRecruited",
    "BossesKilled", "UnderBossesKilled", "Mario", "Sonny", "Romano", "Angelo", "EnforcerChild", "LawyerChild",
    "SeductressChild", "Streetgirl", "Henchman", "Gunman", "Bouncer", "FavorHenchman", "FavorBouncer", "FavorGunman",
    "MoneyEarned", "BusinessesOwnedPeak", "ContractsCompleted", "ICMcompleted", "CiviliansKilled", "FirstToDie",
    "FastestDeath", "ResignedGames", "KilledByPolice", "KilledByVincente", "MafiosiLost", "BusinessesLost",
    "ResourcesLost", "Assassin", "BazookaUnit", "BigMamma", "BlackBouncer", "BlackWidow", "Bodyguard", "Bomber",
    "Businessman", "Infiltrator", "Ninja", "SuperNinja", "Sniper", "Thief", "FakeCop"};

// where a unit's name is (data/text/characterproperties/<file>.ini UIName); the favor units have the original's texts
const char* const kUnitFiles[kStatCount] = {
    "", "", "", "", "", "", "", "", "", "", "mario", "sonny", "romano", "angelo", "boyenforcer", "boylawyer",
    "girlseductress", "streetgirl", "henchman", "gunman", "bouncer", "", "", "", "", "", "", "", "", "", "", "", "",
    "", "", "", "", "assassin", "bazookaunit", "storemanager", "superbouncer", "blackwidow", "bodyguard", "bomber",
    "businessman", "infiltrator", "ninja", "superninja", "sniper", "thief", "fakecop"};

/// halloffame.ini as section -> key (lower case) -> value; the keys keep the original's spelling when written.
using Sections = std::map<std::string, std::map<std::string, int>>;

Sections Read(const fs::path& path) {
    Sections out;
    std::ifstream in(path, std::ios::binary);
    if (!in) return out;
    std::stringstream text;
    text << in.rdbuf();
    IniFile ini;
    ini.Parse(text.str());
    for (const IniFile::Section& s : ini.Sections()) {
        if (s.name.empty()) continue;
        for (const auto& [key, value] : s.values) out[s.name][key] = std::atoi(value.c_str());
    }
    return out;
}

std::string KeyName(const std::string& lower) {
    for (const char* key : kKeys)
        if (*key && ToLower(key) == lower) return key;
    for (const char* prefix : {"BestTimesVictory", "BestTimesVictoryDate", "BestTimesPerfectVictory",
                               "BestTimesPerfectVictoryDate"})
        for (int i = 1; i <= 4; ++i)
            if (ToLower(prefix + std::to_string(i)) == lower) return prefix + std::to_string(i);
    if (lower == "numgamesplayed") return "NumGamesPlayed";
    if (lower == "numperfectwon") return "NumPerfectWon";
    return lower;
}

bool Write(const fs::path& path, const Sections& sections) {
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    out << "; Gangland Reborn - the Hall of Fame of this profile, per skirmish map (game/campaign/hall_of_fame.h)\n";
    for (const auto& [section, values] : sections) {
        out << "\n[" << section << "]\n";
        for (const auto& [key, value] : values) out << KeyName(key) << " = " << value << "\n";
    }
    return true;
}

/// 0x5ad210: the time goes into the four best times (fastest first, -1 = empty) with its date.
void InsertTime(std::map<std::string, int>& s, const std::string& timeKey, const std::string& dateKey, int seconds) {
    int time = seconds, date = (int)std::time(nullptr);
    for (int i = 1; i <= 4; ++i) {
        const std::string t = ToLower(timeKey + std::to_string(i)), d = ToLower(dateKey + std::to_string(i));
        const int old = s.count(t) ? s[t] : -1, oldDate = s.count(d) ? s[d] : -1;
        if ((time < old && time != -1) || old == -1) {
            s[t] = time;
            s[d] = date;
            time = old;
            date = oldDate;
        }
    }
}

}  // namespace

const char* StatKey(int stat) { return stat >= 0 && stat < kStatCount ? kKeys[stat] : ""; }

int UnitStat(const std::string& characterType) {
    // gangland.exe 0x5abf00 by Reborn's character type names
    static const std::map<std::string, int> kUnits = {
        {"GUNMAN", 0x13},      {"HENCHMAN", 0x12},     {"FAMILYHENCHMAN", 0x12}, {"BOUNCER", 0x14},
        {"STREETGIRL", 0x11},  {"HERO", 10},           {"HERO_1", 10},           {"HERO_2", 10},
        {"MARIO", 10},         {"MARIO_1", 10},        {"MARIO_2", 10},          {"ANGELO", 0xd},
        {"SONNY", 0xb},        {"ROMANO", 0xc},        {"BOYENFORCER", 0xe},     {"BOYLAWYER", 0xf},
        {"GIRLSEDUCTRESS", 0x10}, {"ASSASSIN", 0x25},  {"BOMBER", 0x2b},         {"SNIPER", 0x30},
        {"THIEF", 0x31},       {"INFILTRATOR", 0x2d},  {"SUPERBOUNCER", 0x28},   {"BODYGUARD", 0x2a},
        {"BLACKWIDOW", 0x29},  {"BAZOOKAUNIT", 0x26},  {"NINJA", 0x2e},          {"SUPERNINJA", 0x2f},
        {"BUSINESSMAN", 0x2c}, {"FAKECOP", 0x32}};
    const auto it = kUnits.find(ToUpper(characterType));
    return it == kUnits.end() ? -1 : it->second;
}

void RecordGame(const std::string& profileFolder, const std::string& map, const GameRecord& game) {
    const fs::path path = fs::u8path(profileFolder) / kFile;
    Sections all = Read(path);
    std::map<std::string, int>& s = all[ToLower(map)];
    auto value = [&](const char* key) -> int& { return s[ToLower(key)]; };
    auto atLeast = [&](int stat) {
        if (game.stats[stat] > 0 && value(kKeys[stat]) < game.stats[stat]) value(kKeys[stat]) = game.stats[stat];
    };
    auto add = [&](int stat) {
        if (game.stats[stat] > 0) value(kKeys[stat]) += game.stats[stat];
    };
    ++value("NumGamesPlayed");
    value("TotalKills") += game.totalKills;
    if (value("TotalKillsPrGame") < game.totalKills) value("TotalKillsPrGame") = game.totalKills;
    // a victory over at least one other family; perfect when you killed every other boss yourself
    if (game.won && game.families > 1) {
        ++value("NumVictoryWon");
        InsertTime(s, "BestTimesVictory", "BestTimesVictoryDate", game.seconds);
        if (game.stats[kBossKills] >= game.families - 1) {
            ++value("NumPerfectWon");
            InsertTime(s, "BestTimesPerfectVictory", "BestTimesPerfectVictoryDate", game.seconds);
        }
    }
    for (int stat : {kCashPeak, kTakeOversPeak, kContracts, kIcmOffers, kPoliceKills, kRecruited}) atLeast(stat);
    for (int stat : {kBossKills, kUnderbossKills, kCiviliansKilled}) add(stat);
    if (game.stats[kFirstToDie] > 0) ++value("FirstToDie");
    // gangland.exe writes 1 here instead of the time (and never over the default 0); Reborn keeps the fastest death
    if (game.deathSeconds > 0) {
        int& fastest = value("FastestDeath");
        if (fastest <= 0 || game.deathSeconds < fastest) fastest = game.deathSeconds;
    }
    for (int stat : {kResigned, kKilledByPolice, kKilledByVincenzo})
        if (game.stats[stat] > 0) ++value(kKeys[stat]);
    for (int stat : {kMenLost, kBusinessesLost, kResourcesLost}) add(stat);
    for (int stat = kFirstUnit; stat < kStatCount; ++stat)
        if ((stat < kCashPeak || stat > kResourcesLost)) atLeast(stat);
    std::error_code ec;
    fs::create_directories(fs::u8path(profileFolder), ec);
    if (Write(path, all)) LogInfo("hall of fame: game on %s recorded for %s", map.c_str(), profileFolder.c_str());
    else LogError("hall of fame: could not write %s", path.u8string().c_str());
}

bool HasGames(int stat) {
    // 0x5a7110: these categories list four profiles (and their games), the others only the best one
    return stat == kVictories || stat == kEnemyKills || stat == kBossKills || stat == kUnderbossKills ||
           stat == kCashPeak || stat == kTakeOversPeak || stat == kContracts || stat == kIcmOffers;
}

std::vector<Entry> Table(const ProfileStore& profiles, const std::string& map, int stat) {
    std::vector<Entry> out;
    const char* key = StatKey(stat);
    if (!*key) return out;
    // over all maps (the PROFILE tab, milestone X): counters add up, peaks and one man's best take the highest, the
    // fastest death the shortest
    const bool summed = stat == kVictories || stat == kEnemyKills || stat == kBossKills || stat == kUnderbossKills ||
                        (stat >= kCiviliansKilled && stat <= kResourcesLost && stat != kFastestDeath);
    for (const Profile& p : profiles.Profiles()) {
        const Sections all = Read(fs::u8path(p.folder) / kFile);
        int value = 0, games = 0;
        for (const auto& [name, values] : all) {
            if (!map.empty() && name != ToLower(map)) continue;
            const auto it = values.find(ToLower(key));
            const auto played = values.find("numgamesplayed");
            if (played != values.end()) games += played->second;
            if (it == values.end() || it->second <= 0) continue;
            if (summed) value += it->second;
            else if (stat == kFastestDeath) value = value == 0 ? it->second : std::min(value, it->second);
            else value = std::max(value, it->second);
        }
        if (value > 0) out.push_back({p.name, value, games});
    }
    // the fastest death is the shortest time, everything else the most
    std::stable_sort(out.begin(), out.end(), [stat](const Entry& a, const Entry& b) {
        return stat == kFastestDeath ? a.value < b.value : a.value > b.value;
    });
    out.resize(std::min(out.size(), HasGames(stat) ? (size_t)4 : (size_t)1));
    return out;
}

std::string UnitName(int stat) {
    if (stat == 0x15) return OriginalText(0x685bc4);   // Favor Henchman
    if (stat == 0x16) return OriginalText(0x685ba4);   // Favor Bouncer
    if (stat == 0x17) return OriginalText(0x685bb4);   // Favor Gunman
    if (stat < 0 || stat >= kStatCount || !*kUnitFiles[stat]) return "";
    static std::map<int, std::string> cache;
    auto it = cache.find(stat);
    if (it != cache.end()) return it->second;
    IniFile ini;
    std::string name = kKeys[stat];
    if (ini.Load(std::string("data/text/characterproperties/") + kUnitFiles[stat] + ".ini")) {
        for (const IniFile::Section& s : ini.Sections())
            if (s.Has("uiname")) {
                name = Trim(s.Get("uiname"));
                break;
            }
    }
    return cache[stat] = name;
}

}  // namespace hof
}  // namespace reborn
