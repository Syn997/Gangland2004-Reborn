// SPDX-License-Identifier: GPL-3.0-or-later
// game/campaign/scenario.cpp - see scenario.h
#include "game/campaign/scenario.h"

#include "core/localization.h"
#include "core/log.h"
#include "core/strings.h"
#include "core/vfs.h"
#include "game/campaign/sandbox.h"
#include "game/city/city_join.h"
#include "render/scene/lighting.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

namespace fs = std::filesystem;

namespace reborn {

bool ParseCameraStart(const std::string& text, CameraStart& c) {
    float v[5];
    if (ParseFloats(text, v, 5) != 5) return false;
    c = {v[0], v[1], v[2], v[3], v[4]};
    return true;
}

namespace {

/// `top` with every key of `base` it does not set itself.
IniFile Overlay(const IniFile& top, const IniFile& base) {
    std::string text;
    std::set<std::string> done;
    auto emit = [&](const std::string& name) {
        if (name.empty() || !done.insert(name).second) return;
        text += "[" + name + "]\n";
        std::set<std::string> keys;
        if (const IniFile::Section* t = top.Find(name))
            for (const auto& [key, value] : t->values)
                if (keys.insert(key).second) text += key + " = " + value + "\n";
        if (const IniFile::Section* b = base.Find(name))
            for (const auto& [key, value] : b->values)
                if (keys.insert(key).second) text += key + " = " + value + "\n";
    };
    for (const IniFile::Section& s : top.Sections()) emit(s.name);
    for (const IniFile::Section& s : base.Sections()) emit(s.name);
    IniFile out;
    out.Parse(text);
    return out;
}

void ReadHeader(Scenario& s) {
    s.name = s.ini.Get("scenario", "name", s.name);
    s.description = s.ini.Get("scenario", "description", s.description);
    // Reborn's own scenarios bring their German (shown on a German copy)
    GetLocalization().AddGerman(s.name, s.ini.Get("scenario", "name_de"));
    GetLocalization().AddGerman(s.description, s.ini.Get("scenario", "description_de"));
    s.type = ToLower(s.ini.Get("scenario", "type", "viewer"));
    s.level = s.ini.Get("scenario", "level");
    s.music = s.ini.Get("scenario", "music");
    s.order = s.ini.GetInt("scenario", "order", 100);
    s.hour = s.ini.GetFloat("scenario", "hour", -1.f);
    s.timeSpeed = s.ini.GetFloat("scenario", "timespeed", 0.f);
    s.hasCamera = ParseCameraStart(s.ini.Get("scenario", "camera"), s.camera);
    s.weather = ToLower(Trim(s.ini.Get("scenario", "weather")));
}

}  // namespace

std::string SkirmishBoss(int slot, const std::string& yours) {
    // you play `yours`; the computer families take the other brothers in turn
    static const char* const kBrothers[] = {"MARIO", "SONNY", "ROMANO", "ANGELO"};
    if (slot == 0) return ToUpper(yours);
    std::vector<std::string> others;
    for (const char* b : kBrothers)
        if (ToUpper(yours) != b) others.push_back(b);
    return others[(size_t)(slot - 1) % others.size()];
}

std::string ChapterLevel(int number) {
    IniFile list;
    if (number < 1 || !list.Load("data/maps/singleplayer.ini")) return {};
    int n = 0;
    for (const IniFile::Section& section : list.Sections()) {
        const std::string level = section.Get("mapfile");
        if (level.empty() || ToLower(level).find("/conquest/") == std::string::npos) continue;
        if (++n == number) return level;
    }
    return {};
}

namespace {

/// A map of the lobby from its level ini; false if that is no conquest map.
bool ReadSkirmishMap(const std::string& level, SkirmishMap& m, std::string* tileMap = nullptr) {
    IniFile info;
    if (level.empty() || !info.Load(level)) return false;
    if (ToUpper(info.Get("lobby", "type")).find("CONQUEST") == std::string::npos) return false;
    m.level = level;
    m.area = Trim(info.Get("lobby", "area"));
    m.name = Trim(info.Get("lobby", "name", level));
    m.setup = Trim(info.Get("lobby", "setup"));
    m.image = info.Get("lobby", "image");
    m.headline = info.Get("startup", "splashheadline");
    m.story = info.Get("startup", "splashtext");
    m.numPlayers = std::clamp(info.GetInt("logic", "numplayers", 2), 2, 8);
    if (tileMap) *tileMap = Vfs::Normalize(info.Get("maps", "tilemap"));
    return true;
}

}  // namespace

std::vector<SkirmishMap> SkirmishMaps() {
    std::vector<SkirmishMap> maps;
    IniFile list;
    if (!list.Load("data/maps/multiplayer.ini")) return maps;
    for (const IniFile::Section& section : list.Sections()) {
        SkirmishMap m;
        if (ReadSkirmishMap(section.Get("mapfile"), m)) maps.push_back(m);
    }
    return maps;
}

std::vector<SkirmishMap> SandboxMaps() {
    // a district's whole map is its base.fmp (the chapters and the smaller skirmish maps use 01 - 04); of the maps
    // on it, the one with the most families
    std::vector<SkirmishMap> maps;
    IniFile list;
    if (list.Load("data/maps/multiplayer.ini"))
        for (const IniFile::Section& section : list.Sections()) {
            SkirmishMap m;
            std::string tileMap;
            if (!ReadSkirmishMap(section.Get("mapfile"), m, &tileMap) || !EndsWith(tileMap, "/base.fmp")) continue;
            auto same = std::find_if(maps.begin(), maps.end(), [&](const SkirmishMap& other) { return other.area == m.area; });
            if (same == maps.end()) maps.push_back(m);
            else if (m.numPlayers > same->numPlayers) *same = m;
        }
    SkirmishMap city;
    if (ReadSkirmishMap(kCityLevel, city)) maps.push_back(city);
    return maps;
}

std::string SandboxFameKey(const std::string& level) { return Vfs::Normalize(level) + " (sandbox)"; }

Scenario MakeSandboxScenario(const SkirmishMap& map, const std::string& familyName, const std::string& boss,
                             const std::vector<int>& computerLevels, const SandboxRules& rules) {
    // the families die out as in an endless skirmish; the sandbox's goals decide who wins (ConquestMode)
    Scenario s = MakeSkirmishScenario(map, familyName, boss, computerLevels, 1);
    const int civilians = s.ini.GetInt("units", "civilians", 45) * std::clamp(rules.Int("people"), 0, 200) / 100;
    const std::string police = ToLower(rules.Text("police")), fog = ToLower(rules.Text("fogofwar"));
    const std::string start = ToLower(rules.Text("start"));
    std::string text = "[Units]\nCivilians = " + std::to_string(civilians) + "\nPolice = " +
                       (police == "off" ? "0" : police == "strong" ? "2" : "1") + "\nChief = " + std::to_string(rules.Int("chief")) +
                       "\n[Scenario]\nFogOfWar = " + (fog == "off" ? "0" : fog == "all" ? "2" : "1") + "\n";
    const std::string weather = ToLower(rules.Text("weather"));
    if (weather != "settings" && !weather.empty()) text += "Weather = " + weather + "\n";
    // arrival: the standard setup and the skirmish maps' boss graph (as the "Vincenzo Safehouse" maps); takedown: the
    // same setup without his jobs; boss: the map's own setup without a boss, or noboss.lua
    const std::string own = s.ini.Get("conquest", "mapsetup");
    if (start != "boss") text += std::string("[Conquest]\nMapSetup = ") + kDefaultMapSetup + "\nBossGraph = " +
                                 (start == "takedown" ? "none" : kSkirmishBossGraph) + "\n";
    else
        text += "[Conquest]\nMapSetup = " + (ToLower(own).find("noboss") != std::string::npos ? own : std::string(kNoBossMapSetup)) +
                "\nBossGraph = none\n";
    IniFile overlay;
    overlay.Parse(text + rules.IniText());
    s.ini = Overlay(overlay, s.ini);
    if (const int hour = rules.Int("hour"); hour >= 0) s.hour = (float)std::min(hour, 23);
    s.timeSpeed = s.timeSpeed * (float)std::clamp(rules.Int("clock"), 0, 1000) / 100.f;
    s.weather = weather == "settings" ? std::string() : weather;
    s.fameKey = SandboxFameKey(map.level);
    return s;
}

Scenario MakeSkirmishScenario(const SkirmishMap& map, const std::string& familyName, const std::string& boss,
                              const std::vector<int>& computerLevels, int victory) {
    Scenario s = MakeChapterScenario(map.level, familyName);
    // the slots of the lobby: yours, then every computer family that is not NO CPU, in order
    std::string players = "[Players]\nType0 = " + ToUpper(boss) + "\nLevel0 = 3\n";
    int families = 0;
    for (int level : computerLevels) {
        if (level <= 0) continue;
        ++families;
        const std::string n = std::to_string(families);
        players += "Type" + n + " = " + SkirmishBoss(families, boss) + "\nLevel" + n + " = " + std::to_string(std::min(level, 4)) + "\n";
    }
    IniFile overlay;
    static const char* const kVictory[3] = {"all", "endless", "none"};
    overlay.Parse("[Conquest]\nAIFamilies = " + std::to_string(families) + "\nVictory = " + kVictory[std::clamp(victory, 0, 2)] +
                  "\n" + players);
    s.ini = Overlay(overlay, s.ini);
    s.name = map.area.empty() ? map.name : map.area + " - " + map.name;
    return s;
}

Scenario MakeChapterScenario(const std::string& levelIniPath, const std::string& familyName, int capoXp) {
    Scenario s;
    s.source = "Gangland";
    s.chapter = levelIniPath;
    IniFile info;
    if (!info.Load(levelIniPath)) LogWarn("chapter: %s not found", levelIniPath.c_str());
    // the families of the map: [AIPlayers] Disabled only switches their managers off (the challenges' enemy family
    // is run by the map's scripts, 0x56d310 does not start an AIPlayer for it)
    const int rivals = std::max(0, info.GetInt("logic", "numplayers", 2) - 1);
    // milestone 10: a multiplayer map played as a skirmish - the default setup and the player slots
    const bool skirmish = ToUpper(info.Get("lobby", "type")).find("MULTIPLAYER") != std::string::npos;
    std::string setup = info.Get("logic", "setup");
    if (setup.empty() && skirmish) setup = kDefaultMapSetup;   // gangland.exe's default (0x694... stdsetup.lua)
    // everything comes from the player's files; Reborn only says which of its modes runs them
    std::string text = "[Scenario]\nType = conquest\nLevel = " + levelIniPath + "\n";
    // the original's clock runs in its levels: day and night come and go (a game hour in 30 s)
    text += "TimeSpeed = " + std::to_string(kOriginalClockSpeed) + "\n";
    text += "Name = " + info.Get("lobby", "name", levelIniPath) + "\n";
    text += "[Units]\nPlayer = NONE\nCivilians = " + std::to_string(info.GetInt("logic", "numcivilians", 45)) +
            "\nTraffic = " + std::to_string(info.GetInt("logic", "numvehicles", 6)) + "\n";
    text += "[Features]\nFamily = 1\nEconomy = 1\nRecruiting = 1\nDynasty = 1\n";
    text += "[Family]\nCapoXp = " + std::to_string(std::max(0, capoXp)) + "\n";
    if (!familyName.empty()) text += "Name = " + familyName + "\n";
    text += "[Conquest]\nMapSetup = " + setup + "\nBossGraph = " + info.Get("logic", "bossgraph") +
            "\nWorld = " + info.Get("logic", "worldscript") + "\nAIFamilies = " + std::to_string(rivals) + "\n";
    if (skirmish) {
        // the slots as the original's lobby fills them by default: you with your boss, the others normal computers,
        // each with another of the brothers (SkirmishSlots in game/campaign/scenario.h)
        text += "[Players]\n";
        for (int i = 0; i <= rivals; ++i)
            text += "Type" + std::to_string(i) + " = " + SkirmishBoss(i, "MARIO") + "\nLevel" + std::to_string(i) + " = 3\n";
    }
    s.ini.Parse(text);
    ReadHeader(s);
    s.description = info.Get("startup", "splashtext");
    return s;
}

bool LoadScenarioFile(const std::string& diskPath, const std::string& source, Scenario& s) {
    std::ifstream in(fs::u8path(diskPath), std::ios::binary);
    if (!in) return false;
    std::stringstream text;
    text << in.rdbuf();
    s.ini.Parse(text.str());
    // a chapter of the original with this file's changes on top
    if (const std::string chapter = s.ini.Get("scenario", "chapter"); !chapter.empty()) {
        const bool number = chapter.find_first_not_of("0123456789") == std::string::npos;
        const std::string level = number ? ChapterLevel(std::atoi(chapter.c_str())) : chapter;
        if (level.empty()) {
            LogWarn("scenario %s: chapter %s not found", diskPath.c_str(), chapter.c_str());
            return false;
        }
        const Scenario base = MakeChapterScenario(level);
        s.ini = Overlay(s.ini, base.ini);
        s.chapter = level;
        s.description = base.description;
    }

    s.file = diskPath;
    s.source = source;
    s.name = fs::u8path(diskPath).stem().u8string();
    ReadHeader(s);
    return !s.level.empty();
}

Scenario MakeFreeRoamScenario(const std::string& levelIniPath) {
    Scenario s;
    s.level = levelIniPath;
    s.source = "Gangland";
    s.type = "viewer";
    IniFile ini;
    if (ini.Load(levelIniPath)) {
        const std::string type = ini.Get("lobby", "type");
        s.name = ini.Get("lobby", "area") + " - " + ini.Get("lobby", "name");
        s.description = (type.empty() ? std::string() : type + ". ") + ini.Get("startup", "splashtext");
    } else {
        s.name = levelIniPath;
    }
    return s;
}

std::vector<Scenario> LoadScenarioDirectory(const std::string& directory, const std::string& source) {
    std::vector<Scenario> result;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(fs::u8path(directory), ec)) {
        if (ToLower(entry.path().extension().u8string()) != ".ini") continue;
        Scenario s;
        if (LoadScenarioFile(entry.path().u8string(), source, s)) result.push_back(std::move(s));
        else LogWarn("scenario ignored (no Level=): %s", entry.path().u8string().c_str());
    }
    if (!result.empty()) LogInfo("Scenarios: %zu from %s", result.size(), source.c_str());
    return result;
}

void SortScenarios(std::vector<Scenario>& scenarios) {
    std::stable_sort(scenarios.begin(), scenarios.end(), [](const Scenario& a, const Scenario& b) {
        return a.order != b.order ? a.order < b.order : a.name < b.name;
    });
}

IniFile OverlayIni(const IniFile& top, const IniFile& base) { return Overlay(top, base); }

}  // namespace reborn
