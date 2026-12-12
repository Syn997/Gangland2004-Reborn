// SPDX-License-Identifier: GPL-3.0-or-later
// game/world/street_props.cpp - see street_props.h
#include "game/world/street_props.h"

#include "core/log.h"
#include "core/strings.h"
#include "formats/mmo_model.h"
#include "game/city/level.h"
#include "game/navigation/nav_grid.h"
#include "game/world/particles.h"
#include "render/assets/model_cache.h"

#include <algorithm>
#include <cstdlib>

namespace reborn {

namespace {

constexpr float kLyingSeconds = 25.f;    // a fallen prop lies this long ...
constexpr float kSinkSeconds = 2.f;      // ... then sinks into the ground in this time
constexpr float kSinkDepth = 1.2f;
constexpr float kWaterSeconds = 15.f;    // a broken hydrant spouts this long
constexpr float kReleaseRadius = 3.f;    // its walk grid cells lie within this of its foot

/// Which kind of prop a street accessory's model is (false: none a car can knock over).
bool KindOf(const std::string& modelPath, StreetProp::Kind& kind, float& radius) {
    const std::string m = ToLower(modelPath);
    if (m.find("street_accessories/") == std::string::npos) return false;
    if (m.find("/lightpost/") != std::string::npos) kind = StreetProp::Kind::Lamp, radius = 0.25f;
    else if (m.find("/trees/bush") != std::string::npos) kind = StreetProp::Kind::Bush, radius = 0.7f;
    else if (m.find("/trees/") != std::string::npos) kind = StreetProp::Kind::Tree, radius = 0.4f;
    else if (m.find("firehydrant") != std::string::npos) kind = StreetProp::Kind::Hydrant, radius = 0.3f;
    else if (m.find("parkometer") != std::string::npos || m.find("/mailbox/") != std::string::npos ||
             m.find("garbage_bin/garbage_bin") != std::string::npos || m.find("newspaper_stand") != std::string::npos ||
             m.find("barrels/barrel_") != std::string::npos)
        kind = StreetProp::Kind::Small, radius = 0.4f;
    else return false;
    return true;
}

/// 0..1 of the fall: slow at first, faster as it goes (a falling post), a little bounce when it lands.
float FallAngle(const StreetProp& p) {
    const float t = std::clamp(p.age / p.FallSeconds(), 0.f, 1.f);
    const float lying = p.kind == StreetProp::Kind::Bush ? 0.75f : 1.f;
    float angle = t * t * lying;
    if (p.age > p.FallSeconds()) {   // the bounce: 4 % back up, dying away in 0.4 s
        const float b = (p.age - p.FallSeconds()) / 0.4f;
        if (b < 1.f) angle -= 0.04f * std::sin(b * kPi) * (1.f - b);
    }
    return angle * kPi * 0.5f;
}

}  // namespace

float StreetProp::BreakSpeed() const {
    switch (kind) {
    case Kind::Lamp: return 2.5f;
    case Kind::Tree: return 5.f;
    case Kind::Bush: return 1.f;
    default: return 2.f;
    }
}

float StreetProp::SpeedKept() const {
    switch (kind) {
    case Kind::Lamp: return 0.65f;
    case Kind::Tree: return 0.4f;
    case Kind::Bush: return 0.9f;
    default: return 0.85f;
    }
}

float StreetProp::FallSeconds() const {
    switch (kind) {
    case Kind::Lamp: return 1.f;
    case Kind::Tree: return 1.8f;
    case Kind::Bush: return 0.4f;
    case Kind::Hydrant: return 0.5f;
    default: return 0.6f;
    }
}

void StreetProps::Init(const Level& level) {
    Clear();
    const std::vector<LevelObject>& objects = level.Objects();
    for (size_t i = 0; i < objects.size(); ++i) {
        const LevelObject& o = objects[i];
        if (o.kind != LevelObjectKind::Accessory || o.render.buildingId >= 0) continue;   // not a building's sign
        StreetProp p;
        if (!KindOf(o.render.model, p.kind, p.radius)) continue;
        p.object = (int)i;
        p.model = o.render.model;
        p.world = o.render.world;
        p.base = o.render.world.TransformPoint(Vec3(0, 0, 0));
        mByObject[p.object] = mProps.size();
        mProps.push_back(std::move(p));
    }
    LogInfo("street props: %zu a car can knock over", mProps.size());
}

void StreetProps::Clear() {
    mProps.clear();
    mByObject.clear();
}

StreetProp* StreetProps::ByObject(int object) {
    auto it = mByObject.find(object);
    return it == mByObject.end() ? nullptr : &mProps[it->second];
}

void StreetProps::KnockOver(StreetProp& prop, const Vec3& direction, NavGrid& nav) {
    if (prop.state != StreetProp::State::Standing) return;
    Vec3 d(direction.x, 0, direction.z);
    const float length = Length(d);
    prop.fallDirection = length > 0.01f ? d * (1.f / length) : Vec3(1, 0, 0);
    prop.state = StreetProp::State::Falling;
    prop.age = 0;
    nav.ReleaseAccessory(prop.object, prop.base, kReleaseRadius);
}

void StreetProps::Update(float dt, ParticleField& particles, const Vec3& listener) {
    for (StreetProp& p : mProps) {
        if (p.state == StreetProp::State::Standing || p.state == StreetProp::State::Gone) continue;
        p.age += dt;
        if (p.state == StreetProp::State::Falling && p.age > p.FallSeconds() + 0.4f) p.state = StreetProp::State::Down;
        if (p.state == StreetProp::State::Down && p.age > kLyingSeconds + kSinkSeconds) p.state = StreetProp::State::Gone;
        // the hydrant's water: a jet from where it stood, falling back around it
        if (p.kind == StreetProp::Kind::Hydrant && p.age < kWaterSeconds && DistanceXZ(p.base, listener) < 70.f) {
            Random& dice = particles.Dice();
            const float strength = 1.f - p.age / kWaterSeconds * 0.6f;
            for (int i = 0; i < 2; ++i)
                particles.Emit(particles::Water(), p.base + Vec3(0, 0.3f, 0),
                               Vec3(dice.Range(-0.8f, 0.8f), dice.Range(6.f, 8.5f) * strength, dice.Range(-0.8f, 0.8f)),
                               dice.Range(0.6f, 1.f));
        }
    }
}

void StreetProps::AppendDraws(std::vector<DynamicDraw>& out, ModelCache& models) const {
    for (const StreetProp& p : mProps) {
        if (p.state != StreetProp::State::Falling && p.state != StreetProp::State::Down) continue;
        const GpuModel* model = models.Get(p.model);
        if (!model) continue;
        DynamicDraw d;
        d.model = model;
        for (const GpuLayer& layer : model->layers) {
            // what the static object shows, without the lit lamp head (a fallen lamp is dark) and the helpers
            const std::string name = ToLower(layer.name);
            if (IsHelperLayer(name) || name == "light" || name == "lightfromshop") continue;
            d.layers.push_back(&layer);
        }
        // tipped over around its foot, towards where it was pushed; after lying it sinks away
        const float yawOfFall = std::atan2(-p.fallDirection.z, p.fallDirection.x);
        const float sink = std::clamp((p.age - kLyingSeconds) / kSinkSeconds, 0.f, 1.f) * kSinkDepth;
        const Vec3 foot = p.base + p.fallDirection * (0.3f * std::min(1.f, p.age / p.FallSeconds())) - Vec3(0, sink, 0);
        d.world = Mat4::Translate(foot) * Mat4::RotateY(yawOfFall) * Mat4::RotateZ(-FallAngle(p)) *
                  Mat4::RotateY(-yawOfFall) * Mat4::Translate(p.base * -1.f) * p.world;
        d.motion = MotionKey(MotionKind::Prop, p.object);
        out.push_back(std::move(d));
    }
}

void StreetProps::AppendHidden(std::vector<int>& out) const {
    for (const StreetProp& p : mProps)
        if (p.state != StreetProp::State::Standing) out.push_back(p.object);
}

std::string StreetProps::Save() const {
    std::string list;
    for (const StreetProp& p : mProps)
        if (p.state != StreetProp::State::Standing) list += (list.empty() ? "" : ",") + std::to_string(p.object);
    return list;
}

void StreetProps::Restore(const std::string& list, NavGrid& nav) {
    int restored = 0;
    for (const std::string& id : SplitList(list)) {
        StreetProp* p = ByObject(std::atoi(id.c_str()));
        if (!p || p->state != StreetProp::State::Standing) continue;
        KnockOver(*p, Vec3(1, 0, 0), nav);
        p->state = StreetProp::State::Gone;
        ++restored;
    }
    if (restored) LogInfo("street props: %d knocked over before", restored);
}

}  // namespace reborn
