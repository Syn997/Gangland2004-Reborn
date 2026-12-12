// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  hud/city_map.h - The map of the whole city (milestone T.1, key M)
// =====================================================================================================
//  The minimap's city (one grey value per walk cell: streets, pavements, buildings) and its fog of war make one
//  picture of the whole level, north up as the minimap at yaw 0 (x to the right, z down the screen). It is
//  rebuilt only when the fog changes. CityMap keeps the view (zoom and pan) and converts between the world and the
//  screen; the game mode draws the picture and its markers through the Ui:
//
//      map.SetCity(cellsX, cellsZ, cellSize, shades);            // as Minimap::SetMap
//      map.SetFog(&fog, fogX, fogZ, Minimap::kFogCell, version);
//      map.Fit(screen);                                           // opening: the whole city on screen
//      map.ZoomAt(1.25f, mouseX, mouseY, screen);  map.Pan(dx, dy);
//      ui.Draw(image of map.Texture(), map.PictureRect(screen) ...);
// =====================================================================================================
#pragma once

#include "core/math_types.h"

#include <cstdint>
#include <vector>

namespace reborn {

class CityMap {
public:
    struct Rect {
        float x = 0, y = 0, w = 0, h = 0;   // screen pixels
    };

    CityMap() = default;
    ~CityMap();
    CityMap(const CityMap&) = delete;
    CityMap& operator=(const CityMap&) = delete;

    void SetCity(int cellsX, int cellsZ, float cellSize, const std::vector<uint8_t>& shades);
    /// The fog of war (0 never seen .. 255 explored, one byte per fogCell square); null: everything is seen.
    void SetFog(const std::vector<uint8_t>* fog, int fogX, int fogZ, float fogCell, unsigned version);
    bool HasCity() const { return mCellsX > 0; }
    float WidthMetres() const { return mCellsX * mCellSize; }
    float DepthMetres() const { return mCellsZ * mCellSize; }

    /// The picture (a GPU texture), rebuilt first if the city or the fog changed.
    unsigned Texture();

    // --- the view: `screen` is the area the map is drawn in
    void Fit(const Rect& screen);
    void ZoomAt(float factor, float screenX, float screenY, const Rect& screen);
    void Pan(float dxPixels, float dyPixels);
    void CentreOn(const Vec3& world) { mCentre = world; }
    float PixelsPerMetre() const { return mPixelsPerMetre; }
    Rect PictureRect(const Rect& screen) const;   // where the whole picture lands (may reach past the screen)
    void ToScreen(const Vec3& world, const Rect& screen, float& x, float& y) const;
    Vec3 ToWorld(float x, float y, const Rect& screen) const;

private:
    void Build();

    int mCellsX = 0, mCellsZ = 0;
    float mCellSize = 1;
    std::vector<uint8_t> mShades;
    const std::vector<uint8_t>* mFog = nullptr;
    int mFogX = 0, mFogZ = 0;
    float mFogCell = 1;
    unsigned mFogVersion = 0;
    bool mDirty = true;

    std::vector<uint8_t> mPicture;   // RGBA, mCellsX x mCellsZ
    unsigned mTexture = 0;
    int mTextureW = 0, mTextureH = 0;

    Vec3 mCentre;                    // the world point in the middle of the screen
    float mPixelsPerMetre = 2;
    float mFitPixelsPerMetre = 2;    // the whole city on screen (the furthest one can zoom out)
};

}  // namespace reborn
