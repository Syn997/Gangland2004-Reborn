// SPDX-License-Identifier: GPL-3.0-or-later
// formats/dds_image.cpp - see dds_image.h
#include "formats/dds_image.h"

#include <algorithm>
#include <cstring>

namespace reborn {

namespace {

uint32_t U32At(const uint8_t* p) { uint32_t v; std::memcpy(&v, p, 4); return v; }

// RGB565 -> RGB888
void Color565(uint16_t c, uint8_t* out) {
    out[0] = uint8_t(((c >> 11) & 31) * 255 / 31);
    out[1] = uint8_t(((c >> 5) & 63) * 255 / 63);
    out[2] = uint8_t((c & 31) * 255 / 31);
}

// The 4-colour palette of a DXT colour block.
void ColorPalette(const uint8_t* block, uint8_t palette[4][4], bool dxt1) {
    uint16_t c0, c1;
    std::memcpy(&c0, block, 2);
    std::memcpy(&c1, block + 2, 2);
    Color565(c0, palette[0]);
    Color565(c1, palette[1]);
    palette[0][3] = palette[1][3] = 255;
    if (!dxt1 || c0 > c1) {
        for (int k = 0; k < 3; ++k) {
            palette[2][k] = uint8_t((2 * palette[0][k] + palette[1][k]) / 3);
            palette[3][k] = uint8_t((palette[0][k] + 2 * palette[1][k]) / 3);
        }
        palette[2][3] = palette[3][3] = 255;
    } else {   // DXT1 with 1-bit alpha
        for (int k = 0; k < 3; ++k) {
            palette[2][k] = uint8_t((palette[0][k] + palette[1][k]) / 2);
            palette[3][k] = 0;
        }
        palette[2][3] = 255;
        palette[3][3] = 0;
    }
}

}  // namespace

bool DdsImage::Parse(const uint8_t* d, size_t size) {
    if (size < 128 || std::memcmp(d, "DDS ", 4) != 0) return false;
    height = U32At(d + 12);
    width = U32At(d + 16);
    const uint32_t mipCount = std::max<uint32_t>(1, U32At(d + 28));
    const uint32_t pixelFormatFlags = U32At(d + 80);
    const uint8_t* fourcc = d + 84;
    const uint32_t bitsPerPixel = U32At(d + 88);

    size_t blockBytes = 16;
    if (pixelFormatFlags & 4) {   // compressed
        if (!std::memcmp(fourcc, "DXT1", 4)) { format = Format::DXT1; blockBytes = 8; }
        else if (!std::memcmp(fourcc, "DXT3", 4)) format = Format::DXT3;
        else if (!std::memcmp(fourcc, "DXT5", 4)) format = Format::DXT5;
        else return false;
    } else if (bitsPerPixel == 32) {
        format = Format::RGBA8;   // stored as BGRA; the texture loader swizzles
    } else {
        return false;
    }

    size_t offset = 128;
    uint32_t w = width, h = height;
    for (uint32_t i = 0; i < mipCount; ++i) {
        size_t bytes = format == Format::RGBA8 ? (size_t)w * h * 4
                                               : (size_t)((w + 3) / 4) * ((h + 3) / 4) * blockBytes;
        if (offset + bytes > size) break;
        levels.push_back({w, h, d + offset, bytes});
        offset += bytes;
        w = std::max(1u, w / 2);
        h = std::max(1u, h / 2);
    }
    return !levels.empty();
}

void DecodeDxt(DdsImage::Format format, uint32_t width, uint32_t height, const uint8_t* src, uint8_t* rgba) {
    const bool dxt1 = format == DdsImage::Format::DXT1;
    const uint32_t blocksX = (width + 3) / 4, blocksY = (height + 3) / 4;

    for (uint32_t by = 0; by < blocksY; ++by)
        for (uint32_t bx = 0; bx < blocksX; ++bx) {
            const uint8_t* block = src;
            src += dxt1 ? 8 : 16;

            uint8_t alpha[16];
            const uint8_t* colorBlock = block;
            if (format == DdsImage::Format::DXT3) {          // explicit 4-bit alpha
                for (int i = 0; i < 16; ++i) alpha[i] = uint8_t(((block[i / 2] >> ((i & 1) * 4)) & 15) * 17);
                colorBlock = block + 8;
            } else if (format == DdsImage::Format::DXT5) {   // interpolated alpha
                uint8_t a0 = block[0], a1 = block[1], table[8] = {a0, a1};
                if (a0 > a1) {
                    for (int i = 1; i < 7; ++i) table[i + 1] = uint8_t(((7 - i) * a0 + i * a1) / 7);
                } else {
                    for (int i = 1; i < 5; ++i) table[i + 1] = uint8_t(((5 - i) * a0 + i * a1) / 5);
                    table[6] = 0;
                    table[7] = 255;
                }
                uint64_t bits = 0;
                for (int i = 0; i < 6; ++i) bits |= uint64_t(block[2 + i]) << (8 * i);
                for (int i = 0; i < 16; ++i) alpha[i] = table[(bits >> (3 * i)) & 7];
                colorBlock = block + 8;
            }

            uint8_t palette[4][4];
            ColorPalette(colorBlock, palette, dxt1);
            const uint32_t indices = U32At(colorBlock + 4);
            for (int i = 0; i < 16; ++i) {
                uint32_t x = bx * 4 + (i & 3), y = by * 4 + (i >> 2);
                if (x >= width || y >= height) continue;
                uint8_t* out = rgba + (y * width + x) * 4;
                const uint8_t* c = palette[(indices >> (2 * i)) & 3];
                out[0] = c[0];
                out[1] = c[1];
                out[2] = c[2];
                out[3] = dxt1 ? c[3] : alpha[i];
            }
        }
}

}  // namespace reborn
