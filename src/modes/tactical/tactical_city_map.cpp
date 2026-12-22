// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  modes/tactical/tactical_city_map.cpp - The map of the whole city (milestone T.1, a part of TacticalMode)
// =====================================================================================================
//  M (Settings, Keys and mouse: "City map") opens it over the whole screen; the game runs on behind it (P still
//  pauses). The picture is hud/city_map.h (the minimap's city and fog of war); on it:
//
//      your businesses       green squares (a safehouse bigger); extorted by you: a green frame
//      rivals' businesses    in the family's colour - only those in parts of the city your men have seen
//      free businesses       grey, where your men have been
//      arms dealers, police  yellow / blue, always (everybody knows where they are)
//      your men, your cars   green dots / squares; the minimap's alerts as pulsing frames; the camera a cross
//
//  The wheel zooms at the mouse, a drag (any button) moves the map, the mouse over a building names it with its
//  owner, what it earns you and its guards; a click sends the camera there and closes the map, a click on one of
//  your men selects him (Shift: adds him). A right click: the orders of T.2 (tactical_orders.cpp). M or Esc close it.
// =====================================================================================================
#include "modes/tactical/tactical_mode.h"
#include "modes/tactical/tactical_internal.h"

#include "core/keys.h"
#include "core/localization.h"
#include "game/city/level.h"
#include "render/scene/camera.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace reborn {

namespace {

constexpr int kDragPixels = 5;   // a press that moves less is a click

UiColor FamilyColour(int family, float alpha = 1.f) {
    if (family == kPlayerFamily) return {0.35f, 0.86f, 0.35f, alpha};
    static const UiColor kRivals[] = {{0.90f, 0.27f, 0.24f, 1}, {0.94f, 0.59f, 0.16f, 1}, {0.67f, 0.35f, 0.86f, 1},
                                      {0.24f, 0.75f, 0.86f, 1}, {0.90f, 0.45f, 0.70f, 1}};
    UiColor c = kRivals[(size_t)std::max(0, family - 1) % (sizeof(kRivals) / sizeof(kRivals[0]))];
    c.a = alpha;
    return c;
}

void Frame(Ui& ui, float x, float y, float w, float h, float t, UiColor c) {
    ui.Rect(x, y, w, t, c);
    ui.Rect(x, y + h - t, w, t, c);
    ui.Rect(x, y, t, h, c);
    ui.Rect(x + w - t, y, t, h, c);
}

}  // namespace

// The SANDBOX's "See everything": every rival in his family's colour, and a dotted line with a word for each thing the
// families are doing.
void TacticalMode::DrawRivals(GameContext& ctx) {
    Ui& ui = ctx.ui;
    const float zoom = std::clamp(mCityMap.PixelsPerMetre() * 0.35f, 0.7f, 2.2f);
    std::vector<RivalAction> actions;
    AppendRivalActions(ctx, actions);
    const UiFont* font = ui.Font("impact", 14);
    std::vector<std::pair<float, float>> placed;   // the words already there: the next one goes a line down
    for (const RivalAction& action : actions) {
        const UiColor c = FamilyColour(action.family, 0.85f);
        float ax = 0, ay = 0, bx = 0, by = 0;
        mCityMap.ToScreen(action.from, mCityMapScreen, ax, ay);
        mCityMap.ToScreen(action.to, mCityMapScreen, bx, by);
        const int dots = std::clamp((int)(std::hypot(bx - ax, by - ay) / 7.f), 1, 400);
        for (int i = 0; i <= dots; ++i) {
            const float f = (float)i / (float)dots;
            ui.Rect(ax + (bx - ax) * f - 1.f, ay + (by - ay) * f - 1.f, 2.f, 2.f, c);
        }
        Frame(ui, bx - 5, by - 5, 10, 10, 1.5f, c);
        const std::string text = Tr(action.text);
        const float tx = bx + 8;
        float ty = by - 8;
        for (const auto& [px, py] : placed)
            if (std::abs(px - tx) < 60 && std::abs(py - ty) < 15) ty = py + 15;
        placed.push_back({tx, ty});
        ui.TextRaw(font, text, tx + 1, ty + 1, {0, 0, 0, 0.9f});
        ui.TextRaw(font, text, tx, ty, FamilyColour(action.family));
    }
    for (const Agent& a : mWorld.Agents()) {
        if (!a.alive || a.removed || a.InVehicle() || a.team == Team::Player || a.team == Team::Civilian) continue;
        if (a.team == Team::Ally && !HostileToYou(a)) continue;
        float x = 0, y = 0;
        mCityMap.ToScreen(a.position, mCityMapScreen, x, y);
        const float s = 3.f * zoom;
        ui.Rect(x - s * 0.5f - 1, y - s * 0.5f - 1, s + 2, s + 2, {0, 0, 0, 0.9f});
        ui.Rect(x - s * 0.5f, y - s * 0.5f, s, s, FamilyColour(a.team == Team::Enemy ? std::max(1, a.family) : 1));
    }
}

void TacticalMode::ToggleCityMap(GameContext& ctx) {
    (void)ctx;
    mCityMapOpen = !mCityMapOpen && mCityMap.HasCity();
    mCityMapPressed = mCityMapDragged = false;
    mMapMenu.open = false;
}

void TacticalMode::CityMapCanvas(int windowX, int windowY, float& x, float& y) const {
    x = mCityMapScreen.x + (float)windowX / mCityMapWindowW * mCityMapScreen.w;
    y = mCityMapScreen.y + (float)windowY / mCityMapWindowH * mCityMapScreen.h;
}

bool TacticalMode::CityMapEvent(GameContext& ctx, const SDL_Event& e) {
    switch (e.type) {
    case SDL_KEYDOWN: {
        const SDL_Keycode key = e.key.keysym.sym;
        if (KeyIs(KeyAction::Pause, key)) return false;   // the game behind the map pauses as always
        if (key == SDLK_ESCAPE && mMapMenu.open) mMapMenu.open = false;   // Esc closes the menu first
        else if (key == SDLK_ESCAPE || KeyIs(KeyAction::CityMap, key)) ToggleCityMap(ctx);
        return true;
    }
    case SDL_MOUSEWHEEL: {
        int mx = 0, my = 0;
        SDL_GetMouseState(&mx, &my);
        float x = 0, y = 0;
        CityMapCanvas(mx, my, x, y);
        mCityMap.ZoomAt(std::pow(1.25f, (float)e.wheel.y), x, y, mCityMapScreen);
        return true;
    }
    case SDL_MOUSEBUTTONDOWN:
        mCityMapPressed = true;
        mCityMapDragged = false;
        mCityMapPressX = mCityMapLastX = e.button.x;
        mCityMapPressY = mCityMapLastY = e.button.y;
        return true;
    case SDL_MOUSEMOTION:
        if (mCityMapPressed) {
            if (std::abs(e.motion.x - mCityMapPressX) + std::abs(e.motion.y - mCityMapPressY) >= kDragPixels)
                mCityMapDragged = true;
            if (mCityMapDragged)
                mCityMap.Pan((float)(e.motion.x - mCityMapLastX) / mCityMapWindowW * mCityMapScreen.w,
                             (float)(e.motion.y - mCityMapLastY) / mCityMapWindowH * mCityMapScreen.h);
            mCityMapLastX = e.motion.x;
            mCityMapLastY = e.motion.y;
        }
        return true;
    case SDL_MOUSEBUTTONUP: {
        // (not before the map was drawn once: until then it has no place on the screen)
        const bool click = mCityMapPressed && !mCityMapDragged && mCityMapScreen.w > 0;
        mCityMapPressed = false;
        if (!click) return true;
        float x = 0, y = 0;
        CityMapCanvas(e.button.x, e.button.y, x, y);
        if (mMapMenu.open) {   // a line of the menu, or a click elsewhere closes it
            for (const MapMenuItem& item : mMapMenuItems)
                if (x >= item.x && x < item.x + item.w && y >= item.y && y < item.y + item.h) {
                    MapMenuAction(ctx, item.action);
                    return true;
                }
            mMapMenu.open = false;
            return true;
        }
        if (e.button.button == SDL_BUTTON_RIGHT) {   // T.2: the orders for the selected men
            OpenMapMenu(ctx, x, y);
            return true;
        }
        if (e.button.button != SDL_BUTTON_LEFT) return true;
        Vec3 where = mCityMap.ToWorld(x, y, mCityMapScreen);
        if (where.x < 0 || where.z < 0 || where.x > mCityMap.WidthMetres() || where.z > mCityMap.DepthMetres()) return true;
        // one of your men: selected (Shift: added); the map stays open for his orders
        if (SelectOnMap(where, 7.f / std::max(0.01f, mCityMap.PixelsPerMetre()), (SDL_GetModState() & KMOD_SHIFT) != 0))
            return true;
        // else the camera goes to the building under the mouse (its middle), else to the point; the map closes
        for (const LevelBuilding& b : ctx.level.Buildings())
            if (ctx.level.InsideBuilding(b.id, where)) {
                where = b.centre;
                break;
            }
        ctx.camera.LookAtMan(where);
        ToggleCityMap(ctx);
        return true;
    }
    default:
        return true;
    }
}

void TacticalMode::DrawCityMap(GameContext& ctx) {
    Ui& ui = ctx.ui;
    int windowW = 0, windowH = 0;
    SDL_GetWindowSize(ctx.window, &windowW, &windowH);
    mCityMapWindowW = (float)std::max(1, windowW);
    mCityMapWindowH = (float)std::max(1, windowH);
    // the whole window, in canvas units; a strip at the top for the title and one at the bottom for the help line
    const CityMap::Rect whole{ui.VisibleLeft(), ui.VisibleTop(), ui.VisibleWidth(), ui.VisibleHeight()};
    mCityMapScreen = whole;
    const CityMap::Rect area{whole.x + 8, whole.y + 34, whole.w - 16, whole.h - 62};
    if (!mCityMapFitted) {
        mCityMap.Fit(area);
        mCityMapFitted = true;
    }
    const bool fog = mFogOfWar;
    mCityMap.SetFog(fog ? &mMinimap.FogCells() : nullptr, mMinimap.FogWidth(), mMinimap.FogHeight(), Minimap::kFogCell,
                    mMinimap.FogVersion());
    ui.Rect(whole.x, whole.y, whole.w, whole.h, {0.03f, 0.03f, 0.04f, 0.96f});
    UiImage picture;
    picture.texture = mCityMap.Texture();
    const CityMap::Rect p = mCityMap.PictureRect(mCityMapScreen);
    ui.Draw(&picture, p.x, p.y, p.w, p.h);

    const auto toScreen = [&](const Vec3& world, float& x, float& y) { mCityMap.ToScreen(world, mCityMapScreen, x, y); };
    const float zoom = std::clamp(mCityMap.PixelsPerMetre() * 0.35f, 0.7f, 2.2f);   // markers grow a little with the zoom
    const float t = (float)SDL_GetTicks() * 0.001f;
    const Vec3 mouse = mCityMap.ToWorld(ui.MouseX(), ui.MouseY(), mCityMapScreen);
    const Business* hovered = nullptr;

    // --- businesses
    if (const Economy* economy = ActiveEconomy()) {
        for (const Business& b : economy->Businesses()) {
            if (b.front < 0 || b.front >= (int)ctx.level.Buildings().size()) continue;
            const LevelBuilding& building = ctx.level.Buildings()[(size_t)b.front];
            const bool seen = !fog || mMinimap.Explored(building.centre) >= 0.5f;
            const bool police = b.kind == BusinessKind::PoliceStation, dealer = b.kind == BusinessKind::ArmsDealer;
            UiColor colour;
            float size = 6.f;
            if (b.owner == kPlayerFamily) colour = FamilyColour(kPlayerFamily);
            else if (police) colour = {0.32f, 0.50f, 1.f, 1};
            else if (dealer) colour = {0.95f, 0.82f, 0.24f, 1};
            else if (!seen) continue;   // the fog of war keeps the rest
            else if (b.owner != kNoFamily) colour = FamilyColour(b.owner);
            else if (b.CanBeOwned()) colour = {0.72f, 0.72f, 0.70f, 1};
            else continue;   // houses, churches ...: nothing to do there
            if (b.kind == BusinessKind::Safehouse) size = 9.f;
            size *= zoom;
            float x = 0, y = 0;
            toScreen(building.centre, x, y);
            ui.Rect(x - size * 0.5f - 1, y - size * 0.5f - 1, size + 2, size + 2, {0, 0, 0, 0.85f});
            ui.Rect(x - size * 0.5f, y - size * 0.5f, size, size, colour);
            if (b.kind == BusinessKind::Safehouse) ui.Rect(x - size * 0.15f, y - size * 0.15f, size * 0.3f, size * 0.3f, {1, 1, 1, 0.9f});
            if (b.extortioner == kPlayerFamily && b.owner != kPlayerFamily)
                Frame(ui, x - size * 0.5f - 3, y - size * 0.5f - 3, size + 6, size + 6, 1.5f, FamilyColour(kPlayerFamily));
            int guards = 0, posted = 0;   // T.2: a dot for each guard, a hole for each dead one
            GuardCount(b.index, guards, posted);
            for (int k = 0; k < posted; ++k) {
                const float gx = x - posted * 2.5f + k * 5.f + 0.5f, gy = y + size * 0.5f + 3.f;
                ui.Rect(gx - 0.5f, gy - 0.5f, 4.f, 4.f, {0, 0, 0, 0.9f});
                if (k < guards) ui.Rect(gx, gy, 3.f, 3.f, {0.45f, 1.f, 0.45f, 1});
                else Frame(ui, gx, gy, 3.f, 3.f, 1.f, {0.95f, 0.3f, 0.25f, 1});
            }
            if ((seen || b.owner == kPlayerFamily || police || dealer) &&
                (ctx.level.InsideBuilding(b.front, mouse) || ctx.level.InsideBuilding(b.back, mouse)))
                hovered = &b;
        }
    }

    // --- the minimap's alerts (attacks, the families' homes, a favour's targets, a job's buildings)
    std::vector<Minimap::Marker> markers;
    AppendMinimapMarkers(ctx, markers);
    for (const Minimap::Marker& m : markers) {
        float x = 0, y = 0;
        toScreen(m.position, x, y);
        const float pulse = 10.f + 6.f * (0.5f + 0.5f * std::sin(t * 6.f));
        UiColor c = {0.95f, 0.2f, 0.2f, 0.9f};
        if (m.kind == Minimap::MarkerKind::Favor) c = {0.3f, 0.55f, 1.f, 0.9f};
        else if (m.kind == Minimap::MarkerKind::Prospect) c = {0.3f, 0.95f, 0.4f, 0.9f};
        else if (m.kind == Minimap::MarkerKind::Boss) c = m.family >= 0 ? FamilyColour(m.family, 0.95f) : UiColor{m.r / 255.f, m.g / 255.f, m.b / 255.f, 0.95f};
        Frame(ui, x - pulse, y - pulse, pulse * 2, pulse * 2, 2.f, c);
    }

    // --- your cars and your men
    for (const Car& car : mWorld.Cars()) {
        if (car.traffic || car.wrecked) continue;
        const bool ours = std::any_of(mPlayerIds.begin(), mPlayerIds.end(), [&](int id) {
            const Agent* a = mWorld.FindAgent(id);
            return a && a->alive && a->vehicleId == car.id;
        });
        if (!ours) continue;
        float x = 0, y = 0;
        toScreen(car.vehicle.position, x, y);
        const float s = 5.f * zoom;
        ui.Rect(x - s - 1, y - s * 0.6f - 1, s * 2 + 2, s * 1.2f + 2, {0, 0, 0, 0.9f});
        ui.Rect(x - s, y - s * 0.6f, s * 2, s * 1.2f, {0.35f, 0.86f, 0.35f, 1});
    }
    if (mSeeEverything) DrawRivals(ctx);
    for (int id : mPlayerIds) {
        const Agent* a = mWorld.FindAgent(id);
        if (!a || !a->alive || a->removed || a->InVehicle()) continue;
        float x = 0, y = 0;
        toScreen(a->position, x, y);
        const float s = (a->selected ? 4.f : 3.f) * zoom;
        ui.Rect(x - s * 0.5f - 1, y - s * 0.5f - 1, s + 2, s + 2, a->selected ? UiColor{1, 1, 1, 1} : UiColor{0, 0, 0, 0.9f});
        ui.Rect(x - s * 0.5f, y - s * 0.5f, s, s, {0.45f, 1.f, 0.45f, 1});
    }
    // --- T.2: the patrols of the selected men and the one being laid out (dotted, numbered stops)
    const auto dotted = [&](const Vec3& from, const Vec3& to, UiColor c) {
        float ax = 0, ay = 0, bx = 0, by = 0;
        toScreen(from, ax, ay);
        toScreen(to, bx, by);
        const int dots = std::max(1, (int)(std::hypot(bx - ax, by - ay) / 6.f));
        for (int i = 0; i <= dots; ++i) {
            const float f = (float)i / (float)dots;
            ui.Rect(ax + (bx - ax) * f - 1.f, ay + (by - ay) * f - 1.f, 2.f, 2.f, c);
        }
    };
    for (int id : mPlayerIds) {
        const Agent* a = mWorld.FindAgent(id);
        if (!a || !a->alive || !a->selected || !a->patrolling) continue;
        if (a->route.size() >= 2)
            for (size_t i = 0; i < a->route.size(); ++i) dotted(a->route[i], a->route[(i + 1) % a->route.size()], {0.45f, 1.f, 0.45f, 0.7f});
        else if (!a->guarding)
            dotted(a->patrolA, a->patrolB, {0.45f, 1.f, 0.45f, 0.7f});
    }
    const UiFont* stopFont = ui.Font("impact", 14);
    for (size_t i = 0; i < mPatrolStops.size(); ++i) {
        if (i + 1 < mPatrolStops.size()) dotted(mPatrolStops[i], mPatrolStops[i + 1], {1.f, 0.85f, 0.3f, 0.9f});
        float x = 0, y = 0;
        toScreen(mPatrolStops[i], x, y);
        ui.Rect(x - 7, y - 7, 14, 14, {0, 0, 0, 0.9f});
        ui.Rect(x - 6, y - 6, 12, 12, {1.f, 0.85f, 0.3f, 1});
        const std::string number = std::to_string(i + 1);
        ui.TextRaw(stopFont, number, x - ui.TextWidthRaw(stopFont, number) * 0.5f, y - 8, {0, 0, 0, 1});
    }
    {   // where the camera looks
        float x = 0, y = 0;
        toScreen(ctx.camera.target, x, y);
        ui.Rect(x - 7, y - 0.75f, 14, 1.5f, {1, 1, 1, 0.85f});
        ui.Rect(x - 0.75f, y - 7, 1.5f, 14, {1, 1, 1, 0.85f});
    }

    // --- title, legend, help line
    const UiFont* title = ui.Font("impact", 24);
    const UiFont* font = ui.Font("impact", 17);
    ui.Rect(whole.x, whole.y, whole.w, 30, {0, 0, 0, 0.75f});
    ui.Text(title, "CITY MAP", whole.x + 14, whole.y + 3, {0.95f, 0.85f, 0.55f, 1});
    struct Legend {
        const char* text;
        UiColor colour;
    };
    const Legend legend[] = {{"Yours", FamilyColour(kPlayerFamily)}, {"Rivals", FamilyColour(1)},
                             {"Free", {0.72f, 0.72f, 0.70f, 1}}, {"Arms dealer", {0.95f, 0.82f, 0.24f, 1}},
                             {"Police", {0.32f, 0.50f, 1.f, 1}}};
    float lx = whole.x + whole.w - 14;
    for (int i = (int)(sizeof(legend) / sizeof(legend[0])) - 1; i >= 0; --i) {
        const std::string text = Tr(legend[i].text);
        lx -= ui.TextWidthRaw(font, text) + 26;
        ui.Rect(lx, whole.y + 10, 10, 10, legend[i].colour);
        ui.TextRaw(font, text, lx + 15, whole.y + 6, {0.9f, 0.9f, 0.9f, 1});
    }
    ui.Rect(whole.x, whole.y + whole.h - 26, whole.w, 26, {0, 0, 0, 0.75f});
    ui.TextRaw(font, TrF("Wheel: zoom  -  drag: move the map  -  click: look there, on a man: select him (Shift: add)  -  "
                         "right click: orders  -  %1 / Esc: close",
                         {KeyName(BoundKey(KeyAction::CityMap))}),
               whole.x + 14, whole.y + whole.h - 23, {0.8f, 0.8f, 0.8f, 1});
    // the message line (orders taken, "select your men first" ...): the HUD's is hidden behind the map
    if (const float age = mTime - mMessageTime; age < tactical::kMessageSeconds && !mMessage.empty()) {
        const std::string text = Tr(mMessage);
        const float w = ui.TextWidthRaw(font, text) + 24, cx = whole.x + whole.w * 0.5f;
        const float alpha = std::clamp(tactical::kMessageSeconds - age, 0.f, 1.f);
        ui.Rect(cx - w * 0.5f, whole.y + whole.h - 58, w, 26, {0, 0, 0, 0.8f * alpha});
        ui.TextRaw(font, text, cx - w * 0.5f + 12, whole.y + whole.h - 55, {1.f, 0.9f, 0.6f, alpha});
    }

    // --- the building under the mouse
    if (hovered && !mMapMenu.open) {
        std::vector<std::string> lines = {Tr(hovered->Name())};
        const auto who = [&](int family) {
            if (family == kPlayerFamily) return Tr("You");
            if (family == kNoFamily) return Tr("Nobody");
            return ActiveEconomy()->FamilyName(family);
        };
        if (hovered->CanBeOwned() || hovered->owner != kNoFamily) lines.push_back(TrF("Owner: %1", {who(hovered->owner)}));
        if (hovered->extortioner != kNoFamily) lines.push_back(TrF("Extorted by: %1", {who(hovered->extortioner)}));
        if ((hovered->owner == kPlayerFamily || hovered->extortioner == kPlayerFamily) && hovered->MakesMoney())
            lines.push_back(TrF("Takings: $%1", {std::to_string(hovered->earnedPeriod)}));
        int inside = 0;
        for (int id : mPlayerIds)
            if (const Agent* a = mWorld.FindAgent(id); a && a->alive && !a->removed &&
                                                     (ctx.level.InsideBuilding(hovered->front, a->position) ||
                                                      ctx.level.InsideBuilding(hovered->back, a->position)))
                ++inside;
        if (inside > 0) lines.push_back(TrF("Your men there: %1", {std::to_string(inside)}));
        int guards = 0, posted = 0;
        GuardCount(hovered->index, guards, posted);
        if (posted > guards) lines.push_back(TrF("Guards: %1 of %2", {std::to_string(guards), std::to_string(posted)}));
        else if (guards > 0) lines.push_back(TrF("Guards: %1", {std::to_string(guards)}));
        float w = 0;
        for (const std::string& l : lines) w = std::max(w, ui.TextWidthRaw(font, l));
        const float lineH = 21, h = lineH * (float)lines.size() + 10;
        float x = ui.MouseX() + 18, y = ui.MouseY() + 12;
        if (x + w + 16 > whole.x + whole.w) x = ui.MouseX() - w - 30;
        if (y + h > whole.y + whole.h - 28) y = ui.MouseY() - h - 6;
        ui.Rect(x, y, w + 16, h, {0.06f, 0.05f, 0.04f, 0.92f});
        Frame(ui, x, y, w + 16, h, 1.f, {0.85f, 0.7f, 0.4f, 0.8f});
        for (size_t i = 0; i < lines.size(); ++i)
            ui.TextRaw(font, lines[i], x + 8, y + 5 + lineH * (float)i, i == 0 ? UiColor{1, 0.85f, 0.5f, 1} : UiColor{0.92f, 0.92f, 0.92f, 1});
    }
    DrawMapMenu(ctx);
}

}  // namespace reborn
