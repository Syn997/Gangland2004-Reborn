// game/scenario.cpp - see scenario.h
#include "game/scenario.h"

#include "core/log.h"
#include "core/strings.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace reborn {

bool ParseCameraStart(const std::string& text, CameraStart& c) {
    float v[5];
    if (ParseFloats(text, v, 5) != 5) return false;
    c = {v[0], v[1], v[2], v[3], v[4]};
    return true;
}

bool LoadScenarioFile(const std::string& diskPath, const std::string& source, Scenario& s) {
    std::ifstream in(fs::u8path(diskPath), std::ios::binary);
    if (!in) return false;
    std::stringstream text;
    text << in.rdbuf();
    s.ini.Parse(text.str());

    s.file = diskPath;
    s.source = source;
    s.name = s.ini.Get("scenario", "name", fs::u8path(diskPath).stem().u8string());
    s.description = s.ini.Get("scenario", "description");
    s.type = ToLower(s.ini.Get("scenario", "type", "viewer"));
    s.level = s.ini.Get("scenario", "level");
    s.music = s.ini.Get("scenario", "music");
    s.order = s.ini.GetInt("scenario", "order", 100);
    s.hour = s.ini.GetFloat("scenario", "hour", -1.f);
    s.timeSpeed = s.ini.GetFloat("scenario", "timespeed", 0.f);
    s.hasCamera = ParseCameraStart(s.ini.Get("scenario", "camera"), s.camera);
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
