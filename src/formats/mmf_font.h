// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  formats/mmf_font.h - MMF bitmap fonts ("MMF1") from data/fonts/ansi/<face>/<size>.mmf
// =====================================================================================================
//  256 glyphs (one per ANSI code) with texture coordinates in an 8-bit coverage atlas. Rendering
//  lives in ui/ui.h; this file only decodes. Layout: docs/formats.md ("MMF font").
// =====================================================================================================
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace reborn {

struct MmfFont {
    struct Glyph {
        float u0 = 0, v0 = 0, u1 = 0, v1 = 0;   // texture rectangle (0..1)
        float advance = 0;                      // horizontal advance in pixels
    };

    uint32_t atlasWidth = 0, atlasHeight = 0;
    float averageWidth = 0;
    float size = 0;                    // line height in pixels
    Glyph glyphs[256];
    std::vector<uint8_t> atlas;        // atlasWidth * atlasHeight coverage values

    bool Parse(const uint8_t* data, size_t size);
};

}  // namespace reborn
