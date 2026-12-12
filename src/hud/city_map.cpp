// SPDX-License-Identifier: GPL-3.0-or-later
// hud/city_map.cpp - the map of the whole city (see city_map.h)
#include "hud/city_map.h"

#include "render/gpu.h"

#include <algorithm>
#include <cmath>

namespace reborn {

namespace {

constexpr float kMostZoom = 14.f;   // pixels per metre at the closest (a man is a few pixels wide)

}  // namespace

CityMap::~CityMap() { gpu::DeleteTexture(mTexture); }

void CityMap::SetCity(int cellsX, int cellsZ, float cellSize, const std::vector<uint8_t>& shades) {
    mCellsX = cellsX;
    mCellsZ = cellsZ;
    mCellSize = cellSize;
    mShades = shades;
    // small obstacles (lamps, hydrants, benches) are specks on a map of the city: blocked patches of fewer than
    // kSpeck cells become pavement; buildings and walls are far bigger
    constexpr size_t kSpeck = 16;
    std::vector<uint8_t> done(mShades.size(), 0);
    std::vector<int> patch, stack;
    for (int start = 0; start < (int)mShades.size(); ++start) {
        if (mShades[(size_t)start] != 0 || done[(size_t)start]) continue;
        patch.clear();
        stack.assign(1, start);
        done[(size_t)start] = 1;
        while (!stack.empty() && patch.size() <= kSpeck) {
            const int cell = stack.back();
            stack.pop_back();
            patch.push_back(cell);
            const int x = cell % mCellsX, z = cell / mCellsX;
            const int next[4][2] = {{x - 1, z}, {x + 1, z}, {x, z - 1}, {x, z + 1}};
            for (const auto& n : next) {
                if (n[0] < 0 || n[1] < 0 || n[0] >= mCellsX || n[1] >= mCellsZ) continue;
                const size_t i = (size_t)n[1] * mCellsX + n[0];
                if (mShades[i] == 0 && !done[i]) {
                    done[i] = 1;
                    stack.push_back((int)i);
                }
            }
        }
        if (patch.size() < kSpeck && stack.empty())
            for (const int cell : patch) mShades[(size_t)cell] = 235;
    }
    mDirty = true;
}

void CityMap::SetFog(const std::vector<uint8_t>* fog, int fogX, int fogZ, float fogCell, unsigned version) {
    if (fog != mFog || version != mFogVersion) mDirty = true;
    mFog = fog;
    mFogX = fogX;
    mFogZ = fogZ;
    mFogCell = fogCell;
    mFogVersion = version;
}

unsigned CityMap::Texture() {
    if (mDirty && HasCity()) Build();
    return mTexture;
}

void CityMap::Build() {
    mDirty = false;
    mPicture.assign((size_t)mCellsX * mCellsZ * 4, 0);
    // fog of war, bilinear (2.5 m cells over 0.625 m map cells: soft edges)
    const auto seen = [this](float x, float z) {
        if (!mFog || mFogX <= 0 || mFogZ <= 0) return 1.f;
        const float fx = std::clamp(x / mFogCell - 0.5f, 0.f, (float)mFogX - 1.001f);
        const float fz = std::clamp(z / mFogCell - 0.5f, 0.f, (float)mFogZ - 1.001f);
        const int x0 = (int)fx, z0 = (int)fz;
        const int x1 = std::min(x0 + 1, mFogX - 1), z1 = std::min(z0 + 1, mFogZ - 1);
        const float tx = fx - (float)x0, tz = fz - (float)z0;
        const auto at = [this](int cx, int cz) { return (*mFog)[(size_t)cz * mFogX + cx] / 255.f; };
        const float top = at(x0, z0) * (1 - tx) + at(x1, z0) * tx, bottom = at(x0, z1) * (1 - tx) + at(x1, z1) * tx;
        return top * (1 - tz) + bottom * tz;
    };
    for (int z = 0; z < mCellsZ; ++z)
        for (int x = 0; x < mCellsX; ++x) {
            const uint8_t shade = mShades[(size_t)z * mCellsX + x];
            // buildings dark brown-grey, streets asphalt, pavements light stone (the minimap's 0 / 190 / 235)
            float r = 58, g = 54, b = 50;
            if (shade >= 230) r = 156, g = 150, b = 138;
            else if (shade > 0) r = 92, g = 94, b = 100;
            const float s = 0.22f + 0.78f * seen((x + 0.5f) * mCellSize, (z + 0.5f) * mCellSize);   // never seen: dark
            uint8_t* p = &mPicture[((size_t)z * mCellsX + x) * 4];
            p[0] = (uint8_t)(r * s);
            p[1] = (uint8_t)(g * s);
            p[2] = (uint8_t)(b * s);
            p[3] = 255;
        }
    if (mTexture && (mTextureW != mCellsX || mTextureH != mCellsZ)) {
        gpu::DeleteTexture(mTexture);
        mTexture = 0;
    }
    if (!mTexture) {
        mTexture = gpu::CreateTexture(gpu::PixelFormat::Rgba8, mCellsX, mCellsZ, mPicture.data());
        mTextureW = mCellsX;
        mTextureH = mCellsZ;
    } else {
        gpu::UpdateTexture(mTexture, gpu::PixelFormat::Rgba8, mCellsX, mCellsZ, mPicture.data());
    }
}

void CityMap::Fit(const Rect& screen) {
    if (!HasCity() || screen.w <= 0 || screen.h <= 0) return;
    mFitPixelsPerMetre = std::min(screen.w / WidthMetres(), screen.h / DepthMetres()) * 0.96f;
    mPixelsPerMetre = mFitPixelsPerMetre;
    mCentre = Vec3(WidthMetres() * 0.5f, 0, DepthMetres() * 0.5f);
}

void CityMap::ZoomAt(float factor, float screenX, float screenY, const Rect& screen) {
    const Vec3 before = ToWorld(screenX, screenY, screen);
    mPixelsPerMetre = std::clamp(mPixelsPerMetre * factor, mFitPixelsPerMetre, std::max(mFitPixelsPerMetre, kMostZoom));
    const Vec3 after = ToWorld(screenX, screenY, screen);
    mCentre.x += before.x - after.x;   // the point under the mouse stays under it
    mCentre.z += before.z - after.z;
    Pan(0, 0);
}

void CityMap::Pan(float dxPixels, float dyPixels) {
    mCentre.x -= dxPixels / mPixelsPerMetre;
    mCentre.z -= dyPixels / mPixelsPerMetre;
    mCentre.x = std::clamp(mCentre.x, 0.f, WidthMetres());   // the middle of the screen stays over the city
    mCentre.z = std::clamp(mCentre.z, 0.f, DepthMetres());
}

CityMap::Rect CityMap::PictureRect(const Rect& screen) const {
    float x = 0, y = 0;
    ToScreen(Vec3(0, 0, 0), screen, x, y);
    return {x, y, WidthMetres() * mPixelsPerMetre, DepthMetres() * mPixelsPerMetre};
}

void CityMap::ToScreen(const Vec3& world, const Rect& screen, float& x, float& y) const {
    x = screen.x + screen.w * 0.5f + (world.x - mCentre.x) * mPixelsPerMetre;
    y = screen.y + screen.h * 0.5f + (world.z - mCentre.z) * mPixelsPerMetre;
}

Vec3 CityMap::ToWorld(float x, float y, const Rect& screen) const {
    return Vec3(mCentre.x + (x - screen.x - screen.w * 0.5f) / mPixelsPerMetre, 0,
                mCentre.z + (y - screen.y - screen.h * 0.5f) / mPixelsPerMetre);
}

}  // namespace reborn
