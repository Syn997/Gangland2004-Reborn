// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  modes/tactical/tactical_orders.cpp - Orders over the city map (milestone T.2, a part of TacticalMode)
// =====================================================================================================
//  "These three men defend this shop." On the city map (tactical_city_map.cpp) a left click on one of your men
//  selects him (Shift: adds him), a right click opens a menu for the selected men:
//
//      Go there        they run there (a building: to its door); the selected cars drive there
//      Guard           a business of yours (or one you extort): each takes a post there (a window, else a spot
//                      inside, else the door; game/city/guard_posts.h), fights attackers up to 25 m from it
//                      (World::kGuardLeash) and goes back to it after the fight
//      Patrol stop     adds the place to the patrol being laid out (shown numbered on the map) ...
//      Start patrol    ... and this one ends it: the men walk the stops in a loop, fighting on the way
//
//  The men posted at a business are remembered: a dead guard leaves a hole (the map's marker and tooltip show it)
//  until new guards are posted there. Settings "Reinforcements" (off by default): when a guard of a business is
//  in a fight, up to three of your idle men nearby run there (once in 45 s per business).
//  Guards, patrols and the businesses' guard lists are saved with the game.
// =====================================================================================================
#include "modes/tactical/tactical_mode.h"
#include "modes/tactical/tactical_internal.h"

#include "core/localization.h"
#include "core/strings.h"
#include "game/city/guard_posts.h"
#include "game/city/level.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace reborn {

namespace {

constexpr float kReinforcePause = 45.f;      // seconds between two calls of one business
constexpr float kReinforceRange = 250.f;     // metres: who is further away does not come
constexpr int kReinforcements = 3;

bool CanGuard(const Business& b) {
    return !b.destroyed && (b.owner == kPlayerFamily || b.extortioner == kPlayerFamily);
}

}  // namespace

std::vector<Agent*> TacticalMode::OrderedMen(bool onFoot) {
    std::vector<Agent*> men;
    for (Agent& a : mWorld.Agents())
        if (a.selected && a.alive && !a.removed && a.team == Team::Player && !a.busy && (!onFoot || !a.InVehicle()))
            men.push_back(&a);
    return men;
}

bool TacticalMode::SelectOnMap(const Vec3& at, float radius, bool add) {
    Agent* nearest = nullptr;
    float best = radius;
    for (int id : mPlayerIds) {
        Agent* a = mWorld.FindAgent(id);
        if (!a || !a->alive || a->removed || a->InVehicle() || a->busy) continue;
        if (const float d = DistanceXZ(a->position, at); d <= best) {
            best = d;
            nearest = a;
        }
    }
    if (!nearest) return false;
    if (!add) {
        for (Agent& a : mWorld.Agents()) a.selected = false;
        for (Car& c : mWorld.Cars()) c.selected = false;
    }
    nearest->selected = !(add && nearest->selected);
    return true;
}

void TacticalMode::OpenMapMenu(GameContext& ctx, float canvasX, float canvasY) {
    mMapMenu = MapMenu{};
    const Vec3 point = mCityMap.ToWorld(canvasX, canvasY, mCityMapScreen);
    if (point.x < 0 || point.z < 0 || point.x > mCityMap.WidthMetres() || point.z > mCityMap.DepthMetres()) return;
    const bool cars = std::any_of(mWorld.Cars().begin(), mWorld.Cars().end(), [](const Car& c) { return c.selected; });
    if (OrderedMen(false).empty() && !cars) {
        Say("Select your men first");
        return;
    }
    mMapMenu.open = true;
    mMapMenu.x = canvasX;
    mMapMenu.y = canvasY;
    mMapMenu.at = mWorld.Nav().NearestWalkable(point, 12.f);
    for (const LevelBuilding& b : ctx.level.Buildings())
        if (ctx.level.InsideBuilding(b.id, point)) {
            mMapMenu.building = b.id;
            Vec3 door;
            if (ctx.level.BuildingEntrance(b.id, door)) mMapMenu.at = door;
            break;
        }
    if (const Economy* economy = ActiveEconomy(); economy && mMapMenu.building >= 0)
        if (const Business* b = economy->OfBuilding(mMapMenu.building)) {
            mMapMenu.business = b->index;
            mMapMenu.at = b->entrance;
        }
}

void TacticalMode::MapMenuAction(GameContext& ctx, MapAction action) {
    const MapMenu menu = mMapMenu;
    mMapMenu.open = false;
    switch (action) {
    case kMapGo: {
        std::vector<Agent*> men = OrderedMen(false);
        LeaveMarches(men);
        for (Agent* a : men) World::EndStandingOrder(*a);
        MoveUnitsTo(men, menu.at, true);
        break;
    }
    case kMapGuard:
        if (const Economy* economy = ActiveEconomy(); economy && menu.business >= 0)
            GuardBusiness(ctx, economy->Businesses()[(size_t)menu.business], OrderedMen(true));
        break;
    case kMapPatrolStop:
        mPatrolStops.push_back(menu.at);
        Say(TrF("Patrol stop %1 - right click the next one", {std::to_string(mPatrolStops.size())}));
        break;
    case kMapStartPatrol: {
        std::vector<Agent*> men = OrderedMen(true);
        if (men.empty()) {
            Say("Select your men first");
            break;
        }
        mPatrolStops.push_back(menu.at);
        LeaveMarches(men);
        for (Agent* a : men) {
            a->targetId = 0;
            a->orderedAttack = false;
            mWorld.PatrolRoute(*a, mPatrolStops, false);
        }
        const std::string stops = std::to_string(mPatrolStops.size());
        Say(men.size() == 1 ? TrF("One man patrols %1 stops", {stops})
                            : TrF("%1 men patrol %2 stops", {std::to_string(men.size()), stops}));
        mPatrolStops.clear();
        break;
    }
    case kMapClearPatrol:
        mPatrolStops.clear();
        break;
    }
}

void TacticalMode::DrawMapMenu(GameContext& ctx) {
    mMapMenuItems.clear();
    if (!mMapMenu.open) return;
    Ui& ui = ctx.ui;
    const Economy* economy = ActiveEconomy();
    const Business* b = economy && mMapMenu.business >= 0 ? &economy->Businesses()[(size_t)mMapMenu.business] : nullptr;
    struct Line {
        MapAction action;
        std::string text;
    };
    std::vector<Line> lines = {{kMapGo, Tr("Go there")}};
    if (b && CanGuard(*b)) lines.push_back({kMapGuard, Tr("Guard")});
    lines.push_back({kMapPatrolStop, Tr("Patrol: add a stop")});
    if (!mPatrolStops.empty()) {
        lines.push_back({kMapStartPatrol, Tr("Patrol: last stop, start")});
        lines.push_back({kMapClearPatrol, Tr("Patrol: forget the stops")});
    }
    const UiFont* font = ui.Font("impact", 17);
    const std::string title = b ? Tr(b->Name()) : Tr("Here");
    float w = ui.TextWidthRaw(font, title);
    for (const Line& l : lines) w = std::max(w, ui.TextWidthRaw(font, l.text));
    w += 24;
    const float lineH = 24, h = lineH * (float)(lines.size() + 1) + 6;
    const CityMap::Rect& screen = mCityMapScreen;
    const float x = std::min(mMapMenu.x, screen.x + screen.w - w - 4);
    const float y = std::min(mMapMenu.y, screen.y + screen.h - h - 30);
    ui.Rect(x - 1, y - 1, w + 2, h + 2, {0.85f, 0.7f, 0.4f, 0.8f});
    ui.Rect(x, y, w, h, {0.06f, 0.05f, 0.04f, 0.96f});
    ui.TextRaw(font, title, x + 12, y + 4, {1.f, 0.85f, 0.5f, 1});
    for (size_t i = 0; i < lines.size(); ++i) {
        const float ly = y + 3 + lineH * (float)(i + 1);
        const bool hover = ui.MouseX() >= x && ui.MouseX() < x + w && ui.MouseY() >= ly && ui.MouseY() < ly + lineH;
        if (hover) ui.Rect(x + 2, ly, w - 4, lineH, {0.85f, 0.7f, 0.4f, 0.35f});
        ui.TextRaw(font, lines[i].text, x + 12, ly + 2, {0.95f, 0.95f, 0.95f, 1});
        mMapMenuItems.push_back({lines[i].action, x, ly, w, lineH});
    }
}

void TacticalMode::GuardBusiness(GameContext& ctx, const Business& b, const std::vector<Agent*>& men) {
    if (men.empty()) {
        Say("Select your men first");
        return;
    }
    std::vector<Agent*> going = men;
    LeaveMarches(going);
    std::vector<int>& posted = mGuards[b.index];
    int holes = 0;   // the new guards fill the places of the dead first
    posted.erase(std::remove_if(posted.begin(), posted.end(), [&](int id) {
                     const Agent* a = mWorld.FindAgent(id);
                     const bool dead = !a || !a->alive;
                     return dead && holes++ < (int)men.size();
                 }),
                 posted.end());
    for (Agent* a : men) {
        for (auto& [business, ids] : mGuards) ids.erase(std::remove(ids.begin(), ids.end(), a->id), ids.end());
        a->targetId = 0;
        a->orderedAttack = false;
        GuardPost post;
        if (!FindGuardPost(mWorld, ctx.level, ActiveEconomy(), b.front, *a, post) &&
            !FindGuardPost(mWorld, ctx.level, ActiveEconomy(), b.back, *a, post))
            post.spot = b.entrance;
        mWorld.Guard(*a, post.spot, true);
        if (post.hasYaw) {
            a->hasPostYaw = true;
            a->postYaw = post.yaw;
        }
        a->guardOf = b.index;
        mGuards[b.index].push_back(a->id);
    }
    mMarker = b.entrance;
    mMarkerTime = mTime;
    mMarkerTint = Vec3(0.4f, 1.f, 0.4f);
    Say(men.size() == 1 ? TrF("One man guards %1", {Tr(b.Name())})
                        : TrF("%1 men guard %2", {std::to_string(men.size()), Tr(b.Name())}));
}

void TacticalMode::GuardCount(int business, int& alive, int& posted) const {
    alive = posted = 0;
    const auto it = mGuards.find(business);
    if (it == mGuards.end()) return;
    for (int id : it->second) {
        const Agent* a = mWorld.FindAgent(id);
        ++posted;
        if (a && a->alive) ++alive;
    }
}

void TacticalMode::UpdateGuards(GameContext& ctx) {
    if (mWorldTime >= mGuardsCheckAt && mWorldTime < mGuardsCheckAt + 0.5f) return;   // twice a second is plenty
    mGuardsCheckAt = mWorldTime;
    const Economy* economy = ActiveEconomy();
    for (auto it = mGuards.begin(); it != mGuards.end();) {
        // who took another order left his post: no hole
        std::vector<int>& ids = it->second;
        ids.erase(std::remove_if(ids.begin(), ids.end(), [&](int id) {
                      const Agent* a = mWorld.FindAgent(id);
                      return a && a->alive && a->guardOf != it->first;
                  }),
                  ids.end());
        it = ids.empty() ? mGuards.erase(it) : std::next(it);
    }
    if (!ctx.reinforce || !economy) return;
    for (const auto& [business, ids] : mGuards) {
        if (business < 0 || business >= (int)economy->Businesses().size()) continue;
        const bool fight = std::any_of(ids.begin(), ids.end(), [&](int id) {
            const Agent* a = mWorld.FindAgent(id);
            return a && a->alive && a->targetId != 0;
        });
        if (!fight) continue;
        if (auto last = mReinforcedAt.find(business); last != mReinforcedAt.end() && mWorldTime - last->second < kReinforcePause)
            continue;
        mReinforcedAt[business] = mWorldTime;
        const Business& b = economy->Businesses()[(size_t)business];
        std::vector<std::pair<float, Agent*>> idle;
        for (int id : mPlayerIds) {
            Agent* a = mWorld.FindAgent(id);
            if (!a || !a->alive || a->removed || a->InVehicle() || a->busy || a->patrolling || a->IsMoving() ||
                a->targetId || a->healing || a->maxXp > 0 || !a->Fights() || !a->Armed())
                continue;
            const float d = DistanceXZ(a->position, b.entrance);
            if (d > 15.f && d < kReinforceRange) idle.push_back({d, a});
        }
        if (idle.empty()) continue;
        std::sort(idle.begin(), idle.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
        idle.resize(std::min(idle.size(), (size_t)kReinforcements));
        std::vector<Agent*> men;
        for (const auto& [d, a] : idle) men.push_back(a);
        LeaveMarches(men);
        for (size_t i = 0; i < men.size(); ++i) {
            const float angle = (float)i * 2.39996f, radius = i == 0 ? 0.f : 1.1f * std::sqrt((float)i);
            mWorld.MoveTo(*men[i], b.entrance + Vec3(std::cos(angle) * radius, 0, std::sin(angle) * radius), true);
        }
        Say(TrF("Reinforcements on the way to %1", {Tr(b.Name())}));
    }
}

std::string TacticalMode::SaveGuards() const {
    // "business:id/id/id,business:id"
    std::string text;
    for (const auto& [business, ids] : mGuards) {
        if (ids.empty()) continue;
        text += (text.empty() ? "" : ",") + std::to_string(business) + ":";
        for (size_t i = 0; i < ids.size(); ++i) text += (i ? "/" : "") + std::to_string(ids[i]);
    }
    return text;
}

void TacticalMode::RestoreGuards(const std::string& text) {
    mGuards.clear();
    for (const std::string& entry : SplitList(text)) {
        const size_t colon = entry.find(':');
        if (colon == std::string::npos) continue;
        std::vector<int>& ids = mGuards[std::atoi(entry.substr(0, colon).c_str())];
        for (const std::string& id : SplitList(entry.substr(colon + 1), '/')) ids.push_back(std::atoi(id.c_str()));
    }
}

}  // namespace reborn
