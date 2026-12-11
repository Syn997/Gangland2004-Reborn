// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  formats/dds_image.h - DDS textures (the game ships DXT3; DXT1, DXT5 and 32-bit RGBA also work)
// =====================================================================================================
//  Parse() does not copy pixel data: every mip level points into the caller's buffer, so keep the
//  buffer alive while using the image. DecodeDxt() expands a level to RGBA8 for GPUs without S3TC.
// =====================================================================================================
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace reborn {

struct DdsImage {
    enum class Format { DXT1, DXT3, DXT5, RGBA8 };

    struct Level {
        uint32_t width, height;
        const uint8_t* data;   // points into the parsed buffer
        size_t size;
    };

    Format format = Format::DXT3;
    uint32_t width = 0, height = 0;
    std::vector<Level> levels;

    bool Parse(const uint8_t* data, size_t size);
};

/// Decodes one compressed mip level into width*height*4 bytes of RGBA.
void DecodeDxt(DdsImage::Format format, uint32_t width, uint32_t height, const uint8_t* src, uint8_t* rgba);

}  // namespace reborn
