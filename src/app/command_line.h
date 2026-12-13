// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  app/command_line.h - Command line options
// =====================================================================================================
//  GanglandReborn [options]
//      --game <folder>          Gangland installation (default: searched from the exe upwards)
//      --scenario <file.ini>    start a scenario directly
//      --chapter <n>            start campaign chapter n from the original files (as the campaign screen does)
//      --level <n | path>       start free roam on level n (see --list) or a level ini
//      --hour <0-24>            override the start time
//      --cam x,z,yaw,pitch,dist override the start camera
//      --load <file.sav>        continue a saved game
//      --profile <name>         play as this profile (created if it does not exist)
//      --difficulty easy|normal|hard   overrides the profile's difficulty (tests)
//      --size WxH               window size for this run (default: Reborn/settings.ini)
//      --fullscreen             borderless fullscreen for this run
//      --list                   print all levels and exit
//      --lua-test               load every original Lua script and exit
//      --skeleton-test [TYPE]   recover the skeleton of one or every character type, print the errors, exit
//      --export-character TYPE out.glb [--embed-textures]   the type with its skeleton and clips as glTF, exit
//      --dump-nav <out.bmp>     with --level or --scenario: save the walk grid as an image and exit
//                               (white = pavement, grey = road, black = blocked; 1 pixel = 1 m)
//      --list-buildings         with --level or --scenario: print every building (id, name, position)
//      --check-doors            every interior model: door layers, the original's cost map, its street door
//      --test-path ax,az,bx,bz  with --dump-nav: is b reachable from a (the scenario's buildings opened)?
//
//  Automated tests (used to check every build; renders off-screen at fixed 30 fps):
//      --shot <out.bmp>         run, save a screenshot, exit
//      --screen main|player|newprofile|campaign|load|settings|controls|scenarios|freeroam|loading
//                               which menu to capture
//      --seconds <s>            simulated time before the screenshot
//      --test-fps <n>           the automated run steps at n frames a second instead of 30 (frame-rate checks)
//      --dump-shaders           write the built-in shaders to shaders/*.vert / *.frag (edit them there)
//      --render-scale <percent> the world drawn at this share of the window, FSR 1 upscales (0 = auto)
//      --raytracing on|off|full ray-traced shadows and reflections; full: also global illumination (Vulkan, modern
//                               look, a card that can; milestone S.5)
//      --look classic|modern|film   the graphics look for this run (film = modern with the film look)
//      --aa temporal|msaa       the modern look's smooth edges for this run (milestone S.2)
//      --weather clear|fog|rain this weather all the time (milestone G.10; otherwise as the day brings it)
//      --mouse x,y              the mouse cursor rests at window pixel x,y (no click; milestone G.4)
//      --click [r:]x,y[@s]      inject a left click (r: a right one) on the 1024x768 canvas (repeatable;
//                               at s seconds, or spread evenly over the run)
//      --shot-every <s>         also save numbered frames (out_000.bmp ...) every s simulated seconds
//      --shot-from <s>          ... starting at s simulated seconds
//      --key <s>:<key>          press a key at s simulated seconds (SDL key names: F5, Escape, Ctrl+1 ...)
//      --hold <s>:<key>:<t>     hold a key down from s simulated seconds for t seconds (driving tests; repeatable)
//      --pan-speed r,f          the camera glides right / forward, metres per second (motion tests)
//      --ray-debug <n>          ray tracing's debug views (milestone X.A.0; RenderSettings::rayDebug)
// =====================================================================================================
#pragma once

#include "game/campaign/scenario.h"

#include <string>
#include <vector>

namespace reborn {

struct AppOptions {
    std::string gameRoot;          // Gangland installation
    std::string rebornRoot;        // folder of the executable (scenarios/, mods/, savefiles/, settings.ini)
    std::string startScenario, startLevel;
    int startChapter = 0;
    float hour = -1.f;
    bool hasCamera = false;
    CameraStart camera;
    int width = 1600, height = 900;
    bool hasSize = false;
    bool fullscreen = false;
    std::string loadSave;          // --load
    std::string profile;           // --profile
    int difficulty = -1;           // --difficulty (0 easy, 1 normal, 2 hard; -1: the profile's)
    bool listLevels = false, luaTest = false;
    bool reportUntranslated = false;   // --report-untranslated: log texts shown in German without a translation
    bool localeTest = false;       // --locale-test: the copy's language file, file moves and a few texts
    std::string language;          // --language auto|english: this run only (settings.ini is the default)
    std::string dumpNavPath;
    bool listBuildings = false;
    std::string testPath;         // --test-path ax,az,bx,bz (with --dump-nav): is b reachable from a?
    bool checkDoors = false;      // --check-doors: door layers of every interior model
    std::string modelInfo;        // --model-info <model.mmo>: its layers, heights and materials
    bool skeletonTest = false;    // --skeleton-test [TYPE]: recovered skeletons of one or every type (milestone V.1)
    std::string skeletonType;
    std::string exportCharacter, exportPath;   // --export-character TYPE out.glb (milestone V.3)
    bool embedTextures = false;                // --embed-textures: the textures inside the .glb
    // milestone M.1: --upscale-textures [--upscaler <realesrgan-ncnn-vulkan>] [--upscale-model <name>] [--upscale-limit N]
    bool upscaleTextures = false;
    std::string upscaler, upscaleModel = "realesrgan-x4plus";
    int upscaleLimit = 0;         // only the first N textures (tests)

    // automated test run
    std::string shotPath, shotScreen;
    float shotSeconds = 0.f;
    float testFps = 0.f;   // --test-fps: the automated run's fixed frame rate (default 30)
    float shotEvery = 0.f;         // > 0: frame sequence
    float shotFrom = 0.f;          // --shot-from <s>: the frame sequence starts there (trailer captures)
    std::vector<std::string> shotClicks;
    std::string renderer;       // --renderer opengl|vulkan: this run only (else settings.ini's Renderer, Vulkan)
    bool vkShaderTest = false;  // --vk-shader-test: every shader compiled to SPIR-V for Vulkan (milestone S.3)
    bool dumpShaders = false;   // --dump-shaders: write the built-in GLSL into shaders/ (to edit; milestone G.6)
    std::string look;           // --look classic|modern|film: this run only
    std::string antiAliasing;   // --aa temporal|msaa|fsr3|dlss|xess: this run only (milestones S.2, S.4)
    std::string rayTracing;     // --raytracing on|off|full: this run only (milestone S.5)
    int rayDebug = 0;           // --ray-debug N: a debug view of the ray tracing (milestone X.A.0)
    int renderScale = -1;       // --render-scale percent (0 = auto): this run only (milestone G.8)
    std::string weather;        // --weather clear|fog|rain (milestone G.10)
    std::string testMouse;   // --mouse x,y: the cursor rests there (window pixels) during the test, no click
    std::vector<std::string> shotKeys;   // "seconds:KeyName"
    std::vector<std::string> holdKeys;   // "seconds:KeyName:seconds held" (--hold)
    int msaa = 0;               // --msaa N: multisampling in an automated run (normal play always asks for 4x)
    bool noFogOfWar = false;    // --no-fog-of-war: the city is not black where your men have not been (captures)
    bool trainer = false;       // --trainer: your men take no damage, the others three times as much (campaign review)
    bool noAutopilot = false;   // --no-autopilot: nobody plays the chapter in the test run (Q.0 captures)
    bool throughput = false;    // --throughput: frames not waited for (CPU and GPU overlap, as in play); intervals logged
    std::string shotPan;   // --pan right,forward[@seconds]: moves the camera in metres (comparison scenes, Q.0)
    std::string shotPanSpeed;   // --pan-speed right,forward: the camera glides, metres per second (milestone S.2 tests)

    bool AutomatedTest() const { return !shotPath.empty(); }
};

/// Parses argv. Unknown options are logged and ignored.
AppOptions ParseCommandLine(int argc, char** argv);

}  // namespace reborn
