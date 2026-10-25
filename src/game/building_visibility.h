// =====================================================================================================
//  game/building_visibility.h - Which buildings are shown closed, cut away or open (like the original)
// =====================================================================================================
//  Rebuilt from the original game's per-frame building pass (the function the city's draw calls with
//  the visible tile rectangle and the camera; see docs/formats.md, "Buildings: cut-away and interiors"):
//
//  * Open      a building one of your units can see into, which in practice means one standing in it.
//              Upper floors, roof and ceiling are hidden, the interior (furniture included) is shown.
//  * CutAway   a building between the camera and the point it looks at: the original moves that
//              point 4 m towards the camera (or uses a point 14 m in front of a camera closer than
//              18 m) and cuts every building whose centre lies on the camera's side of it. Only the
//              ground floor is drawn, closed by its "ceiling" lid, so the street behind stays visible.
//  * Closed    everything else: the complete building.
//
//  A two-part business (a "_front" and a "_back" model, e.g. the 2x4 safehouse or a restaurant with its
//  speak-easy) is one building in the original: both halves always share the state of either.
//
//  The original only cuts buildings the player has explored (its fog of war); Reborn has no fog of
//  war yet, so every building counts as explored.
// =====================================================================================================
#pragma once

#include "core/math_types.h"
#include "render/scene_types.h"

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
    void Update(const RtsCamera& camera, const std::vector<Vec3>& viewers, bool cutAway);

    const std::vector<BuildingView>& Views() const { return mViews; }
    /// The building whose room contains `point`, or -1.
    int BuildingAt(const Vec3& point) const;

private:
    struct Room {
        Vec3 centre;                         // footprint centre
        float minX = 0, maxX = 0, minZ = 0, maxZ = 0;   // world-space box of the room
        bool hasRoom = false;
        int partner = -1;   // the other half of a two-part business (front + back share one state)
    };
    std::vector<Room> mRooms;
    std::vector<BuildingView> mViews;
};

}  // namespace reborn
