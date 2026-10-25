#include "app/app.h"
#include "app/gamemode.h"
#include "audio/audio.h"
#include "core/log.h"
#include "core/vfs.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>

namespace fs = std::filesystem;

namespace gl
{

    static App *gApp = nullptr;
    App &GetApp() { return *gApp; }

    static const UiColor kGold{1.f, 0.78f, 0.32f, 1.f};
    static const UiColor kText{0.92f, 0.9f, 0.86f, 1.f};
    static const UiColor kDim{0.65f, 0.63f, 0.6f, 1.f};

    bool App::Init(const AppOptions &o)
    {
        gApp = this;
        mOpt = o;
        mFullscreen = o.fullscreen;
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        bool shot = !o.shotPath.empty();
        if (!shot)
        {
            SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 1);
            SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 4);
        }
        Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
        if (shot)
            flags |= SDL_WINDOW_HIDDEN;
        if (mFullscreen && !shot)
            flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
        const char *title = "Gangland Reborn";
        mWin = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, o.width, o.height, flags);
        if (!mWin)
        {
            SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 0);
            SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 0);
            mWin = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, o.width, o.height, flags);
        }
        if (!mWin)
        {
            LogError("window: %s", SDL_GetError());
            return false;
        }
        mCtx = SDL_GL_CreateContext(mWin);
        if (!mCtx || !LoadGLFunctions())
        {
            LogError("OpenGL 3.3 context failed: %s", SDL_GetError());
            return false;
        }
        SDL_GL_SetSwapInterval(1);
        LogInfo("OpenGL: %s / %s", (const char *)glGetString(GL_VERSION), (const char *)glGetString(GL_RENDERER));
        if (!mRenderer.Init() || !mUi.Init())
            return false;
        if (!shot)
        {
            GetAudio().Init();
            SDL_ShowCursor(SDL_DISABLE);
        }

        mScenarios = LoadScenarios((fs::path(o.rebornRoot) / "scenarios").string());
        for (auto &path : ListLevels())
        {
            Scenario s;
            s.level = path;
            s.file = path;
            Ini ini;
            if (ini.Load(path))
            {
                std::string type = ini.Get("lobby", "type"), area = ini.Get("lobby", "area"), name = ini.Get("lobby", "name");
                s.name = area + " - " + name;
                s.description = (type.empty() ? std::string("") : type + ". ") + ini.Get("startup", "splashtext");
            }
            else
                s.name = path;
            s.type = "viewer";
            mLevels.push_back(std::move(s));
        }

        if (!o.startScenario.empty())
        {
            Scenario s;
            if (LoadScenarioFile(o.startScenario, s))
                StartScenario(s);
            else
            {
                LogError("scenario not found: %s", o.startScenario.c_str());
                return false;
            }
        }
        else if (!o.startLevel.empty())
        {
            Scenario s;
            bool numeric = o.startLevel.find_first_not_of("0123456789") == std::string::npos;
            if (numeric && !mLevels.empty())
                s = mLevels[std::atoi(o.startLevel.c_str()) % mLevels.size()];
            else
            {
                s.level = o.startLevel;
                s.name = o.startLevel;
            }
            s.hour = o.hour;
            StartScenario(s);
        }
        else if (o.shotScreen == "scenarios")
            mScreen = Screen::Scenarios;
        else if (o.shotScreen == "freeroam")
            mScreen = Screen::FreeRoam;
        else if (o.shotScreen == "options")
            mScreen = Screen::Options;
        if (mScreen == Screen::MainMenu || mScreen == Screen::Scenarios)
            GetAudio().PlayMusic("data/streams/theme.ogg", mMusicVolume);
        return true;
    }

    void App::StartScenario(const Scenario &s)
    {
        mScenario = s;
        mScreen = Screen::Loading;
        mLoaded = false;
        mLoadTimer = 0;
        // read splash info right away so the loading screen can show it
        Ini ini;
        if (ini.Load(s.level))
        {
            std::string m = ini.Get("startup", "splashmusic");
            if (!m.empty())
                GetAudio().PlayMusic(m, mMusicVolume);
        }
    }

    bool App::FinishLoading()
    {
        mMode.reset();
        mLevel = Level();
        if (!mLevel.Load(mScenario.level))
        {
            mStatus = "Could not load " + mScenario.level;
            mScreen = Screen::MainMenu;
            return false;
        }
        mRenderer.SetLevel(&mLevel);
        const auto &m = mLevel.Map();
        mCam = RtsCamera();
        mCam.minX = 0;
        mCam.minZ = 0;
        mCam.maxX = m.width * 5.f;
        mCam.maxZ = m.height * 5.f;
        mCam.target = {m.width * 2.5f, 0, m.height * 2.5f};
        if (mScenario.hasCamera)
        {
            mCam.target = {mScenario.camera[0], 0, mScenario.camera[1]};
            mCam.yaw = mScenario.camera[2];
            mCam.pitch = mScenario.camera[3];
            mCam.distance = mScenario.camera[4];
        }
        if (mOpt.haveCam)
        {
            mCam.target = {mOpt.cam[0], 0, mOpt.cam[1]};
            mCam.yaw = mOpt.cam[2];
            mCam.pitch = mOpt.cam[3];
            mCam.distance = mOpt.cam[4];
        }
        float hour = mScenario.hour >= 0 ? mScenario.hour : mLevel.StartHour();
        if (mOpt.hour >= 0)
            hour = mOpt.hour;
        mRs.hour = hour;
        mTimeSpeed = mScenario.timeSpeed;
        mMode = CreateGameMode(mScenario.type);
        if (!mMode->Start(*this))
            LogWarn("scenario start reported problems: %s", mScenario.name.c_str());
        mLoaded = true;
        return true;
    }

    void App::UpdateMusic()
    {
        if (mScreen != Screen::InGame && mScreen != Screen::Paused)
            return;
        std::string want = mScenario.music;
        if (want.empty())
        {
            bool night = mRs.hour < 6.f || mRs.hour >= 20.f;
            want = mLevel.Music(night);
        }
        if (!want.empty())
            GetAudio().PlayMusic(want, mMusicVolume);
    }

    void App::ReturnToMenu()
    {
        mMode.reset();
        mScreen = Screen::MainMenu;
        GetAudio().PlayMusic("data/streams/theme.ogg", mMusicVolume);
    }

    // ---------------------------------------------------------------------------------------------- menus

    void App::DrawMenuBackground(float dim)
    {
        // the original main menu backdrop: 1024x768 used area of a 1024x1024 texture
        const UiImage *bg = mUi.Image("data/user_interface/menu/bg.png");
        float drift = std::sin(mTime * 0.05f) * 12.f;
        // cover the whole window (wider screens extend past the 1024x768 canvas), keeping the aspect
        float left = -mUi.OffX() / mUi.Scale(), fullW = Ui::kW - 2 * left + 40;
        float fullH = fullW * 768.f / 1024.f;
        float top = -mUi.OffY() / mUi.Scale() - (fullH - (Ui::kH - 2 * (-mUi.OffY() / mUi.Scale()))) * 0.5f;
        mUi.Draw(bg, left - 20 + drift, top, fullW, fullH, {}, 0, 0, 1, 768.f / 1024.f);
        // vignette
        for (int i = 0; i < 24; ++i)
        {
            float a = 0.025f * (1 - i / 24.f);
            mUi.Rect(left, Ui::kH - 12.f * (i + 1), fullW, 12, {0, 0, 0, a * 6});
        }
        if (dim > 0)
            mUi.Rect(left, -200, fullW, Ui::kH + 400, {0, 0, 0, dim});
    }

    static void Logo(Ui &ui, float y, float width, float time)
    {
        // gl-logo.png: 512x512, lettering occupies roughly rows 190-335
        const UiImage *logo = ui.ImageMasked("data/user_interface/startup/gl-logo.png", "data/user_interface/startup/gl-mask.png");
        const UiImage *glow = ui.Image("data/user_interface/startup/gl-mask.png");
        float v0 = 150.f / 512.f, v1 = 376.f / 512.f;
        float h = width * (v1 - v0);
        float x = (Ui::kW - width) * 0.5f;
        float pulse = 0.22f + 0.08f * std::sin(time * 2.1f);
        ui.SetAdditive(true);
        ui.Draw(glow, x, y, width, h, {1.f, 0.45f, 0.12f, pulse}, 0, v0, 1, v1);
        ui.SetAdditive(false);
        ui.Draw(logo, x, y, width, h, {}, 0, v0, 1, v1);
        // REBORN, set in the game's Impact face with a flickering ember tint
        UiFont *f = ui.Font("impact", 50);
        if (!f)
            return;
        float flick = 0.9f + 0.1f * std::sin(time * 7.3f) * std::sin(time * 3.1f);
        float scale = width / 600.f * 0.95f;
        std::string word = "R E B O R N";
        float ty = y + h - 34 * scale;
        ui.TextCentered(f, word, Ui::kW * 0.5f + 3, ty + 3, {0, 0, 0, 0.8f}, scale);
        ui.TextCentered(f, word, Ui::kW * 0.5f, ty, {1.f, 0.42f * flick + 0.1f, 0.08f, 1.f}, scale);
        ui.TextCentered(f, word, Ui::kW * 0.5f, ty, {1.f, 0.85f, 0.4f, 0.35f * flick}, scale);
    }

    void App::DrawMainMenu()
    {
        DrawMenuBackground(0.15f);
        Logo(mUi, 20, 600, mTime);
        float bx = 362, by = 340, bw = 300, bh = 56, gap = 68;
        if (mUi.Button("SCENARIOS", bx, by, bw, bh))
        {
            mScreen = Screen::Scenarios;
            mSelected = 0;
            mScroll = 0;
        }
        if (mUi.Button("FREE ROAM", bx, by + gap, bw, bh))
        {
            mScreen = Screen::FreeRoam;
            mSelected = 0;
            mScroll = 0;
        }
        if (mUi.Button("OPTIONS", bx, by + gap * 2, bw, bh))
            mScreen = Screen::Options;
        if (mUi.Button("QUIT", bx, by + gap * 3, bw, bh))
            mRunning = false;
        UiFont *f = mUi.Font("impact", 17);
        mUi.Text(f, "GANGLAND REBORN  -  new engine, original game data", 20, 735, kDim);
        mUi.Text(f, "requires the original Gangland installation", 1004 - mUi.TextWidth(f, "requires the original Gangland installation"), 735, kDim);
        if (!mStatus.empty())
            mUi.TextCentered(f, mStatus, 512, 640, {1, 0.4f, 0.3f, 1});
    }

    void App::DrawScenarioList(bool freeRoam)
    {
        DrawMenuBackground(0.55f);
        auto &list = freeRoam ? mLevels : mScenarios;
        UiFont *title = mUi.Font("impact", 50);
        UiFont *small = mUi.Font("impact", 17);
        UiFont *body = mUi.Font("palatinolinotype", 20);
        mUi.Text(title, freeRoam ? "FREE ROAM" : "SCENARIOS", 60, 40, kGold, 0.9f);
        mUi.Text(small, freeRoam ? "Every map of the original game - fly around any district at any time of day." : "Test scenarios for Gangland Reborn. Add your own as .ini files in Reborn/scenarios.", 62, 100, kDim);
        // list
        const float lx = 60, ly = 140, lw = 400, ih = 34;
        const int visible = 15;
        mUi.Rect(lx - 6, ly - 6, lw + 12, visible * ih + 12, {0, 0, 0, 0.55f});
        if (mUi.Hover(lx, ly, lw, visible * ih))
        {
            mScroll -= (int)mWheel;
        }
        mScroll = std::clamp(mScroll, 0, std::max(0, (int)list.size() - visible));
        for (int i = 0; i < visible && mScroll + i < (int)list.size(); ++i)
        {
            int idx = mScroll + i;
            if (mUi.ListItem(list[idx].name, lx, ly + i * ih, lw, ih - 2, idx == mSelected))
                mSelected = idx;
        }
        if (list.empty())
            mUi.Text(small, "No scenarios found.", lx + 10, ly + 10, kText);
        // details
        float px = 500, py = 140, pw = 470;
        mUi.Rect(px - 6, py - 6, pw + 12, 520, {0, 0, 0, 0.55f});
        if (mSelected < (int)list.size())
        {
            const Scenario &s = list[mSelected];
            Ini ini;
            std::string img;
            if (ini.Load(s.level))
                img = ini.Get("lobby", "image");
            const UiImage *pic = img.empty() ? nullptr : mUi.Image(img);
            if (pic)
                mUi.Draw(pic, px, py, 460, 230, {}, 0, 0, 1.f, 1.f);
            mUi.Text(mUi.Font("impact", 26), s.name, px, py + 268, kGold, 1.f);
            std::string desc = s.description;
            if (desc.size() > 600)
                desc = desc.substr(0, 600) + "...";
            mUi.TextBox(body, desc, px, py + 305, pw - 10, kText, 0.85f);
            if (!freeRoam)
                mUi.Text(small, "Type: " + s.type, px, py + 488, kDim);
        }
        if (mUi.Button("START", 690, 680, 200, 48, mSelected < (int)list.size()))
            StartScenario(list[mSelected]);
        if (mUi.Button("BACK", 60, 680, 200, 48))
            mScreen = Screen::MainMenu;
    }

    void App::DrawOptions()
    {
        DrawMenuBackground(0.55f);
        UiFont *title = mUi.Font("impact", 50);
        UiFont *f = mUi.Font("impact", 21);
        mUi.Text(title, "OPTIONS", 60, 40, kGold, 0.9f);
        float x = 300, y = 200, bw = 420, bh = 50, gap = 64;
        if (mUi.Button(std::string("SHADOWS: ") + (mRs.shadows ? "ON" : "OFF"), x, y, bw, bh))
            mRs.shadows = !mRs.shadows;
        if (mUi.Button(std::string("FULLSCREEN: ") + (mFullscreen ? "ON" : "OFF"), x, y + gap, bw, bh))
        {
            mFullscreen = !mFullscreen;
            SDL_SetWindowFullscreen(mWin, mFullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
        }
        char vol[64];
        snprintf(vol, sizeof(vol), "MUSIC VOLUME: %d%%", (int)std::lround(mMusicVolume * 100));
        mUi.Text(f, vol, x + bw * 0.5f - mUi.TextWidth(f, vol) * 0.5f, y + gap * 2 + 12, kText);
        if (mUi.Button("-", x, y + gap * 2, 60, bh))
        {
            mMusicVolume = std::max(0.f, mMusicVolume - 0.1f);
            std::string m = GetAudio().CurrentMusic();
            GetAudio().PlayMusic("");
            GetAudio().PlayMusic(m, mMusicVolume);
        }
        if (mUi.Button("+", x + bw - 60, y + gap * 2, 60, bh))
        {
            mMusicVolume = std::min(1.f, mMusicVolume + 0.1f);
            std::string m = GetAudio().CurrentMusic();
            GetAudio().PlayMusic("");
            GetAudio().PlayMusic(m, mMusicVolume);
        }
        if (mUi.Button(std::string("BUILDING INTERIORS: ") + (mRs.showInteriors ? "ON" : "OFF"), x, y + gap * 3, bw, bh))
            mRs.showInteriors = !mRs.showInteriors;
        if (mUi.Button("BACK", 60, 680, 200, 48))
            mScreen = Screen::MainMenu;
    }

    void App::DrawLoading()
    {
        // like the original: splash image (1024x768 of a 1024x1024 png), headline and story text
        Ini ini;
        ini.Load(mScenario.level);
        std::string splash = ini.Get("startup", "splashimage");
        const UiImage *img = splash.empty() ? nullptr : mUi.Image(splash);
        if (img)
            mUi.Draw(img, 0, 0, Ui::kW, Ui::kH, {}, 0, 0, 1, 768.f / 1024.f);
        else
            DrawMenuBackground(0.6f);
        std::string head = ini.Get("startup", "splashheadline", mScenario.name);
        std::string text = ini.Get("startup", "splashtext");
        if (!mScenario.description.empty() && mScenario.file != mScenario.level)
        {
            head = mScenario.name;
            text = mScenario.description;
        }
        mUi.Rect(40, 470, 944, 250, {0, 0, 0, 0.6f});
        mUi.Text(mUi.Font("impact", 29), head, 64, 488, kGold);
        mUi.TextBox(mUi.Font("palatinolinotype", 20), text, 64, 535, 896, kText, 0.95f);
        UiFont *f = mUi.Font("impact", 21);
        std::string state = mLoaded ? "CLICK TO CONTINUE" : "LOADING...";
        float pulse = mLoaded ? 0.6f + 0.4f * std::sin(mTime * 4) : 1.f;
        mUi.TextCentered(f, state, 512, 690, {1, 0.85f, 0.4f, pulse});
    }

    void App::DrawHud()
    {
        UiFont *f = mUi.Font("impact", 19);
        UiFont *s = mUi.Font("impact", 17);
        float left = -mUi.OffX() / mUi.Scale(), fullW = Ui::kW - 2 * left;
        mUi.Rect(left, 0, fullW, 30, {0, 0, 0, 0.45f});
        int hh = (int)mRs.hour, mm = (int)((mRs.hour - hh) * 60);
        char clock[32];
        snprintf(clock, sizeof(clock), "%02d:%02d%s", hh, mm, mTimeSpeed > 0 ? "  >>" : "");
        mUi.Text(f, mScenario.name, 12, 4, kGold);
        mUi.Text(f, clock, 1012 - mUi.TextWidth(f, clock), 4, kText);
        if (mMode)
            mMode->DrawHud(*this);
        std::string help = mMode ? mMode->HelpLine() : "";
        mUi.Rect(left, Ui::kH - 26, fullW, 26, {0, 0, 0, 0.45f});
        mUi.TextCentered(s, help, 512, Ui::kH - 23, kDim);
    }

    void App::DrawPause()
    {
        mUi.Rect(-mUi.OffX() / mUi.Scale(), 0, Ui::kW + 2 * mUi.OffX() / mUi.Scale(), Ui::kH, {0, 0, 0, 0.55f});
        Logo(mUi, 60, 420, mTime);
        if (mUi.Button("RESUME", 362, 330, 300, 56))
            mScreen = Screen::InGame;
        if (mUi.Button("RESTART SCENARIO", 362, 398, 300, 56))
            StartScenario(mScenario);
        if (mUi.Button("MAIN MENU", 362, 466, 300, 56))
            ReturnToMenu();
        if (mUi.Button("QUIT", 362, 534, 300, 56))
            mRunning = false;
    }

    // ---------------------------------------------------------------------------------------------- loop

    void App::Frame(float dt)
    {
        mTime += dt;
        int w, h;
        SDL_GL_GetDrawableSize(mWin, &w, &h);
        int ww, wh;
        SDL_GetWindowSize(mWin, &ww, &wh);
        float mx = mMouseX * (float)w / std::max(1, ww), my = mMouseY * (float)h / std::max(1, wh);

        bool inWorld = mScreen == Screen::InGame || mScreen == Screen::Paused;
        if (mScreen == Screen::InGame && mMode)
        {
            if (mMode->CameraControlsEnabled())
            {
                const Uint8 *k = SDL_GetKeyboardState(nullptr);
                float speed = mCam.distance * 1.2f * dt * ((k[SDL_SCANCODE_LSHIFT] || k[SDL_SCANCODE_RSHIFT]) ? 3.f : 1.f);
                if (!ScreenshotMode())
                {
                    if (k[SDL_SCANCODE_W] || k[SDL_SCANCODE_UP])
                        mCam.Pan(0, speed);
                    if (k[SDL_SCANCODE_S] || k[SDL_SCANCODE_DOWN])
                        mCam.Pan(0, -speed);
                    if (k[SDL_SCANCODE_A] || k[SDL_SCANCODE_LEFT])
                        mCam.Pan(-speed, 0);
                    if (k[SDL_SCANCODE_D] || k[SDL_SCANCODE_RIGHT])
                        mCam.Pan(speed, 0);
                    if (k[SDL_SCANCODE_Q])
                        mCam.Rotate(1.5f * dt, 0);
                    if (k[SDL_SCANCODE_E])
                        mCam.Rotate(-1.5f * dt, 0);
                    if (k[SDL_SCANCODE_R])
                        mCam.Rotate(0, 0.8f * dt);
                    if (k[SDL_SCANCODE_F])
                        mCam.Rotate(0, -0.8f * dt);
                    if (mWheel != 0)
                        mCam.Zoom(mWheel > 0 ? 0.9f : 1.1f);
                    if ((SDL_GetWindowFlags(mWin) & SDL_WINDOW_INPUT_FOCUS) && !mRotating && !mMouseDown)
                    {
                        const int edge = 4;
                        if (mMouseX <= edge)
                            mCam.Pan(-speed, 0);
                        if (mMouseX >= ww - 1 - edge)
                            mCam.Pan(speed, 0);
                        if (mMouseY <= edge)
                            mCam.Pan(0, speed);
                        if (mMouseY >= wh - 1 - edge)
                            mCam.Pan(0, -speed);
                    }
                }
            }
            mRs.hour = std::fmod(mRs.hour + mTimeSpeed * dt, 24.f);
            mRs.time += dt;
            mMode->Update(*this, dt);
            UpdateMusic();
        }

        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        if (inWorld)
        {
            mRenderer.Draw(mCam, w, h, mRs);
            if (mMode)
                mMode->Draw3D(*this);
        }
        mUi.Begin(w, h, (int)mx, (int)my, mMouseDown, mClicked);
        switch (mScreen)
        {
        case Screen::MainMenu:
            DrawMainMenu();
            break;
        case Screen::Scenarios:
            DrawScenarioList(false);
            break;
        case Screen::FreeRoam:
            DrawScenarioList(true);
            break;
        case Screen::Options:
            DrawOptions();
            break;
        case Screen::Loading:
            DrawLoading();
            mLoadTimer += dt;
            if (!mLoaded && mLoadTimer > 0.05f)
            { // one frame of splash is visible before the (blocking) load
                if (FinishLoading() && ScreenshotMode() && mOpt.shotScreen != "loading")
                    mScreen = Screen::InGame;
            }
            else if (mLoaded && (mClicked || ScreenshotMode() && mOpt.shotScreen != "loading"))
            {
                mScreen = Screen::InGame;
            }
            break;
        case Screen::InGame:
            DrawHud();
            break;
        case Screen::Paused:
            DrawHud();
            DrawPause();
            break;
        }
        if (!ScreenshotMode() || mScreen != Screen::InGame)
        {
            if (mScreen != Screen::InGame || !mMode || mMode->CameraControlsEnabled() || true)
                mUi.DrawCursor();
        }
        mUi.End();
        mClicked = false;
        mRightClicked = false;
        mWheel = 0;
    }

    void App::SaveScreenshot(const std::string &path)
    {
        int w, h;
        SDL_GL_GetDrawableSize(mWin, &w, &h);
        std::vector<uint8_t> px((size_t)w * h * 4);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ABGR8888);
        for (int y = 0; y < h; ++y)
            memcpy((uint8_t *)s->pixels + (size_t)y * s->pitch, &px[(size_t)(h - 1 - y) * w * 4], (size_t)w * 4);
        SDL_SaveBMP(s, path.c_str());
        SDL_FreeSurface(s);
        LogInfo("screenshot: %s", path.c_str());
    }

    int App::Run()
    {
        if (ScreenshotMode())
        {
            // deterministic test run: fixed 30 fps steps, optional injected clicks, then one screenshot
            int steps = std::max(1, (int)(mOpt.shotSeconds * 30.f));
            size_t clickIdx = 0;
            int clickEvery = mOpt.shotClicks.empty() ? 0 : std::max(1, steps / (int)(mOpt.shotClicks.size() + 1));
            for (int i = 0; i < steps + 2; ++i)
            {
                if (clickEvery && i > 0 && i % clickEvery == 0 && clickIdx < mOpt.shotClicks.size())
                {
                    float cx, cy;
                    if (sscanf(mOpt.shotClicks[clickIdx++].c_str(), "%f,%f", &cx, &cy) == 2)
                    {
                        int w, h;
                        SDL_GL_GetDrawableSize(mWin, &w, &h);
                        float sc = std::min(w / Ui::kW, h / Ui::kH);
                        mMouseX = (int)((w - Ui::kW * sc) * 0.5f + cx * sc);
                        mMouseY = (int)((h - Ui::kH * sc) * 0.5f + cy * sc);
                        mClicked = true;
                        SDL_Event e{};
                        e.type = SDL_MOUSEBUTTONDOWN;
                        e.button.button = SDL_BUTTON_LEFT;
                        e.button.x = mMouseX;
                        e.button.y = mMouseY;
                        if (mScreen == Screen::InGame && mMode)
                            mMode->HandleEvent(*this, e);
                    }
                }
                Frame(1.f / 30.f);
            }
            SaveScreenshot(mOpt.shotPath);
            return 0;
        }
        Uint64 prev = SDL_GetPerformanceCounter();
        while (mRunning)
        {
            SDL_Event e;
            while (SDL_PollEvent(&e))
            {
                if (e.type == SDL_QUIT)
                    mRunning = false;
                if (mScreen == Screen::InGame && mMode && mMode->HandleEvent(*this, e))
                    continue;
                switch (e.type)
                {
                case SDL_MOUSEMOTION:
                    mMouseX = e.motion.x;
                    mMouseY = e.motion.y;
                    if (mRotating && mScreen == Screen::InGame)
                        mCam.Rotate(-e.motion.xrel * 0.006f, e.motion.yrel * 0.004f);
                    break;
                case SDL_MOUSEBUTTONDOWN:
                    if (e.button.button == SDL_BUTTON_LEFT)
                    {
                        mMouseDown = true;
                        mClicked = true;
                    }
                    if (e.button.button == SDL_BUTTON_MIDDLE || e.button.button == SDL_BUTTON_RIGHT)
                    {
                        mRotating = true;
                        mRightClicked = true;
                    }
                    break;
                case SDL_MOUSEBUTTONUP:
                    if (e.button.button == SDL_BUTTON_LEFT)
                        mMouseDown = false;
                    if (e.button.button == SDL_BUTTON_MIDDLE || e.button.button == SDL_BUTTON_RIGHT)
                        mRotating = false;
                    break;
                case SDL_MOUSEWHEEL:
                    mWheel += (float)e.wheel.y;
                    break;
                case SDL_KEYDOWN:
                    switch (e.key.keysym.sym)
                    {
                    case SDLK_ESCAPE:
                        if (mScreen == Screen::InGame)
                            mScreen = Screen::Paused;
                        else if (mScreen == Screen::Paused)
                            mScreen = Screen::InGame;
                        else if (mScreen != Screen::MainMenu && mScreen != Screen::Loading)
                            mScreen = Screen::MainMenu;
                        break;
                    case SDLK_t:
                        if (mScreen == Screen::InGame)
                            mTimeSpeed = mTimeSpeed == 0.f ? 1.f : (mTimeSpeed < 8.f ? mTimeSpeed * 2.f : 0.f);
                        break;
                    case SDLK_n:
                        if (mScreen == Screen::InGame)
                            mRs.hour = std::fmod(mRs.hour + 1.f, 24.f);
                        break;
                    case SDLK_b:
                        if (mScreen == Screen::InGame)
                            mRs.hour = std::fmod(mRs.hour + 23.f, 24.f);
                        break;
                    case SDLK_F2:
                        mRs.shadows = !mRs.shadows;
                        break;
                    case SDLK_F3:
                        mRs.showInteriors = !mRs.showInteriors;
                        break;
                    case SDLK_F4:
                        mRs.showHelpers = !mRs.showHelpers;
                        break;
                    case SDLK_F12:
                    {
                        char name[64];
                        snprintf(name, sizeof(name), "screenshot_%u.bmp", (unsigned)SDL_GetTicks());
                        SaveScreenshot((fs::path(mOpt.rebornRoot) / name).string());
                        break;
                    }
                    default:
                        break;
                    }
                    break;
                default:
                    break;
                }
            }
            Uint64 now = SDL_GetPerformanceCounter();
            float dt = std::min(0.1f, (float)(now - prev) / (float)SDL_GetPerformanceFrequency());
            prev = now;
            Frame(dt);
            SDL_GL_SwapWindow(mWin);
        }
        return 0;
    }

    void App::Shutdown()
    {
        mMode.reset();
        GetAudio().Shutdown();
        if (mCtx)
            SDL_GL_DeleteContext(mCtx);
        if (mWin)
            SDL_DestroyWindow(mWin);
    }

} // namespace gl
