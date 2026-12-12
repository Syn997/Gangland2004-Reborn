// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/world/particles.h - Smoke, sparks and flames (milestone G.9)
// =====================================================================================================
//  Rebuilt from the original's particle system (gangland.exe: the engine's ParticleSystem 0x6147c0, its update
//  0x615600 and emit 0x6154f0; the game's SmokeParticleSystem 0x4e9190 with data/effect_textures/particles/
//  emission_0000.dds). A particle is born with size 0 and, while its "raise time" lasts, grows at `growth` metres a
//  second; then it shrinks (or, with `fade`, fades) at `decay` a second and is gone at 0. It is pushed by
//      a = ((r - 0.5) x spread x gravity,  -gravity,  (r - 0.5) x spread x gravity)       r = random 0..1 each frame
//  so a negative "gravity" lifts it (smoke: -3) and the spread makes it wander (6); sparks use a positive one.
//
//  Who emits what (the original's numbers where its data or code gives them, else Reborn's):
//      car exhaust     text/vehicleproperties [Visual] Exhaust* (position, colour, gravity, decay, raise time);
//                      16 a second (0x4ddf20: frame ms x 0.016), 3 m/s backwards (straight up 3.2 m/s if
//                      ExhaustVertical)
//      gunshot         3 puffs at the muzzle (0x4b3f40), random +-0.5 m/s
//      explosions      a puff ring and sparks (0x4d6aa0 / 0x4e45b0 shape: (2r - 1, -1, 2r - 1) ...)
//      burning ruin    Reborn: the original's car fire frames (data/effect_textures/fire/fire_NN, 0x4dc7c0) on the
//                      ruin for 30 s, smoke rising from it for 60 s
//  Particles use their own dice, so they never change a fight. At most kMaxParticles live at once.
// =====================================================================================================
#pragma once

#include "core/math_types.h"
#include "core/random.h"
#include "render/scene/scene_types.h"

#include <string>
#include <vector>

namespace reborn {

struct ParticleStyle {
    std::string texture;          // virtual path; with `frames` a printf pattern with one %02d
    int frames = 0;               // > 0: an animation of that many pictures over the particle's life
    bool additive = false;        // sparks and flames; else blended (smoke), drawn back to front
    float gravity = -3.f;         // the original's: negative rises
    float spread = 6.f;           // random sideways push, x gravity
    float decay = 1.f;            // size (or alpha) lost per second after the raise time
    float raise = 0.3f;           // seconds it grows
    float growth = 2.f;           // metres per second while it grows
    bool fade = false;            // decay the alpha instead of the size
    Vec3 color{1, 1, 1};
    float alpha = 1.f;
    bool streak = false;          // drawn stretched along its velocity (sparks)
};

class ParticleField {
public:
    static constexpr size_t kMaxParticles = 4000;

    /// `scale` multiplies the growth (bigger or smaller puffs of the same kind).
    void Emit(const ParticleStyle& style, const Vec3& position, const Vec3& velocity, float scale = 1.f);
    void Update(float dt);
    /// Sprites of every living particle.
    void Append(std::vector<SpriteDraw>& sprites) const;
    void Clear() { mParticles.clear(); }
    size_t Count() const { return mParticles.size(); }
    Random& Dice() { return mRandom; }

private:
    struct Particle {
        const ParticleStyle* style;
        Vec3 position, velocity;
        float size = 0, raise = 0, alpha = 1, growth = 0, age = 0, life = 1;
    };
    std::vector<Particle> mParticles;
    Random mRandom{0x6a9};
};

/// The styles used by the world (built once).
namespace particles {
const ParticleStyle& GunSmoke();
const ParticleStyle& ExplosionSmoke();
const ParticleStyle& Sparks();
const ParticleStyle& RuinSmoke();
const ParticleStyle& RuinFire();
// milestone T.6 (Reborn): a sliding car's tyre smoke, the dust of a crash or a falling tree, a broken hydrant's water
const ParticleStyle& TyreSmoke();
const ParticleStyle& Dust();
const ParticleStyle& Water();
}  // namespace particles

}  // namespace reborn
