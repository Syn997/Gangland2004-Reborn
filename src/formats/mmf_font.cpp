// SPDX-License-Identifier: GPL-3.0-or-later
// formats/mmf_font.cpp - see mmf_font.h
#include "formats/mmf_font.h"

#include "formats/binary_reader.h"

#include <cstring>

namespace reborn {

bool MmfFont::Parse(const uint8_t* data, size_t dataSize) {
    if (dataSize < 4 || std::memcmp(data, "MMF1", 4) != 0) return false;
    BinaryReader r(data + 4, dataSize - 4);
    atlasWidth = r.U32();
    atlasHeight = r.U32();
    averageWidth = r.F32();
    size = r.F32();
    for (Glyph& g : glyphs) {
        g.u0 = r.F32();
        g.v0 = r.F32();
        g.u1 = r.F32();
        g.v1 = r.F32();
        r.I32();              // unknown per-glyph value
        g.advance = r.F32();
    }
    const size_t atlasBytes = (size_t)atlasWidth * atlasHeight;
    if (!r.ok || !r.Need(atlasBytes)) return false;
    atlas.assign(r.p, r.p + atlasBytes);
    return true;
}

}  // namespace reborn
