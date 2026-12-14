// SPDX-License-Identifier: GPL-3.0-or-later
// game/campaign/profiles.cpp - see profiles.h
#include "game/campaign/profiles.h"

#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace reborn {

namespace {

const char* const kProfileFile = "profile.ini";
const char* const kIndexFile = "profiles.ini";

bool ReadIni(const fs::path& path, IniFile& ini) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::stringstream text;
    text << in.rdbuf();
    ini.Parse(text.str());
    return true;
}

Difficulty ParseDifficulty(const std::string& text) {
    const std::string t = ToLower(text);
    if (t == "easy") return Difficulty::Easy;
    if (t == "hard") return Difficulty::Hard;
    return Difficulty::Normal;
}

std::string FormatNow(const char* format) {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char text[32];
    std::strftime(text, sizeof(text), format, &local);
    return text;
}

}  // namespace

// ------------------------------------------------------------------------------------------ helpers

const char* DifficultyName(Difficulty difficulty) {
    switch (difficulty) {
    case Difficulty::Easy: return "Easy";
    case Difficulty::Hard: return "Hard";
    default: return "Normal";
    }
}

// gangland.exe 0x4f3f74: a family a person plays gets the damage factor (family +0x1B0, used by 0x4aa910) of
// [Logic] ArmorEasy / ArmorNormal / ArmorHard - 0.3 / 1.0 / 1.5 by default; every other family keeps 1.0
float PlayerDamageTaken(Difficulty difficulty) {
    return difficulty == Difficulty::Easy ? 0.3f : difficulty == Difficulty::Hard ? 1.5f : 1.f;
}

float EnemyDamageTaken(Difficulty) { return 1.f; }

// 0x4ccc40: 0.4 / 0.2 / 0.1 by the profile's SinglePlayerDifficulty
float CrateChance(Difficulty difficulty) {
    return difficulty == Difficulty::Easy ? 0.4f : difficulty == Difficulty::Hard ? 0.1f : 0.2f;
}

bool Profile::HasCompleted(const std::string& missionId) const {
    return std::find(completed.begin(), completed.end(), ToLower(missionId)) != completed.end();
}

const std::vector<std::string>& ProfilePortraits() {
    static const std::vector<std::string> portraits = {"mario", "angelo", "romano", "sonny"};
    return portraits;
}

std::string PortraitImage(const std::string& portrait) {
    return "data/user_interface/preplay/profileview/pic_" + ToLower(portrait) + ".png";
}

std::string NowText() { return FormatNow("%Y-%m-%d %H:%M:%S"); }
std::string NowFileStamp() { return FormatNow("%Y%m%d_%H%M%S"); }

// ------------------------------------------------------------------------------------------ store

bool ProfileStore::ValidName(const std::string& name) {
    if (Trim(name).empty() || name.size() > kMaxNameLength) return false;
    for (unsigned char c : name)
        if (!std::isalnum(c) && c != ' ' && c != '-' && c != '_') return false;
    return name.front() != ' ' && name.back() != ' ';
}

void ProfileStore::Open(const std::string& directory) {
    mDirectory = directory;
    mProfiles.clear();
    std::error_code ec;
    fs::create_directories(fs::u8path(directory), ec);
    for (const auto& entry : fs::directory_iterator(fs::u8path(directory), ec)) {
        if (!entry.is_directory(ec)) continue;
        Profile p;
        if (LoadProfile(entry.path().u8string(), p)) mProfiles.push_back(std::move(p));
    }
    // most recently played first
    std::sort(mProfiles.begin(), mProfiles.end(),
              [](const Profile& a, const Profile& b) { return a.lastPlayed > b.lastPlayed; });
    IniFile index;
    if (ReadIni(fs::u8path(directory) / kIndexFile, index)) {
        mLastUsed = index.Get("profiles", "last");
        mLastTab = index.Get("profiles", "tab");
    }
    if (!Find(mLastUsed)) mLastUsed = mProfiles.empty() ? "" : mProfiles.front().name;
    LogInfo("Profiles: %zu in %s", mProfiles.size(), directory.c_str());
}

bool ProfileStore::LoadProfile(const std::string& folder, Profile& p) const {
    IniFile ini;
    if (!ReadIni(fs::u8path(folder) / kProfileFile, ini)) return false;
    p.folder = folder;
    p.name = ini.Get("profile", "name", fs::u8path(folder).filename().u8string());
    p.portrait = ToLower(ini.Get("profile", "portrait", "mario"));
    p.difficulty = ParseDifficulty(ini.Get("profile", "difficulty", "normal"));
    p.created = ini.Get("profile", "created");
    p.lastPlayed = ini.Get("profile", "lastplayed", p.created);
    for (const std::string& id : SplitList(ini.Get("campaign", "completed"))) p.completed.push_back(ToLower(id));
    p.spouseType = ToUpper(Trim(ini.Get("family", "spouse")));
    for (const std::string& type : SplitList(ini.Get("campaign", "superunits"))) p.superUnits.push_back(ToUpper(Trim(type)));
    p.carriedFrom = ToLower(Trim(ini.Get("family", "from")));
    p.sandboxRules = Trim(ini.Get("sandbox", "rules"));
    for (const std::string& entry : SplitList(ini.Get("family", "children"))) {   // TYPE:xp, ...
        const size_t colon = entry.find(':');
        p.children.push_back({ToUpper(Trim(entry.substr(0, colon))), colon == std::string::npos ? 0 : std::atoi(entry.substr(colon + 1).c_str())});
    }
    for (const std::string& entry : SplitList(ini.Get("campaign", "heroxp"))) {   // id=xp, ...
        const size_t eq = entry.rfind('=');
        if (eq != std::string::npos) p.heroXp[ToLower(Trim(entry.substr(0, eq)))] = std::atoi(entry.substr(eq + 1).c_str());
    }
    return true;
}

Profile* ProfileStore::Find(const std::string& name) {
    for (Profile& p : mProfiles)
        if (ToLower(p.name) == ToLower(name)) return &p;
    return nullptr;
}

Profile* ProfileStore::Create(const std::string& rawName, const std::string& portrait, Difficulty difficulty,
                              std::string& error) {
    const std::string name = Trim(rawName);
    if (!ValidName(name)) {
        error = name.empty() ? "Please enter a name." : "Use letters, digits, space, - or _ (16 at most).";
        return nullptr;
    }
    if (Find(name)) {
        error = "A profile called " + name + " already exists.";
        return nullptr;
    }
    Profile p;
    p.name = name;
    p.portrait = portrait;
    p.difficulty = difficulty;
    p.created = p.lastPlayed = NowText();
    p.folder = (fs::u8path(mDirectory) / fs::u8path(name)).u8string();
    std::error_code ec;
    fs::create_directories(fs::u8path(p.folder), ec);
    if (!Save(p)) {
        error = "Could not write " + p.folder;
        return nullptr;
    }
    mProfiles.insert(mProfiles.begin(), p);
    SetLastUsed(name);
    return &mProfiles.front();
}

bool ProfileStore::Delete(const std::string& name) {
    auto it = std::find_if(mProfiles.begin(), mProfiles.end(),
                           [&](const Profile& p) { return ToLower(p.name) == ToLower(name); });
    if (it == mProfiles.end()) return false;
    std::error_code ec;
    fs::remove_all(fs::u8path(it->folder), ec);
    mProfiles.erase(it);
    if (ToLower(mLastUsed) == ToLower(name)) SetLastUsed(mProfiles.empty() ? "" : mProfiles.front().name);
    return !ec;
}

bool ProfileStore::Save(const Profile& p) const {
    std::ofstream out(fs::u8path(p.folder) / kProfileFile, std::ios::binary);
    if (!out) return false;
    std::string completed;
    for (const std::string& id : p.completed) completed += (completed.empty() ? "" : ", ") + id;
    out << "[Profile]\n"
        << "Name = " << p.name << "\n"
        << "Portrait = " << p.portrait << "\n"
        << "Difficulty = " << ToLower(DifficultyName(p.difficulty)) << "\n"
        << "Created = " << p.created << "\n"
        << "LastPlayed = " << p.lastPlayed << "\n\n"
        << "[Campaign]\n"
        << "Completed = " << completed << "\n";
    std::string xp;
    for (const auto& [id, value] : p.heroXp) xp += (xp.empty() ? "" : ", ") + id + "=" + std::to_string(value);
    out << "HeroXp = " << xp << "\n";
    std::string units;
    for (const std::string& type : p.superUnits) units += (units.empty() ? "" : ", ") + type;
    out << "SuperUnits = " << units << "\n";
    std::string children;
    for (const auto& [type, childXp] : p.children) children += (children.empty() ? "" : ", ") + type + ":" + std::to_string(childXp);
    out << "\n[Family]\n"
        << "Spouse = " << p.spouseType << "\n"
        << "Children = " << children << "\n"
        << "From = " << p.carriedFrom << "\n";
    if (!p.sandboxRules.empty()) out << "\n[Sandbox]\nRules = " << p.sandboxRules << "\n";
    return true;
}

void ProfileStore::SetLastUsed(const std::string& name) {
    mLastUsed = name;
    WriteIndex();
}

void ProfileStore::SetLastTab(const std::string& tab) {
    if (tab == mLastTab) return;
    mLastTab = tab;
    WriteIndex();
}

void ProfileStore::WriteIndex() const {
    std::ofstream out(fs::u8path(mDirectory) / kIndexFile, std::ios::binary);
    if (!out) return;
    out << "[Profiles]\nLast = " << mLastUsed << "\n";
    if (!mLastTab.empty()) out << "Tab = " << mLastTab << "\n";
}

}  // namespace reborn
