// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  core/random.h - Small deterministic random number generator
// =====================================================================================================
//  Gameplay randomness (where civilians spawn, where they stroll, which car goes where) uses this
//  instead of rand() so a scenario with the same Seed plays out the same way every time - useful for
//  testing and for reproducing bugs.
// =====================================================================================================
#pragma once

#include <cstdint>

namespace reborn {

class Random {
public:
    explicit Random(uint32_t seed = 12345) : mState(seed) {}

    void Seed(uint32_t seed) { mState = seed; }

    /// Uniform in [0, 1).
    float Next01() {
        mState = mState * 1664525u + 1013904223u;   // LCG constants from Numerical Recipes
        return (mState >> 8) / 16777216.f;
    }
    /// Uniform in [lo, hi).
    float Range(float lo, float hi) { return lo + (hi - lo) * Next01(); }
    /// Uniform integer in [0, count).
    int Index(int count) { return count > 0 ? (int)(Next01() * count) % count : 0; }
    bool Chance(float probability) { return Next01() < probability; }

private:
    uint32_t mState;
};

}  // namespace reborn
