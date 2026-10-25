// Gangland Reborn - test scenarios (Reborn/scenarios/*.ini), selectable from the main menu.
//
// [Scenario]
// Name        = Little Italy by night
// Description = Free camera over the first conquest map at 22:00.
// Order       = 10                       ; sort key in the menu
// Type        = viewer                   ; viewer | movement | shootout | mission
// Level       = data/maps/conquest/little_italy/con1/little_italy.ini
// Hour        = 22                       ; start time (default: level StartHour)
// TimeSpeed   = 0                        ; game hours per real second
// Camera      = x,z,yaw,pitch,distance   ; optional start camera
// Music       = data/streams/conquests/italian_night.ogg   ; optional
// Further sections are read by the scenario type (units, vehicles, script, ...).
#pragma once
#include "core/ini.h"
#include <string>
#include <vector>

namespace gl
{

    struct Scenario
    {
        std::string file;
        std::string name, description, type = "viewer", level, music;
        int order = 100;
        float hour = -1, timeSpeed = 0;
        bool hasCamera = false;
        float camera[5] = {};
        Ini ini; // full file for type-specific sections
    };

    std::vector<Scenario> LoadScenarios(const std::string &dir);
    bool LoadScenarioFile(const std::string &path, Scenario &out);

} // namespace gl
