// SPDX-License-Identifier: GPL-3.0-or-later
// app/command_line.cpp - see command_line.h
#include "app/command_line.h"

#include <cstdio>
#include <cstdlib>

namespace reborn {

AppOptions ParseCommandLine(int argc, char** argv) {
    AppOptions o;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto value = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };

        if (arg == "--game") o.gameRoot = value();
        else if (arg == "--scenario") o.startScenario = value();
        else if (arg == "--chapter") o.startChapter = std::atoi(value().c_str());
        else if (arg == "--level") o.startLevel = value();
        else if (arg == "--hour") o.hour = (float)std::atof(value().c_str());
        else if (arg == "--cam") o.hasCamera = ParseCameraStart(value(), o.camera);
        else if (arg == "--size") o.hasSize = std::sscanf(value().c_str(), "%dx%d", &o.width, &o.height) == 2;
        else if (arg == "--fullscreen") o.fullscreen = true;
        else if (arg == "--list") o.listLevels = true;
        else if (arg == "--lua-test") o.luaTest = true;
        else if (arg == "--locale-test") o.localeTest = true;
        else if (arg == "--report-untranslated") o.reportUntranslated = true;
        else if (arg == "--language") o.language = value();
        else if (arg == "--dump-nav") o.dumpNavPath = value();
        else if (arg == "--list-buildings") o.listBuildings = true;
        else if (arg == "--check-doors") o.checkDoors = true;
        else if (arg == "--model-info") o.modelInfo = value();
        else if (arg == "--export-character") {
            o.exportCharacter = value();
            o.exportPath = value();
        }
        else if (arg == "--embed-textures") o.embedTextures = true;
        else if (arg == "--skeleton-test") {
            o.skeletonTest = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') o.skeletonType = argv[++i];
        }
        else if (arg == "--test-path") o.testPath = value();
        else if (arg == "--shot-every") o.shotEvery = (float)std::atof(value().c_str());
        else if (arg == "--shot-from") o.shotFrom = (float)std::atof(value().c_str());
        else if (arg == "--shot") o.shotPath = value();
        else if (arg == "--mouse") o.testMouse = value();
        else if (arg == "--dump-shaders") o.dumpShaders = true;
        else if (arg == "--vk-shader-test") o.vkShaderTest = true;
        else if (arg == "--renderer") {
            o.renderer = value();
            if (o.renderer.empty()) o.renderer = "(nothing)";   // "--renderer" last: said in the log, OpenGL runs
        }
        else if (arg == "--look") o.look = value();
        else if (arg == "--aa") o.antiAliasing = value();
        else if (arg == "--raytracing") o.rayTracing = value();
        else if (arg == "--ray-debug") o.rayDebug = std::atoi(value().c_str());
        else if (arg == "--render-scale") o.renderScale = std::atoi(value().c_str());
        else if (arg == "--weather") o.weather = value();
        else if (arg == "--screen") o.shotScreen = value();
        else if (arg == "--seconds") o.shotSeconds = (float)std::atof(value().c_str());
        else if (arg == "--test-fps") o.testFps = (float)std::atof(value().c_str());
        else if (arg == "--click") o.shotClicks.push_back(value());
        else if (arg == "--key") o.shotKeys.push_back(value());
        else if (arg == "--hold") o.holdKeys.push_back(value());
        else if (arg == "--pan") o.shotPan = value();
        else if (arg == "--pan-speed") o.shotPanSpeed = value();
        else if (arg == "--no-autopilot") o.noAutopilot = true;
        else if (arg == "--trainer") o.trainer = true;
        else if (arg == "--no-fog-of-war") o.noFogOfWar = true;
        else if (arg == "--throughput") o.throughput = true;
        else if (arg == "--msaa") o.msaa = std::atoi(value().c_str());
        else if (arg == "--upscale-textures") o.upscaleTextures = true;
        else if (arg == "--upscaler") o.upscaler = value();
        else if (arg == "--upscale-model") o.upscaleModel = value();
        else if (arg == "--upscale-limit") o.upscaleLimit = std::atoi(value().c_str());
        else if (arg == "--load") o.loadSave = value();
        else if (arg == "--profile") o.profile = value();
        else if (arg == "--difficulty") {
            const std::string d = value();
            o.difficulty = d == "easy" ? 0 : d == "hard" ? 2 : 1;
        }
        else std::fprintf(stderr, "unknown option ignored: %s\n", arg.c_str());
    }
    return o;
}

}  // namespace reborn
