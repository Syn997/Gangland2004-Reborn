// SPDX-License-Identifier: GPL-3.0-or-later
// game/city/building_visibility.cpp - see building_visibility.h
#include "game/city/building_visibility.h"

#include "core/log.h"
#include "core/vfs.h"
#include "formats/mmo_model.h"
#include "game/city/building_cost_map.h"
#include "game/city/level.h"
#include "render/scene/camera.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace reborn {

namespace {

// values from the original's building pass
constexpr float kFarCamera = 18.f;       // a camera at least this far from its target ...
constexpr float kPullTowardsCamera = 4.f;   // ... cuts in front of a point this much closer to it
constexpr float kNearCameraPoint = 14.f;    // closer cameras cut in front of a point this far ahead
constexpr int kBareFloorCells = 4;           // a cost map with no more free cells than this: a room nobody enters
constexpr float kRoomMargin = 0.3f;         // a unit in the doorway already counts as inside
// Reborn: what is in the way of the view. The original only cuts by the line above (its camera is fixed at 30 m);
// with Reborn's free camera a building beside the target can still cover the lower screen and your men. Rays from
// the eye to the ground under the lower half of the screen and to every unit of yours find the buildings that
// stand in the way; those are cut too. (Milestone Q.2: the ground rays only when the camera is turned away from the
// original's view - there the original's line is all it cuts by, and the rays cut the houses beside the safehouse
// that the original keeps whole, the GIRLS sign with them.)
constexpr float kBlockBottom = 1.0f, kBlockTop = 40.f;   // heights of a building's box that can block
constexpr float kRayAspect = 1.8f;                      // covers wide screens
constexpr float kDefaultTop = 10.f;                     // a building whose height the renderer did not give
constexpr float kOriginalYaw = -kPi * 0.5f;             // the original's view (along +X, app.cpp kOriginalStartYaw)
constexpr float kOriginalYawSlack = 0.2f;               // radians: still the original's view

/// Does the segment from a to b pass through the box (slab test)?
bool SegmentHitsBox(const Vec3& a, const Vec3& b, const float lo[3], const float hi[3]) {
    float t0 = 0, t1 = 1;
    const float from[3] = {a.x, a.y, a.z}, d[3] = {b.x - a.x, b.y - a.y, b.z - a.z};
    for (int i = 0; i < 3; ++i) {
        if (std::fabs(d[i]) < 1e-6f) {
            if (from[i] < lo[i] || from[i] > hi[i]) return false;
            continue;
        }
        float n = (lo[i] - from[i]) / d[i], f = (hi[i] - from[i]) / d[i];
        if (n > f) std::swap(n, f);
        t0 = std::max(t0, n);
        t1 = std::min(t1, f);
        if (t0 > t1) return false;
    }
    return true;
}

}  // namespace

void BuildingVisibility::Init(const Level& level) {
    const std::vector<LevelBuilding>& buildings = level.Buildings();
    mRooms.assign(buildings.size(), Room{});
    mViews.assign(buildings.size(), BuildingView::Closed);

    // the room box in model space, once per model
    struct Box {
        bool valid = false;
        bool lid = false;
        float minX = 0, maxX = 0, minZ = 0, maxZ = 0;
    };
    std::unordered_map<std::string, Box> boxes;
    for (size_t i = 0; i < buildings.size(); ++i) {
        const LevelBuilding& b = buildings[i];
        mRooms[i].centre = b.centre;
        const float halfX = b.tilesX * kTileSize * 0.5f, halfZ = b.tilesZ * kTileSize * 0.5f;
        mRooms[i].footMinX = b.centre.x - halfX;
        mRooms[i].footMaxX = b.centre.x + halfX;
        mRooms[i].footMinZ = b.centre.z - halfZ;
        mRooms[i].footMaxZ = b.centre.z + halfZ;
        auto it = boxes.find(b.model);
        if (it == boxes.end()) {
            Box box;
            std::vector<uint8_t> bytes;
            MmoModel model;
            if (GetVfs().Read(b.model, bytes) && model.Parse(bytes.data(), bytes.size())) {
                const bool lid = model.FindLayer("ceiling") != nullptr;
                const MmoLayer* room = model.FindLayer("inside physics");
                if (!room) room = model.FindLayer("inside");
                if (room && !room->vertices.empty()) {
                    box = {true, lid, 1e9f, -1e9f, 1e9f, -1e9f};
                    for (const MmoVertex& v : room->vertices) {
                        box.minX = std::min(box.minX, v.pos[0]);
                        box.maxX = std::max(box.maxX, v.pos[0]);
                        box.minZ = std::min(box.minZ, v.pos[2]);
                        box.maxZ = std::max(box.maxZ, v.pos[2]);
                    }
                }
                box.lid = lid;
            }
            it = boxes.emplace(b.model, box).first;
        }
        mRooms[i].partner = level.BuildingPartner((int)i);
        const Box& box = it->second;
        BuildingCostMap costMap;
        if (box.lid && costMap.Load(b)) {
            int floor = 0;
            for (int row = 0; row < costMap.Rows(); ++row)
                for (int column = 0; column < costMap.Columns(); ++column) floor += costMap.Walkable(column, row) ? 1 : 0;
            mRooms[i].nobodyEnters = floor <= kBareFloorCells;
        }
        if (!box.valid) continue;
        // model box -> world box (the buildings are turned in quarter steps, so it stays a box)
        const Vec3 a = b.world.TransformPoint(Vec3(box.minX, 0, box.minZ));
        const Vec3 c = b.world.TransformPoint(Vec3(box.maxX, 0, box.maxZ));
        Room& r = mRooms[i];
        r.hasRoom = true;
        r.minX = std::min(a.x, c.x) - kRoomMargin;
        r.maxX = std::max(a.x, c.x) + kRoomMargin;
        r.minZ = std::min(a.z, c.z) - kRoomMargin;
        r.maxZ = std::max(a.z, c.z) + kRoomMargin;
    }
    const long withRoom = (long)std::count_if(mRooms.begin(), mRooms.end(), [](const Room& r) { return r.hasRoom; });
    const long bare = (long)std::count_if(mRooms.begin(), mRooms.end(), [](const Room& r) { return r.nobodyEnters; });
    LogInfo("BuildingVisibility: %zu buildings, %ld with a room, %ld nobody can enter", mRooms.size(), withRoom, bare);
}

void BuildingVisibility::SetCursor(bool valid, const Vec3& origin, const Vec3& direction, double seconds) {
    mCursorValid = valid;
    mCursorOrigin = origin;
    mCursorDirection = direction;
    mCursorTime = seconds;
}

// The nearest building whose box (its tiles, from the ground to its top) the cursor's ray passes through.
int BuildingVisibility::BuildingUnderCursor() const {
    if (!mCursorValid) return -1;
    const Vec3 end = mCursorOrigin + mCursorDirection * 2000.f;
    int best = -1;
    float bestDistance = 1e30f;
    for (size_t i = 0; i < mRooms.size(); ++i) {
        const Room& r = mRooms[i];
        if (r.footMaxX <= r.footMinX) continue;
        const float top = i < mTops.size() && mTops[i] > 0.5f ? mTops[i] : kDefaultTop;
        const float lo[3] = {r.footMinX, -0.5f, r.footMinZ}, hi[3] = {r.footMaxX, top, r.footMaxZ};
        if (!SegmentHitsBox(mCursorOrigin, end, lo, hi)) continue;
        const Vec3 centre((r.footMinX + r.footMaxX) * 0.5f, top * 0.5f, (r.footMinZ + r.footMaxZ) * 0.5f);
        const float distance = Length(centre - mCursorOrigin);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = (int)i;
        }
    }
    return best;
}

int BuildingVisibility::Pick(const Vec3& origin, const Vec3& direction) const {
    const Vec3 end = origin + direction * 2000.f;
    const float from[3] = {origin.x, origin.y, origin.z}, d[3] = {end.x - origin.x, end.y - origin.y, end.z - origin.z};
    int best = -1;
    float bestT = 1e30f;
    for (size_t i = 0; i < mRooms.size(); ++i) {
        const Room& r = mRooms[i];
        if (r.footMaxX <= r.footMinX) continue;
        float top = i < mTops.size() && mTops[i] > 0.5f ? mTops[i] : kDefaultTop;
        if (i < mViews.size() && mViews[i] != BuildingView::Closed) top = std::min(top, kGroundFloorTop);
        const float lo[3] = {r.footMinX, -0.5f, r.footMinZ}, hi[3] = {r.footMaxX, top, r.footMaxZ};
        float t0 = 0, t1 = 1;   // where the segment enters and leaves the box
        bool hit = true;
        for (int k = 0; k < 3 && hit; ++k) {
            if (std::fabs(d[k]) < 1e-6f) {
                hit = from[k] >= lo[k] && from[k] <= hi[k];
                continue;
            }
            float n = (lo[k] - from[k]) / d[k], f = (hi[k] - from[k]) / d[k];
            if (n > f) std::swap(n, f);
            t0 = std::max(t0, n);
            t1 = std::min(t1, f);
            hit = t0 <= t1;
        }
        if (hit && t0 < bestT) {
            bestT = t0;
            best = (int)i;
        }
    }
    return best;
}

int BuildingVisibility::BuildingAt(const Vec3& p) const {
    for (size_t i = 0; i < mRooms.size(); ++i) {
        const Room& r = mRooms[i];
        if (r.hasRoom && p.x >= r.minX && p.x <= r.maxX && p.z >= r.minZ && p.z <= r.maxZ) return (int)i;
    }
    return -1;
}

void BuildingVisibility::Update(const RtsCamera& camera, const std::vector<Vec3>& viewers, bool cutAway,
                                const std::vector<int>& shownRooms) {
    std::fill(mViews.begin(), mViews.end(), BuildingView::Closed);
    if (cutAway) {
        // the cutting point: the camera's ground target pulled towards the camera
        const Vec3 eye = camera.Eye();
        Vec3 toTarget(camera.target.x - eye.x, 0, camera.target.z - eye.z);
        const float length = std::sqrt(toTarget.x * toTarget.x + toTarget.z * toTarget.z);
        if (length > 0.001f) {
            const Vec3 direction(toTarget.x / length, 0, toTarget.z / length);
            const Vec3 cut = length >= kFarCamera
                                 ? Vec3(camera.target.x - direction.x * kPullTowardsCamera, 0,
                                        camera.target.z - direction.z * kPullTowardsCamera)
                                 : Vec3(eye.x + direction.x * kNearCameraPoint, 0, eye.z + direction.z * kNearCameraPoint);
            // everything that lies wholly on the camera's side of the line through `cut`: milestone Q.2, the original
            // (0x533f1d - 0x533ff9) tests a corner of the building's tiles (its anchor + size - 1), not the centre -
            // from its view the far one, so a long building reaching past the line stays whole (chapter 1: the
            // houses beside the safehouse, the GIRLS sign). Reborn takes the corner farthest along the view, whatever
            // way the camera turns.
            for (size_t i = 0; i < mRooms.size(); ++i) {
                const Room& r = mRooms[i];
                const Vec3 c = r.footMaxX > r.footMinX
                                   ? Vec3(direction.x > 0 ? r.footMaxX : r.footMinX, 0, direction.z > 0 ? r.footMaxZ : r.footMinZ)
                                   : r.centre;
                const float side = -(direction.x * (c.x - cut.x) + direction.z * (c.z - cut.z));
                // only cut down to the ground floor and its lid, as the original (open only with one of your men inside)
                if (side > 0) mViews[i] = BuildingView::CutAway;
            }
        }
    }
    if (cutAway) {
        // whatever stands between the eye and the lower half of the screen, or one of your men
        const Vec3 eye = camera.Eye();
        const Vec3 forward = Normalize(camera.target - eye);
        const Vec3 right = Normalize(Cross(forward, Vec3(0, 1, 0)));
        const Vec3 up = Cross(right, forward);
        const float tanHalf = std::tan(camera.ViewFov() * 0.5f);
        std::vector<Vec3> ends;
        const float turned = std::fabs(std::remainder(camera.yaw - kOriginalYaw, 2.f * kPi));
        if (turned > kOriginalYawSlack) {
            for (float sy : {-1.f, -0.66f, -0.33f, 0.f})
                for (float sx : {-1.f, -0.5f, 0.f, 0.5f, 1.f}) {
                    const Vec3 dir = forward + right * (sx * tanHalf * kRayAspect) + up * (sy * tanHalf);
                    if (dir.y >= -0.01f) continue;
                    ends.push_back(eye + dir * (-eye.y / dir.y));   // where it meets the ground
                }
        }
        for (const Vec3& p : viewers) ends.push_back(p + Vec3(0, 1.f, 0));   // a man's chest
        for (size_t i = 0; i < mRooms.size(); ++i) {
            const Room& r = mRooms[i];
            if (mViews[i] != BuildingView::Closed || r.footMaxX <= r.footMinX) continue;
            const float lo[3] = {r.footMinX, kBlockBottom, r.footMinZ}, hi[3] = {r.footMaxX, kBlockTop, r.footMaxZ};
            for (const Vec3& end : ends)
                if (SegmentHitsBox(eye, end, lo, hi)) {
                    mViews[i] = BuildingView::CutAway;
                    break;
                }
        }
    }
    // the building under the cursor (milestone G.4), once pointed at long enough
    const int hovered = BuildingUnderCursor();
    if (hovered != mHovered) {
        mHovered = hovered;
        mHoverSince = mCursorTime;
    }
    mHoverOpen = hovered >= 0 && mCursorTime - mHoverSince >= kHoverDelay;
    if (mHoverOpen) mViews[hovered] = std::max(mViews[hovered], BuildingView::CutAway);
    for (const Vec3& p : viewers) {
        const int building = BuildingAt(p);
        if (building >= 0) mViews[building] = BuildingView::Open;
    }
    for (int building : shownRooms)
        if (building >= 0 && building < (int)mViews.size()) mViews[building] = BuildingView::Open;
    // both halves of a business take the "most open" state of the two (Open > CutAway > Closed)
    for (size_t i = 0; i < mRooms.size(); ++i) {
        const int partner = mRooms[i].partner;
        if (partner < 0 || partner < (int)i) continue;
        const BuildingView shared = std::max(mViews[i], mViews[partner]);
        mViews[i] = mViews[partner] = shared;
    }
    for (size_t i = 0; i < mRooms.size(); ++i)   // ... but an empty shell keeps its lid
        if (mRooms[i].nobodyEnters && mViews[i] == BuildingView::Open) mViews[i] = BuildingView::CutAway;
}

}  // namespace reborn
