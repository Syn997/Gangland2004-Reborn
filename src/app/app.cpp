// SPDX-License-Identifier: GPL-3.0-or-later
// app/app.cpp - window, main loop, loading and input; see app.h
#include "core/frame_probe.h"
#include "app/app.h"

#include "audio/audio.h"
#include "core/keys.h"
#include "core/log.h"
#include "core/localization.h"
#include "core/strings.h"
#include "core/vfs.h"
#include "game/characters/character_library.h"
#include "game/world/balance.h"
#include "render/gpu.h"
#include "render/scene/lighting.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>

namespace fs = std::filesystem;

namespace reborn {

namespace {
const char* const kMenuMusic = "data/streams/theme.ogg";
const char* const kGameOverMusic = "data/streams/gameover.ogg";   // 0x6851a4 (App::UpdateMusic)
const char* const kWindowTitle = "Gangland Reborn";
float gTestStep = 1.f / 30.f;   // automated tests run at a fixed 30 fps (--test-fps: another rate)
constexpr float kKeyRotateDeadZone = 12.f;   // T.8: window pixels the mouse moves with Alt held before the view turns
constexpr size_t kMaxNameInput = ProfileStore::kMaxNameLength;
}  // namespace

// ------------------------------------------------------------------------------------------ setup

bool App::CreateWindowAndContext(bool openGlOnly) {
    const bool test = mOptions.AutomatedTest();
    const int width = test ? mOptions.width : mSettings.resolution.width;
    const int height = test ? mOptions.height : mSettings.resolution.height;
    // Vulkan by default (both looks); OpenGL where the settings ask for it or the PC has no Vulkan 1.3
    const std::string renderer = ToLower(mOptions.renderer);
    bool vulkan = mSettings.vulkan;
    if (renderer == "vulkan" || renderer == "opengl") vulkan = renderer == "vulkan";
    else if (!renderer.empty())
        LogWarn("--renderer %s: unknown (choices: opengl, vulkan)", mOptions.renderer.c_str());
    if (vulkan && !openGlOnly) {
        Uint32 flags = SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
        if (test) flags |= SDL_WINDOW_HIDDEN;
        mWindow = SDL_CreateWindow(kWindowTitle, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, width, height, flags);
        if (mWindow && gpu::StartVulkan(mWindow)) {
            LogInfo("%s", gpu::Describe().c_str());
            return true;
        }
        LogWarn("Vulkan is not available here (%s), OpenGL instead", mWindow ? "see above" : SDL_GetError());
        if (mWindow) SDL_DestroyWindow(mWindow);
        mWindow = nullptr;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    const int samples = test ? mOptions.msaa : 4;   // 4x MSAA when available (automated runs: --msaa)
    if (samples > 1) {
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 1);
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, samples);
    }
    Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
    if (test) flags |= SDL_WINDOW_HIDDEN;

    mWindow = SDL_CreateWindow(kWindowTitle, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, width, height, flags);
    if (!mWindow) {   // retry without multisampling
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 0);
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 0);
        mWindow = SDL_CreateWindow(kWindowTitle, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, width, height, flags);
    }
    if (!mWindow) {
        LogError("window: %s", SDL_GetError());
        return false;
    }
    // milestone G.6: OpenGL 4.6 (4.5 accepted) for the remastered look, 3.3 for the original look on older cards
    for (const int version : {46, 45, 33}) {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, version / 10);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, version % 10);
        mGlContext = SDL_GL_CreateContext(mWindow);
        if (mGlContext) break;
    }
    if (!mGlContext || !LoadGlFunctions()) {
        LogError("OpenGL 3.3 context failed: %s", SDL_GetError());
        return false;
    }
    mGlVersion = GlVersion();
    LogInfo("%s (%d.%d)", gpu::Describe().c_str(), mGlVersion / 10, mGlVersion % 10);
    return true;
}

void App::LoadSettings() {
    const std::string path = (fs::u8path(mOptions.rebornRoot) / "settings.ini").u8string();
    if (!mSettings.Load(path)) {
        UseDesktopDisplay(mSettings);   // first start: borderless at the screen's own resolution
        LogInfo("settings: defaults (no %s yet), %s %dx%d", path.c_str(), DisplayModeName(mSettings.displayMode),
                mSettings.resolution.width, mSettings.resolution.height);
    }
    // the command line wins for this run (and is not written back)
    if (mOptions.hasSize) mSettings.resolution = {mOptions.width, mOptions.height};
    if (mOptions.fullscreen) mSettings.displayMode = DisplayMode::Borderless;
    if (!mOptions.look.empty()) {
        const std::string look = ToLower(mOptions.look);
        mSettings.modernLook = look != "classic" && look != "original";
        if (look == "cinematic" || look == "film") mSettings.filmLook = true;
    }
    if (!mOptions.antiAliasing.empty()) {   // temporal | msaa | fsr3 | dlss | xess
        const std::string aa = ToLower(mOptions.antiAliasing);
        mSettings.temporalAa = aa != "msaa";
        mSettings.upscaler = aa == "fsr3" ? 1 : aa == "dlss" ? 2 : aa == "xess" ? 3 : 0;
    }
    if (mOptions.renderScale >= 0) mSettings.renderScale = mOptions.renderScale;
    if (!mOptions.rayTracing.empty()) {   // off | on | full
        const std::string rt = ToLower(mOptions.rayTracing);
        mSettings.rayTracing = rt == "off" || rt == "0" ? 0 : rt == "full" || rt == "2" ? 2 : 1;
    }
    // the language of the copy (or English); --language wins for this run
    GetLocalization().Select(mOptions.language.empty() ? mSettings.language : mOptions.language);
    GetLocalization().ReportMissing(mOptions.reportUntranslated);
}

void App::SaveSettings() {
    mSettings.Save((fs::u8path(mOptions.rebornRoot) / "settings.ini").u8string());
}

// Release polish: the look is one switch. Classic = the original's renderer (its sun shadows, nothing else); modern =
// every effect Reborn has (smooth edges, shading in corners, glow, the modern light, lamp shadows), the film grade on
// top if chosen. The remaster's own light (milestone G.6 / G.7) stays in the renderer but is no longer offered.
void App::ApplyLook() {
    const bool modern = mSettings.modernLook && mRenderer && mRenderer->RemasterSupported();
    mRenderSettings.shadows = true;
    mRenderSettings.remaster = modern;
    mRenderSettings.modern = modern ? (mSettings.filmLook ? 2 : 1) : 0;
    mRenderSettings.smoothEdges = mRenderSettings.occlusion = mRenderSettings.glow = true;
    mRenderSettings.temporal = mSettings.temporalAa;   // milestone S.2
    mRenderSettings.upscaler = mSettings.temporalAa ? mSettings.upscaler : 0;   // milestone S.4
    mRenderSettings.rayTracing = mSettings.rayTracing > 0;   // milestone S.5
    mRenderSettings.rayBounce = mSettings.rayTracing > 1;     // S.5c: global illumination
    mRenderSettings.rayDebug = mOptions.rayDebug;              // milestone X.A.0
    mRenderSettings.lightShadows = true;
}

void App::ApplySettings(bool display) {
    if (display && !mOptions.AutomatedTest()) ApplyDisplayMode(mWindow, mSettings.displayMode, mSettings.resolution);
    mActiveVSync = mOptions.AutomatedTest() ? ApplyVSync(VSyncMode::Off) : ApplyVSync(mSettings.vsync);
    ApplyLook();
    mRenderSettings.renderScale = mSettings.renderScale > 0 ? mSettings.renderScale / 100.f : mAutoRenderScale;
    if (mUi) mUi->SetSharpText(mSettings.sharpText);
    GetAudio().SetMusicVolume(mSettings.musicVolume);
    GetAudio().SetSoundVolume(mSettings.effectsVolume);
}

void App::CollectScenarios(const ModManager& mods) {
    mScenarios = LoadScenarioDirectory((fs::u8path(mOptions.rebornRoot) / "scenarios").u8string(), "Reborn");
    for (const ModInfo& mod : mods.Mods()) {
        if (!mod.enabled) continue;
        ++mActiveMods;
        std::vector<Scenario> fromMod = LoadScenarioDirectory(mod.ScenarioDirectory(), mod.name);
        std::move(fromMod.begin(), fromMod.end(), std::back_inserter(mScenarios));
    }
    SortScenarios(mScenarios);
    for (const std::string& path : ListLevels()) mLevels.push_back(MakeFreeRoamScenario(path));
}

bool App::Init(const AppOptions& options, ModManager& mods) {
    mOptions = options;
    mModManager = &mods;
    LoadSettings();
    if (!CreateWindowAndContext()) return false;
    mRenderer = std::make_unique<Renderer>();
    mUi = std::make_unique<Ui>();
    // sharp text: TrueType fonts dropped into Reborn/fonts come before the system's (ui/ui.h)
    mUi->SetFontFolders({(fs::u8path(mOptions.rebornRoot) / "fonts").u8string()});
    if (!InitRenderer()) {
        if (gpu::ActiveApi() != gpu::Api::Vulkan) return false;
        // Vulkan started but the renderer could not be made on it: everything again on OpenGL
        LogWarn("the renderer could not start on Vulkan: OpenGL instead");
        mUi.reset();
        mRenderer.reset();
        gpu::Shutdown();
        SDL_DestroyWindow(mWindow);
        mWindow = nullptr;
        if (!CreateWindowAndContext(true)) return false;
        mRenderer = std::make_unique<Renderer>();
        mUi = std::make_unique<Ui>();
        mUi->SetFontFolders({(fs::u8path(mOptions.rebornRoot) / "fonts").u8string()});
        if (!InitRenderer()) return false;
    }
    // milestone M.1: the HD textures made on this PC (UpscaleTextures.bat), if any
    mTexturePack = std::make_unique<TexturePack>();
    if (!mTexturePack->Open(TexturePackFolder(mOptions.rebornRoot))) mTexturePack.reset();
    mRenderer->Textures().SetPack(mTexturePack.get());
    mRenderer->Textures().SetHd(mSettings.hdTextures);
    if (!options.AutomatedTest()) {
        GetAudio().Init();
        SDL_ShowCursor(SDL_DISABLE);   // the game's own cursor is drawn instead
    }
    ApplySettings(mSettings.displayMode != DisplayMode::Windowed);
    GetCharacters().SetSmoothModels(mSettings.smoothCharacters);   // rounder people (character_smooth.h)
    GetCharacters().Init();
    CollectScenarios(mods);
    mModScripts.Collect(mods.Mods());   // milestone T.7: the enabled mods' scripts, checked now
    mProfiles.Open((fs::u8path(mOptions.rebornRoot) / "savefiles").u8string());
    mProfileName = mProfiles.LastUsed();
    mCampaign.Load();
    RefreshSaves(true);
    HandleStartupOptions();
    const bool introTest = options.AutomatedTest() && options.shotScreen == "intro";
    if (mScreen == Screen::MainMenu && (introTest || (!options.AutomatedTest() && options.shotScreen.empty())))
        mScreen = Screen::Intro;   // the original's logos first (skipped with a key or a click)
    if (mScreen != Screen::Loading && mScreen != Screen::Intro) GetAudio().PlayMusic(kMenuMusic);
    return true;
}

bool App::InitRenderer() {
    const bool ready =
        gpu::ActiveApi() == gpu::Api::Vulkan
            ? mRenderer->InitVulkan()   // milestone S.3b: the same renderer, its programs and targets on Vulkan
            : mRenderer->Init(mGlVersion, (fs::u8path(mOptions.rebornRoot) / "shaders").u8string(),
                              (fs::u8path(mOptions.rebornRoot) / "cache").u8string(), mOptions.dumpShaders);
    return ready && mUi->Init();
}

void App::HandleStartupOptions() {
    const AppOptions& o = mOptions;
    if (!o.profile.empty()) {
        if (!mProfiles.Find(o.profile)) {
            std::string error;
            if (!mProfiles.Create(o.profile, "mario", Difficulty::Normal, error)) LogError("profile: %s", error.c_str());
        }
        SelectProfile(o.profile);
    }
    if (!o.loadSave.empty()) {
        if (!LoadSavedGame(o.loadSave)) LogError("could not load %s", o.loadSave.c_str());
    } else if (o.startChapter > 0) {
        const std::string level = ChapterLevel(o.startChapter);
        if (level.empty()) LogError("no chapter %d", o.startChapter);
        else {
            mCampaignMissionId = ToLower(level);
            StartScenario(ChapterScenario(level));
        }
    } else if (!o.startScenario.empty()) {
        Scenario s;
        if (LoadScenarioFile(o.startScenario, "command line", s)) {
            // automated chapter tests can count for the profile's campaign ([Test] Campaign = 1)
            if (!s.chapter.empty() && s.ini.GetInt("test", "campaign", 0) != 0) {
                mCampaignMissionId = ToLower(s.chapter);
                const int xp = HeroXpBefore(s.chapter);
                s.ini = [&] {
                    IniFile copy = s.ini;
                    std::string text;
                    bool family = false;
                    for (const IniFile::Section& sec : copy.Sections()) {
                        if (sec.name.empty()) continue;
                        text += "[" + sec.name + "]\n";
                        if (sec.name == "family") {
                            family = true;
                            text += "capoxp = " + std::to_string(xp) + "\n";
                        }
                        for (const auto& [k, v] : sec.values)
                            if (!(sec.name == "family" && k == "capoxp")) text += k + " = " + v + "\n";
                    }
                    if (!family) text += "[family]\ncapoxp = " + std::to_string(xp) + "\n";
                    IniFile out;
                    out.Parse(text);
                    return out;
                }();
            }
            StartScenario(s);
        } else {
            LogError("scenario not found: %s", o.startScenario.c_str());
        }
    } else if (!o.startLevel.empty()) {
        const bool numeric = o.startLevel.find_first_not_of("0123456789") == std::string::npos;
        Scenario s = numeric && !mLevels.empty() ? mLevels[std::atoi(o.startLevel.c_str()) % mLevels.size()]
                                                 : MakeFreeRoamScenario(o.startLevel);
        StartScenario(s);
    } else if (o.shotScreen == "scenarios") {
        GoTo(Screen::Scenarios);
    } else if (o.shotScreen == "freeroam") {
        GoTo(Screen::FreeRoam);
    } else if (o.shotScreen == "settings" || o.shotScreen == "options") {
        GoTo(Screen::Settings);
    } else if (o.shotScreen == "mods") {
        GoTo(Screen::Mods);
    } else if (o.shotScreen == "controls") {
        GoTo(Screen::Settings);
        mSettingsPage = 5;
        GoTo(Screen::Controls);
    } else if (o.shotScreen == "player") {
        GoTo(Screen::PlayerSelect);
    } else if (o.shotScreen == "newprofile") {
        GoTo(Screen::CreateProfile);
    } else if (o.shotScreen == "campaign") {
        GoTo(Screen::Campaign);
    } else if (o.shotScreen == "skirmish") {
        OpenSkirmish();
    } else if (o.shotScreen.rfind("skirmish:", 0) == 0) {
        // tests: --screen skirmish:<map number>:<boss 0-3>:<AI levels, e.g. 4,0,1>[:<victory 0-2>] starts it like START
        OpenSkirmish();
        const std::vector<std::string> parts = SplitList(o.shotScreen, ':');
        if (parts.size() > 1) mSkirmishMap = std::atoi(parts[1].c_str());
        if (parts.size() > 2) mSkirmishBoss = std::clamp(std::atoi(parts[2].c_str()), 0, 3);
        if (mSkirmishMap >= 0 && mSkirmishMap < (int)mSkirmishMaps.size()) {
            mSkirmishSlots.assign(mSkirmishMaps[mSkirmishMap].numPlayers - 1, 3);
            if (parts.size() > 3) {
                const std::vector<std::string> levels = SplitList(parts[3], ',');
                for (size_t i = 0; i < levels.size() && i < mSkirmishSlots.size(); ++i)
                    mSkirmishSlots[i] = std::clamp(std::atoi(levels[i].c_str()), 0, 4);
            }
            if (parts.size() > 4) mSkirmishVictory = std::clamp(std::atoi(parts[4].c_str()), 0, 2);   // 0 all, 1 endless, 2 none
            StartSkirmish();
        }
    } else if (o.shotScreen == "sandbox" || o.shotScreen.rfind("sandbox:", 0) == 0) {
        // tests: --screen sandbox shows the SANDBOX tab; sandbox:<map number>:<boss 0-3>:<AI levels>[:<preset number>
        // [:<rules, e.g. money=50000;goalmoney=60000>]] starts a game like START (the preset first, the rules over it)
        OpenSkirmish();
        SetSandboxTab(true);
        const std::vector<std::string> parts = SplitList(o.shotScreen, ':');
        if (parts.size() > 1) mSandboxMap = std::atoi(parts[1].c_str());
        if (parts.size() > 2) mSkirmishBoss = std::clamp(std::atoi(parts[2].c_str()), 0, 3);
        if (parts.size() > 3 && mSandboxMap >= 0 && mSandboxMap < (int)mSandboxMaps.size()) {
            mSkirmishSlots.assign(mSandboxMaps[mSandboxMap].numPlayers - 1, 3);
            const std::vector<std::string> levels = SplitList(parts[3], ',');
            for (size_t i = 0; i < levels.size() && i < mSkirmishSlots.size(); ++i)
                mSkirmishSlots[i] = std::clamp(std::atoi(levels[i].c_str()), 0, 4);
            if (parts.size() > 4 && !parts[4].empty())
                mSandboxRules = SandboxPresets()[std::clamp(std::atoi(parts[4].c_str()), 0, (int)SandboxPresets().size() - 1)].rules;
            if (parts.size() > 5) {
                const SandboxRules extra = SandboxRules::Parse(parts[5]);
                for (const SandboxOption& option : mSandboxOptions)
                    if (!extra.Text(option.key).empty() && extra.Text(option.key) != SandboxRules().Text(option.key))
                        mSandboxRules.Set(option.key, extra.Text(option.key));
            }
            StartSkirmish();
        }
    } else if (o.shotScreen.rfind("fame:", 0) == 0) {
        // tests: --screen fame:<map number>:<tab 0-3> shows the SKIRMISH screen's Hall of Fame (milestone 10.5)
        OpenSkirmish();
        const std::vector<std::string> parts = SplitList(o.shotScreen, ':');
        if (parts.size() > 1) mSkirmishMap = std::atoi(parts[1].c_str());
        if (parts.size() > 2) mFameTab = std::clamp(std::atoi(parts[2].c_str()), -1, 3);
    } else if (o.shotScreen == "load") {
        GoTo(Screen::LoadGame);
    }
}

void App::Shutdown() {
    RecordStatistics();
    mModScripts.Stop();
    mMode.reset();
    GetAudio().Shutdown();
    // GPU data must go before the context
    GetCharacters().Clear();
    mRenderer.reset();
    mUi.reset();
    gpu::Shutdown();
    if (mGlContext) SDL_GL_DeleteContext(mGlContext);
    if (mWindow) SDL_DestroyWindow(mWindow);
    mGlContext = nullptr;
    mWindow = nullptr;
}

GameContext App::Context() {
    GameContext ctx{mLevel,
                    *mRenderer,
                    mCamera,
                    mRenderSettings,
                    mClock,
                    *mUi,
                    mScenario,
                    mWindow,
                    mOptions.AutomatedTest(),
                    [this] { mReturnToMenuRequested = true; },
                    [this](const std::string& kind) { RequestSave(kind); },
                    [this](bool won) { ReportMissionResult(won); }};
    if (const Profile* profile = ActiveProfile()) ctx.difficulty = (int)profile->difficulty;
    if (mOptions.difficulty >= 0) ctx.difficulty = mOptions.difficulty;
    ctx.hudScale = mSettings.hudScale;
    ctx.debugOverlay = mDebugOverlay;
    ctx.keyDriving = mSettings.keyDriving;
    ctx.keysTurnMen = mSettings.keysTurnMen;
    ctx.runOver = mSettings.runOver;
    ctx.driveBy = mSettings.driveBy;
    ctx.damageNumbers = mSettings.damageNumbers;
    ctx.reinforce = mSettings.reinforce;
    ctx.autopilot = !mOptions.noAutopilot;
    ctx.trainer = mOptions.trainer;
    ctx.fogOfWar = !mOptions.noFogOfWar;
    ctx.buildings = &mBuildingViews;
    return ctx;
}

void App::Toast(const std::string& text) {
    mToast = text;
    mToastTime = mTime;
    LogInfo("%s", text.c_str());
}

// ------------------------------------------------------------------------------------------ scenarios

void App::StartScenario(const Scenario& scenario) {
    RecordStatistics();
    mModScripts.Stop();
    mMode.reset();
    mScenario = scenario;
    mScreen = Screen::Loading;
    mLevelLoaded = false;
    mLoadingTime = 0;
    if (Profile* profile = ActiveProfile()) {
        profile->lastPlayed = NowText();
        mProfiles.Save(*profile);
    }
    // the loading screen plays the level's splash music while the level loads
    IniFile ini;
    if (ini.Load(scenario.level)) {
        const std::string music = ini.Get("startup", "splashmusic");
        if (!music.empty()) GetAudio().PlayMusic(music);
    }
}

bool App::FinishLoading() {
    mModScripts.Stop();
    mModWeather = "auto";
    mMode.reset();
    mLevel = Level();
    mDoorPoints.clear();
    if (!mLevel.Load(mScenario.level)) {
        mStatus = "Could not load " + mScenario.level;
        mScreen = Screen::MainMenu;
        mRestorePending = false;
        return false;
    }
    mHints.clear();
    mHintIndex = 0;
    mBattleMusic = false;
    mGameOverMusic = false;
    if (const std::string hintFile = mLevel.Info().Get("hints", "file"); !hintFile.empty()) {
        IniFile hints;   // 0x4443bc: [Hints] File (the original falls back to "Hints.ini", which no copy has)
        if (hints.Load(hintFile))
            if (const IniFile::Section* section = hints.Find("hints"))
                for (const auto& kv : section->values)
                    if (!Trim(kv.second).empty()) mHints.push_back(Trim(kv.second));
    }
    mRenderer->SetStaticScene(mLevel.RenderObjects());
    mRenderer->SetInteriorFocus({}, {}, 0);   // nobody inside a building yet
    {   // milestone M.2: the rooms' lamps light only their own building
        std::vector<std::array<float, 4>> footprints;
        for (const LevelBuilding& b : mLevel.Buildings()) {
            const float halfX = b.tilesX * kTileSize * 0.5f, halfZ = b.tilesZ * kTileSize * 0.5f;
            if (b.id >= (int)footprints.size()) footprints.resize((size_t)b.id + 1, {0, 0, 0, 0});
            if (b.id >= 0) footprints[(size_t)b.id] = {b.centre.x - halfX, b.centre.z - halfZ, b.centre.x + halfX, b.centre.z + halfZ};
        }
        mRenderer->SetBuildingFootprints(footprints);
    }
    mRenderer->SetExploration(nullptr, 0, 0, 1, 0);   // no fog of war until a mode with your men sets it
    mBuildingViews.Init(mLevel);
    mRenderer->dynamics.clear();
    mRenderer->lights.clear();
    mRenderer->characters.clear();
    mRenderer->portraits.clear();
    mRenderer->modelViews.clear();
    mRenderSettings.time = 0;

    // camera: centre of the map unless the scenario or the command line says otherwise
    mCamera = RtsCamera();
    mCamera.maxX = mLevel.WidthMetres();
    mCamera.maxZ = mLevel.DepthMetres();
    mCamera.target = {mLevel.WidthMetres() * 0.5f, 0, mLevel.DepthMetres() * 0.5f};
    auto applyCamera = [&](const CameraStart& c) {
        mCamera.target = {c.x, 0, c.z};
        mCamera.yaw = c.yaw;
        mCamera.pitch = c.pitch;
        mCamera.distance = c.distance;
    };
    if (mScenario.hasCamera) applyCamera(mScenario.camera);
    if (mOptions.hasCamera) applyCamera(mOptions.camera);

    mClock.hour = mScenario.hour >= 0 ? mScenario.hour : mLevel.StartHour();
    if (mOptions.hour >= 0) mClock.hour = mOptions.hour;
    mClock.day = 0;
    mWeather.Seed(WeatherSchedule::SeedOf(mLevel.Path()));
    mClock.speed = mScenario.timeSpeed;

    SetRebornBalance(mSettings.rebornBalance);   // milestone T.5 (a balance test scenario may choose for itself)
    mMode = GameModeRegistry::Create(mScenario.type);
    // the game modes start with the original's view unless the scenario or the command line chose one;
    // before Start, so a mission's script can still move the camera
    if (mMode->OwnsHud() && !mScenario.hasCamera && !mOptions.hasCamera) ApplyOriginalStartView();
    GameContext ctx = Context();
    if (mRestorePending) ctx.restore = &mRestoreData;
    if (!mMode->Start(ctx)) LogWarn("scenario start reported problems: %s", mScenario.name.c_str());
    if (mMode->OwnsHud()) ApplyOriginalCameraLimits();

    if (mRestorePending) {   // time of day and camera as they were saved
        mRestorePending = false;
        mClock.hour = mRestoreData.GetFloat("save", "hour", mClock.hour);
        // the original's levels always run their clock (saves before milestone Q.2 kept it stopped)
        if (mScenario.chapter.empty()) mClock.speed = mRestoreData.GetFloat("save", "clockspeed", mClock.speed);
        mClock.day = mRestoreData.GetInt("save", "day", mClock.day);
        CameraStart camera;
        if (ParseCameraStart(mRestoreData.Get("save", "camera"), camera)) applyCamera(camera);
        Toast("Game loaded");
    }
    mLevelLoaded = true;
    mHeldPause = false;
    {   // milestone T.7: the mods' scripts run in every game (what the setup did is not news to them)
        std::vector<ModEvent> setup;
        mMode->TakeModEvents(setup);
        mModScripts.Start(*this);
    }
    return true;
}

void App::ReturnToMenu() {
    RecordStatistics();
    mModScripts.Stop();
    mMode.reset();
    mLevelLoaded = false;
    mCampaignMissionId.clear();
    GoTo(Screen::MainMenu);
    GetAudio().PlayMusic(kMenuMusic);
}

void App::UpdateBuildingViews() {
    std::vector<Vec3> viewers;
    if (mMode) mMode->AppendViewers(viewers);
    // milestone G.4: the view ray under the mouse cursor, while playing
    int windowW = 0, windowH = 0;
    SDL_GetWindowSize(mWindow, &windowW, &windowH);
    const bool cursor = mSettings.cursorOpens && mScreen == Screen::InGame && mMode && windowW > 0 && windowH > 0 &&
                        mMouseX >= 0 && mMouseY >= 0 && mMouseX < windowW && mMouseY < windowH;
    const Vec3 eye = mCamera.Eye();
    const Vec3 forward = Normalize(mCamera.target - eye);
    const Vec3 right = Normalize(Cross(forward, Vec3(0, 1, 0)));
    const Vec3 up = Cross(right, forward);
    const float tanHalf = std::tan(mCamera.ViewFov() * 0.5f), aspect = (float)windowW / (float)std::max(1, windowH);
    const float ndcX = (mMouseX + 0.5f) / std::max(1, windowW) * 2.f - 1.f;
    const float ndcY = 1.f - (mMouseY + 0.5f) / std::max(1, windowH) * 2.f;
    const Vec3 direction = Normalize(forward + right * (ndcX * tanHalf * aspect) + up * (ndcY * tanHalf));
    mBuildingViews.SetHeights(mRenderer->BuildingTops());
    mBuildingViews.SetCursor(cursor, eye, direction, (double)SDL_GetTicks64() / 1000.0);
    std::vector<int> shownRooms;
    if (mMode) mMode->AppendShownRooms(shownRooms);
    mBuildingViews.Update(mCamera, viewers, true, shownRooms);   // the original's cut-away, always
    mRenderer->SetBuildingViews(mBuildingViews.Views());
    std::vector<int> ruins;
    if (mMode) mMode->AppendRuins(ruins);
    mRenderer->SetRuins(ruins);
    std::vector<int> hidden;   // milestone T.6: street props knocked over
    if (mMode) mMode->AppendHiddenObjects(hidden);
    mRenderer->SetHiddenObjects(hidden);
    // the street doors (polish milestone): open while somebody stands in them, with the original's door sounds
    if (mMode && mLevelLoaded) {
        if (mDoorPoints.size() != mLevel.Buildings().size()) {
            mDoorPoints.assign(mLevel.Buildings().size(), Vec3());
            mDoorHas.assign(mLevel.Buildings().size(), 0);
            mDoorsOpen.assign(mLevel.Buildings().size(), 0);
            for (size_t i = 0; i < mDoorPoints.size(); ++i) mDoorHas[i] = mLevel.DoorPoint((int)i, mDoorPoints[i]) ? 1 : 0;
        }
        mRenderer->SetDoorPoints(mDoorPoints, mDoorHas);   // milestone M.2: the rooms' light at the doors at night
        std::vector<uint8_t> open;
        mMode->DoorsInUse(mDoorPoints, mDoorHas, open);
        if (open.size() == mDoorsOpen.size()) {
            for (size_t i = 0; i < open.size(); ++i)
                if (open[i] && !mDoorsOpen[i]) mMode->DoorOpened((int)i, mDoorPoints[i]);
            for (size_t i = 0; i < open.size(); ++i)
                if (open[i] != mDoorsOpen[i] && DistanceXZ(mDoorPoints[i], mCamera.target) < 25.f)
                    GetAudio().PlaySoundAt(open[i] ? "data/sound/fx/dooropening.wav" : "data/sound/fx/doorclosing.wav",
                                           mDoorPoints[i].x, mDoorPoints[i].y, mDoorPoints[i].z, SoundKind::Door);   // 0x578b28: kind 0
            mDoorsOpen = open;
            mRenderer->SetDoorsOpen(mDoorsOpen);
        }
    }
}

// Milestone G.10: this frame's weather (the setting, or --weather for tests) and the sound of the rain, heard while
// the city is on the screen.
void App::UpdateWeather() {
    // a mod's world.setweather comes before the setting and the day's own weather (milestone T.7)
    // ... and so does the scenario's ([Scenario] Weather - the sandbox's choice, milestone U.4); "changing" is the
    // day's own weather whatever the setting says
    const std::string& ofScenario = mLevelLoaded ? mScenario.weather : mOptions.weather;
    const WeatherOverride forced =
        ParseWeatherOverride(mModWeather != "auto" ? mModWeather : !mOptions.weather.empty() ? mOptions.weather : ofScenario);
    const bool changing = mLevelLoaded && mScenario.weather == "changing";
    Weather w;
    mWeather.SetWinter(mSettings.weather == 2);
    if (!mLevelLoaded || (mSettings.weather == 0 && forced == WeatherOverride::None && !changing)) w = Weather();
    else if (forced == WeatherOverride::Clear) w = Weather();
    // forced fog: thick in the fog's hours (morning and evening), a thin mist over the streets for the rest of the day
    else if (forced == WeatherOverride::Fog) w.fog = 0.3f + 0.7f * WeatherSchedule::FogHours(mClock.hour);
    else if (forced == WeatherOverride::Rain) {
        w.rain = w.wetness = w.cloud = 1.f;
        w.wind = Vec3(1.2f, 0, 0.7f);
    } else if (forced == WeatherOverride::Snow) {   // G.11: snowing on a white city
        w.snow = w.snowCover = w.cloud = 1.f;
        w.wind = Vec3(0.6f, 0, 0.35f);
    } else w = mWeather.At(mClock.day, mClock.hour);
    mWeatherNow = w;
    const bool hearing = mLevelLoaded && (mScreen == Screen::InGame || mScreen == Screen::Paused);
    GetAudio().SetRain(hearing ? w.rain : 0.f);
}

void App::UpdateMusic() {
    if (mScreen != Screen::InGame && mScreen != Screen::Paused) return;
    if (mMode && mMode->OwnsMusic()) return;
    // 0x5af8a0, every frame: first, while the player's capo is gone or dead (0x5af8ec / 0x5af93f, see
    // GameMode::PlayerDefeated) data/streams/gameover.ogg plays, looped and cut in (0x5afae8: the stream call's third
    // argument 0, every stream stops); nothing else stops it while he is dead. Else, while the player's men fight
    // (0x4f6c30, see World::PlayerInBattle) the level's [Sound] BattleMusic plays from its start, also cut in
    // (0x5af9c4); afterwards the day / night music goes on where it was (0x5af9b1 keeps the position, 0x5afa3e /
    // 0x5afac7 start there again), cross-faded over 4 s (third argument 1), as the change between day and night.
    const bool defeated = mScenario.music.empty() && mMode && mMode->PlayerDefeated();
    if (defeated != mGameOverMusic) LogInfo("music: %s", defeated ? "game over" : "game over ended");
    mGameOverMusic = defeated;
    if (defeated) {
        mBattleMusic = false;
        GetAudio().PlayMusic(kGameOverMusic, false, MusicChange::Cut);
        return;
    }
    const std::string& battle = mLevel.BattleMusic();
    const bool fighting = mScenario.music.empty() && !battle.empty() && mMode && mMode->InBattle();
    if (fighting != mBattleMusic) LogInfo("music: %s", fighting ? "battle" : "battle over");
    mBattleMusic = fighting;
    if (fighting) {
        GetAudio().PlayMusic(battle, true, MusicChange::Cut);
        return;
    }
    const std::string music = !mScenario.music.empty() ? mScenario.music : mLevel.Music(IsNight(mClock.hour));
    if (!music.empty()) GetAudio().PlayMusic(music, false, MusicChange::CrossFade);
}

// ------------------------------------------------------------------------------------------ navigation

void App::GoTo(Screen screen) {
    // the main menu is its tabs (milestone X): "to the menu" opens the tab used last
    if (screen == Screen::MainMenu) {
        screen = LandingScreen();
        if (screen == Screen::Skirmish) {   // the FREE MODE tab gathers its maps first
            OpenSkirmish();
            return;
        }
    }
    // a tab is remembered: the menu opens on it next time
    static const std::pair<Screen, const char*> kTabNames[] = {{Screen::PlayerSelect, "player"}, {Screen::Campaign, "campaign"},
                                                               {Screen::Skirmish, "skirmish"}, {Screen::Scenarios, "scenarios"},
                                                               {Screen::FreeRoam, "freeroam"}};
    for (const auto& [tabScreen, name] : kTabNames)
        if (screen == tabScreen && ActiveProfile()) mProfiles.SetLastTab(name);
    // screens opened from the pause menu return there, the rest to the main menu
    if ((screen == Screen::Settings && mScreen != Screen::Controls) || screen == Screen::LoadGame)
        mBackScreen = (mScreen == Screen::Paused || mScreen == Screen::SaveGame) ? Screen::Paused : mScreen;
    if (screen == Screen::LoadGame) RefreshSaves(false);
    if (screen == Screen::PlayerSelect || screen == Screen::Campaign) RefreshSaves(true);   // the player's saves (CONTINUE)
    if (screen == Screen::SaveGame) RefreshSaves(true);
    if (screen == Screen::CreateProfile) {
        mNameInput.clear();
        mCreateError.clear();
        mPortraitChoice = 0;
        mNewDifficulty = Difficulty::Normal;
        SDL_StartTextInput();
    } else if (mScreen == Screen::CreateProfile) {
        SDL_StopTextInput();
    }
    if (screen == Screen::Scenarios || screen == Screen::FreeRoam) mSelected = mScroll = 0;
    if (screen == Screen::Campaign) {   // open the district of the first chapter not completed yet
        const Profile* profile = ActiveProfile();
        const std::vector<std::string> areas = mCampaign.Areas();
        mSelectedMission = 0;
        for (const CampaignMission& m : mCampaign.Missions())
            if (profile && !profile->HasCompleted(m.id) && m.Available()) {
                mSelectedMission = m.number - 1;
                break;
            }
        mSelectedArea = 0;
        if (mSelectedMission < (int)mCampaign.Missions().size())
            for (size_t i = 0; i < areas.size(); ++i)
                if (areas[i] == mCampaign.Missions()[mSelectedMission].area) mSelectedArea = (int)i;
    }
    mScreen = screen;
}

void App::GoBack() {
    switch (mScreen) {
    case Screen::CreateProfile: GoTo(Screen::PlayerSelect); break;
    case Screen::PlayerSelect:   // the menu's tabs have no BACK: Esc asks to quit (milestone X)
    case Screen::Campaign:
    case Screen::Skirmish:
    case Screen::Scenarios:
    case Screen::FreeRoam: AskQuit(); break;
    case Screen::Settings:
    case Screen::Controls:   // (the keys are pages of SETTINGS)
        mRebinding = -1;
        SaveSettings();
        GoTo(mBackScreen);
        break;
    case Screen::LoadGame: GoTo(mBackScreen); break;
    case Screen::SaveGame: GoTo(Screen::Paused); break;
    case Screen::Paused: mScreen = Screen::InGame; break;
    case Screen::InGame: mScreen = Screen::Paused; break;
    case Screen::MainMenu:
    case Screen::Loading: break;
    default: GoTo(Screen::MainMenu); break;
    }
}

bool App::WorldVisible() const {
    if (!mLevelLoaded || !mMode) return false;
    switch (mScreen) {
    case Screen::InGame:
    case Screen::Paused:
    case Screen::SaveGame: return true;
    case Screen::Settings:
    case Screen::Controls:
    case Screen::LoadGame: return mBackScreen == Screen::Paused;
    default: return false;
    }
}

namespace {

// The original's camera (Game::StartGame, gangland.exe 0x5afee0) floats 30 m above the ground and zooms by changing
// its field of view: zoom = the vertical view angle in radians. The game starts at zoom 0.3, pitch 0.8 (the camera
// call at 0x5b04c3; the 0.4 read before is a default it replaces). Measured against the original at 4:3 (chapter 1,
// 1600 x 1200, tools/compare, 2026-12-11): the start picture, and the wheel's farthest (1.72 x more) and nearest
// (1.9 x less) views all match. Reborn keeps that vertical view at every aspect, so wide screens see more to the
// sides and nothing is cut off at the top and bottom.
// (The same call puts the eye 22 m up - 30 m is the camera's constructor default, 0x60d4e0. How the original's
// projection turns zoom into the picture is not traced yet; with 30 m the measured scales above match, and renders
// at 22 and 30 m could not be told apart against the original's frame, so Reborn keeps 30 m.)
constexpr float kOriginalEyeHeight = 30.f;
constexpr float kOriginalStartZoom = 0.3f, kOriginalStartPitch = 0.8f;
// The original's start view looks along the streets with north up; in Reborn's axes that is a quarter turn.
constexpr float kOriginalStartYaw = -kPi * 0.5f;

/// The `RtsCamera::distance` (a fovY camera that shows the same picture) for one of the original's zoom values.
float OriginalZoomDistance(float zoom, float fovY) {
    const float slant = kOriginalEyeHeight / std::sin(kOriginalStartPitch);
    return slant * std::tan(std::clamp(zoom, 0.02f, 2.f) * 0.5f) / std::tan(fovY * 0.5f);
}

}  // namespace

void App::ApplyOriginalStartView() {
    mCamera.yaw = kOriginalStartYaw;
    mCamera.pitch = kOriginalStartPitch;
    mCamera.distance = OriginalZoomDistance(kOriginalStartZoom, mCamera.fovY);
}

void App::ApplyOriginalCameraLimits() {
    // config/user.ini [Camera] PitchMin = 0.5, PitchMax = 1.5, ZoomMin = 0.16, ZoomMax = 0.5 (the original's zoom
    // values, see OriginalZoomDistance: 0.16 -> 7.2 m, 0.3 -> 13.6 m (the start), 0.5 -> 22.9 m)
    IniFile user;
    user.Load("config/user.ini");
    const float zoomMin = user.GetFloat("camera", "zoommin", 0.16f), zoomMax = user.GetFloat("camera", "zoommax", 0.5f);
    mCamera.minDistance = OriginalZoomDistance(zoomMin, mCamera.fovY);
    mCamera.maxDistance = std::max(mCamera.minDistance + 1.f, OriginalZoomDistance(zoomMax, mCamera.fovY));
    mCamera.minPitch = std::clamp(user.GetFloat("camera", "pitchmin", 0.5f), 0.1f, 1.5f);
    mCamera.maxPitch = std::clamp(user.GetFloat("camera", "pitchmax", 1.5f), mCamera.minPitch, 1.5f);
    mCamera.ClampZoom();
    // 0x5b0506: the camera stays [Misc] CameraBorderSize metres inside the map (bounds border .. tiles x 5 - border
    // on both axes; chapter 1: 15). The original's default is 5; Reborn applies it only where a level sets the key.
    if (const IniFile::Section* misc = mLevel.Info().Find("misc"); misc && misc->Has("camerabordersize")) {
        const float border = misc->GetFloat("camerabordersize", 5.f);
        if (border > 0 && border * 2 < std::min(mLevel.WidthMetres(), mLevel.DepthMetres())) {
            mCamera.minX = mCamera.minZ = border;
            mCamera.maxX = mLevel.WidthMetres() - border;
            mCamera.maxZ = mLevel.DepthMetres() - border;
        }
    }
    mCamera.fixedHeight = true;   // the original's eye: 30 m above the ground, zoom narrows the view
    mCamera.height = kOriginalEyeHeight;
    LogInfo("camera: zoom %.1f - %.1f m, pitch %.2f - %.2f (config/user.ini), x %.0f - %.0f, z %.0f - %.0f m",
            mCamera.minDistance, mCamera.maxDistance, mCamera.minPitch, mCamera.maxPitch, mCamera.minX, mCamera.maxX,
            mCamera.minZ, mCamera.maxZ);
}

// ------------------------------------------------------------------------------------------ input

void App::UpdateCameraFromInput(float dt) {
    mCamera.Update(dt);   // milestone Q.4 / Q.10: the eased zoom and quarter turns (also in the automated runs)
    if (!mMode->CameraControlsEnabled() || mOptions.AutomatedTest()) return;
    const Uint8* keys = KeyboardState();
    const bool fast = keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT];
    const float pan = mCamera.distance * 1.2f * dt * (fast ? 3.f : 1.f);

    if (!mMode->KeysDriveCar()) {   // Q.10: while you drive a car yourself the keys steer it
        // the scroll keys (CONTROLS screen) and the arrows; with "W A S D turn the men" the scroll keys turn them
        const bool scrollKeys = !mMode->KeysTurnMen();
        auto held = [&](KeyAction action, SDL_Scancode arrow) { return keys[arrow] || (scrollKeys && KeyHeld(action)); };
        if (held(KeyAction::ScrollUp, SDL_SCANCODE_UP)) mCamera.Pan(0, pan);
        if (held(KeyAction::ScrollDown, SDL_SCANCODE_DOWN)) mCamera.Pan(0, -pan);
        if (held(KeyAction::ScrollLeft, SDL_SCANCODE_LEFT)) mCamera.Pan(-pan, 0);
        if (held(KeyAction::ScrollRight, SDL_SCANCODE_RIGHT)) mCamera.Pan(pan, 0);
    }
    if (!mMode->OwnsHud()) {   // the viewers; in the game Q / E / R / F are the original's stamina, medikit, reload, secondary
        if (keys[SDL_SCANCODE_Q]) mCamera.Rotate(1.5f * dt, 0);
        if (keys[SDL_SCANCODE_E]) mCamera.Rotate(-1.5f * dt, 0);
        if (keys[SDL_SCANCODE_R]) mCamera.Rotate(0, 0.8f * dt);
        if (keys[SDL_SCANCODE_F]) mCamera.Rotate(0, -0.8f * dt);
    }
    if (mWheel != 0) mCamera.ZoomSmooth(mWheel > 0 ? 0.9f : 1.1f);

    // scroll when the mouse touches the window edge (like the original; CONTROLS: its speed, 0 = off)
    const bool focused = (SDL_GetWindowFlags(mWindow) & SDL_WINDOW_INPUT_FOCUS) != 0;
    if (focused && !mRotating && !mMouseDown && !mWorldDrag && mSettings.borderScroll > 0.01f) {
        const float edge = pan * 2.f * mSettings.borderScroll;   // 0.5: as fast as the scroll keys
        constexpr int kEdge = 4;
        int w, h;
        SDL_GetWindowSize(mWindow, &w, &h);
        if (mMouseX <= kEdge) mCamera.Pan(-edge, 0);
        if (mMouseX >= w - 1 - kEdge) mCamera.Pan(edge, 0);
        if (mMouseY <= kEdge) mCamera.Pan(0, edge);
        if (mMouseY >= h - 1 - kEdge) mCamera.Pan(0, -edge);
    }
}

void App::HandleKey(SDL_Keycode key) {
    const bool inGame = mScreen == Screen::InGame;
    const bool ctrl = (SDL_GetModState() & KMOD_CTRL) != 0;
    if (!mConfirmText.empty()) {   // a question is open: Enter = yes, Esc = no
        if (key == SDLK_RETURN || key == SDLK_KP_ENTER) {
            auto yes = mConfirmYes;
            mConfirmText.clear();
            if (yes) yes();
        } else if (key == SDLK_ESCAPE) {
            auto no = mConfirmNo;
            mConfirmText.clear();
            if (no) no();
        }
        return;
    }
    if (mScreen == Screen::CreateProfile) {
        if (key == SDLK_BACKSPACE && !mNameInput.empty()) mNameInput.pop_back();
        if (key == SDLK_RETURN || key == SDLK_KP_ENTER) CreateProfileFromInput();
        if (key == SDLK_ESCAPE) GoBack();
        return;
    }
    if (!ctrl && MenuKey(key)) return;
    if (inGame && !ctrl && KeyIs(KeyAction::Pause, key)) {   // the original's General_Pause (Q.10)
        mHeldPause = !mHeldPause;
        return;
    }
    switch (key) {
    case SDLK_ESCAPE: GoBack(); break;
    case SDLK_F6: if (inGame) RequestSave("quicksave"); break;   // F5 is the original's hold fire
    case SDLK_F9: if (inGame || mScreen == Screen::Paused) QuickLoad(); break;
    case SDLK_t:   // Ctrl + T: time speed: off -> 1 -> 2 -> 4 -> 8 -> off (game hours per second; a test key)
        if (inGame && ctrl) mClock.speed = mClock.speed == 0.f ? 1.f : (mClock.speed < 8.f ? mClock.speed * 2.f : 0.f);
        break;
    case SDLK_n: if (inGame && ctrl) mClock.hour = WrapHour(mClock.hour + 1.f); break;
    case SDLK_b: if (inGame && ctrl) mClock.hour = WrapHour(mClock.hour - 1.f); break;
    case SDLK_F2: mRenderSettings.shadows = !mRenderSettings.shadows; break;   // debugging: not saved
    case SDLK_F3: mRenderSettings.openAllBuildings = !mRenderSettings.openAllBuildings; break;
    case SDLK_F4: mRenderSettings.showHelperLayers = !mRenderSettings.showHelperLayers; break;
    case SDLK_F11: mDebugOverlay = !mDebugOverlay; break;
    case SDLK_F12: {
        char name[64];
        std::snprintf(name, sizeof(name), "screenshot_%u.bmp", (unsigned)SDL_GetTicks());
        SaveScreenshot((fs::u8path(mOptions.rebornRoot) / name).u8string());
        break;
    }
    default: break;
    }
}

void App::HandleTextInput(const SDL_Event& e) {
    if (mScreen != Screen::CreateProfile) return;
    for (const char* c = e.text.text; *c; ++c) {
        const unsigned char ch = (unsigned char)*c;
        const bool allowed = std::isalnum(ch) || ch == ' ' || ch == '-' || ch == '_';
        if (allowed && mNameInput.size() < kMaxNameInput) mNameInput += (char)ch;
    }
}

void App::HandleEvent(const SDL_Event& e) {
    if (e.type == SDL_QUIT) mRunning = false;
    if (mScreen == Screen::Controls && mRebinding >= 0 && e.type == SDL_KEYDOWN) {   // the CONTROLS screen: a new key
        if (e.key.keysym.sym != SDLK_ESCAPE) BindKey((KeyAction)mRebinding, e.key.keysym.sym);
        mRebinding = -1;
        return;
    }
    // Milestone Q.10: the original's fixed keys - Space held: the mouse drags the world (a tap centres the view on
    // the selection), Alt held: the mouse turns it
    if (mScreen == Screen::InGame && mMode && (e.type == SDL_KEYDOWN || e.type == SDL_KEYUP) &&
        KeyIs(KeyAction::MoveWorld, e.key.keysym.sym)) {
        if (e.type == SDL_KEYDOWN && !e.key.repeat) {
            mWorldDrag = true;
            mWorldDragged = false;
        } else if (e.type == SDL_KEYUP && mWorldDrag) {
            mWorldDrag = false;
            GameContext ctx = Context();
            if (!mWorldDragged) mMode->CentreView(ctx);
        }
        return;
    }
    // milestone T.7: a key bound by a mod's script is the mod's
    if (mScreen == Screen::InGame && mMode && e.type == SDL_KEYDOWN && !e.key.repeat && mModScripts.Key(e.key.keysym.sym))
        return;
    // the cursor follows the mouse even when the mode takes the motion (the city map, the roster): their hover needs it
    if (e.type == SDL_MOUSEMOTION) {
        mMouseX = e.motion.x;
        mMouseY = e.motion.y;
    }
    // the mods' panels and buttons take their clicks from the world (window -> drawable pixels -> canvas)
    if (mScreen == Screen::InGame && mUi && (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)) {
        int drawableW, drawableH, windowW, windowH;
        gpu::DrawableSize(mWindow, drawableW, drawableH);
        SDL_GetWindowSize(mWindow, &windowW, &windowH);
        const float cx = mUi->ToCanvasX(e.button.x * (float)drawableW / (float)std::max(1, windowW));
        const float cy = mUi->ToCanvasY(e.button.y * (float)drawableH / (float)std::max(1, windowH));
        if (OverModWidget(cx, cy)) {
            if (e.button.button == SDL_BUTTON_LEFT) {
                mMouseDown = e.type == SDL_MOUSEBUTTONDOWN;
                mClicked = mClicked || mMouseDown;
            }
            return;
        }
    }
    if (mScreen == Screen::InGame && mMode) {
        GameContext ctx = Context();
        if (mMode->HandleEvent(ctx, e)) return;
    }
    switch (e.type) {
    case SDL_MOUSEMOTION:
        mMouseX = e.motion.x;
        mMouseY = e.motion.y;
        if (mScreen != Screen::InGame) break;
        if (!KeyHeld(KeyAction::RotateWorld)) mKeyRotateTravel = 0;
        if (mWorldDrag) {   // the world follows the mouse
            const float k = mCamera.distance * 0.0022f * Settings::SpeedFactor(mSettings.dragSpeed) *
                            (mSettings.invertDrag ? -1.f : 1.f);
            mCamera.Pan(-e.motion.xrel * k, e.motion.yrel * k);
            if (e.motion.xrel != 0 || e.motion.yrel != 0) mWorldDragged = true;
        } else if (mRotating || KeyHeld(KeyAction::RotateWorld)) {
            // T.8: Alt held also shows every health bar - the view turns only once the mouse really moves, so a hand
            // resting on the mouse does not turn it
            mKeyRotateTravel += (float)(std::abs(e.motion.xrel) + std::abs(e.motion.yrel));
            if (!mRotating && mKeyRotateTravel < kKeyRotateDeadZone) break;
            const float k = Settings::SpeedFactor(mSettings.rotateSpeed) * (mSettings.invertRotation ? -1.f : 1.f);
            mCamera.Rotate(-e.motion.xrel * 0.006f * k, e.motion.yrel * 0.004f * k);
        }
        break;
    case SDL_MOUSEBUTTONDOWN:
        if (e.button.button == SDL_BUTTON_LEFT && mScreen == Screen::Intro) mIntroTime = 1e6f;
        else if (e.button.button == SDL_BUTTON_LEFT) mMouseDown = mClicked = true;
        if (e.button.button == SDL_BUTTON_MIDDLE || e.button.button == SDL_BUTTON_RIGHT) mRotating = true;
        break;
    case SDL_MOUSEBUTTONUP:
        if (e.button.button == SDL_BUTTON_LEFT) mMouseDown = false;
        if (e.button.button == SDL_BUTTON_MIDDLE || e.button.button == SDL_BUTTON_RIGHT) mRotating = false;
        break;
    case SDL_MOUSEWHEEL: mWheel += (float)e.wheel.y; break;
    case SDL_KEYDOWN:
        if (mScreen == Screen::Intro) mIntroTime = 1e6f;   // skip the logos
        else HandleKey(e.key.keysym.sym);
        break;
    case SDL_TEXTINPUT: HandleTextInput(e); break;
    default: break;
    }
}

// ------------------------------------------------------------------------------------------ frame

void App::Frame(float dt, bool draw) {
    mTime += dt;
    mFps.Tick(dt);
    int drawableW, drawableH, windowW, windowH;
    gpu::DrawableSize(mWindow, drawableW, drawableH);
    SDL_GetWindowSize(mWindow, &windowW, &windowH);
    UpdateAutoRenderScale(dt, drawableW, drawableH);

    // --- simulate
    if (mScreen == Screen::InGame && mMode && mHeldPause && !mMode->RunsWhilePaused()) {
        UpdateCameraFromInput(dt);   // P: the world stands still, the camera still moves
    } else if (mScreen == Screen::InGame && mMode) {
        UpdateCameraFromInput(dt);
        // T.4: P holds the game - a mode that runs while paused gets one update with its world standing still (the
        // selection, the order marks and the HUD go on); 2x / 3x run the whole simulation two or three times a
        // frame, every step at most 0.1 s as always (dt is capped in Run), so nothing goes faster than at 1x
        const bool paused = mHeldPause;
        const int steps = paused ? 1 : std::clamp(mMode->GameSpeed(), 1, 3);
        const Uint64 start = SDL_GetPerformanceCounter();
        probe::Begin();
        for (int step = 0; step < steps; ++step) {
            if (!paused) {
                if (mClock.hour + mClock.speed * dt >= 24.f) ++mClock.day;
                mClock.hour = WrapHour(mClock.hour + mClock.speed * dt);
                mRenderSettings.time += dt;
            }
            mRenderer->dynamics.clear();     // the mode refills the lists every frame (the last step's are drawn)
            mRenderer->sprites.clear();
            mRenderer->lights.clear();
            mRenderer->characters.clear();
            mRenderer->portraits.clear();
            mRenderer->modelViews.clear();
            GameContext ctx = Context();
            ctx.paused = paused;
            ctx.drawStep = step == steps - 1;
            mMode->Update(ctx, dt);
            if (mModScripts.Running() && !paused) {   // milestone T.7: what happened for the mods' scripts, then their turn
                std::vector<ModEvent> events;
                mMode->TakeModEvents(events);
                for (const ModEvent& event : events) mModScripts.Event(event);
                mModScripts.Update(dt);
            }
        }
        probe::Mark("rest");
        mSimMs = 1000.f * (float)(SDL_GetPerformanceCounter() - start) / (float)SDL_GetPerformanceFrequency();
        if (mOptions.AutomatedTest() && mScreen == Screen::InGame) {
            mSimTimes.push_back(mSimMs);
            if (mSimMs > 100.f)
                LogInfo("slow frame: simulation %.0f ms (frame %zu): %s", mSimMs, mSimTimes.size(), probe::Report().c_str());
        }
        UpdateMusic();
    }
    UpdateWeather();
    if (mReturnToMenuRequested) {   // a mode may not destroy itself during its own update
        mReturnToMenuRequested = false;
        ReturnToMenu();
    }
    // a display change reverts by itself unless confirmed
    if (mDisplayPending && mTime - mDisplayPendingTime > 15.f) {
        mConfirmText.clear();
        mDisplayPending = false;
        ChangeDisplay(mPreviousDisplayMode, mPreviousResolution);
        mDisplayPending = false;
    }

    // automated tests skip drawing in-game frames they do not capture (software GL is slow)
    const bool saving = !mPendingSaveKind.empty();
    // (a test click needs its frame drawn: the panels react to it while they are drawn)
    if (!draw && !saving && !mClicked && mScreen == Screen::InGame) {
        gpu::FinishUndrawnFrame();   // Vulkan: this frame's uploads, or their memory piles up over a long test run
        mClicked = false;
        mWheel = 0;
        return;
    }

    // --- draw the world
    gpu::ClearFrame(drawableW, drawableH);
    if (WorldVisible()) {
        UpdateBuildingViews();
        Lighting light = ComputeLighting(mLevel.DaylightAt(mClock.hour, mClock.day), mClock.hour);
        ApplyWeather(light, mWeatherNow);   // milestone G.10
        const Uint64 start = SDL_GetPerformanceCounter();
        const float toMs = 1000.f / (float)SDL_GetPerformanceFrequency();
        if (mOptions.AutomatedTest() && mScreen == Screen::InGame) {   // how fast frames follow each other
            if (mLastFrameStart) mFrameIntervals.push_back(toMs * (float)(start - mLastFrameStart));
            mLastFrameStart = start;
        }
        mRenderer->Draw(mCamera, drawableW, drawableH, mRenderSettings, light);
        if (mSettings.showFps || mOptions.AutomatedTest()) {
            const Uint64 recorded = SDL_GetPerformanceCounter();
            // test runs wait for the GPU (the frame's whole cost; --throughput: not, as in play); the counter on
            // screen shows the CPU's part, without stalling the frames it counts
            if (mOptions.AutomatedTest() && !mOptions.throughput) gpu::WaitIdle();
            mDrawMs = toMs * (float)(SDL_GetPerformanceCounter() - start);
            if (mOptions.AutomatedTest() && mScreen == Screen::InGame) {
                mDrawTimes.push_back(mDrawMs);
                mRecordTimes.push_back(toMs * (float)(recorded - start));
            }
        }
        if (saving) {   // the thumbnail shows the world without menus
            CaptureThumbnail();
            PerformPendingSave();
        }
    } else if (saving) {
        PerformPendingSave();
    }

    // --- draw the 2D layer (the mouse is converted from window to drawable pixels)
    UiInput input;
    input.mouseX = (int)(mMouseX * (float)drawableW / std::max(1, windowW));
    input.mouseY = (int)(mMouseY * (float)drawableH / std::max(1, windowH));
    input.mouseDown = mMouseDown;
    input.clicked = mClicked;
    mUi->SetTime(mTime);
    mUi->Begin(drawableW, drawableH, input);
    const bool confirming = !mConfirmText.empty();
    mUi->BlockInput(confirming);
    if (mScreen == Screen::MainMenu) GoTo(Screen::MainMenu);   // forwards to a tab (the intro ends here, too)
    switch (mScreen) {
    case Screen::MainMenu: break;
    case Screen::Intro: DrawIntro(dt); break;
    case Screen::PlayerSelect: DrawPlayerSelect(); break;
    case Screen::CreateProfile: DrawCreateProfile(); break;
    case Screen::Campaign: DrawCampaign(); break;
    case Screen::Skirmish: DrawSkirmish(); break;
    case Screen::Scenarios: DrawScenarioList(false); break;
    case Screen::FreeRoam: DrawScenarioList(true); break;
    case Screen::Settings: DrawSettings(); break;
    case Screen::Controls: DrawControls(); break;
    case Screen::Mods: DrawMods(); break;
    case Screen::LoadGame: DrawLoadGame(); break;
    case Screen::SaveGame: DrawSaveGame(); break;
    case Screen::Loading: {
        const bool start = DrawLoading();
        mLoadingTime += dt;
        const bool skipClick = mOptions.AutomatedTest() && mOptions.shotScreen != "loading";
        if (!mLevelLoaded && mLoadingTime > 0.05f) {   // show one frame of the splash before the blocking load
            if (FinishLoading() && skipClick) mScreen = Screen::InGame;
        } else if (mLevelLoaded && (start || skipClick)) {
            mScreen = Screen::InGame;
        }
        break;
    }
    case Screen::InGame: DrawHud(); break;
    case Screen::Paused:
        DrawHud();
        DrawPause();
        break;
    }
    mUi->BlockInput(false);
    mUi->SetFade(1, 0);   // the menu's panels fade in (DrawMenuShell), the dialogs over them do not
    if (confirming) DrawConfirm();
    DrawToastAndFps();
    // automated captures: no cursor unless --mouse put it somewhere (Q.11: a mouse at 0,0 never moved showed at the
    // top left of every menu capture)
    if (!mOptions.AutomatedTest() || (mScreen != Screen::InGame && !mOptions.testMouse.empty())) mUi->DrawCursor();
    mUi->End();

    mClicked = false;
    mWheel = 0;
}

// Render scale "Auto" (milestone R): the world at the screen's full resolution - 4K on a 4K screen. Only when a
// game runs below 45 frames a second for 4 s on a screen larger than 1440p is it drawn smaller and FSR 1 brings it
// up (77 %, then 67 %); it does not go up again in that run.
void App::UpdateAutoRenderScale(float dt, int drawableW, int drawableH) {
    if (mSettings.renderScale != 0 || mOptions.AutomatedTest() || mScreen != Screen::InGame ||
        (double)drawableW * drawableH <= 2560.0 * 1440.0 * 1.05 || mAutoRenderScale <= 0.67f) {
        mAutoScaleTime = 0;
        mAutoScaleFrames = 0;
        return;
    }
    mAutoScaleTime += dt;
    ++mAutoScaleFrames;
    if (mAutoScaleTime < 4.f) return;
    const float fps = mAutoScaleFrames / mAutoScaleTime;
    const float wanted = mSettings.frameLimit > 0 ? std::min(45.f, mSettings.frameLimit * 0.8f) : 45.f;
    mAutoScaleTime = 0;
    mAutoScaleFrames = 0;
    if (fps >= wanted) return;
    mAutoRenderScale = mAutoRenderScale > 0.77f ? 0.77f : 0.67f;
    mRenderSettings.renderScale = mAutoRenderScale;
    LogInfo("render scale auto: %.0f fps at %dx%d, the world is drawn at %.0f %%", fps, drawableW, drawableH,
            mAutoRenderScale * 100.f);
}

void App::SaveScreenshot(const std::string& path) {
    int w, h;
    gpu::DrawableSize(mWindow, w, h);
    std::vector<uint8_t> pixels;
    gpu::ReadFrame(w, h, pixels);
    SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ABGR8888);
    for (int y = 0; y < h; ++y)
        std::memcpy((uint8_t*)surface->pixels + (size_t)y * surface->pitch, &pixels[(size_t)y * w * 4], (size_t)w * 4);
    SDL_SaveBMP(surface, path.c_str());
    SDL_FreeSurface(surface);
    LogInfo("screenshot: %s", path.c_str());
}

/// "out.bmp" -> "out_007.bmp" for --shot-every sequences.
std::string App::SequenceFramePath(int index) const {
    const fs::path shot = fs::u8path(mOptions.shotPath);
    char suffix[32];
    std::snprintf(suffix, sizeof(suffix), "_%03d", index);
    return (shot.parent_path() / (shot.stem().u8string() + suffix + shot.extension().u8string())).u8string();
}

int App::RunAutomatedTest() {
    // fixed 30 fps steps; the injected clicks are spread evenly over the run, keys at their times
    if (mOptions.testFps > 0) gTestStep = 1.f / std::clamp(mOptions.testFps, 10.f, 500.f);
    const int steps = std::max(1, (int)(mOptions.shotSeconds / gTestStep));
    // clicks without a time ("x,y") are spread evenly over the run, "x,y@seconds" happen at that time
    std::vector<std::pair<int, std::string>> clicks;
    const size_t clickCount = mOptions.shotClicks.size();
    for (size_t i = 0; i < clickCount; ++i) {
        const std::string& c = mOptions.shotClicks[i];
        const size_t at = c.find('@');
        const int step = at != std::string::npos ? (int)(std::atof(c.c_str() + at + 1) / gTestStep)
                                                 : (int)((i + 1) * steps / (clickCount + 1));
        clicks.push_back({std::max(1, step), c.substr(0, at)});
    }
    const int frameEvery = mOptions.shotEvery > 0 ? std::max(1, (int)(mOptions.shotEvery / gTestStep)) : 0;
    int frameNumber = 0;
    struct TimedKey {
        int step;
        SDL_Keycode key;
        Uint16 mod;
    };
    std::vector<TimedKey> keys;
    for (const std::string& k : mOptions.shotKeys) {
        const size_t colon = k.find(':');
        if (colon == std::string::npos) continue;
        std::string name = k.substr(colon + 1);   // "Ctrl+1": with Ctrl held
        Uint16 mod = 0;
        if (ToLower(name).rfind("ctrl+", 0) == 0) {
            mod = KMOD_LCTRL;
            name = name.substr(5);
        }
        const SDL_Keycode code = SDL_GetKeyFromName(name.c_str());
        if (code != SDLK_UNKNOWN) keys.push_back({(int)(std::atof(k.c_str()) / gTestStep), code, mod});
    }
    // --hold S:KEY:seconds: the key goes down at S and stays held that long (driving in automated runs, T.6)
    struct HeldKey {
        int from, to;
        SDL_Keycode key;
    };
    std::vector<HeldKey> holds;
    for (const std::string& k : mOptions.holdKeys) {
        const std::vector<std::string> parts = SplitList(k, ':');
        if (parts.size() != 3) continue;
        const SDL_Keycode code = SDL_GetKeyFromName(parts[1].c_str());
        const int from = (int)(std::atof(parts[0].c_str()) / gTestStep);
        if (code != SDLK_UNKNOWN) holds.push_back({from, from + std::max(1, (int)(std::atof(parts[2].c_str()) / gTestStep)), code});
    }

    // --pan right,forward[@seconds]: the camera moves once, after the scenario's own scripts placed it (0.5 s)
    float panRight = 0, panForward = 0, panAt = 0.5f;
    const bool pan = std::sscanf(mOptions.shotPan.c_str(), "%f,%f@%f", &panRight, &panForward, &panAt) >= 2;
    const int panStep = (int)(panAt / gTestStep);
    // --pan-speed right,forward: the camera glides from then on (metres per second; motion tests, milestone S.2)
    float glideRight = 0, glideForward = 0;
    const bool glide = std::sscanf(mOptions.shotPanSpeed.c_str(), "%f,%f", &glideRight, &glideForward) == 2;

    if (!mOptions.testMouse.empty()) std::sscanf(mOptions.testMouse.c_str(), "%d,%d", &mMouseX, &mMouseY);
    for (int step = 0; step < steps + 2; ++step) {
        if (pan && step == panStep) mCamera.Pan(panRight, panForward);
        if (glide && step >= panStep) mCamera.Pan(glideRight * gTestStep, glideForward * gTestStep);
        for (const HeldKey& k : holds)
            if (k.from == step || k.to == step) {
                const bool down = k.from == step;
                SetTestKeyHeld(SDL_GetScancodeFromKey(k.key), down);
                SDL_Event e{};
                e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
                e.key.keysym.sym = k.key;
                e.key.keysym.scancode = SDL_GetScancodeFromKey(k.key);
                HandleEvent(e);
            }
        for (const TimedKey& k : keys)
            if (k.step == step) {
                SDL_Event e{};
                e.type = SDL_KEYDOWN;
                e.key.keysym.sym = k.key;
                e.key.keysym.mod = k.mod;
                HandleEvent(e);
                e.type = SDL_KEYUP;   // a tap (Space: a tap centres the view, held it drags the world)
                HandleEvent(e);
            }
        for (const auto& click : clicks) {
            float cx, cy;
            const bool right = StartsWith(click.second, "r:");   // "r:x,y": the right button
            if (click.first == step && std::sscanf(click.second.c_str() + (right ? 2 : 0), "%f,%f", &cx, &cy) == 2) {
                // canvas -> window pixels (hidden test windows have drawable == window size)
                int w, h;
                gpu::DrawableSize(mWindow, w, h);
                const float scale = std::min(w / Ui::kCanvasWidth, h / Ui::kCanvasHeight);
                mMouseX = (int)((w - Ui::kCanvasWidth * scale) * 0.5f + cx * scale);
                mMouseY = (int)((h - Ui::kCanvasHeight * scale) * 0.5f + cy * scale);
                mClicked = !right;   // the Ui's buttons answer the left one
                SDL_Event e{};
                e.type = SDL_MOUSEBUTTONDOWN;
                e.button.button = right ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
                e.button.x = mMouseX;
                e.button.y = mMouseY;
                // (a mod's panel or button takes the click from the world, as in HandleEvent; mClicked is its click)
                if (mScreen == Screen::InGame && mMode && !OverModWidget(cx, cy)) {
                    GameContext ctx = Context();
                    mMode->HandleEvent(ctx, e);
                    e.type = SDL_MOUSEBUTTONUP;   // a whole click (the world's selection happens on release)
                    mMode->HandleEvent(ctx, e);
                }
            }
        }
        const bool capture = frameEvery && step % frameEvery == 0 && step * gTestStep >= mOptions.shotFrom - 1e-4f;
        // --throughput: every frame drawn and shown from --shot-from (at least a second in), none saved
        const bool measure = mOptions.throughput && step * gTestStep >= std::max(1.f, mOptions.shotFrom);
        Frame(gTestStep, capture || measure || step >= steps);   // the last frames feed the final screenshot
        if (capture) SaveScreenshot(SequenceFramePath(frameNumber++));
    }
    SaveScreenshot(mOptions.shotPath);
    ReportFrameTimes();
    return 0;
}

void App::ReportFrameTimes() const {
    // the test log's line for the frame times (tests read it; drawing uses the test machine's GL, often software)
    auto stats = [](std::vector<float> v, float& average, float& p95, float& most) {
        average = p95 = most = 0;
        if (v.empty()) return;
        std::sort(v.begin(), v.end());
        for (float t : v) average += t;
        average /= (float)v.size();
        p95 = v[std::min(v.size() - 1, v.size() * 95 / 100)];
        most = v.back();
    };
    float simAvg, simP95, simMax, drawAvg, drawP95, drawMax, recordAvg, recordP95, recordMax;
    stats(mSimTimes, simAvg, simP95, simMax);
    stats(mDrawTimes, drawAvg, drawP95, drawMax);
    stats(mRecordTimes, recordAvg, recordP95, recordMax);
    float intervalAvg, intervalP95, intervalMax;
    stats(mFrameIntervals, intervalAvg, intervalP95, intervalMax);
    LogInfo("frame intervals: %.2f / %.2f / %.2f ms (average, 95%%, worst) over %zu frames", intervalAvg, intervalP95,
            intervalMax, mFrameIntervals.size());
    // the CPU's part of drawing (Vulkan: recording the commands; the GPU runs them after; OpenGL: as the driver goes)
    LogInfo("frame recording: %.2f / %.2f / %.2f ms (average, 95%%, worst) of drawing", recordAvg, recordP95, recordMax);
    int people = 0;
    if (mMode) people = mMode->PeopleCount();
    LogInfo("frame times: simulation %.2f ms average, %.2f ms 95%%, %.2f ms worst over %zu frames; drawing %.2f / %.2f / "
            "%.2f ms over %zu frames; %d people, %zu drawn, %zu culled, %zu + %zu draw calls in the last frame (%zu for shadows, %zu for people); city shadow map drawn %zu times",
            simAvg, simP95, simMax, mSimTimes.size(), drawAvg, drawP95, drawMax, mDrawTimes.size(), people,
            mRenderer ? mRenderer->CharactersDrawn() : 0, mRenderer ? mRenderer->CharactersCulled() : 0,
            mRenderer ? mRenderer->DrawCalls() : 0, mUi ? mUi->DrawCalls() : 0, mRenderer ? mRenderer->ShadowDrawCalls() : 0,
            mRenderer ? mRenderer->CharacterDrawCalls() : 0, mRenderer ? mRenderer->ShadowRebuilds() : 0);
}

int App::Run() {
    if (mOptions.AutomatedTest()) return RunAutomatedTest();

    Uint64 previous = SDL_GetPerformanceCounter();
    while (mRunning) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) HandleEvent(e);
        const Uint64 now = SDL_GetPerformanceCounter();
        const float dt = std::min(0.1f, (float)(now - previous) / (float)SDL_GetPerformanceFrequency());
        previous = now;
        Frame(dt);
        mLimiter.Wait(mSettings.frameLimit);   // before the swap, so vsync and the limit work together
        gpu::Present(mWindow);
    }
    SaveSettings();
    return 0;
}

}  // namespace reborn
