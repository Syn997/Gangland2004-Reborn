// SPDX-License-Identifier: GPL-3.0-or-later
// hud/minimap.cpp - see minimap.h
#include "hud/minimap.h"

#include "render/gpu.h"
#include "ui/ui.h"

#include <algorithm>
#include <cstdlib>
#include <cmath>

namespace reborn {

namespace {

const char* const kArt = "data/user_interface/minimap/";
constexpr float kRimRadius = 101.f;   // where off-map markers sit (on the dark ring)
constexpr float kRevealSoftness = 6.f;

float Smooth(float edge0, float edge1, float x) {
    const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.f, 1.f);
    return t * t * (3 - 2 * t);
}

}  // namespace

Minimap::~Minimap() {
    gpu::DeleteTexture(mTexture);
}

void Minimap::LoadArt() {
    mArtLoaded = true;
    auto load = [](const char* name, Rgba& out) { LoadImageRgba(std::string(kArt) + name, out.pixels, out.w, out.h); };
    load("minimap.png", mGlass);
    load("minimap_bottom.png", mRim);
    load("boss_marker.png", mBoss);
    load("boss_marker_arrow.png", mBossArrow);
    load("alert.png", mAlert);
    load("favor.png", mFavor);
    load("prospect_notice.png", mProspect);
}

void Minimap::SetMap(int cellsX, int cellsZ, float cellSize, std::vector<uint8_t> shades) {
    const bool sameSize = cellsX == mCellsX && cellsZ == mCellsZ;
    mCellsX = cellsX;
    mCellsZ = cellsZ;
    mCellSize = cellSize;
    mShades = std::move(shades);
    if (!sameSize) ClearFog();   // a new level; an update of the same level keeps what was explored
}

void Minimap::SetOutlines(std::vector<Outline> outlines) {
    const int inkX = (int)std::ceil(mCellsX * mCellSize), inkZ = (int)std::ceil(mCellsZ * mCellSize);
    if (inkX == mInkX && inkZ == mInkZ && outlines == mOutlines) return;
    mOutlines = std::move(outlines);
    mInkX = inkX;
    mInkZ = inkZ;
    mInk.assign((size_t)inkX * inkZ, 0);
    for (const Outline& o : mOutlines) {
        const uint32_t colour = 0xff000000u | (uint32_t)o.b << 16 | (uint32_t)o.g << 8 | o.r;
        const auto put = [&](int x, int z) {
            if (x >= 0 && z >= 0 && x < mInkX && z < mInkZ) mInk[(size_t)z * mInkX + x] = colour;
        };
        const auto drawn = [&](int i) { return !o.dashed || (i / 3) % 2 == 0; };   // 0x463566
        for (int i = 0; i < o.x1 - o.x0; ++i)
            if (drawn(i)) {
                put(o.x0 + i, o.z0);
                put(o.x0 + i, o.z1 - 1);
            }
        for (int i = 0; i < o.z1 - o.z0; ++i)
            if (drawn(i)) {
                put(o.x0, o.z0 + i);
                put(o.x1 - 1, o.z0 + i);
            }
    }
}

void Minimap::ClearFog() {
    mFogX = std::max(1, (int)std::ceil(mCellsX * mCellSize / kFogCell));
    mFogZ = std::max(1, (int)std::ceil(mCellsZ * mCellSize / kFogCell));
    mFog.assign((size_t)mFogX * mFogZ, 0);
    ++mFogVersion;
}

void Minimap::Reveal(const Vec3& p, float radius) {
    if (mFog.empty()) return;
    const int cx = (int)(p.x / kFogCell), cz = (int)(p.z / kFogCell);
    const int r = (int)std::ceil(radius / kFogCell) + 1;
    for (int z = std::max(0, cz - r); z <= std::min(mFogZ - 1, cz + r); ++z)
        for (int x = std::max(0, cx - r); x <= std::min(mFogX - 1, cx + r); ++x) {
            const float dx = (x + 0.5f) * kFogCell - p.x, dz = (z + 0.5f) * kFogCell - p.z;
            const float seen = 1.f - Smooth(radius - kRevealSoftness, radius, std::sqrt(dx * dx + dz * dz));
            uint8_t& cell = mFog[(size_t)z * mFogX + x];
            const uint8_t value = (uint8_t)(seen * 255);
            if (value > cell) {
                cell = value;
                ++mFogVersion;
            }
        }
}

std::string Minimap::SaveFog() const {
    // "<level><count>," per run: level 0-f (16 steps of the 0..255 value), count in decimal
    std::string out;
    static const char* const kHex = "0123456789abcdef";
    for (size_t i = 0; i < mFog.size();) {
        const int level = mFog[i] >> 4;
        size_t run = 1;
        while (i + run < mFog.size() && (mFog[i + run] >> 4) == level) ++run;
        out += kHex[level];
        out += std::to_string(run);
        out += ',';
        i += run;
    }
    return out;
}

void Minimap::LoadFog(const std::string& text) {
    if (mFog.empty()) return;
    size_t cell = 0, pos = 0;
    while (pos < text.size() && cell < mFog.size()) {
        const char c = text[pos];
        const int level = c >= 'a' ? c - 'a' + 10 : c - '0';
        const size_t comma = text.find(',', pos);
        if (level < 0 || level > 15 || comma == std::string::npos) break;
        const size_t run = (size_t)std::strtoul(text.c_str() + pos + 1, nullptr, 10);
        for (size_t k = 0; k < run && cell < mFog.size(); ++k) mFog[cell++] = (uint8_t)(level * 17);
        pos = comma + 1;
    }
    ++mFogVersion;
}

float Minimap::Fog(float x, float z) const {
    if (mShowAll) return 1;
    if (mFog.empty()) return 0;
    const float fx = x / kFogCell - 0.5f, fz = z / kFogCell - 0.5f;
    const int x0 = (int)std::floor(fx), z0 = (int)std::floor(fz);
    const float tx = fx - x0, tz = fz - z0;
    auto at = [&](int ix, int iz) -> float {
        if (ix < 0 || iz < 0 || ix >= mFogX || iz >= mFogZ) return 0;
        return mFog[(size_t)iz * mFogX + ix] / 255.f;
    };
    const float a = at(x0, z0) * (1 - tx) + at(x0 + 1, z0) * tx;
    const float b = at(x0, z0 + 1) * (1 - tx) + at(x0 + 1, z0 + 1) * tx;
    return a * (1 - tz) + b * tz;
}

void Minimap::ToPixel(const Vec3& world, float& px, float& py) const {
    // the camera's view direction is up: right = (cos yaw, 0, -sin yaw), forward = (-sin yaw, 0, -cos yaw)
    const float dx = world.x - mCentre.x, dz = world.z - mCentre.z;
    const float c = std::cos(mYaw), s = std::sin(mYaw);
    px = kSize * 0.5f + (dx * c - dz * s) / kMetresPerPixel;
    py = kSize * 0.5f + (dx * s + dz * c) / kMetresPerPixel;
}

bool Minimap::ToWorld(float u, float v, Vec3& world) const {
    const float rx = (u * kSize - kSize * 0.5f) * kMetresPerPixel, ry = (v * kSize - kSize * 0.5f) * kMetresPerPixel;
    if (std::sqrt(rx * rx + ry * ry) > kMapRadius * kMetresPerPixel) return false;
    const float c = std::cos(mYaw), s = std::sin(mYaw);
    // inverse of ToPixel: (rx, ry) = R (dx, dz) with R = [c -s; s c]
    world = Vec3(mCentre.x + rx * c + ry * s, 0, mCentre.z - rx * s + ry * c);
    return true;
}

void Minimap::Blend(int x, int y, uint8_t r, uint8_t g, uint8_t b, float a) {
    if (x < 0 || y < 0 || x >= kSize || y >= kSize || a <= 0) return;
    uint8_t* p = &mPicture[((size_t)y * kSize + x) * 4];
    const float inv = 1 - a, outA = a + p[3] / 255.f * inv;
    if (outA <= 0) return;
    // straight alpha "over"
    p[0] = (uint8_t)((r * a + p[0] * (p[3] / 255.f) * inv) / outA);
    p[1] = (uint8_t)((g * a + p[1] * (p[3] / 255.f) * inv) / outA);
    p[2] = (uint8_t)((b * a + p[2] * (p[3] / 255.f) * inv) / outA);
    p[3] = (uint8_t)(outA * 255);
}

void Minimap::Disc(float cx, float cy, float radius, uint8_t r, uint8_t g, uint8_t b) {
    for (int y = (int)(cy - radius - 1); y <= (int)(cy + radius + 1); ++y)
        for (int x = (int)(cx - radius - 1); x <= (int)(cx + radius + 1); ++x) {
            const float d = std::hypot(x + 0.5f - cx, y + 0.5f - cy);
            Blend(x, y, r, g, b, std::clamp(radius + 0.5f - d, 0.f, 1.f));
        }
}

void Minimap::Line(float x0, float y0, float x1, float y1, uint8_t r, uint8_t g, uint8_t b) {
    const float length = std::hypot(x1 - x0, y1 - y0);
    const int steps = std::max(1, (int)(length * 2));
    for (int i = 0; i <= steps; ++i) {
        const float t = (float)i / steps, x = x0 + (x1 - x0) * t, y = y0 + (y1 - y0) * t;
        const float c = kSize * 0.5f;
        if (std::hypot(x - c, y - c) > kMapRadius) continue;   // only inside the disc
        Blend((int)x, (int)y, r, g, b, 0.9f);
    }
}

void Minimap::PlayerColour(int colourIndex, uint8_t& r, uint8_t& g, uint8_t& b) {
    // 0x699968: red, blue, orange, green, light blue, purple, beige, pink
    static const uint8_t kColours[8][3] = {{194, 2, 2},    {0, 50, 194},  {193, 104, 11}, {25, 146, 0},
                                           {96, 145, 184}, {64, 0, 98},   {176, 174, 132}, {174, 69, 135}};
    const uint8_t* c = kColours[(size_t)std::max(0, colourIndex) % 8];
    r = c[0];
    g = c[1];
    b = c[2];
}

void Minimap::Stamp(const Rgba& art, int sx, int sy, int sw, int sh, float x, float y, float angle, float alpha,
                    const uint8_t* tint) {
    if (art.pixels.empty() || sw <= 0 || sh <= 0) return;
    const float c = std::cos(angle), s = std::sin(angle);
    const float hw = sw * 0.5f, hh = sh * 0.5f, reach = std::hypot(hw, hh);
    const float cx = x + hw, cy = y + hh;
    for (int py = (int)(cy - reach); py <= (int)(cy + reach); ++py)
        for (int px = (int)(cx - reach); px <= (int)(cx + reach); ++px) {
            // turn the output pixel back into the picture (clockwise rotation on screen = angle)
            const float ox = px + 0.5f - cx, oy = py + 0.5f - cy;
            const float ax = ox * c + oy * s + hw, ay = -ox * s + oy * c + hh;
            const int ix = (int)std::floor(ax), iy = (int)std::floor(ay);
            if (ix < 0 || iy < 0 || ix >= sw || iy >= sh) continue;
            const uint8_t* src = &art.pixels[((size_t)(sy + iy) * art.w + sx + ix) * 4];
            if (tint)
                Blend(px, py, (uint8_t)(src[0] * tint[0] / 255), (uint8_t)(src[1] * tint[1] / 255),
                      (uint8_t)(src[2] * tint[2] / 255), src[3] / 255.f * alpha);
            else
                Blend(px, py, src[0], src[1], src[2], src[3] / 255.f * alpha);
        }
}

void Minimap::Compose(const Vec3& centre, float yaw, const std::vector<Dot>& dots, const std::vector<Marker>& markers,
                      const std::array<Vec3, 4>* view, float time) {
    if (!mArtLoaded) LoadArt();
    mCentre = centre;
    mYaw = yaw;
    mPicture.assign((size_t)kSize * kSize * 4, 0);
    const float half = kSize * 0.5f;
    const float c = std::cos(yaw), s = std::sin(yaw);

    // 1. the city where your men have been: streets grey, buildings black
    for (int y = 0; y < kSize; ++y)
        for (int x = 0; x < kSize; ++x) {
            const float rx = x + 0.5f - half, ry = y + 0.5f - half, d = std::hypot(rx, ry);
            if (d > kMapRadius + 1) continue;
            const float wx = centre.x + (rx * c + ry * s) * kMetresPerPixel;
            const float wz = centre.z + (-rx * s + ry * c) * kMetresPerPixel;
            float shade = 0;
            const int cellX = (int)std::floor(wx / mCellSize), cellZ = (int)std::floor(wz / mCellSize);
            if (cellX >= 0 && cellZ >= 0 && cellX < mCellsX && cellZ < mCellsZ)
                shade = mShades[(size_t)cellZ * mCellsX + cellX] / 255.f * Fog(wx, wz);
            const uint8_t v = (uint8_t)(6 + shade * 190);
            const float edge = std::clamp(kMapRadius + 1 - d, 0.f, 1.f);
            Blend(x, y, v, v, v, edge);
            // the businesses' outlines, smoothed between their pixels as the original's map texture
            const float ix = wx - 0.5f, iz = wz - 0.5f;
            const int x0 = (int)std::floor(ix), z0 = (int)std::floor(iz);
            if (x0 < 0 || z0 < 0 || x0 + 1 >= mInkX || z0 + 1 >= mInkZ) continue;
            float r = 0, g = 0, b = 0, cover = 0;
            for (int k = 0; k < 4; ++k) {
                const uint32_t ink = mInk[(size_t)(z0 + k / 2) * mInkX + x0 + k % 2];
                if (!ink) continue;
                const float w = (k % 2 ? ix - x0 : 1 - ix + x0) * (k / 2 ? iz - z0 : 1 - iz + z0);
                r += w * (ink & 255);
                g += w * (ink >> 8 & 255);
                b += w * (ink >> 16 & 255);
                cover += w;
            }
            if (cover <= 0.01f) continue;
            Blend(x, y, (uint8_t)(r / cover), (uint8_t)(g / cover), (uint8_t)(b / cover), std::min(1.f, cover) * edge * Fog(wx, wz));
        }

    // 2. what the screen shows
    if (view) {
        float px[4], py[4];
        for (int i = 0; i < 4; ++i) ToPixel((*view)[i], px[i], py[i]);
        for (int i = 0; i < 4; ++i) Line(px[i], py[i], px[(i + 1) % 4], py[(i + 1) % 4], 255, 255, 255);
    }

    // 3. people
    for (const Dot& dot : dots) {
        float px, py;
        ToPixel(dot.position, px, py);
        if (std::hypot(px - half, py - half) > kMapRadius - dot.radius) continue;
        Disc(px, py, dot.radius, dot.r, dot.g, dot.b);
    }

    // 4. the boss and the pulsing notices (8 frames of 16 x 16)
    const int frame = (int)(time * 10) % 8;
    std::vector<const Marker*> onRim;   // drawn after the glass, whose dark ring they sit on
    for (const Marker& m : markers) {
        float px, py;
        ToPixel(m.position, px, py);
        const float dx = px - half, dy = py - half, d = std::hypot(dx, dy);
        if (m.kind == MarkerKind::Boss) {
            if (d > kMapRadius - 8) {   // outside: a dot on the rim in his direction
                onRim.push_back(&m);
                continue;
            }
            for (int y = (int)py - 6; y < (int)py + 6; ++y)
                for (int x = (int)px - 6; x < (int)px + 6; ++x) Blend(x, y, m.r, m.g, m.b, 0.85f);
            Stamp(mBoss, 0, 0, mBoss.w, mBoss.h, px - mBoss.w * 0.5f, py - mBoss.h * 0.5f);
            continue;
        }
        if (d > kMapRadius - 8) continue;
        const Rgba& art = m.kind == MarkerKind::Alert ? mAlert : m.kind == MarkerKind::Favor ? mFavor : mProspect;
        Stamp(art, frame * 16, 0, 16, 16, px - 8, py - 8);
    }

    // 5. the rim turns with the camera ("N" points north), the glass on top
    Stamp(mRim, 0, 0, mRim.w, mRim.h, 0, 0, yaw);
    Stamp(mGlass, 0, 0, mGlass.w, mGlass.h, 0, 0);
    for (const Marker* m : onRim) {
        float px, py;
        ToPixel(m->position, px, py);
        const float dx = px - half, dy = py - half, k = kRimRadius / std::max(std::hypot(dx, dy), 1.f);
        const uint8_t colour[3] = {m->r, m->g, m->b};
        Stamp(mBossArrow, 0, 0, mBossArrow.w, mBossArrow.h, half + dx * k - mBossArrow.w * 0.5f,
              half + dy * k - mBossArrow.h * 0.5f, 0, 1, colour);
    }

    if (!mTexture) mTexture = gpu::CreateTexture(gpu::PixelFormat::Rgba8, kSize, kSize, mPicture.data());
    else gpu::UpdateTexture(mTexture, gpu::PixelFormat::Rgba8, kSize, kSize, mPicture.data());
}

}  // namespace reborn
