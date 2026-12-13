// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/campaign/save_game.h - Saved games: file format, writer and the list for the load screen
// =====================================================================================================
//  A saved game is a text file in the ini dialect (readable, easy to debug), next to a small .bmp
//  thumbnail of the moment it was saved:
//
//      [Save]                     written by the App
//      Version = 1
//      Title = Meeting Vincenzo - Kill Jimmy's soldier
//      Profile = Mario
//      Scenario = scenarios/10_meeting_vincenzo.ini     relative to the Reborn folder when inside it
//      Campaign = data/maps/conquest/...ini              set when it is a campaign chapter
//      Created = 2026-10-25 17:15
//      PlayTime = 312.5                                  seconds of mission time
//      Hour = 11.2   ClockSpeed = 0   Camera = x,z,yaw,pitch,distance
//
//      [World] [Unit1..n] [Car1..n]                      written by TacticalMode (units, cars, buildings)
//      [Mission]                                         written by MissionMode (stage, objectives, Lua state)
//
//  Values with characters the ini dialect treats specially ("//" comments, line breaks) are stored with
//  EncodeValue(); the Lua state of a mission is stored hex-encoded.
// =====================================================================================================
#pragma once

#include "core/ini_file.h"

#include <string>
#include <vector>

namespace reborn {

/// Builds the text of a save file section by section.
class SaveWriter {
public:
    void Section(const std::string& name);
    void Set(const std::string& key, const std::string& value);   // value is encoded
    void Set(const std::string& key, const char* value) { Set(key, std::string(value)); }
    void Set(const std::string& key, float value);
    void Set(const std::string& key, int value);
    void Set(const std::string& key, bool value) { Set(key, value ? 1 : 0); }
    const std::string& Text() const { return mText; }
    bool WriteFile(const std::string& diskPath) const;

private:
    std::string mText;
};

/// Reading back: Get() of a value written with SaveWriter::Set(string).
std::string SaveValue(const IniFile::Section& section, const std::string& key, const std::string& fallback = "");
std::string SaveValue(const IniFile& ini, const std::string& section, const std::string& key,
                      const std::string& fallback = "");

/// "%"-escapes '%', "//", ';', '#' and control characters such as line breaks (and back).
std::string EncodeValue(const std::string& text);
std::string DecodeValue(const std::string& text);
std::string HexEncode(const std::string& bytes);
std::string HexDecode(const std::string& hex);

/// What the load screen shows of a save.
struct SaveInfo {
    std::string path, thumbnail;   // disk paths
    std::string title, profile, scenario, campaign, created, kind;
    float playTime = 0;
    bool skirmish = false;   // a FREE MODE game (it keeps its players: [Save] SkirmishBoss)
};

bool ReadSaveFile(const std::string& diskPath, IniFile& out);
bool ReadSaveInfo(const std::string& diskPath, SaveInfo& out);
/// Every *.sav below `savefilesDirectory` (all profiles, or only `profile`), newest first.
std::vector<SaveInfo> ListSaves(const std::string& savefilesDirectory, const std::string& profile = "");
/// Removes a save and its thumbnail.
bool DeleteSave(const SaveInfo& save);
/// "312.5" -> "5:12"
std::string FormatPlayTime(float seconds);

}  // namespace reborn
