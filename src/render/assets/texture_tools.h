// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/assets/texture_tools.h - CPU picture helpers shared by the texture cache and the HD texture tool
// =====================================================================================================
//  Rgba images, the alpha-weighted 2 x 2 reduction for mipmaps (milestone G.9), keeping a cut-out's coverage,
//  block compression (DXT1 / DXT3 / DXT5, stb_dxt) and writing a DDS file with its mip chain (milestone M.1).
// =====================================================================================================
#pragma once

#include "formats/dds_image.h"

#include <cstdint>
#include <string>
#include <vector>

namespace reborn {

constexpr int kAlphaTestByte = 115;   // 0.45 x 255: the renderer's kOpaqueAlphaRef

struct Rgba {
    int width = 0, height = 0;
    std::vector<uint8_t> pixels;   // RGBA8, top row first
    const uint8_t* At(int x, int y) const;
};

/// The share of the picture that passes the alpha test when the alpha is multiplied by `scale`.
float Coverage(const Rgba& image, float scale);
/// Half size, colour weighted by alpha (cut-outs get no dark rims).
Rgba Half(const Rgba& src);
/// Scales the alpha so `wanted` of the picture passes the alpha test (fences and leaves do not melt away).
void KeepCoverage(Rgba& image, float wanted);
/// Level 0 of a DDS file as RGBA.
bool DecodeLevel(const DdsImage& image, size_t level, Rgba& out);

/// Block compression of a whole picture (rows of 4 x 4 blocks; partial blocks repeat the edge).
std::vector<uint8_t> Compress(const Rgba& image, DdsImage::Format format, bool highQuality = true);
/// The picture and its mip chain (cut-outs keep their coverage) as a DDS file in `format` (DXT1 or DXT5).
std::vector<uint8_t> MakeDdsWithMips(const Rgba& image, DdsImage::Format format);

}  // namespace reborn
