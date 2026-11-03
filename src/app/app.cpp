// app/app.cpp - window, main loop, loading and input; see app.h
#include "app/app.h"

#include "audio/audio.h"
#include "core/log.h"
#include "core/localization.h"
#include "core/strings.h"
#include "core/vfs.h"
#include "game/character_library.h"
#include "render/gl_api.h"
#include "render/lighting.h"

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
const char* const kWindowTitle = "Gangland Reborn";
constexpr float kTestStep = 1.f / 30.f;   // automated tests run at a fixed 30 fps
constexpr size_t kMaxNameInput = ProfileStore::kMaxNameLength;
}  // namespace

// ------------------------------------------------------------------------------------------ setup

bool App::CreateWindowAndContext() {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    const bool test = mOptions.AutomatedTest();
    if (!test) {   // 4x MSAA when available
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 1);
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 4);
    }
    Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
    if (test) flags |= SDL_WINDOW_HIDDEN;
    const int width = test ? mOptions.width : mSettings.resolution.width;
    const int height = test ? mOptions.height : mSettings.resolution.height;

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
    mGlContext = SDL_GL_CreateContext(mWindow);
    if (!mGlContext || !LoadGlFunctions()) {
        LogError("OpenGL 3.3 context failed: %s", SDL_GetError());
        return false;
    }
    LogInfo("OpenGL: %s / %s", (const char*)glGetString(GL_VERSION), (const char*)glGetString(GL_RENDERER));
    return true;
}

void App::LoadSettings() {
    const std::string path = (fs::u8path(mOptions.rebornRoot) / "settings.ini").u8string();
    if (!mSettings.Load(path)) LogInfo("settings: defaults (no %s yet)", path.c_str());
    // the command line wins for this run (and is not written back)
    if (mOptions.hasSize) mSettings.resolution = {mOptions.width, mOptions.height};
    if (mOptions.fullscreen) mSettings.displayMode = DisplayMode::Borderless;
    // the language of the copy (or English); --language wins for this run
    GetLocalization().Select(mOptions.language.empty() ? mSettings.language : mOptions.language);
    GetLocalization().ReportMissing(mOptions.reportUntranslated);
}

void App::SaveSettings() {
    mSettings.Save((fs::u8path(mOptions.rebornRoot) / "settings.ini").u8string());
}

void App::ApplySettings(bool display) {
    if (display && !mOptions.AutomatedTest()) ApplyDisplayMode(mWindow, mSettings.displayMode, mSettings.resolution);
    mActiveVSync = mOptions.AutomatedTest() ? ApplyVSync(VSyncMode::Off) : ApplyVSync(mSettings.vsync);
    mRenderSettings.shadows = mSettings.shadows;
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

bool App::Init(const AppOptions& options, const ModManager& mods) {
    mOptions = options;
    LoadSettings();
    if (!CreateWindowAndContext()) return false;
    mRenderer = std::make_unique<Renderer>();
    mUi = std::make_unique<Ui>();
    if (!mRenderer->Init() || !mUi->Init()) return false;
    if (!options.AutomatedTest()) {
        GetAudio().Init();
        SDL_ShowCursor(SDL_DISABLE);   // the game's own cursor is drawn instead
    }
    ApplySettings(mSettings.displayMode != DisplayMode::Windowed);
    GetCharacters().Init();
    CollectScenarios(mods);
    mProfiles.Open((fs::u8path(mOptions.rebornRoot) / "savefiles").u8string());
    mProfileName = mProfiles.LastUsed();
    mCampaign.Load();
    RefreshSaves(true);
    HandleStartupOptions();
    if (mScreen != Screen::Loading) GetAudio().PlayMusic(kMenuMusic);
    return true;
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
    } else if (o.shotScreen == "player") {
        GoTo(Screen::PlayerSelect);
    } else if (o.shotScreen == "newprofile") {
        GoTo(Screen::CreateProfile);
    } else if (o.shotScreen == "campaign") {
        GoTo(Screen::Campaign);
    } else if (o.shotScreen == "load") {
        GoTo(Screen::LoadGame);
    }
}

void App::Shutdown() {
    mMode.reset();
    GetAudio().Shutdown();
    // GPU data must go before the context
    GetCharacters().Clear();
    mRenderer.reset();
    mUi.reset();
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
    return ctx;
}

void App::Toast(const std::string& text) {
    mToast = text;
    mToastTime = mTime;
    LogInfo("%s", text.c_str());
}

// ------------------------------------------------------------------------------------------ scenarios

void App::StartScenario(const Scenario& scenario) {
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
    mMode.reset();
    mLevel = Level();
    if (!mLevel.Load(mScenario.level)) {
        mStatus = "Could not load " + mScenario.level;
        mScreen = Screen::MainMenu;
        mRestorePending = false;
        return false;
    }
    mRenderer->SetStaticScene(mLevel.RenderObjects());
    mRenderer->SetInteriorFocus({}, {}, 0);   // nobody inside a building yet
    mRenderer->SetExploration(nullptr, 0, 0, 1, 0);   // no fog of war until a mode with your men sets it
    mBuildingViews.Init(mLevel);
    mRenderer->dynamics.clear();
    mRenderer->characters.clear();
    mRenderer->portraits.clear();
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
    mClock.speed = mScenario.timeSpeed;

    mMode = GameModeRegistry::Create(mScenario.type);
    GameContext ctx = Context();
    if (mRestorePending) ctx.restore = &mRestoreData;
    if (!mMode->Start(ctx)) LogWarn("scenario start reported problems: %s", mScenario.name.c_str());
    if (mMode->OwnsHud()) ApplyOriginalCameraLimits();

    if (mRestorePending) {   // time of day and camera as they were saved
        mRestorePending = false;
        mClock.hour = mRestoreData.GetFloat("save", "hour", mClock.hour);
        mClock.speed = mRestoreData.GetFloat("save", "clockspeed", mClock.speed);
        CameraStart camera;
        if (ParseCameraStart(mRestoreData.Get("save", "camera"), camera)) applyCamera(camera);
        Toast("Game loaded");
    }
    mLevelLoaded = true;
    return true;
}

void App::ReturnToMenu() {
    mMode.reset();
    mLevelLoaded = false;
    mCampaignMissionId.clear();
    GoTo(Screen::MainMenu);
    GetAudio().PlayMusic(kMenuMusic);
}

void App::UpdateBuildingViews() {
    std::vector<Vec3> viewers;
    if (mMode) mMode->AppendViewers(viewers);
    mBuildingViews.Update(mCamera, viewers, mSettings.cutAway);
    mRenderer->SetBuildingViews(mBuildingViews.Views());
}

void App::UpdateMusic() {
    if (mScreen != Screen::InGame && mScreen != Screen::Paused) return;
    if (mMode && mMode->OwnsMusic()) return;
    const std::string music = !mScenario.music.empty() ? mScenario.music : mLevel.Music(IsNight(mClock.hour));
    if (!music.empty()) GetAudio().PlayMusic(music);
}

// ------------------------------------------------------------------------------------------ navigation

void App::GoTo(Screen screen) {
    // screens opened from the pause menu return there, the rest to the main menu
    if (screen == Screen::Settings || screen == Screen::LoadGame)
        mBackScreen = (mScreen == Screen::Paused || mScreen == Screen::SaveGame) ? Screen::Paused : mScreen;
    if (screen == Screen::LoadGame) RefreshSaves(false);
    if (screen == Screen::MainMenu || screen == Screen::PlayerSelect) RefreshSaves(true);   // the player's saves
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
    case Screen::CreateProfile:
    case Screen::Campaign: GoTo(Screen::PlayerSelect); break;
    case Screen::Settings:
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
    case Screen::LoadGame: return mBackScreen == Screen::Paused;
    default: return false;
    }
}

// ------------------------------------------------------------------------------------------ input

void App::ApplyOriginalCameraLimits() {
    // The original (Game::StartGame, gangland.exe 0x5afee0) reads config/user.ini [Camera] PitchMin = 0.5,
    // PitchMax = 1.5, ZoomMin = 0.16, ZoomMax = 0.5. Its camera stays 30 m above the ground and zooms by changing
    // its field of view (zoom = the view angle in radians; the start view is 0.4 at pitch 0.8). Reborn keeps a
    // 50 degree view and moves the camera instead: the same picture size comes at
    //     distance = 30 / sin(0.8) * tan(zoom / 2) / tan(25 deg)       (0.16 -> 7.2 m, 0.4 -> 18 m, 0.5 -> 22.9 m)
    IniFile user;
    user.Load("config/user.ini");
    const float zoomMin = user.GetFloat("camera", "zoommin", 0.16f), zoomMax = user.GetFloat("camera", "zoommax", 0.5f);
    const float slant = 30.f / std::sin(0.8f), halfView = std::tan(mCamera.fovY * 0.5f);
    auto distanceFor = [&](float zoom) { return slant * std::tan(std::clamp(zoom, 0.02f, 2.f) * 0.5f) / halfView; };
    mCamera.minDistance = distanceFor(zoomMin);
    mCamera.maxDistance = std::max(mCamera.minDistance + 1.f, distanceFor(zoomMax));
    mCamera.minPitch = std::clamp(user.GetFloat("camera", "pitchmin", 0.5f), 0.1f, 1.5f);
    mCamera.maxPitch = std::clamp(user.GetFloat("camera", "pitchmax", 1.5f), mCamera.minPitch, 1.5f);
    mCamera.ClampZoom();
    mCamera.fixedHeight = true;   // the original's eye: 30 m above the ground, zoom narrows the view
    LogInfo("camera: zoom %.1f - %.1f m, pitch %.2f - %.2f (config/user.ini)", mCamera.minDistance, mCamera.maxDistance,
            mCamera.minPitch, mCamera.maxPitch);
}

void App::UpdateCameraFromInput(float dt) {
    if (!mMode->CameraControlsEnabled() || mOptions.AutomatedTest()) return;
    const Uint8* keys = SDL_GetKeyboardState(nullptr);
    const bool fast = keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT];
    const float pan = mCamera.distance * 1.2f * dt * (fast ? 3.f : 1.f);

    if (keys[SDL_SCANCODE_W] || keys[SDL_SCANCODE_UP]) mCamera.Pan(0, pan);
    if (keys[SDL_SCANCODE_S] || keys[SDL_SCANCODE_DOWN]) mCamera.Pan(0, -pan);
    if (keys[SDL_SCANCODE_A] || keys[SDL_SCANCODE_LEFT]) mCamera.Pan(-pan, 0);
    if (keys[SDL_SCANCODE_D] || keys[SDL_SCANCODE_RIGHT]) mCamera.Pan(pan, 0);
    if (keys[SDL_SCANCODE_Q]) mCamera.Rotate(1.5f * dt, 0);
    if (keys[SDL_SCANCODE_E]) mCamera.Rotate(-1.5f * dt, 0);
    if (keys[SDL_SCANCODE_R]) mCamera.Rotate(0, 0.8f * dt);
    if (keys[SDL_SCANCODE_F] && !mMode->OwnsHud()) mCamera.Rotate(0, -0.8f * dt);   // F: "get out" in the game modes
    if (mWheel != 0) mCamera.Zoom(mWheel > 0 ? 0.9f : 1.1f);

    // scroll when the mouse touches the window edge (like the original)
    const bool focused = (SDL_GetWindowFlags(mWindow) & SDL_WINDOW_INPUT_FOCUS) != 0;
    if (focused && !mRotating && !mMouseDown) {
        constexpr int kEdge = 4;
        int w, h;
        SDL_GetWindowSize(mWindow, &w, &h);
        if (mMouseX <= kEdge) mCamera.Pan(-pan, 0);
        if (mMouseX >= w - 1 - kEdge) mCamera.Pan(pan, 0);
        if (mMouseY <= kEdge) mCamera.Pan(0, pan);
        if (mMouseY >= h - 1 - kEdge) mCamera.Pan(0, -pan);
    }
}

void App::HandleKey(SDL_Keycode key) {
    const bool inGame = mScreen == Screen::InGame;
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
    switch (key) {
    case SDLK_ESCAPE: GoBack(); break;
    case SDLK_F5: if (inGame) RequestSave("quicksave"); break;
    case SDLK_F9: if (inGame || mScreen == Screen::Paused) QuickLoad(); break;
    case SDLK_t:   // time speed: off -> 1 -> 2 -> 4 -> 8 -> off (game hours per second)
        if (inGame) mClock.speed = mClock.speed == 0.f ? 1.f : (mClock.speed < 8.f ? mClock.speed * 2.f : 0.f);
        break;
    case SDLK_n: if (inGame) mClock.hour = WrapHour(mClock.hour + 1.f); break;
    case SDLK_b: if (inGame) mClock.hour = WrapHour(mClock.hour - 1.f); break;
    case SDLK_F2: mRenderSettings.shadows = mSettings.shadows = !mSettings.shadows; break;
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
    if (mScreen == Screen::InGame && mMode) {
        GameContext ctx = Context();
        if (mMode->HandleEvent(ctx, e)) return;
    }
    switch (e.type) {
    case SDL_MOUSEMOTION:
        mMouseX = e.motion.x;
        mMouseY = e.motion.y;
        if (mRotating && mScreen == Screen::InGame) mCamera.Rotate(-e.motion.xrel * 0.006f, e.motion.yrel * 0.004f);
        break;
    case SDL_MOUSEBUTTONDOWN:
        if (e.button.button == SDL_BUTTON_LEFT) mMouseDown = mClicked = true;
        if (e.button.button == SDL_BUTTON_MIDDLE || e.button.button == SDL_BUTTON_RIGHT) mRotating = true;
        break;
    case SDL_MOUSEBUTTONUP:
        if (e.button.button == SDL_BUTTON_LEFT) mMouseDown = false;
        if (e.button.button == SDL_BUTTON_MIDDLE || e.button.button == SDL_BUTTON_RIGHT) mRotating = false;
        break;
    case SDL_MOUSEWHEEL: mWheel += (float)e.wheel.y; break;
    case SDL_KEYDOWN: HandleKey(e.key.keysym.sym); break;
    case SDL_TEXTINPUT: HandleTextInput(e); break;
    default: break;
    }
}

// ------------------------------------------------------------------------------------------ frame

void App::Frame(float dt, bool draw) {
    mTime += dt;
    mFps.Tick(dt);
    int drawableW, drawableH, windowW, windowH;
    SDL_GL_GetDrawableSize(mWindow, &drawableW, &drawableH);
    SDL_GetWindowSize(mWindow, &windowW, &windowH);

    // --- simulate
    if (mScreen == Screen::InGame && mMode) {
        UpdateCameraFromInput(dt);
        mClock.hour = WrapHour(mClock.hour + mClock.speed * dt);
        mRenderSettings.time += dt;
        mRenderer->dynamics.clear();     // the mode refills the lists every frame
        mRenderer->sprites.clear();
        mRenderer->characters.clear();
        mRenderer->portraits.clear();
        GameContext ctx = Context();
        mMode->Update(ctx, dt);
        UpdateMusic();
    }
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
        mClicked = false;
        mWheel = 0;
        return;
    }

    // --- draw the world
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (WorldVisible()) {
        UpdateBuildingViews();
        const Lighting light = ComputeLighting(mLevel.DaylightAt(mClock.hour), mClock.hour);
        mRenderer->Draw(mCamera, drawableW, drawableH, mRenderSettings, light);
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
    mUi->Begin(drawableW, drawableH, input);
    const bool confirming = !mConfirmText.empty();
    mUi->BlockInput(confirming);
    switch (mScreen) {
    case Screen::MainMenu: DrawMainMenu(); break;
    case Screen::PlayerSelect: DrawPlayerSelect(); break;
    case Screen::CreateProfile: DrawCreateProfile(); break;
    case Screen::Campaign: DrawCampaign(); break;
    case Screen::Scenarios: DrawScenarioList(false); break;
    case Screen::FreeRoam: DrawScenarioList(true); break;
    case Screen::Settings: DrawSettings(); break;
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
    if (confirming) DrawConfirm();
    DrawToastAndFps();
    if (!mOptions.AutomatedTest() || mScreen != Screen::InGame) mUi->DrawCursor();
    mUi->End();

    mClicked = false;
    mWheel = 0;
}

void App::SaveScreenshot(const std::string& path) {
    int w, h;
    SDL_GL_GetDrawableSize(mWindow, &w, &h);
    std::vector<uint8_t> pixels((size_t)w * h * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ABGR8888);
    for (int y = 0; y < h; ++y)   // OpenGL rows start at the bottom
        std::memcpy((uint8_t*)surface->pixels + (size_t)y * surface->pitch, &pixels[(size_t)(h - 1 - y) * w * 4],
                    (size_t)w * 4);
    SDL_SaveBMP(surface, path.c_str());
    SDL_FreeSurface(surface);
    LogInfo("screenshot: %s", path.c_str());
}

/// "out.bmp" -> "out_007.bmp" for --shot-every sequences.
std::string App::SequenceFramePath(int index) const {
    const fs::path shot = fs::u8path(mOptions.shotPath);
    char suffix[16];
    std::snprintf(suffix, sizeof(suffix), "_%03d", index);
    return (shot.parent_path() / (shot.stem().u8string() + suffix + shot.extension().u8string())).u8string();
}

int App::RunAutomatedTest() {
    // fixed 30 fps steps; the injected clicks are spread evenly over the run, keys at their times
    const int steps = std::max(1, (int)(mOptions.shotSeconds / kTestStep));
    // clicks without a time ("x,y") are spread evenly over the run, "x,y@seconds" happen at that time
    std::vector<std::pair<int, std::string>> clicks;
    const size_t clickCount = mOptions.shotClicks.size();
    for (size_t i = 0; i < clickCount; ++i) {
        const std::string& c = mOptions.shotClicks[i];
        const size_t at = c.find('@');
        const int step = at != std::string::npos ? (int)(std::atof(c.c_str() + at + 1) / kTestStep)
                                                 : (int)((i + 1) * steps / (clickCount + 1));
        clicks.push_back({std::max(1, step), c.substr(0, at)});
    }
    const int frameEvery = mOptions.shotEvery > 0 ? std::max(1, (int)(mOptions.shotEvery / kTestStep)) : 0;
    int frameNumber = 0;
    struct TimedKey {
        int step;
        SDL_Keycode key;
    };
    std::vector<TimedKey> keys;
    for (const std::string& k : mOptions.shotKeys) {
        const size_t colon = k.find(':');
        if (colon == std::string::npos) continue;
        const SDL_Keycode code = SDL_GetKeyFromName(k.substr(colon + 1).c_str());
        if (code != SDLK_UNKNOWN) keys.push_back({(int)(std::atof(k.c_str()) / kTestStep), code});
    }

    for (int step = 0; step < steps + 2; ++step) {
        for (const TimedKey& k : keys)
            if (k.step == step) {
                SDL_Event e{};
                e.type = SDL_KEYDOWN;
                e.key.keysym.sym = k.key;
                HandleEvent(e);
            }
        for (const auto& click : clicks) {
            float cx, cy;
            if (click.first == step && std::sscanf(click.second.c_str(), "%f,%f", &cx, &cy) == 2) {
                // canvas -> window pixels (hidden test windows have drawable == window size)
                int w, h;
                SDL_GL_GetDrawableSize(mWindow, &w, &h);
                const float scale = std::min(w / Ui::kCanvasWidth, h / Ui::kCanvasHeight);
                mMouseX = (int)((w - Ui::kCanvasWidth * scale) * 0.5f + cx * scale);
                mMouseY = (int)((h - Ui::kCanvasHeight * scale) * 0.5f + cy * scale);
                mClicked = true;
                SDL_Event e{};
                e.type = SDL_MOUSEBUTTONDOWN;
                e.button.button = SDL_BUTTON_LEFT;
                e.button.x = mMouseX;
                e.button.y = mMouseY;
                if (mScreen == Screen::InGame && mMode) {
                    GameContext ctx = Context();
                    mMode->HandleEvent(ctx, e);
                }
            }
        }
        const bool capture = frameEvery && step % frameEvery == 0;
        Frame(kTestStep, capture || step >= steps);   // the last frames feed the final screenshot
        if (capture) SaveScreenshot(SequenceFramePath(frameNumber++));
    }
    SaveScreenshot(mOptions.shotPath);
    return 0;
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
        SDL_GL_SwapWindow(mWindow);
    }
    SaveSettings();
    return 0;
}

}  // namespace reborn
