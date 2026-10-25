// Gangland Reborn - per-scenario gameplay. The App owns camera, level and renderer;
// a GameMode adds simulation, extra drawing and input on top.
#pragma once
#include <SDL.h>
#include <memory>
#include <string>

namespace gl
{

    class App;
    struct Scenario;

    class GameMode
    {
    public:
        virtual ~GameMode() = default;
        virtual bool Start(App &app)
        {
            (void)app;
            return true;
        }
        virtual void Update(App &app, float dt)
        {
            (void)app;
            (void)dt;
        }
        virtual void Draw3D(App &app) { (void)app; }  // after the world, depth buffer intact
        virtual void DrawHud(App &app) { (void)app; } // 2D overlay (virtual 1024x768)
        virtual bool HandleEvent(App &app, const SDL_Event &e)
        {
            (void)app;
            (void)e;
            return false;
        }
        virtual std::string HelpLine() const { return "WASD scroll  -  wheel zoom  -  right drag rotate  -  T time  -  F12 screenshot  -  Esc menu"; }
        virtual bool CameraControlsEnabled() const { return true; }
    };

    std::unique_ptr<GameMode> CreateGameMode(const std::string &type);

} // namespace gl
