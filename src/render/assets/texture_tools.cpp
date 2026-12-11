// SPDX-License-Identifier: GPL-3.0-or-later
// render/assets/texture_tools.cpp - see texture_tools.h
#include "render/assets/texture_tools.h"

#include "stb_dxt.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace reborn {

const uint8_t* Rgba::At(int x, int y) const {
    x = std::clamp(x, 0, width - 1);
    y = std::clamp(y, 0, height - 1);
    return &pixels[((size_t)y * width + x) * 4];
}

float Coverage(const Rgba& image, float scale) {
    size_t passing = 0;
    for (size_t i = 3; i < image.pixels.size(); i += 4) passing += image.pixels[i] * scale >= kAlphaTestByte ? 1 : 0;
    return image.pixels.empty() ? 0.f : (float)passing / (float)(image.pixels.size() / 4);
}

Rgba Half(const Rgba& src) {
    Rgba dst;
    dst.width = std::max(1, src.width / 2);
    dst.height = std::max(1, src.height / 2);
    dst.pixels.resize((size_t)dst.width * dst.height * 4);
    for (int y = 0; y < dst.height; ++y)
        for (int x = 0; x < dst.width; ++x) {
            float c[3] = {0, 0, 0}, a = 0, plain[3] = {0, 0, 0};
            for (int k = 0; k < 4; ++k) {
                const uint8_t* p = src.At(x * 2 + (k & 1), y * 2 + (k >> 1));
                for (int i = 0; i < 3; ++i) {
                    c[i] += p[i] * (float)p[3];
                    plain[i] += p[i];
                }
                a += p[3];
            }
            uint8_t* out = &dst.pixels[((size_t)y * dst.width + x) * 4];
            for (int i = 0; i < 3; ++i) out[i] = (uint8_t)std::lround(a > 0 ? c[i] / a : plain[i] / 4.f);
            out[3] = (uint8_t)std::lround(a / 4.f);
        }
    return dst;
}

void KeepCoverage(Rgba& image, float wanted) {
    float lo = 0.f, hi = 8.f;
    for (int i = 0; i < 16; ++i) {
        const float mid = (lo + hi) * 0.5f;
        (Coverage(image, mid) < wanted ? lo : hi) = mid;
    }
    const float scale = (lo + hi) * 0.5f;
    for (size_t i = 3; i < image.pixels.size(); i += 4) image.pixels[i] = (uint8_t)std::min(255.f, image.pixels[i] * scale);
}

bool DecodeLevel(const DdsImage& image, size_t level, Rgba& out) {
    if (level >= image.levels.size()) return false;
    const DdsImage::Level& mip = image.levels[level];
    out.width = (int)mip.width;
    out.height = (int)mip.height;
    if (image.format == DdsImage::Format::RGBA8) {
        out.pixels.assign(mip.data, mip.data + std::min(mip.size, (size_t)mip.width * mip.height * 4));
        out.pixels.resize((size_t)mip.width * mip.height * 4);
        for (size_t i = 0; i + 3 < out.pixels.size(); i += 4) std::swap(out.pixels[i], out.pixels[i + 2]);   // BGRA
    } else {
        out.pixels.resize((size_t)mip.width * mip.height * 4);
        DecodeDxt(image.format, mip.width, mip.height, mip.data, out.pixels.data());
    }
    return true;
}

namespace {

/// DXT3's explicit 4-bit alpha (stb_dxt makes DXT1 / DXT5 only).
void Dxt3Alpha(const uint8_t block[64], uint8_t out[8]) {
    uint64_t alpha = 0;
    for (int i = 0; i < 16; ++i) alpha |= (uint64_t)((block[i * 4 + 3] * 15 + 127) / 255) << (4 * i);
    std::memcpy(out, &alpha, 8);
}

}  // namespace

std::vector<uint8_t> Compress(const Rgba& image, DdsImage::Format format, bool highQuality) {
    const int mode = highQuality ? STB_DXT_HIGHQUAL : STB_DXT_NORMAL;
    const int blocksX = (image.width + 3) / 4, blocksY = (image.height + 3) / 4;
    const size_t blockBytes = format == DdsImage::Format::DXT1 ? 8 : 16;
    std::vector<uint8_t> out((size_t)blocksX * blocksY * blockBytes);
    uint8_t block[64];
    for (int by = 0; by < blocksY; ++by)
        for (int bx = 0; bx < blocksX; ++bx) {
            for (int i = 0; i < 16; ++i) std::memcpy(&block[i * 4], image.At(bx * 4 + (i & 3), by * 4 + (i >> 2)), 4);
            uint8_t* dst = &out[((size_t)by * blocksX + bx) * blockBytes];
            if (format == DdsImage::Format::DXT1) {
                stb_compress_dxt_block(dst, block, 0, mode);
            } else if (format == DdsImage::Format::DXT5) {
                stb_compress_dxt_block(dst, block, 1, mode);
            } else {   // DXT3: explicit alpha + a DXT1 colour block
                Dxt3Alpha(block, dst);
                for (int i = 0; i < 16; ++i) block[i * 4 + 3] = 255;
                stb_compress_dxt_block(dst + 8, block, 0, mode);
            }
        }
    return out;
}

std::vector<uint8_t> MakeDdsWithMips(const Rgba& image, DdsImage::Format format) {
    std::vector<std::vector<uint8_t>> levels;
    levels.push_back(Compress(image, format));
    const float coverage = Coverage(image, 1.f);
    const bool cutOut = format != DdsImage::Format::DXT1 && coverage > 0.02f && coverage < 0.98f;
    Rgba level = image;
    while (level.width > 1 || level.height > 1) {
        level = Half(level);
        if (cutOut) KeepCoverage(level, coverage);
        levels.push_back(Compress(level, format));
    }

    // DDS header (124 bytes after "DDS "): caps | height | width | pixel format | mipmap count | linear size
    std::vector<uint8_t> file(128, 0);
    auto put = [&](size_t at, uint32_t v) { std::memcpy(&file[at], &v, 4); };
    std::memcpy(file.data(), "DDS ", 4);
    put(4, 124);
    put(8, 0x1 | 0x2 | 0x4 | 0x1000 | 0x20000 | 0x80000);
    put(12, (uint32_t)image.height);
    put(16, (uint32_t)image.width);
    put(20, (uint32_t)levels[0].size());
    put(28, (uint32_t)levels.size());
    put(76, 32);    // pixel format size
    put(80, 0x4);   // FOURCC
    std::memcpy(&file[84], format == DdsImage::Format::DXT1 ? "DXT1" : format == DdsImage::Format::DXT3 ? "DXT3" : "DXT5", 4);
    put(108, 0x1000 | 0x400000 | 0x8);   // texture | mipmap | complex
    for (const auto& l : levels) file.insert(file.end(), l.begin(), l.end());
    return file;
}

}  // namespace reborn
