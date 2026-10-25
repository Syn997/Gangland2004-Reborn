// =====================================================================================================
//  modes/movement_mode.cpp - Type = movement: your gang, civilians and traffic moving through the city
// =====================================================================================================
//  Controls (like the original):
//      left click / drag a box     select units (Shift adds)        left click a car: select it
//      right click                 walk there / drive there          double right click (or Ctrl): run
//      Space                       centre the camera on the selection
//
//      [Movement]
//      Player        = HERO,HENCHMAN,HENCHMAN     your units (character type ids)
//      PlayerStart   = 222,150                    world x,z
//      PlayerCar     = towncar,236,140,0          type,x,z,yaw in degrees (optional, parked)
//      Civilians     = 70
//      CivilianTypes = CIVILIAN_FEMALE,...        optional (default: World::DefaultCivilianTypes)
//      Traffic       = 8
//      TrafficTypes  = chrysler,yellowcab,...     optional (default: World::DefaultTrafficTypes)
//      Seed          = 7                          same seed = same city
//
//      [Test]                                     only for automated test runs (--shot)
//      MoveTo = x,z     Run = 0|1     DriveTo = x,z
// =====================================================================================================
#include "app/game_mode.h"
#include "audio/audio.h"
#include "core/strings.h"
#include "game/character_library.h"
#include "game/level.h"
#include "game/scenario.h"
#include "game/world.h"
#include "modes/view_helpers.h"
#include "render/lighting.h"
#include "render/renderer.h"
#include "ui/ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace reborn {

namespace {

const char* const kMoveMarkerModel = "data/models/general/cursor/cursor_move.mmo";
const char* const kOrderSound = "data/sound/ui/click.wav";
constexpr Uint32 kDoubleClickMs = 350;
constexpr int kDragThresholdPixels = 8;
constexpr float kMarkerSeconds = 1.2f;
constexpr float kMessageSeconds = 3.f;

bool ParseXZ(const std::string& text, Vec3& out) {
    float v[2];
    if (ParseFloats(text, v, 2) != 2) return false;
    out = Vec3(v[0], 0, v[1]);
    return true;
}

std::vector<std::string> ListOrDefault(const std::string& value, const std::vector<std::string>& fallback) {
    std::vector<std::string> list = SplitList(value);
    return list.empty() ? fallback : list;
}

}  // namespace

class MovementMode : public GameMode {
public:
    bool Start(GameContext& ctx) override {
        const IniFile& ini = ctx.scenario.ini;
        mWorld.Init(ctx.level);

        const uint32_t seed = (uint32_t)ini.GetInt("movement", "seed", 7);
        const float poorPercentage = ctx.level.Info().GetFloat("environment", "poorpercentage", 20.f);
        mWorld.SpawnCivilians(ini.GetInt("movement", "civilians", 40), seed, poorPercentage,
                              ListOrDefault(ini.Get("movement", "civiliantypes"), World::DefaultCivilianTypes()));
        mWorld.SpawnTraffic(ini.GetInt("movement", "traffic", 6), seed + 1, ctx.renderer.Models(),
                            ListOrDefault(ini.Get("movement", "traffictypes"), World::DefaultTrafficTypes()));
        SpawnPlayerUnits(ini);
        SpawnPlayerCar(ctx, ini);
        if (ctx.automatedTest) ApplyTestOrders(ini);
        return true;
    }

    void Update(GameContext& ctx, float dt) override {
        mTime += dt;
        mWorld.Update(dt);
        Renderer& renderer = ctx.renderer;
        mWorld.AppendDraws(renderer, IsNight(ctx.clock.hour), mTime);

        // the green target marker grows and fades after an order
        if (mTime - mMarkerTime < kMarkerSeconds) {
            if (const GpuModel* marker = renderer.Models().Get(kMoveMarkerModel)) {
                DynamicDraw d;
                d.model = marker;
                for (const GpuLayer& layer : marker->layers) d.layers.push_back(&layer);
                d.world = Mat4::Translate(mMarker + Vec3(0, 0.08f, 0)) * Mat4::Scale(1.f + (mTime - mMarkerTime) * 0.4f);
                d.blend = BlendMode::Additive;
                d.emissive = 1;
                d.tint = Vec3(0.4f, 1.f, 0.4f);
                renderer.dynamics.push_back(d);
            }
        }
    }

    bool HandleEvent(GameContext& ctx, const SDL_Event& e) override {
        switch (e.type) {
        case SDL_MOUSEBUTTONDOWN:
            if (e.button.button == SDL_BUTTON_LEFT) {
                mDragging = true;
                mDragStartX = mDragEndX = e.button.x;
                mDragStartY = mDragEndY = e.button.y;
            } else if (e.button.button == SDL_BUTTON_RIGHT) {
                mRightDownX = e.button.x;
                mRightDownY = e.button.y;
            }
            return false;   // the App still tracks the mouse
        case SDL_MOUSEMOTION:
            if (mDragging) {
                mDragEndX = e.motion.x;
                mDragEndY = e.motion.y;
            }
            return false;
        case SDL_MOUSEBUTTONUP:
            if (e.button.button == SDL_BUTTON_LEFT && mDragging) {
                mDragging = false;
                if (IsDragBox()) BoxSelect(ctx);
                else ClickSelect(ctx, e.button.x, e.button.y, (SDL_GetModState() & KMOD_SHIFT) != 0);
            } else if (e.button.button == SDL_BUTTON_RIGHT) {
                // a right drag rotates the camera; only a right click gives an order
                if (std::abs(e.button.x - mRightDownX) + std::abs(e.button.y - mRightDownY) < 6) {
                    const Uint32 now = SDL_GetTicks();
                    const bool run = now - mLastRightClick < kDoubleClickMs || (SDL_GetModState() & KMOD_CTRL);
                    mLastRightClick = now;
                    GiveOrder(ctx, e.button.x, e.button.y, run);
                }
            }
            return false;
        case SDL_KEYDOWN:
            if (e.key.keysym.sym == SDLK_SPACE) {
                for (const Agent& a : mWorld.Agents())
                    if (a.selected) {
                        ctx.camera.target = a.position;
                        break;
                    }
                return true;
            }
            return false;
        default:
            return false;
        }
    }

    void DrawHud(GameContext& ctx) override {
        Ui& ui = ctx.ui;
        const UiFont* font = ui.Font("impact", 19);
        const UiFont* small = ui.Font("impact", 17);
        if (mDragging && IsDragBox()) DrawSelectionBox(ctx);

        // selection panel (bottom left)
        std::vector<const Agent*> selected;
        for (const Agent& a : mWorld.Agents())
            if (a.selected) selected.push_back(&a);
        const size_t shown = std::min<size_t>(selected.size(), 4);
        const float panelY = 640;
        if (shown > 0) {
            ui.Rect(10, panelY - 6, 300, 22.f * shown + 12, {0, 0, 0, 0.55f});
            for (size_t i = 0; i < shown; ++i) {
                const Agent& a = *selected[i];
                const char* state = !a.IsMoving() ? "standing" : a.running ? "running" : "walking";
                ui.Text(font, a.name, 20, panelY + i * 22.f, {1, 0.85f, 0.4f, 1});
                ui.Text(small, state, 200, panelY + 2 + i * 22.f, {0.85f, 0.85f, 0.85f, 1});
            }
        }

        const long civilians = std::count_if(mWorld.Agents().begin(), mWorld.Agents().end(),
                                             [](const Agent& a) { return a.team == Team::Civilian; });
        char info[96];
        std::snprintf(info, sizeof(info), "%ld civilians  -  %zu cars", civilians, mWorld.Cars().size());
        ui.Text(small, info, 12, 36, {0.85f, 0.85f, 0.85f, 0.9f});

        const float age = mTime - mMessageTime;
        if (age < kMessageSeconds)
            ui.TextCentered(font, mMessage, 512, 80, {1, 0.9f, 0.5f, 1.f - std::max(0.f, age - (kMessageSeconds - 1))});
    }

    std::string HelpLine() const override {
        return "Left click / drag: select  -  right click: move  -  double right click: run  -  Space: centre  -  Esc menu";
    }

private:
    // --- setup

    void SpawnPlayerUnits(const IniFile& ini) {
        Vec3 start(100, 0, 100);
        ParseXZ(ini.Get("movement", "playerstart"), start);
        int placed = 0;
        for (const std::string& id : SplitList(ini.Get("movement", "player", "HERO,HENCHMAN,HENCHMAN"))) {
            // three abreast, facing +Z
            const Vec3 offset((float)(placed % 3) * 1.2f, 0, (float)(placed / 3) * 1.2f);
            if (Agent* a = mWorld.Spawn(id, Team::Player, start + offset, kPi)) {
                a->selected = true;
                ++placed;
            }
        }
    }

    void SpawnPlayerCar(GameContext& ctx, const IniFile& ini) {
        const std::vector<std::string> parts = SplitList(ini.Get("movement", "playercar"));
        if (parts.size() < 3) return;
        const float x = (float)std::atof(parts[1].c_str()), z = (float)std::atof(parts[2].c_str());
        const float yawDegrees = parts.size() > 3 ? (float)std::atof(parts[3].c_str()) : 0.f;
        if (Car* car = mWorld.SpawnCar(parts[0], Vec3(x, 0, z), yawDegrees * kPi / 180.f, false, ctx.renderer.Models()))
            car->parked = true;
    }

    void ApplyTestOrders(const IniFile& ini) {
        Vec3 target;
        if (ParseXZ(ini.Get("test", "moveto"), target)) {
            const bool run = ini.GetInt("test", "run", 0) != 0;
            for (Agent& a : mWorld.Agents())
                if (a.team == Team::Player) mWorld.MoveTo(a, target, run);
        }
        if (ParseXZ(ini.Get("test", "driveto"), target))
            for (Car& c : mWorld.Cars())
                if (!c.traffic) mWorld.DriveTo(c, target);
    }

    // --- selection and orders

    void Say(const std::string& message) {
        mMessage = message;
        mMessageTime = mTime;
    }

    bool IsDragBox() const {
        return std::abs(mDragEndX - mDragStartX) + std::abs(mDragEndY - mDragStartY) > kDragThresholdPixels;
    }

    void ClearSelection() {
        for (Agent& a : mWorld.Agents()) a.selected = false;
        for (Car& c : mWorld.Cars()) c.selected = false;
    }

    void ClickSelect(GameContext& ctx, int windowX, int windowY, bool addToSelection) {
        Vec3 ground;
        if (!PickGround(ctx, windowX, windowY, ground)) return;
        if (!addToSelection) ClearSelection();

        // people are clicked on their bodies, above the ground point: also test a bit lower on screen
        Agent* agent = mWorld.AgentAt(ground, 1.2f);
        Vec3 below;
        if (!agent && PickGround(ctx, windowX, windowY + 25, below)) agent = mWorld.AgentAt(below, 1.0f);
        if (agent) {
            agent->selected = true;
            Say(agent->name + (agent->team == Team::Player ? "" : "  (not your unit)"));
            return;
        }
        if (Car* car = mWorld.CarAt(ground)) {
            car->selected = true;
            Say("Vehicle: " + car->vehicle.type->id + " - right click a street to drive there");
        }
    }

    void BoxSelect(GameContext& ctx) {
        const int x0 = std::min(mDragStartX, mDragEndX), x1 = std::max(mDragStartX, mDragEndX);
        const int y0 = std::min(mDragStartY, mDragEndY), y1 = std::max(mDragStartY, mDragEndY);
        ClearSelection();
        int count = 0;
        for (Agent& a : mWorld.Agents()) {
            if (a.team != Team::Player) continue;
            float cx, cy, wx, wy;
            if (!ProjectToCanvas(ctx, a.position + Vec3(0, 0.9f, 0), cx, cy)) continue;   // body centre
            CanvasToWindow(ctx, cx, cy, wx, wy);
            if (wx >= x0 && wx <= x1 && wy >= y0 && wy <= y1) {
                a.selected = true;
                ++count;
            }
        }
        Say(std::to_string(count) + " units selected");
    }

    void GiveOrder(GameContext& ctx, int windowX, int windowY, bool run) {
        Vec3 target;
        if (!PickGround(ctx, windowX, windowY, target)) return;
        std::vector<Agent*> units;
        for (Agent& a : mWorld.Agents())
            if (a.selected && a.team == Team::Player) units.push_back(&a);

        int accepted = 0;
        for (size_t i = 0; i < units.size(); ++i) {
            // spread the group on a sunflower spiral around the target so they do not bunch up
            const float angle = i * 2.39996f, radius = i == 0 ? 0.f : 1.1f * std::sqrt((float)i);
            mWorld.MoveTo(*units[i], target + Vec3(std::cos(angle) * radius, 0, std::sin(angle) * radius), run);
            if (!units[i]->path.empty()) ++accepted;
        }
        for (Car& c : mWorld.Cars())
            if (c.selected) {
                mWorld.DriveTo(c, target);
                if (!c.route.empty()) ++accepted;
            }
        mMarker = target;
        mMarkerTime = mTime;
        if (accepted == 0 && !units.empty()) Say("Can't go there");
        GetAudio().PlaySound(kOrderSound, 0.5f);
    }

    void DrawSelectionBox(GameContext& ctx) {
        float ax, ay, bx, by;
        WindowToCanvas(ctx, std::min(mDragStartX, mDragEndX), std::min(mDragStartY, mDragEndY), ax, ay);
        WindowToCanvas(ctx, std::max(mDragStartX, mDragEndX), std::max(mDragStartY, mDragEndY), bx, by);
        const UiColor fill{0.3f, 1.f, 0.3f, 0.12f}, edge{0.4f, 1, 0.4f, 0.9f};
        Ui& ui = ctx.ui;
        ui.Rect(ax, ay, bx - ax, by - ay, fill);
        ui.Rect(ax, ay, bx - ax, 1.5f, edge);
        ui.Rect(ax, by, bx - ax, 1.5f, edge);
        ui.Rect(ax, ay, 1.5f, by - ay, edge);
        ui.Rect(bx, ay, 1.5f, by - ay, edge);
    }

    World mWorld;
    float mTime = 0;
    Vec3 mMarker;
    float mMarkerTime = -10;
    bool mDragging = false;
    int mDragStartX = 0, mDragStartY = 0, mDragEndX = 0, mDragEndY = 0;
    int mRightDownX = 0, mRightDownY = 0;
    Uint32 mLastRightClick = 0;
    std::string mMessage;
    float mMessageTime = -10;
};

REBORN_REGISTER_GAME_MODE("movement", MovementMode);

}  // namespace reborn
