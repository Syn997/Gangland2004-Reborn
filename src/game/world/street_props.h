// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/world/street_props.h - Lamps, trees and hydrants a driven car knocks over (milestone T.6, Reborn's own)
// =====================================================================================================
//  The city's street accessories are static objects (game/city/city_builder.cpp); the original never moves one.
//  Reborn picks those of them a car can knock over, by their model (data/models/street_accessories/...):
//
//      kind      models                                  falls when hit at    car keeps   falls in
//      lamp      lightpost/*                             2.5 m/s              65 %        1.0 s
//      tree      trees/* (not the bushes)                5 m/s (else a wall)  40 %        1.8 s
//      bush      trees/bush_*                            1 m/s                90 %        0.4 s
//      hydrant   firehydrant/*  (water spouts 15 s)      2 m/s                85 %        0.5 s
//      small     parkometer, mailbox, garbage bins,      2 m/s                85 %        0.6 s
//                newspaper stand, barrels
//
//  None of their models has a falling animation: the prop tips over around its foot in the way the car pushed it
//  (drawn as a dynamic copy while the static one is hidden - Renderer::SetHiddenObjects), lies for 25 s and then
//  sinks into the ground. Its "path" footprint is freed in the walk grid (NavGrid::ReleaseAccessory). A car meets a
//  prop as a circle around its foot (the footprints are not always there), so the walk grid's cells of these props
//  never stop a car by themselves (World::CarHitsCity).
//
//  Saved with the game: the props knocked over (they are gone after loading).
// =====================================================================================================
#pragma once

#include "core/math_types.h"
#include "render/scene/scene_types.h"

#include <cmath>
#include <string>
#include <unordered_map>
#include <vector>

namespace reborn {

class Level;
class ModelCache;
class NavGrid;
class ParticleField;

struct StreetProp {
    enum class Kind { Lamp, Tree, Bush, Hydrant, Small };
    enum class State { Standing, Falling, Down, Gone };
    int object = -1;          // index into Level::Objects() (and the renderer's static objects)
    Kind kind = Kind::Small;
    std::string model;
    Mat4 world;               // its placement in the city
    Vec3 base;                // its foot
    float radius = 0.3f;      // metres: the circle a car meets
    State state = State::Standing;
    float age = 0;            // seconds since it was knocked over
    Vec3 fallDirection{1, 0, 0};

    /// The slowest a car can be to knock it over (slower, it stops the car like a wall).
    float BreakSpeed() const;
    /// The share of its speed a car keeps when it drives through.
    float SpeedKept() const;
    float FallSeconds() const;
    /// Metal (sparks) or wood and leaves (dust).
    bool Metal() const { return kind == Kind::Lamp || kind == Kind::Hydrant || kind == Kind::Small; }
};

class StreetProps {
public:
    /// The props of the level (its street accessories with a model of the table above).
    void Init(const Level& level);
    void Clear();

    /// The prop of a static object (null: not one that can be knocked over).
    StreetProp* ByObject(int object);
    bool Has(int object) const { return mByObject.count(object) != 0; }
    /// Calls `visit` for every standing prop whose circle comes within `reach` of (x, z).
    template <class Visit>
    void ForEachStandingNear(float x, float z, float reach, Visit visit) {
        for (StreetProp& p : mProps)
            if (p.state == StreetProp::State::Standing && std::fabs(p.base.x - x) < reach + p.radius &&
                std::fabs(p.base.z - z) < reach + p.radius)
                visit(p);
    }
    /// It starts to fall the way `direction` points; its cells in the walk grid are freed.
    void KnockOver(StreetProp& prop, const Vec3& direction, NavGrid& nav);
    /// Falling, lying, sinking; a hydrant knocked off spouts water (particles near the listener only).
    void Update(float dt, ParticleField& particles, const Vec3& listener);
    /// The props that fell (the static copies are hidden).
    void AppendDraws(std::vector<DynamicDraw>& out, ModelCache& models) const;
    /// The static objects not to draw: every prop knocked over.
    void AppendHidden(std::vector<int>& out) const;

    /// Saved games: the objects knocked over ("12,40,377"); Restore takes them away at once.
    std::string Save() const;
    void Restore(const std::string& list, NavGrid& nav);
    size_t Count() const { return mProps.size(); }

private:
    std::vector<StreetProp> mProps;
    std::unordered_map<int, size_t> mByObject;
};

}  // namespace reborn
