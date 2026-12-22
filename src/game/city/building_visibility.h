// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/city/building_visibility.h - Which buildings are shown closed, cut away or open (like the original)
// =====================================================================================================
//  Rebuilt from the original game's per-frame building pass (the function the city's draw calls with
//  the visible tile rectangle and the camera; see docs/formats.md, "Buildings: cut-away and interiors"):
//
//  * Open      a building one of your units can see into, which in practice means one standing in it;
//              and (milestone Q.2) the player's own opened businesses, as the original shows its safehouse.
//              Upper floors, roof and ceiling are hidden, the interior (furniture included) is shown.
//  * CutAway   a building between the camera and the point it looks at: the original moves that
//              point 4 m towards the camera (or uses a point 14 m in front of a camera closer than
//              18 m) and cuts every building wholly on the camera's side of it (milestone Q.2: its footprint
//              corner farthest along the view, as the original's corner test). Only the
//              ground floor is drawn, closed by its "ceiling" lid, so the street behind stays visible.
//              As in the original, a building stays CutAway (closed by its lid) after your men have left it; it is
//              Open only while one of them is inside. (Campaign review 2.4: Reborn's former rule that showed a
//              building your units had been inside ("explored") as Open from then on is gone - the user's request.)
//  * Closed    everything else: the complete building.
//
//  * Under the cursor (Reborn, milestone G.4, the user's request; the original's pass in gangland.exe 0x533af0 has
//              no mouse rule): a building the cursor has pointed at for kHoverDelay is cut like one in the way
//              (CutAway; Open only with one of your men inside). The pointing test uses the building's full height, so it stays
//              cut while the cursor is over where the building stands, even over the street seen through it.
//
//  A two-part business (a "_front" and a "_back" model, e.g. the 2x4 safehouse or a restaurant with its
//  speak-easy) is one building in the original: both halves always share the state of either. Except (Reborn, the
//  user's request) a half nobody can enter - the back of the trashy and the nice apartments and the "empty back" of
//  some shops: a bare shell in the game's data. It is never Open, only CutAway: its lid stays on.
//
// =====================================================================================================
#pragma once

#include "core/math_types.h"
#include "render/scene/scene_types.h"

#include <vector>

namespace reborn {

class Level;
struct RtsCamera;

class BuildingVisibility {
public:
    /// Reads the room of every building of the level (its "inside physics" box).
    void Init(const Level& level);

    /// `viewers`: where your units are; the building each one stands in is opened.
    /// `cutAway`: the camera cut-away (a setting; the original always does it).
    /// `shownRooms`: buildings shown open anyway (milestone Q.2: the player's own opened businesses, as the original).
    void Update(const RtsCamera& camera, const std::vector<Vec3>& viewers, bool cutAway,
                const std::vector<int>& shownRooms = {});

    /// The view ray under the mouse cursor (milestone G.4); `valid` false when there is none (menus, cursor
    /// outside the window). `seconds`: a running clock. Applied by the next Update.
    void SetCursor(bool valid, const Vec3& origin, const Vec3& direction, double seconds);
    /// The top of every building in the world (metres; Renderer::BuildingTops), for the cursor test.
    void SetHeights(const std::vector<float>& tops) { mTops = tops; }
    /// Milestone P.2: the building a view ray hits first, as the buildings are drawn now - a closed one up to its
    /// top, a cut-away or open one up to its ground floor (kGroundFloorTop) - or -1 (the ray hits the street).
    int Pick(const Vec3& origin, const Vec3& direction) const;
    static constexpr float kGroundFloorTop = 3.f;   // the ground floor walls of a cut or open building
    /// The building the cursor points at (after the delay), or -1.
    int Hovered() const { return mHoverOpen ? mHovered : -1; }
    static constexpr double kHoverDelay = 0.25;   // seconds, so sweeping the mouse over the city does not flicker

    const std::vector<BuildingView>& Views() const { return mViews; }
    /// The building whose room contains `point`, or -1.
    int BuildingAt(const Vec3& point) const;

private:
    struct Room {
        Vec3 centre;                         // footprint centre
        float minX = 0, maxX = 0, minZ = 0, maxZ = 0;   // world-space box of the room
        bool hasRoom = false;
        bool nobodyEnters = false;           // no floor to walk on in its cost map: an empty shell behind the front
        float footMinX = 0, footMaxX = 0, footMinZ = 0, footMaxZ = 0;   // the building's tiles (what can block)
        int partner = -1;   // the other half of a two-part business (front + back share one state)
    };
    std::vector<Room> mRooms;
    std::vector<BuildingView> mViews;
    std::vector<float> mTops;
    bool mCursorValid = false;
    Vec3 mCursorOrigin, mCursorDirection;
    double mCursorTime = 0;
    int mHovered = -1;
    double mHoverSince = 0;
    bool mHoverOpen = false;
    int BuildingUnderCursor() const;
};

}  // namespace reborn
