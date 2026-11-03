// game/scenario.cpp - see scenario.h
#include "game/scenario.h"

#include "core/localization.h"
#include "core/log.h"
#include "core/strings.h"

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
}

}  // namespace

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

Scenario MakeChapterScenario(const std::string& levelIniPath, const std::string& familyName, int capoXp) {
    Scenario s;
    s.source = "Gangland";
    s.chapter = levelIniPath;
    IniFile info;
    if (!info.Load(levelIniPath)) LogWarn("chapter: %s not found", levelIniPath.c_str());
    const bool aiOff = info.GetInt("aiplayers", "disabled", 0) != 0;
    const int rivals = aiOff ? 0 : std::max(0, info.GetInt("logic", "numplayers", 2) - 1);
    // everything comes from the player's files; Reborn only says which of its modes runs them
    std::string text = "[Scenario]\nType = conquest\nLevel = " + levelIniPath + "\n";
    text += "Name = " + info.Get("lobby", "name", levelIniPath) + "\n";
    text += "[Units]\nPlayer = NONE\nCivilians = " + std::to_string(info.GetInt("logic", "numcivilians", 45)) +
            "\nTraffic = " + std::to_string(info.GetInt("logic", "numvehicles", 6)) + "\n";
    text += "[Features]\nFamily = 1\nEconomy = 1\nRecruiting = 1\nDynasty = 1\n";
    text += "[Family]\nCapoXp = " + std::to_string(std::max(0, capoXp)) + "\n";
    if (!familyName.empty()) text += "Name = " + familyName + "\n";
    text += "[Conquest]\nMapSetup = " + info.Get("logic", "setup") + "\nBossGraph = " + info.Get("logic", "bossgraph") +
            "\nWorld = " + info.Get("logic", "worldscript") + "\nAIFamilies = " + std::to_string(rivals) + "\n";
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

}  // namespace reborn
