// app/app.cpp - window, main loop, loading and input; see app.h
#include "app/app.h"

#include "audio/audio.h"
#include "core/log.h"
#include "core/vfs.h"
#include "game/character_library.h"
#include "render/gl_api.h"
#include "render/lighting.h"

#include <algorithm>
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
    else if (mFullscreen) flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;

    mWindow = SDL_CreateWindow(kWindowTitle, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, mOptions.width,
                               mOptions.height, flags);
    if (!mWindow) {   // retry without multisampling
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 0);
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 0);
        mWindow = SDL_CreateWindow(kWindowTitle, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, mOptions.width,
                                   mOptions.height, flags);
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
    SDL_GL_SetSwapInterval(1);
    LogInfo("OpenGL: %s / %s", (const char*)glGetString(GL_VERSION), (const char*)glGetString(GL_RENDERER));
    return true;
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
    mFullscreen = options.fullscreen;
    if (!CreateWindowAndContext()) return false;
    mRenderer = std::make_unique<Renderer>();
    mUi = std::make_unique<Ui>();
    if (!mRenderer->Init() || !mUi->Init()) return false;
    if (!options.AutomatedTest()) {
        GetAudio().Init();
        SDL_ShowCursor(SDL_DISABLE);   // the game's own cursor is drawn instead
    }
    GetCharacters().Init();
    CollectScenarios(mods);
    HandleStartupOptions();
    if (mScreen == Screen::MainMenu || mScreen == Screen::Scenarios) GetAudio().PlayMusic(kMenuMusic);
    return true;
}

void App::HandleStartupOptions() {
    const AppOptions& o = mOptions;
    if (!o.startScenario.empty()) {
        Scenario s;
        if (LoadScenarioFile(o.startScenario, "command line", s)) StartScenario(s);
        else LogError("scenario not found: %s", o.startScenario.c_str());
    } else if (!o.startLevel.empty()) {
        const bool numeric = o.startLevel.find_first_not_of("0123456789") == std::string::npos;
        Scenario s = numeric && !mLevels.empty() ? mLevels[std::atoi(o.startLevel.c_str()) % mLevels.size()]
                                                 : MakeFreeRoamScenario(o.startLevel);
        StartScenario(s);
    } else if (o.shotScreen == "scenarios") {
        mScreen = Screen::Scenarios;
    } else if (o.shotScreen == "freeroam") {
        mScreen = Screen::FreeRoam;
    } else if (o.shotScreen == "options") {
        mScreen = Screen::Options;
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
    return GameContext{mLevel, *mRenderer, mCamera, mRenderSettings, mClock, *mUi, mScenario, mWindow,
                       mOptions.AutomatedTest(), [this] { mReturnToMenuRequested = true; }};
}

// ------------------------------------------------------------------------------------------ scenarios

void App::StartScenario(const Scenario& scenario) {
    mMode.reset();
    mScenario = scenario;
    mScreen = Screen::Loading;
    mLevelLoaded = false;
    mLoadingTime = 0;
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
        return false;
    }
    mRenderer->SetStaticScene(mLevel.RenderObjects());
    mRenderer->dynamics.clear();
    mRenderer->characters.clear();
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
    if (!mMode->Start(ctx)) LogWarn("scenario start reported problems: %s", mScenario.name.c_str());
    mLevelLoaded = true;
    return true;
}

void App::ReturnToMenu() {
    mMode.reset();
    mScreen = Screen::MainMenu;
    GetAudio().PlayMusic(kMenuMusic);
}

void App::UpdateMusic() {
    if (mScreen != Screen::InGame && mScreen != Screen::Paused) return;
    if (mMode && mMode->OwnsMusic()) return;
    const std::string music = !mScenario.music.empty() ? mScenario.music : mLevel.Music(IsNight(mClock.hour));
    if (!music.empty()) GetAudio().PlayMusic(music);
}

// ------------------------------------------------------------------------------------------ input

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
    if (keys[SDL_SCANCODE_F]) mCamera.Rotate(0, -0.8f * dt);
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
    switch (key) {
    case SDLK_ESCAPE:
        if (inGame) mScreen = Screen::Paused;
        else if (mScreen == Screen::Paused) mScreen = Screen::InGame;
        else if (mScreen != Screen::MainMenu && mScreen != Screen::Loading) mScreen = Screen::MainMenu;
        break;
    case SDLK_t:   // time speed: off -> 1 -> 2 -> 4 -> 8 -> off (game hours per second)
        if (inGame) mClock.speed = mClock.speed == 0.f ? 1.f : (mClock.speed < 8.f ? mClock.speed * 2.f : 0.f);
        break;
    case SDLK_n: if (inGame) mClock.hour = WrapHour(mClock.hour + 1.f); break;
    case SDLK_b: if (inGame) mClock.hour = WrapHour(mClock.hour - 1.f); break;
    case SDLK_F2: mRenderSettings.shadows = !mRenderSettings.shadows; break;
    case SDLK_F3: mRenderSettings.showInteriors = !mRenderSettings.showInteriors; break;
    case SDLK_F4: mRenderSettings.showHelperLayers = !mRenderSettings.showHelperLayers; break;
    case SDLK_F12: {
        char name[64];
        std::snprintf(name, sizeof(name), "screenshot_%u.bmp", (unsigned)SDL_GetTicks());
        SaveScreenshot((fs::u8path(mOptions.rebornRoot) / name).u8string());
        break;
    }
    default: break;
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
    default: break;
    }
}

// ------------------------------------------------------------------------------------------ frame

void App::Frame(float dt, bool draw) {
    mTime += dt;
    int drawableW, drawableH, windowW, windowH;
    SDL_GL_GetDrawableSize(mWindow, &drawableW, &drawableH);
    SDL_GetWindowSize(mWindow, &windowW, &windowH);

    // --- simulate
    if (mScreen == Screen::InGame && mMode) {
        UpdateCameraFromInput(dt);
        mClock.hour = WrapHour(mClock.hour + mClock.speed * dt);
        mRenderSettings.time += dt;
        mRenderer->dynamics.clear();     // the mode refills both lists every frame
        mRenderer->characters.clear();
        GameContext ctx = Context();
        mMode->Update(ctx, dt);
        UpdateMusic();
    }
    if (mReturnToMenuRequested) {   // a mode may not destroy itself during its own update
        mReturnToMenuRequested = false;
        ReturnToMenu();
    }

    // automated tests skip drawing in-game frames they do not capture (software GL is slow)
    if (!draw && mScreen == Screen::InGame) {
        mClicked = false;
        mWheel = 0;
        return;
    }

    // --- draw the world
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (mScreen == Screen::InGame || mScreen == Screen::Paused) {
        const Lighting light = ComputeLighting(mLevel.DaylightAt(mClock.hour), mClock.hour);
        mRenderer->Draw(mCamera, drawableW, drawableH, mRenderSettings, light);
    }

    // --- draw the 2D layer (the mouse is converted from window to drawable pixels)
    UiInput input;
    input.mouseX = (int)(mMouseX * (float)drawableW / std::max(1, windowW));
    input.mouseY = (int)(mMouseY * (float)drawableH / std::max(1, windowH));
    input.mouseDown = mMouseDown;
    input.clicked = mClicked;
    mUi->Begin(drawableW, drawableH, input);
    switch (mScreen) {
    case Screen::MainMenu: DrawMainMenu(); break;
    case Screen::Scenarios: DrawScenarioList(false); break;
    case Screen::FreeRoam: DrawScenarioList(true); break;
    case Screen::Options: DrawOptions(); break;
    case Screen::Loading: {
        DrawLoading();
        mLoadingTime += dt;
        const bool skipClick = mOptions.AutomatedTest() && mOptions.shotScreen != "loading";
        if (!mLevelLoaded && mLoadingTime > 0.05f) {   // show one frame of the splash before the blocking load
            if (FinishLoading() && skipClick) mScreen = Screen::InGame;
        } else if (mLevelLoaded && (mClicked || skipClick)) {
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
    // fixed 30 fps steps; the injected clicks are spread evenly over the run
    const int steps = std::max(1, (int)(mOptions.shotSeconds / kTestStep));
    const size_t clickCount = mOptions.shotClicks.size();
    const int clickEvery = clickCount ? std::max(1, steps / (int)(clickCount + 1)) : 0;
    size_t nextClick = 0;
    const int frameEvery = mOptions.shotEvery > 0 ? std::max(1, (int)(mOptions.shotEvery / kTestStep)) : 0;
    int frameNumber = 0;

    for (int step = 0; step < steps + 2; ++step) {
        if (clickEvery && step > 0 && step % clickEvery == 0 && nextClick < clickCount) {
            float cx, cy;
            if (std::sscanf(mOptions.shotClicks[nextClick++].c_str(), "%f,%f", &cx, &cy) == 2) {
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
        SDL_GL_SwapWindow(mWindow);
    }
    return 0;
}

}  // namespace reborn
