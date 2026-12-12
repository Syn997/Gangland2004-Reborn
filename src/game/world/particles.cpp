// SPDX-License-Identifier: GPL-3.0-or-later
// game/world/particles.cpp - see particles.h
#include "game/world/particles.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace reborn {

void ParticleField::Emit(const ParticleStyle& style, const Vec3& position, const Vec3& velocity, float scale) {
    if (mParticles.size() >= kMaxParticles) return;
    Particle p;
    p.style = &style;
    p.position = position;
    p.velocity = velocity;
    p.raise = style.raise;
    p.alpha = style.alpha;
    p.growth = style.growth * scale;
    // how long it lives: the raise time, then the size (or alpha) it reached going down at the decay speed
    const float peak = style.fade ? style.alpha : p.growth * style.raise;
    p.life = style.raise + peak / std::max(0.01f, style.decay);
    mParticles.push_back(p);
}

// 0x615600, per particle: grows during its raise time, then shrinks (or fades); pushed up by -gravity and sideways
// by a random spread x gravity
void ParticleField::Update(float dt) {
    if (dt <= 0) return;
    for (Particle& p : mParticles) {
        const ParticleStyle& s = *p.style;
        if (p.raise > 0) p.size += dt * p.growth;
        else if (s.fade) p.alpha -= dt * s.decay;
        else p.size -= dt * s.decay;
        const Vec3 push((mRandom.Next01() - 0.5f) * s.spread * s.gravity, -s.gravity,
                        (mRandom.Next01() - 0.5f) * s.spread * s.gravity);
        p.velocity = p.velocity + push * dt;
        p.position = p.position + p.velocity * dt;
        p.raise -= dt;
        p.age += dt;
    }
    mParticles.erase(std::remove_if(mParticles.begin(), mParticles.end(),
                                    [](const Particle& p) {
                                        return p.raise <= 0 && (p.size <= 0 || p.alpha <= 0);
                                    }),
                     mParticles.end());
}

void ParticleField::Append(std::vector<SpriteDraw>& sprites) const {
    char path[128];
    for (const Particle& p : mParticles) {
        const ParticleStyle& s = *p.style;
        SpriteDraw d;
        d.texture = s.texture;
        if (s.frames > 0) {
            const int frame = std::clamp((int)(p.age / std::max(0.01f, p.life) * s.frames), 0, s.frames - 1);
            std::snprintf(path, sizeof(path), s.texture.c_str(), frame);
            d.texture = path;
        }
        d.from = d.to = p.position;
        d.width = std::max(0.f, p.size);
        if (s.streak) {   // a spark: a short streak behind it
            d.to = p.position - p.velocity * 0.04f;
            d.width = std::max(0.02f, p.size);
        }
        if (s.frames > 0) {   // a flame: twice as tall as wide, standing on its point
            d.to = p.position + Vec3(0, p.size * 2.f, 0);
        }
        d.color = s.color;
        d.alpha = std::clamp(p.alpha, 0.f, 1.f);
        d.blended = !s.additive;
        sprites.push_back(std::move(d));
    }
}

namespace particles {

namespace {
ParticleStyle Make(const char* texture, bool additive, float gravity, float spread, float decay, float raise,
                   float growth, bool fade, Vec3 color, float alpha) {
    ParticleStyle s;
    s.texture = texture;
    s.additive = additive;
    s.gravity = gravity;
    s.spread = spread;
    s.decay = decay;
    s.raise = raise;
    s.growth = growth;
    s.fade = fade;
    s.color = color;
    s.alpha = alpha;
    return s;
}
constexpr const char* kPuff = "data/effect_textures/particles/emission_0000.dds";
constexpr const char* kRagged = "data/effect_textures/particles/smoke_00.dds";
}  // namespace

const ParticleStyle& GunSmoke() {   // 0x4b3f40: three small grey puffs per shot
    static const ParticleStyle s = Make(kPuff, false, -1.f, 2.f, 0.9f, 0.15f, 2.5f, true, {0.75f, 0.75f, 0.75f}, 0.35f);
    return s;
}
const ParticleStyle& ExplosionSmoke() {
    static const ParticleStyle s = Make(kRagged, false, -1.5f, 3.f, 0.3f, 0.6f, 4.5f, true, {0.32f, 0.3f, 0.28f}, 0.75f);
    return s;
}
const ParticleStyle& Sparks() {
    static ParticleStyle s = [] {
        ParticleStyle p = Make("data/effect_textures/spark/spark_00.dds", true, 9.81f, 0.f, 1.6f, 0.02f, 4.f, true,
                               {1.f, 0.85f, 0.55f}, 1.f);
        p.streak = true;
        return p;
    }();
    return s;
}
const ParticleStyle& RuinSmoke() {
    static const ParticleStyle s = Make(kRagged, false, -1.2f, 2.5f, 0.12f, 1.2f, 3.f, true, {0.22f, 0.21f, 0.2f}, 0.6f);
    return s;
}
const ParticleStyle& RuinFire() {
    static ParticleStyle s = [] {
        ParticleStyle p = Make("data/effect_textures/fire/fire_%02d.dds", true, -0.5f, 0.f, 2.f, 0.3f, 4.f, false,
                               {1.f, 0.9f, 0.8f}, 0.9f);
        p.frames = 10;
        return p;
    }();
    return s;
}

const ParticleStyle& TyreSmoke() {
    static const ParticleStyle s = Make(kPuff, false, -0.6f, 2.f, 0.5f, 0.4f, 2.2f, true, {0.8f, 0.8f, 0.8f}, 0.45f);
    return s;
}
const ParticleStyle& Dust() {
    static const ParticleStyle s = Make(kRagged, false, -0.4f, 2.5f, 0.45f, 0.35f, 3.f, true, {0.55f, 0.5f, 0.42f}, 0.6f);
    return s;
}
const ParticleStyle& Water() {   // drops that fall back: a positive gravity, white-blue, fading
    static const ParticleStyle s = Make(kPuff, false, 9.81f, 0.3f, 1.4f, 0.15f, 1.6f, true, {0.75f, 0.85f, 1.f}, 0.55f);
    return s;
}

}  // namespace particles

}  // namespace reborn
