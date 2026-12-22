// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  modes/tactical/tactical_crowd.cpp - The people in the streets follow the day during play (milestone W.2b)
// =====================================================================================================
//  From gangland.exe (World's tick 0x5bc0a0, every 64 ms of game time):
//      target      [Logic] NumCivilians x the day curve of the hour (0x5bdc90: 50, 75, 95, 100, 75, 65 % for the six
//                  4-hour slots, TacticalMode::DayCurvePercent) x 0.01 - the same as at the start (StreetPeople)
//      one more    with the chance (target - count) / count a tick one more person comes (ActivateCivilian 0x5bb5e0,
//                  the start's mix: 80 % prospects with a hidden type picked for his spot, 0x497600 within 50 m)
//                  at a queued spot (World +0x64: where an earlier one went in), else a random one
//      one less    a civilian or prospect too many (0x48fa2f) walks into the nearest building with the chance
//                  (count - target) / count and is gone (+0x1cc); his door goes into the queue
//  Reborn's choices:
//      * only where W.2a's prospects are (economy and recruiting) and the day curve is (the original's maps)
//      * the crowd: the townspeople and prospects spawned at the start or here, alive, on foot - customers inside and
//        the men at the tables count too (the original counts its civilians wherever they are; left out, the crowd
//        would grow by a hundred at once at the start of chapter 1), but they are never sent away. Not counted: the
//        dynasty's beauties, cops, newspaper boys, muscle, workers, collectors, the men they became, the favour's man
//        on his way; the target loses the beauties' 7.4 % share (the start spawns the street people the same way)
//      * the beauties keep the number they had at the start: a new person is a prospect with 80 / 92.6 %, else
//        a townsman of the scenario's civilian types (the start's mix without the beauties)
//      * "one less" is tried once a tick for the whole crowd: one person, picked at random among the free ones,
//        per success; those on their way in count as gone already (no overshoot while they walk)
//      * a free person: nobody's target, not fleeing, unhurt, not attacked before, not bribed, no contract on him,
//        not in a hire dialog, his info window or a test, not stationary (a customer, at a table, called as a
//        worker or collector, the favour's man). Who stops being free on his
//        way (called, attacked, scared ...) stays in the city
//      * the queue of doors: the last 16; a new person comes out of the oldest. Else a random pavement spot the
//        camera does not show (40 tries), else any pavement spot
//      * "the nearest building": the nearest door (Level::BuildingEntrance) of any building of the map; he is
//        gone within 1.5 m of it; not there after 90 s, he gives up and stays
// =====================================================================================================
#include "modes/tactical/tactical_mode.h"
#include "modes/tactical/tactical_internal.h"

#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/campaign/scenario.h"
#include "game/city/level.h"
#include "game/navigation/nav_grid.h"
#include "render/scene/camera.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace reborn {

using namespace tactical;

namespace {

constexpr float kTick = 0.064f;              // the original's world tick: 64 ms
constexpr int kMaxTicksPerUpdate = 8;        // Reborn: a long frame does not run a burst of ticks
constexpr float kProspectComes = 0.5f;       // Reborn: a newcomer is a prospect while the street has too few
constexpr size_t kDoorQueue = 16;            // Reborn: the doors kept
constexpr float kAtDoor = 1.5f;              // Reborn: he is in
constexpr float kLeaveSeconds = 90.f;        // Reborn: not in by then, he stays

/// True if the camera shows the ground point (a person 1 m up there), with a small margin.
bool OnScreen(const GameContext& ctx, const Vec3& p) {
    int w = 0, h = 0;
    SDL_GetWindowSize(ctx.window, &w, &h);
    const float aspect = w > 0 && h > 0 ? (float)w / (float)h : 16.f / 9.f;
    const Mat4 vp = ctx.camera.Projection(aspect) * ctx.camera.View();
    const Vec3 q(p.x, p.y + 1.f, p.z);
    const float* m = vp.m;
    const float cw = m[3] * q.x + m[7] * q.y + m[11] * q.z + m[15];
    if (cw <= 0.f) return false;
    const float cx = (m[0] * q.x + m[4] * q.y + m[8] * q.z + m[12]) / cw;
    const float cy = (m[1] * q.x + m[5] * q.y + m[9] * q.z + m[13]) / cw;
    return std::fabs(cx) <= 1.15f && std::fabs(cy) <= 1.15f;
}

}  // namespace

void TacticalMode::StartCrowd(GameContext& ctx, bool prospects) {
    const IniFile& ini = ctx.scenario.ini;
    mCrowdOn = prospects && !ctx.scenario.chapter.empty();
    mCrowdIds.clear();
    mCrowdLeavers.clear();
    mCrowdDoors.clear();
    mCrowdEntrances.clear();
    if (!mCrowdOn) return;
    mCrowdCivilians = ini.GetInt("units", "civilians", 40);
    mCrowdTypes = ListOrDefault(ini.Get("units", "civiliantypes"), World::DefaultCivilianTypes());
    mCrowdPoor = ctx.level.Info().GetFloat("environment", "poorpercentage", 20.f);
    // the people just spawned (SpawnCivilians: nobody else is in the city yet)
    for (const Agent& a : mWorld.Agents())
        if (a.team == Team::Civilian && !a.police) mCrowdIds.insert(a.id);
    for (const LevelBuilding& b : ctx.level.Buildings()) {
        Vec3 door;
        if (ctx.level.BuildingEntrance(b.id, door) && mWorld.Nav().WalkableAt(door)) mCrowdEntrances.push_back(door);
    }
    LogInfo("crowd: follows the day ([Logic] NumCivilians %d, %zu people, %zu doors)", mCrowdCivilians, mCrowdIds.size(),
            mCrowdEntrances.size());
}

bool TacticalMode::CrowdMember(const Agent& a) const {
    if (!a.alive || a.removed || a.team != Team::Civilian || a.police || a.Muscle() || a.workerOf >= 0 ||
        a.collectorOf >= 0 || a.family >= 0 || a.InVehicle() || a.busy || a.id == mFavor.prospectId)
        return false;
    return mCrowdIds.count(a.id) != 0;
}

bool TacticalMode::CrowdFree(const Agent& a) const {
    if (!CrowdMember(a) || a.stationary || a.fleeing || a.targetId || a.bribedBy >= 0 || a.contractBy >= 0 || a.lastAttackerId ||
        a.health < a.maxHealth || a.Paralyzed() || a.selected || a.seated)
        return false;
    for (int id : {mFavor.prospectId, mHireAgent, mCharInfoAgent, mTestHitToHireTarget})
        if (id == a.id) return false;
    return !HitHirePending(a.id);   // the men at the tables are stationary
}

int TacticalMode::CrowdTarget(GameContext& ctx) const {
    const float people = mCrowdCivilians * DayCurvePercent(ctx.clock.hour) * 0.01f;
    return (int)std::lround(people) - (int)std::lround(people * Dynasty::kBeautyShare);   // the beauties' share apart
}

int TacticalMode::CrowdCount() const {
    int count = 0;
    for (const Agent& a : mWorld.Agents())
        if (CrowdMember(a) && !(a.stationary && !a.prospectType.empty() && mEconomy.AtTable(a.id)))
            ++count;   // the men at the tables are out of the street: others come
    return count - (int)mCrowdLeavers.size();   // on their way in: gone already
}

void TacticalMode::CrowdArrive(GameContext& ctx) {
    const NavGrid& nav = mWorld.Nav();
    Vec3 at;
    bool found = false;
    while (!found && !mCrowdDoors.empty()) {   // where an earlier one went in
        at = nav.NearestWalkable(mCrowdDoors.front(), 3.f);
        mCrowdDoors.pop_front();
        found = nav.WalkableAt(at);
    }
    const float width = nav.CellsX() * NavGrid::kCellSize, depth = nav.CellsZ() * NavGrid::kCellSize;
    for (int pass = 0; pass < 2 && !found; ++pass)   // a pavement spot out of view, else any
        for (int attempt = 0; attempt < 40 && !found; ++attempt) {
            at = Vec3(mCrowdRandom.Range(0, width), 0, mCrowdRandom.Range(0, depth));
            found = nav.WalkableAt(at) && !nav.RoadAt(at) && (pass == 1 || !OnScreen(ctx, at));
        }
    if (!found) return;
    // a townsman, or a prospect (his hidden type for this spot) while fewer than their share are out in the street
    int others = 0, prospects = 0;
    for (const Agent& a : mWorld.Agents())
        if (CrowdMember(a) && !mEconomy.AtTable(a.id)) ++(a.prospectType.empty() ? others : prospects);
    const bool few = (float)prospects < Economy::kProspectShare / (1.f - Dynasty::kBeautyShare) * (float)(others + prospects);
    const bool prospect = few && mCrowdRandom.Chance(kProspectComes);
    const std::string hidden = prospect ? mEconomy.PickProspectType(at, false) : std::string();
    const std::string type = hidden.empty() ? mCrowdTypes[(size_t)mCrowdRandom.Index((int)mCrowdTypes.size())]
                                            : World::ProspectLook(hidden);
    Agent* a = mWorld.Spawn(type, Team::Civilian, at, mCrowdRandom.Range(0, 2 * kPi));
    if (!a) return;
    a->poor = mCrowdRandom.Chance(mCrowdPoor / 100.f);
    a->prospectType = hidden;
    World::SetLook(*a, hidden);
    mCrowdIds.insert(a->id);
    ++mCrowdCame;
}

void TacticalMode::CrowdLeave() {
    if (mCrowdEntrances.empty()) return;
    std::vector<Agent*> free;
    for (Agent& a : mWorld.Agents())
        if (CrowdFree(a) && std::none_of(mCrowdLeavers.begin(), mCrowdLeavers.end(),
                                         [&](const CrowdLeaver& l) { return l.agentId == a.id; }))
            free.push_back(&a);
    if (free.empty()) return;
    Agent& a = *free[(size_t)mCrowdRandom.Index((int)free.size())];
    for (const Agent& other : mWorld.Agents())   // somebody is after him
        if (other.alive && (other.targetId == a.id || other.patientId == a.id)) return;
    const Vec3* door = nullptr;
    for (const Vec3& d : mCrowdEntrances)
        if (!door || DistanceXZ(d, a.position) < DistanceXZ(*door, a.position)) door = &d;
    mWorld.MoveTo(a, *door, false, World::kShortWalkNodes);
    if (a.path.empty() && DistanceXZ(a.position, *door) > kAtDoor) return;   // no way in: he stays
    mCrowdLeavers.push_back({a.id, *door, mWorldTime});
}

void TacticalMode::UpdateCrowd(GameContext& ctx, float dt) {
    // those on their way in
    for (size_t i = 0; i < mCrowdLeavers.size();) {
        const CrowdLeaver& l = mCrowdLeavers[i];
        Agent* a = mWorld.FindAgent(l.agentId);
        bool done = !a || !a->alive || a->removed || !CrowdFree(*a) || mWorldTime > l.since + kLeaveSeconds;
        if (!done && DistanceXZ(a->position, l.door) <= kAtDoor) {
            mWorld.Remove(*a);   // he went in (+0x1cc)
            mCrowdIds.erase(a->id);
            mCrowdDoors.push_back(l.door);
            if (mCrowdDoors.size() > kDoorQueue) mCrowdDoors.pop_front();
            ++mCrowdWent;
            done = true;
        } else if (!done && !a->IsMoving()) {
            mWorld.MoveTo(*a, l.door, false, World::kShortWalkNodes);   // stopped short (pushed, blocked): on again
        }
        if (done) mCrowdLeavers.erase(mCrowdLeavers.begin() + (std::ptrdiff_t)i);
        else ++i;
    }
    // the world's ticks (64 ms of game time each)
    mCrowdTicks += dt;
    int ticks = 0;
    while (mCrowdTicks >= kTick && ticks < kMaxTicksPerUpdate) {
        mCrowdTicks -= kTick;
        ++ticks;
    }
    mCrowdTicks = std::min(mCrowdTicks, kTick);
    if (!ticks) return;
    const int target = CrowdTarget(ctx);
    int count = CrowdCount();
    for (int t = 0; t < ticks; ++t) {
        if (count < target) {
            if (mCrowdRandom.Next01() < (float)(target - count) / (float)std::max(count, 1)) {
                CrowdArrive(ctx);
                ++count;
            }
        } else if (count > target && mCrowdRandom.Next01() < (float)(count - target) / (float)count) {
            const size_t before = mCrowdLeavers.size();
            CrowdLeave();
            if (mCrowdLeavers.size() > before) --count;
        }
    }
}

}  // namespace reborn
