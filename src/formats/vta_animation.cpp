// SPDX-License-Identifier: GPL-3.0-or-later
// formats/vta_animation.cpp - see vta_animation.h
#include "formats/vta_animation.h"

#include "formats/binary_reader.h"

namespace reborn {

namespace {
constexpr uint32_t kMaxPositionsPerFrame = 100000;
}

bool VtaAnimation::Parse(const uint8_t* data, size_t size) {
    BinaryReader r(data, size);
    scale = r.F32();
    if (!r.ok) return false;

    // frames run until the end of the file
    while (r.Remaining() >= 12) {
        VtaFrame frame;
        frame.number = r.U32();
        frame.time = r.F32();
        const uint32_t count = r.U32();
        if (count > kMaxPositionsPerFrame || !r.Need((size_t)count * 6)) return false;
        frame.positions.resize((size_t)count * 3);
        for (float& v : frame.positions) v = r.I16() * scale;
        frames.push_back(std::move(frame));
    }
    return !frames.empty();
}

bool CloneMap::Parse(const uint8_t* data, size_t size) {
    BinaryReader r(data, size);
    const uint32_t count = r.U32();
    if (!r.ok || !r.Need(count)) return false;
    counts.assign(r.p, r.p + count);
    return true;
}

}  // namespace reborn
