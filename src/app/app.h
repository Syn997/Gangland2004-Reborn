// =====================================================================================================
//  app/app.h - The application: window, main loop and the screen state machine
// =====================================================================================================
//                    +-----------+
//       start ------>| MainMenu  |<--------------------------------+
//                    +-----------+                                 |
//                     |    |    \                                  |
//              Scenarios FreeRoam Options                          |
//                     |    |                                       |
//                     v    v                                       |
//                    +-----------+  level loaded  +--------+  Esc  +--------+
//                    |  Loading  |--------------->| InGame |<----->| Paused |
//                    +-----------+  (click)       +--------+       +--------+
//
//  Menus are drawn in app_screens.cpp, everything else lives in app.cpp. Gameplay inside a level is
//  delegated to the scenario's GameMode (app/game_mode.h).
// =====================================================================================================
#pragma once

#include "app/command_line.h"
#include "app/game_mode.h"
#include "core/mod_manager.h"
#include "game/level.h"
#include "game/scenario.h"
#include "render/camera.h"
#include "render/renderer.h"
#include "ui/ui.h"

#include <SDL.h>

#include <memory>
#include <string>
#include <vector>

namespace reborn {

class App {
public:
    enum class Screen { MainMenu, Scenarios, FreeRoam, Options, Loading, InGame, Paused };

    bool Init(const AppOptions& options, const ModManager& mods);
    int Run();
    void Shutdown();

private:
    // --- app.cpp
    bool CreateWindowAndContext();
    void CollectScenarios(const ModManager& mods);
    void HandleStartupOptions();
    void StartScenario(const Scenario& scenario);
    bool FinishLoading();
    void ReturnToMenu();
    void UpdateMusic();
    void UpdateCameraFromInput(float dt);
    void HandleEvent(const SDL_Event& event);
    void HandleKey(SDL_Keycode key);
    void Frame(float dt, bool draw = true);
    int RunAutomatedTest();
    void SaveScreenshot(const std::string& path);
    std::string SequenceFramePath(int index) const;
    GameContext Context();

    // --- app_screens.cpp
    void DrawMenuBackground(float dim);
    void DrawLogo(float y, float width);
    void DrawMainMenu();
    void DrawScenarioList(bool freeRoam);
    void DrawOptions();
    void DrawLoading();
    void DrawHud();
    void DrawPause();

    AppOptions mOptions;
    SDL_Window* mWindow = nullptr;
    SDL_GLContext mGlContext = nullptr;
    // GPU owners; created after and released before the GL context (see Init / Shutdown)
    std::unique_ptr<Ui> mUi;
    std::unique_ptr<Renderer> mRenderer;
    Level mLevel;
    RtsCamera mCamera;
    RenderSettings mRenderSettings;
    GameClock mClock;
    Scenario mScenario;
    std::unique_ptr<GameMode> mMode;

    std::vector<Scenario> mScenarios;   // Reborn/scenarios + mods
    std::vector<Scenario> mLevels;      // free roam: one per level of the game
    size_t mActiveMods = 0;

    Screen mScreen = Screen::MainMenu;
    int mSelected = 0, mScroll = 0;
    bool mLevelLoaded = false, mRunning = true, mFullscreen = false;
    float mTime = 0.f, mLoadingTime = 0.f;
    std::string mStatus;                // error line on the main menu

    // input of the current frame (window pixels)
    int mMouseX = 0, mMouseY = 0;
    bool mMouseDown = false, mClicked = false, mRotating = false;
    float mWheel = 0;
    bool mReturnToMenuRequested = false;   // set by a game mode, handled after its update
};

}  // namespace reborn
