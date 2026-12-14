// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  app/app.h - The application: window, main loop and the screen state machine
// =====================================================================================================
//                     +-----------+
//        start ------>| MainMenu  |  draws nothing: forwards to the menu's tab used last (milestone X)
//                     +-----------+<------------------------------------------------+
//   the top bar's tabs:  PROFILE        CAMPAIGN      FREE MODE     SCENARIOS        |
//                        PlayerSelect   Campaign      Skirmish      Scenarios /      |
//                        CreateProfile  LoadGame                    FreeRoam         |
//   and its buttons:     MODS -> Mods, SETTINGS -> Settings / Controls (also from Paused), QUIT
//                                                                                    |
//                                               +-----------+  loaded  +--------+   |  Esc  +--------+
//            Play / Start / Load -------------->|  Loading  |--------->| InGame |<--------->| Paused |
//                                               +-----------+          +--------+           +--------+
//                                                                  SaveGame, LoadGame, Settings <-+
//
//  Files:
//      app.cpp                 window, main loop, loading, input
//      app_menu_shell.cpp      the menu's frame: top bar, stage, title, sub-tabs, footer (screens/menu_layout.h)
//      app_screens.cpp         scenario lists, loading screen, HUD, pause menu, confirmations
//      app_player_screens.cpp  player (profile) selection, new profile, campaign
//      app_settings_screen.cpp settings (display, frame rate, graphics, audio)
//      app_save_screens.cpp    saving and loading games, the save / load screens
//
//  Gameplay inside a level is delegated to the scenario's GameMode (app/game_mode.h).
// =====================================================================================================
#pragma once

#include "app/command_line.h"
#include "app/game_mode.h"
#include "app/settings.h"
#include "core/mod_manager.h"
#include "game/city/building_visibility.h"
#include "game/world/weather.h"
#include "game/campaign/campaign.h"
#include "game/city/level.h"
#include "game/campaign/profiles.h"
#include "game/campaign/save_game.h"
#include "game/campaign/sandbox.h"
#include "game/campaign/scenario.h"
#include "render/scene/camera.h"
#include "render/renderer.h"
#include "render/assets/texture_pack.h"
#include "script/mod_scripts.h"
#include "ui/ui.h"

#include <SDL.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace reborn {

class App : private ModScriptHost {
public:
    enum class Screen {
        MainMenu, PlayerSelect, CreateProfile, Campaign, LoadGame, SaveGame,
        Scenarios, FreeRoam, Settings, Loading, InGame, Paused, Skirmish, Intro, Controls, Mods
    };

    bool Init(const AppOptions& options, ModManager& mods);
    int Run();
    void Shutdown();

private:
    // --- app.cpp
    /// The window and the graphics API: Vulkan unless the settings or --renderer say OpenGL (or openGlOnly).
    bool CreateWindowAndContext(bool openGlOnly = false);
    /// The renderer and the 2D layer on the API that runs.
    bool InitRenderer();
    void LoadSettings();
    void ApplySettings(bool display);
    void SaveSettings();
    void CollectScenarios(const ModManager& mods);
    void HandleStartupOptions();
    void StartScenario(const Scenario& scenario);
    bool FinishLoading();
    void ReturnToMenu();
    void UpdateMusic();
    void UpdateBuildingViews();
    void UpdateCameraFromInput(float dt);
    void HandleEvent(const SDL_Event& event);
    void HandleKey(SDL_Keycode key);
    void HandleTextInput(const SDL_Event& event);
    void GoTo(Screen screen);
    void GoBack();
    bool WorldVisible() const;
    void Frame(float dt, bool draw = true);
    int RunAutomatedTest();
    void SaveScreenshot(const std::string& path);
    void UpdateAutoRenderScale(float dt, int drawableW, int drawableH);
    void ApplyLook();   // the look switch -> the renderer's effects (release polish)
    std::string SequenceFramePath(int index) const;
    GameContext Context();
    void Toast(const std::string& text);

    // --- app_menu_shell.cpp (milestone X: the main menu like the original - a top bar, a stage, cards)
    enum class MenuTab { Profile, Campaign, FreeMode, Scenarios, Mods, Settings };
    /// Every menu screen calls this first: the backdrop, the stage's bands and rails, the top bar with its tabs and
    /// buttons (clicks handled), the section title, the sub-tabs and the footer. Returns the sub-tab clicked this frame
    /// (-1: none). `back`: a BACK button in the strip (sub-screens); opened from the pause menu (WorldVisible) the
    /// shell has no tabs and no MODS / QUIT, only the title, the sub-tabs and BACK. `disabledSubs`: a bit per sub-tab.
    int DrawMenuShell(MenuTab tab, const std::string& title, const std::vector<std::string>& subTabs = {},
                      int selectedSub = -1, bool back = false, unsigned disabledSubs = 0);
    void OpenTab(MenuTab tab);
    /// The screen MainMenu forwards to: PROFILE without a profile, else the tab used last (CAMPAIGN at first).
    Screen LandingScreen();
    /// QUIT and Esc on a tab: the confirmation box, then the original's good-bye.
    void AskQuit();
    /// The menu's keys: 1 - 4, Q / E, Tab, Enter. True when the key was the menu's.
    bool MenuKey(SDL_Keycode key);
    float mTabGlideFrom = -1, mTabGlideTo = -1, mTabGlideStart = 0;   // the active tab's underline glides
    Screen mPanelFadeScreen = Screen::MainMenu;   // the panels fade in when the screen or its sub-tab changes
    int mPanelFadeSub = -1;
    float mPanelFadeStart = 0;
    bool mMenuKeySubTab = false, mMenuKeyPrimary = false;   // Tab / Enter, for the next DrawMenuShell
    int mSettingsPage = 0;   // the SETTINGS sub-tab (0 - 4 the settings, 5 - 6 the keys and the mouse: Controls)

    // --- app_screens.cpp
    void DrawMenuBackground(float dim);
    void DrawLogo(float y, float width);
    /// The original's start-up (Launcher::Init 0x485510): the MediaMobsters logo 6 s, the burning GANGLAND
    /// lettering (gangland_logo/logo_01..20, logofire.wav + intro_logo.wav), then the menu. Any key or click skips.
    void DrawIntro(float dt);
    float mIntroTime = 0;
    int mIntroStage = -1;
    std::vector<Vec3> mDoorPoints;              // each building's street door (polish milestone)
    std::vector<uint8_t> mDoorHas, mDoorsOpen;
    void DrawScenarioList(bool freeRoam);
    /// The level's splash screen; true when START was clicked.
    bool DrawLoading();
    /// The game modes zoom and tilt like the original (config/user.ini [Camera]).
    void ApplyOriginalCameraLimits();
    /// The original's start view: looking along the streets, its start zoom and tilt (App::ApplyOriginalCameraLimits).
    void ApplyOriginalStartView();
    void DrawHud();
    void DrawPause();
    void DrawPauseGoalAndHints(float top, float bottom);   // the pause menu's "Objective:" and "Hints:" panel
    void DrawToastAndFps();
    void DrawConfirm();
    /// Asks a yes/no question on top of the current screen; `onYes` runs on YES.
    void Confirm(const std::string& question, std::function<void()> onYes, std::function<void()> onNo = {});

    // --- app_player_screens.cpp
    Profile* ActiveProfile();
    void SelectProfile(const std::string& name);
    void DrawPlayerSelect();
    void DrawProfileCard(const Profile* profile, int number, float x, float y, bool selected);
    void DrawCreateProfile();
    void CreateProfileFromInput();
    void DrawCampaign();
    void StartCampaignMission(const CampaignMission& mission);
    void ReportMissionResult(bool won);
    /// The hero's experience from the profile's chapters before this one, and a chapter scenario with it.
    int HeroXpBefore(const std::string& missionId);
    Scenario ChapterScenario(const std::string& level);

    // --- app_skirmish_screen.cpp (milestone 10.2: the original's SKIRMISH, a game against computer families)
    void OpenSkirmish();
    void DrawSkirmish();
    void StartSkirmish();
    /// Milestone 10.5: the Hall of Fame of the chosen map (the original lobby's four tabs, 0x42f4f0).
    /// `map` empty: over all maps (the PROFILE tab's HALL OF FAME). `tab`: 0 COMBAT, 1 KILLS'N'SKILLS, 2 BUSINESS,
    /// 3 HALL OF SHAME.
    void DrawHallOfFame(const std::string& map, int tab, float x, float y, float w, float h);
    /// The four tabs of the Hall of Fame as chips in x .. x + w; a click sets `tab`.
    void DrawFameTabs(int& tab, float x, float y, float w);
    /// The game that stops now goes into the profile's Hall of Fame (gangland.exe Game::StopGame 0x5b1d90 -> 0x5ad210).
    void RecordStatistics();

    // --- app_mods_screen.cpp (milestone T.7: the mods, their scripts' host)
    void DrawMods();
    /// The mods' own widgets (ui.panel / ui.button / ui.label) over the running game; a click runs a widget's onclick.
    void DrawModWidgets();
    /// A shown panel or button of a mod (or a label with an onclick) is at this canvas point: the click is not the world's.
    bool OverModWidget(float canvasX, float canvasY) const;
    int ModMoney() override;
    bool ModAddMoney(int amount) override;
    int ModHealAll() override;
    void ModSetGodMode(bool on) override;
    void ModSetInfiniteAmmo(bool on) override;
    int ModSpawnMan(const std::string& type) override;
    bool ModSpawnCar(const std::string& type) override;
    void ModMessage(const std::string& text) override;
    void ModSetWeather(const std::string& kind) override;
    std::string ModWeather() override { return mModWeather; }
    void ModSetHour(float hour) override;
    float ModHour() override { return mClock.hour; }
    ModManager* mModManager = nullptr;   // main's; the MODS screen changes the choices
    ModScripts mModScripts;
    std::string mModWeather = "auto";    // world.setweather: over the day's weather until the game ends
    int mModSelected = 0;
    bool mModsChanged = false;           // enabled / priority changed: takes effect after a restart

    // --- app_settings_screen.cpp
    void DrawSettingsShell();
    /// SETTINGS' help line in the strip: the explanation of the row under the mouse.
    void DrawSettingsHelp();   // the shell with SETTINGS' pages as sub-tabs (Settings and Controls)
    void DrawSettings();
    void DrawControls();   // milestone Q.10: keys and mouse (app_settings_screen.cpp)
    void ChangeDisplay(DisplayMode mode, const Resolution& resolution);

    // --- app_save_screens.cpp
    std::string SaveDirectory();
    void RefreshSaves(bool onlyActiveProfile);
    void RequestSave(const std::string& kind, const std::string& overwritePath = "");
    void PerformPendingSave();
    void CaptureThumbnail();
    bool WriteThumbnail(const std::string& path) const;
    bool LoadSavedGame(const std::string& path);
    void QuickLoad();
    void DrawLoadGame();
    void DrawSaveGame();
    void DrawSaveDetails(const SaveInfo* save, float x, float y, float w);

    AppOptions mOptions;
    Settings mSettings;
    VSyncMode mActiveVSync = VSyncMode::On;
    FrameLimiter mLimiter;
    FpsCounter mFps;
    // frame times (milestone 9.6): simulation and drawing of the last frame, and every in-game frame of a test run
    float mSimMs = 0, mDrawMs = 0;
    std::vector<float> mSimTimes, mDrawTimes, mRecordTimes;   // (recording: the CPU's part of drawing)
    std::vector<float> mFrameIntervals;   // test runs: from one frame's drawing to the next's
    Uint64 mLastFrameStart = 0;
    void ReportFrameTimes() const;
    SDL_Window* mWindow = nullptr;
    int mGlVersion = 33;   // the context's OpenGL version, major * 10 + minor (milestone G.6)
    SDL_GLContext mGlContext = nullptr;
    // GPU owners; created after and released before the GL context (see Init / Shutdown)
    std::unique_ptr<Ui> mUi;
    std::unique_ptr<Renderer> mRenderer;
    Level mLevel;
    /// The level's [Hints] File, section [Hints] in the file's order (English; translated when drawn), and the one the
    /// pause menu shows (the original's InGameLobby 0x444370: read when the level changes, starting at the first).
    std::vector<std::string> mHints;
    int mHintIndex = 0;
    bool mBattleMusic = false;   // UpdateMusic: the level's battle music is playing
    bool mGameOverMusic = false; // UpdateMusic: the game-over music is playing
    BuildingVisibility mBuildingViews;   // closed / cut away / open, every frame
    RtsCamera mCamera;
    RenderSettings mRenderSettings;
    bool mHeldPause = false;      // P (Q.10): the game stands still without the pause menu
    bool mWorldDrag = false, mWorldDragged = false;   // Space held (Q.10): the mouse drags the world
    int mRebinding = -1;          // the CONTROLS screen waits for a key for this KeyAction
    bool mDebugOverlay = false;   // F11: Reborn's information bars over the original HUD
    GameClock mClock;
    WeatherSchedule mWeather;   // milestone G.10: morning fog and rain (the level's own)
    Weather mWeatherNow;        // this frame's
    void UpdateWeather();
    Scenario mScenario;
    std::unique_ptr<GameMode> mMode;

    std::vector<Scenario> mScenarios;   // Reborn/scenarios + mods
    std::vector<Scenario> mLevels;      // free roam: one per level of the game
    size_t mActiveMods = 0;

    // players and the campaign
    ProfileStore mProfiles;
    Campaign mCampaign;
    std::string mProfileName;           // active profile ("" = none)
    std::string mCampaignMissionId;     // the running chapter ("" = not a campaign game)
    int mSelectedArea = 0, mSelectedMission = 0;
    std::string mNameInput, mCreateError;
    int mPortraitChoice = 0;
    Difficulty mNewDifficulty = Difficulty::Normal;

    // the SKIRMISH screen: the maps, the chosen one, your boss (0..3, text::kBosses) and the computer slots
    // (AI level per slot: 0 NO CPU, 1 weak, 2 local, 3 normal, 4 hard)
    std::vector<SkirmishMap> mSkirmishMaps;
    int mSkirmishMap = 0, mSkirmishBoss = 0, mSkirmishScroll = 0;
    std::vector<int> mSkirmishSlots;
    int mSkirmishVictory = 0;   // 0 defeat all bosses, 1 endless, 2 none (Reborn's option, milestone 10)
    int mFameTab = -1;   // the Hall of Fame tab shown instead of the three panels (-1: the panels)
    int mSkirmishListMap = -1;   // the map the list last scrolled to (it follows the arrows and the chips)
    // milestone U: the SANDBOX sub-tab - whole districts and the joined city, with the rules of game/campaign/sandbox.h
    bool mSandboxTab = false;
    std::vector<SkirmishMap> mSandboxMaps;
    int mSandboxMap = 0, mSandboxScroll = 0;
    int mSandboxPreset = 0;   // the built-in preset shown (-1: your own rules)
    SandboxRules mSandboxRules;
    std::vector<SandboxOption> mSandboxOptions;
    float mSandboxSaveAt = -1;   // the changed rules go into the profile then
    void SetSandboxTab(bool sandbox);
    /// Panel 3 of the SANDBOX: the preset, the scrolling rules with their sliders, the hovered rule's help.
    void DrawSandboxRules(float x, float y, float w, float h);
    int mProfilePage = 0, mProfileFameTab = 0;   // PROFILE: GENERAL / HALL OF FAME, and the latter's tab

    // saved games
    std::vector<SaveInfo> mSaves;
    int mSaveSelected = 0;
    std::string mPendingSaveKind, mPendingSavePath;   // done after the world of this frame is drawn
    std::vector<uint8_t> mThumbnail;                  // RGB, kThumbnailWidth x kThumbnailHeight
    IniFile mRestoreData;                             // the save being loaded
    bool mRestorePending = false;

    // screens
    Screen mScreen = Screen::MainMenu;
    Screen mBackScreen = Screen::MainMenu;            // where Settings / LoadGame return to
    int mSelected = 0, mScroll = 0;
    bool mLevelLoaded = false, mRunning = true;
    float mTime = 0.f, mLoadingTime = 0.f;
    std::string mStatus;                // error line on the main menu
    std::string mToast;
    float mToastTime = -10;

    // confirmation overlay (yes / no)
    std::string mConfirmText;
    std::function<void()> mConfirmYes, mConfirmNo;
    // display changes wait for "keep" (and are reverted automatically otherwise)
    bool mDisplayPending = false;
    std::unique_ptr<TexturePack> mTexturePack;   // milestone M.1 (render/assets/texture_pack.h); null without one
    float mAutoRenderScale = 1.f;   // render scale "Auto": 1, lowered when a 4K game runs slow (UpdateAutoRenderScale)
    float mAutoScaleTime = 0;
    int mAutoScaleFrames = 0;
    float mDisplayPendingTime = 0;
    DisplayMode mPreviousDisplayMode = DisplayMode::Windowed;
    Resolution mPreviousResolution;

    // input of the current frame (window pixels)
    int mMouseX = -1, mMouseY = -1;   // -1: not over the window yet (no building under the cursor)
    bool mMouseDown = false, mClicked = false, mRotating = false;
    float mKeyRotateTravel = 0;   // T.8: pixels the mouse moved since the turn key (Alt) went down
    float mWheel = 0;
    bool mReturnToMenuRequested = false;   // set by a game mode, handled after its update
};

}  // namespace reborn
