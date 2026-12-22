// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  hud/minimap.h - The round minimap in the top right corner, like the original's
// =====================================================================================================
//  The original (gangland.exe Minimap::UpdateBuildingTexture / UpdateFOWTexture / UpdateCharacterTexture,
//  data/user_interface/minimap/) shows a disc of the city around the camera:
//
//      the city        streets and pavements grey, buildings black - only where your men have been (fog of war,
//                      soft edges)
//      businesses      a 1 m outline each (Minimap::UpdateBuildings 0x462e50): grey, in the owner's colour, dashed in
//                      the colour of the family that extorts it (SetOutlines)
//      your men        green dots; other people small white dots; enemies near your men red
//      the boss        a red square with the cross-hair (boss_marker.png); outside the disc an arrow on the rim
//                      (boss_marker_arrow.png)
//      alerts          pulsing rings: alert.png (red, attacks), favor.png (blue), prospect_notice.png (green,
//                      the job's target buildings) - 8 frames of 16 x 16 in a row
//      the camera      a white outline of what the screen shows
//      rim             minimap_bottom.png (the ring with "N" and four arrows) turns with the camera so that "N"
//                      points north; the map turns with it (what is ahead on screen is up)
//      glass           minimap.png on top
//
//  Reborn composes the whole 256 x 256 picture on the CPU every frame (a few hundred thousand simple
//  operations) and uploads it as one texture; the HUD draws it in its "Minimap" box.
//
//      mMinimap.SetMap(cellsX, cellsZ, cellSize, shades);         // once per level (and when buildings open)
//      mMinimap.Reveal(unit.position, 22);                        // the fog of war lifts around your men
//      mMinimap.Compose(camera.target, camera.yaw, dots, markers, view, time);
//      state.minimapTexture = mMinimap.Texture();
// =====================================================================================================
#pragma once

#include "core/math_types.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace reborn {

class Minimap {
public:
    static constexpr int kSize = 256;            // picture size (the original's minimap.png)
    static constexpr float kMapRadius = 95.f;    // pixels of map inside the glass (a 190 x 190 window at 33, 33)
    // gangland.exe 0x461100 / 0x4644d0: the map texture has 1 px per metre (5 per tile) and the 190 px disc shows
    // 128 of them
    static constexpr float kMetresPerPixel = 128.f / 190.f;
    static constexpr float kFogCell = 2.5f;      // metres per fog of war cell

    struct Dot {
        Vec3 position;
        uint8_t r, g, b;
        float radius;   // pixels
    };
    /// The outline of a business on the map (metres, along the axes).
    struct Outline {
        int x0 = 0, z0 = 0, x1 = 0, z1 = 0;
        uint8_t r = 0x9b, g = 0x9b, b = 0x9b;   // 0x9b9b9b: free, or a rival's you do not see
        bool dashed = false;                    // extorted: 3 m on, 3 m off
        bool operator==(const Outline& o) const {
            return x0 == o.x0 && z0 == o.z0 && x1 == o.x1 && z1 == o.z1 && r == o.r && g == o.g && b == o.b && dashed == o.dashed;
        }
    };
    enum class MarkerKind { Boss, Alert, Favor, Prospect };
    struct Marker {
        Vec3 position;
        MarkerKind kind;
        /// Boss (a family's home): the family's colour, for the square under the marker and the rim arrow; the
        /// original tints both with the player's colour (0x464bbd / 0x464c18).
        uint8_t r = 194, g = 2, b = 2;
        int family = -1;   // Boss: whose home (the city map has its own colours)
    };
    /// The original's player colours (gangland.exe 0x699968, eight of them): a player gets the colour index of his
    /// slot, else the first one no other player has (0x5bacea; Family+0x10C index, +0x110 the colour). The minimap
    /// tints a family's home with it (0x464b07).
    static void PlayerColour(int colourIndex, uint8_t& r, uint8_t& g, uint8_t& b);

    Minimap() = default;
    ~Minimap();
    Minimap(const Minimap&) = delete;
    Minimap& operator=(const Minimap&) = delete;

    /// The city: one grey value per walk cell (0 = blocked: buildings, walls), x along +X, rows along +Z.
    void SetMap(int cellsX, int cellsZ, float cellSize, std::vector<uint8_t> shades);
    bool HasMap() const { return mCellsX > 0; }
    /// The businesses' outlines, later ones over earlier ones (drawn anew only when they changed).
    void SetOutlines(std::vector<Outline> outlines);
    /// Lifts the fog of war around a point (soft edge).
    void Reveal(const Vec3& position, float radius);
    void ClearFog();
    /// No fog of war: everything counts as explored (what your men saw is still kept, and saved).
    void ShowAll(bool on) { mShowAll = on; }
    /// 0 = never seen, 1 = explored.
    float Explored(const Vec3& position) const { return Fog(position.x, position.z); }
    // the fog of war itself: one byte per kFogCell square (0 = never seen .. 255 = explored), rows along +Z; the
    // city view darkens what was never seen with it (Renderer::SetExploration). The version grows with every change.
    const std::vector<uint8_t>& FogCells() const { return mFog; }
    int FogWidth() const { return mFogX; }
    int FogHeight() const { return mFogZ; }
    unsigned FogVersion() const { return mFogVersion; }
    /// The explored parts as text for saved games (16 levels, run-length coded) and back.
    std::string SaveFog() const;
    void LoadFog(const std::string& text);

    /// Draws the picture for this frame (camera target and yaw, see render/scene/camera.h). `view`: the corners of what
    /// the screen shows on the ground (may be null).
    void Compose(const Vec3& centre, float yaw, const std::vector<Dot>& dots, const std::vector<Marker>& markers,
                 const std::array<Vec3, 4>* view, float time);
    /// The GL texture of the last Compose (0 before).
    unsigned Texture() const { return mTexture; }
    /// A point of the picture (0..1, as drawn by the HUD) -> the world point under it; false outside the map disc.
    bool ToWorld(float u, float v, Vec3& world) const;

private:
    struct Rgba {
        std::vector<uint8_t> pixels;
        int w = 0, h = 0;
    };
    void LoadArt();
    /// World -> picture pixel (centre of the disc = camera target).
    void ToPixel(const Vec3& world, float& px, float& py) const;
    float Fog(float x, float z) const;   // 0 = unexplored, 1 = explored (bilinear)
    void Blend(int x, int y, uint8_t r, uint8_t g, uint8_t b, float a);
    void Disc(float cx, float cy, float radius, uint8_t r, uint8_t g, uint8_t b);
    void Line(float x0, float y0, float x1, float y1, uint8_t r, uint8_t g, uint8_t b);
    /// Draws (part of) a picture with its top left at (x, y), rotated by `angle` around its centre.
    void Stamp(const Rgba& art, int sx, int sy, int sw, int sh, float x, float y, float angle = 0, float alpha = 1,
               const uint8_t* tint = nullptr);   // tint: r, g, b multiplied in

    int mCellsX = 0, mCellsZ = 0;
    float mCellSize = 1;
    std::vector<uint8_t> mShades;
    std::vector<Outline> mOutlines;
    int mInkX = 0, mInkZ = 0;
    std::vector<uint32_t> mInk;   // the outlines, a pixel a metre: 0xffbbggrr, 0 = none
    int mFogX = 0, mFogZ = 0;
    std::vector<uint8_t> mFog;
    unsigned mFogVersion = 0;
    bool mShowAll = false;

    bool mArtLoaded = false;
    Rgba mGlass, mRim, mBoss, mBossArrow, mAlert, mFavor, mProspect;

    std::vector<uint8_t> mPicture;   // kSize² RGBA
    unsigned mTexture = 0;
    Vec3 mCentre;
    float mYaw = 0;
};

}  // namespace reborn
