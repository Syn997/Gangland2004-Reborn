// =====================================================================================================
//  game/scenario.h - Scenarios: small ini files that start a level in a given game mode
// =====================================================================================================
//  Scenarios are listed in the main menu. They are read from Reborn/scenarios/ and from the
//  scenarios/ folder of every enabled mod, so new test maps or mini games need no code.
//
//      [Scenario]
//      Name        = Little Italy by night
//      Description = Free camera over the first conquest map at 22:00.
//      Order       = 10                         sort key in the menu (default 100)
//      Type        = viewer                     game mode, see app/game_mode.h (viewer, gallery, movement ...)
//      Level       = data/maps/conquest/little_italy/con1/little_italy.ini
//      Hour        = 22                         start time (default: the level's StartHour)
//      TimeSpeed   = 0                          game hours per real second
//      Camera      = x,z,yaw,pitch,distance     optional start camera
//      Music       = data/streams/...ogg        optional; default is the level's day/night music
//
//  Further sections belong to the game mode ([Gallery], [Movement] ...); it reads them from `ini`.
//
//  Campaign chapters need no file: MakeChapterScenario builds the scenario from the original files
//  (data/maps/singleplayer.ini and the level ini's [Lobby], [Logic], [AIPlayers]). A file can start from a
//  chapter and change parts of it (tests, mods):
//
//      [Scenario]
//      Chapter = 1                              the first Conquest map of singleplayer.ini (or a level ini path)
//      [Test]
//      PlayerDamageTaken = 0.15                 everything else as the chapter has it
// =====================================================================================================
#pragma once

#include "core/ini_file.h"

#include <string>
#include <vector>

namespace reborn {

struct CameraStart {
    float x = 0, z = 0, yaw = 0, pitch = 0, distance = 0;
};

struct Scenario {
    std::string file;          // disk path of the .ini ("" for free-roam levels)
    std::string source;        // "Reborn" or the name of the mod that ships it
    std::string name, description;
    std::string type = "viewer";
    std::string level;         // virtual path of the level ini
    std::string music;
    int order = 100;
    float hour = -1;           // < 0: level default
    float timeSpeed = 0;
    bool hasCamera = false;
    CameraStart camera;
    std::string chapter;       // level ini of the original chapter it runs ("" = none)
    IniFile ini;               // the whole file, for the game mode's own sections

    bool IsFreeRoam() const { return file.empty(); }
};

/// Reads one scenario file from disk. False if unreadable or without Level=.
bool LoadScenarioFile(const std::string& diskPath, const std::string& source, Scenario& out);

/// A campaign chapter straight from the original files: conquest mode, the level's own scripts
/// ([Logic] Setup / WorldScript / BossGraph), its people and cars ([Logic] NumCivilians / NumVehicles) and its
/// rival families (NumPlayers - 1, none if [AIPlayers] Disabled). `familyName`: the player's family; `capoXp`: the
/// experience the hero brings from the chapters before (the profile's, see game/profiles.h).
Scenario MakeChapterScenario(const std::string& levelIniPath, const std::string& familyName = "", int capoXp = 0);
/// The level ini of campaign chapter `number` (1 = the first Conquest map of data/maps/singleplayer.ini), or "".
std::string ChapterLevel(int number);

/// A free-roam pseudo scenario for a level (viewer mode, info from the level's [Lobby]/[Startup]).
Scenario MakeFreeRoamScenario(const std::string& levelIniPath);

/// Parses "x,z,yaw,pitch,distance".
bool ParseCameraStart(const std::string& text, CameraStart& out);

/// All *.ini scenarios in a directory, tagged with `source`.
std::vector<Scenario> LoadScenarioDirectory(const std::string& directory, const std::string& source);

/// Sorts by Order, then name.
void SortScenarios(std::vector<Scenario>& scenarios);

}  // namespace reborn
