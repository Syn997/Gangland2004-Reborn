// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  core/ini_file.h - Reader for the game's .ini dialect
// =====================================================================================================
//  The original game keeps almost all of its content in .ini files (levels, tile objects, characters,
//  vehicles, weapons, AI settings ...). Reborn reads the same files, so every value can be changed by
//  a mod without touching code.
//
//  Dialect:
//      // comment          # comment          ; comment
//      [Section]                     section and key names are case-insensitive
//      Key = Value                   values keep their case; trailing "// comment" is stripped
//      [12]                          numbered sections are common (tile object ids)
//
//  Usage:
//      IniFile ini;
//      if (ini.Load("data/maps/conquest/little_italy/con1/little_italy.ini")) {
//          std::string map = ini.Get("Maps", "TileMap");
//          float hour = ini.GetFloat("Environment", "StartHour", 12.f);
//          for (const auto& section : ini.Sections()) { ... }
//      }
// =====================================================================================================
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace reborn {

class IniFile {
public:
    struct Section {
        std::string name;                                          // lower-case
        std::vector<std::pair<std::string, std::string>> values;   // key (lower-case), value

        std::string Get(const std::string& key, const std::string& fallback = "") const;
        int GetInt(const std::string& key, int fallback = 0) const;
        float GetFloat(const std::string& key, float fallback = 0.f) const;
        bool Has(const std::string& key) const;
    };

    /// Reads a file through the virtual file system (so mods can replace it). False if missing.
    bool Load(const std::string& vfsPath);
    /// Parses text directly (used for files outside the VFS, e.g. scenarios).
    void Parse(const std::string& text);

    const Section* Find(const std::string& section) const;
    const std::vector<Section>& Sections() const { return mSections; }
    const std::string& Path() const { return mPath; }

    std::string Get(const std::string& section, const std::string& key, const std::string& fallback = "") const;
    int GetInt(const std::string& section, const std::string& key, int fallback = 0) const;
    float GetFloat(const std::string& section, const std::string& key, float fallback = 0.f) const;

private:
    std::string mPath;
    std::vector<Section> mSections;   // index 0 holds keys that appear before the first [section]
};

}  // namespace reborn
