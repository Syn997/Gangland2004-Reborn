// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  formats/vta_animation.h - VTA vertex animations (characters) and MMC clone maps
// =====================================================================================================
//  Characters are not skinned: every animation stores the position of every vertex in every key
//  frame (16-bit fixed point). To save space, positions are de-duplicated; the model's .mmc "clone"
//  file says how many consecutive model vertices share each stored position.
//
//      VtaAnimation walk;   walk.Parse(...)      // frames with unique positions
//      CloneMap clones;     clones.Parse(...)    // expand unique -> model vertices
//
//  Layout: docs/formats.md ("VTA animation").
// =====================================================================================================
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace reborn {

struct VtaFrame {
    uint32_t number = 0;          // frame number in the source animation
    float time = 0;               // normalised time 0..1 within the animation
    std::vector<float> positions; // unique positions, 3 floats each (already multiplied by scale)
};

struct VtaAnimation {
    float scale = 1;
    std::vector<VtaFrame> frames;

    bool Parse(const uint8_t* data, size_t size);
};

struct CloneMap {
    std::vector<uint8_t> counts;  // for each unique position: how many model vertices use it

    bool Parse(const uint8_t* data, size_t size);

    /// Number of model vertices after expansion.
    size_t ExpandedCount() const {
        size_t n = 0;
        for (uint8_t c : counts) n += c;
        return n;
    }
};

}  // namespace reborn
