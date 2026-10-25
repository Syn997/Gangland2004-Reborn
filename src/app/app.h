// Gangland Reborn - application: window, state machine (menus, loading, in-game)
#pragma once
#include "app/gamemode.h"
#include "game/level.h"
#include "game/scenario.h"
#include "render/camera.h"
#include "render/renderer.h"
#include "ui/ui.h"
#include <SDL.h>
#include <memory>
#include <string>
#include <vector>

namespace gl
{

    // scenario-type specific gameplay (viewer, movement, shootout, mission)

    struct AppOptions
    {
        std::string gameRoot, rebornRoot;
        std::string startScenario, startLevel, shotPath, shotScreen;
        float hour = -1.f;
        int width = 1600, height = 900;
        bool fullscreen = false;
        int shotFrames = 1;
        float shotSeconds = 0.f;             // simulated seconds before the screenshot (fixed 1/30 s steps)
        std::vector<std::string> shotClicks; // "x,y" virtual-canvas clicks to inject (testing)
        bool haveCam = false;
        float cam[5] = {};
    };

    class App
    {
    public:
        enum class Screen
        {
            MainMenu,
            Scenarios,
            FreeRoam,
            Options,
            Loading,
            InGame,
            Paused
        };

        bool Init(const AppOptions &o);
        int Run();
        void Shutdown();

        // used by game modes
        Level &CurrentLevel() { return mLevel; }
        Renderer &GetRenderer() { return mRenderer; }
        RtsCamera &Camera() { return mCam; }
        RenderSettings &Settings() { return mRs; }
        Ui &GetUi() { return mUi; }
        const Scenario &CurrentScenario() const { return mScenario; }
        SDL_Window *Window() { return mWin; }
        void ReturnToMenu();
        bool ScreenshotMode() const { return !mOpt.shotPath.empty(); }

    private:
        void Frame(float dt);
        void DrawMainMenu();
        void DrawScenarioList(bool freeRoam);
        void DrawOptions();
        void DrawLoading();
        void DrawHud();
        void DrawPause();
        void DrawMenuBackground(float dim = 0.f);
        void StartScenario(const Scenario &s);
        bool FinishLoading();
        void UpdateMusic();
        void SaveScreenshot(const std::string &path);

        AppOptions mOpt;
        SDL_Window *mWin = nullptr;
        SDL_GLContext mCtx = nullptr;
        Ui mUi;
        Renderer mRenderer;
        Level mLevel;
        RtsCamera mCam;
        RenderSettings mRs;
        Scenario mScenario;
        std::unique_ptr<GameMode> mMode;
        std::vector<Scenario> mScenarios;
        std::vector<Scenario> mLevels; // free roam: one pseudo-scenario per level
        int mSelected = 0, mScroll = 0;
        Screen mScreen = Screen::MainMenu;
        bool mLoaded = false, mRunning = true, mFullscreen = false;
        float mMusicVolume = 0.7f, mTime = 0.f, mLoadTimer = 0.f;
        int mMouseX = 0, mMouseY = 0;
        bool mMouseDown = false, mClicked = false, mRightClicked = false, mRotating = false;
        float mWheel = 0;
        float mTimeSpeed = 0.f;
        std::string mStatus;
    };

    App &GetApp();

} // namespace gl
