// =====================================================================================================
//  app/command_line.h - Command line options
// =====================================================================================================
//  GanglandReborn [options]
//      --game <folder>          Gangland installation (default: searched from the exe upwards)
//      --scenario <file.ini>    start a scenario directly
//      --level <n | path>       start free roam on level n (see --list) or a level ini
//      --hour <0-24>            override the start time
//      --cam x,z,yaw,pitch,dist override the start camera
//      --size WxH               window size (default 1600x900)
//      --fullscreen
//      --list                   print all levels and exit
//      --lua-test               load every original Lua script and exit
//
//  Automated tests (used to check every build; renders off-screen at fixed 30 fps):
//      --shot <out.bmp>         run, save a screenshot, exit
//      --screen main|scenarios|freeroam|options|loading     which menu to capture
//      --seconds <s>            simulated time before the screenshot
//      --click x,y              inject a left click on the 1024x768 canvas (repeatable)
// =====================================================================================================
#pragma once

#include "game/scenario.h"

#include <string>
#include <vector>

namespace reborn {

struct AppOptions {
    std::string gameRoot;          // Gangland installation
    std::string rebornRoot;        // folder of the executable (scenarios/, mods/, reborn.log)
    std::string startScenario, startLevel;
    float hour = -1.f;
    bool hasCamera = false;
    CameraStart camera;
    int width = 1600, height = 900;
    bool fullscreen = false;
    bool listLevels = false, luaTest = false;

    // automated test run
    std::string shotPath, shotScreen;
    float shotSeconds = 0.f;
    std::vector<std::string> shotClicks;

    bool AutomatedTest() const { return !shotPath.empty(); }
};

/// Parses argv. Unknown options are logged and ignored.
AppOptions ParseCommandLine(int argc, char** argv);

}  // namespace reborn
