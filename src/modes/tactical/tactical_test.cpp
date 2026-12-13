// SPDX-License-Identifier: GPL-3.0-or-later
// modes/tactical/tactical_test.cpp - TacticalMode: automated test runs (see tactical_mode.h, tactical_internal.h)
#include "modes/tactical/tactical_mode.h"
#include "modes/tactical/tactical_internal.h"

#include "audio/audio.h"
#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/characters/character_library.h"
#include "game/city/level.h"
#include "game/campaign/profiles.h"
#include "game/campaign/save_game.h"
#include "game/campaign/scenario.h"
#include "game/characters/weapons.h"
#include "modes/view_helpers.h"
#include "render/scene/camera.h"
#include "render/scene/lighting.h"
#include "render/renderer.h"
#include "ui/ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace reborn {

using namespace tactical;
// ================================================================================================ test sequence

void TacticalMode::StartTestSequence(const IniFile& ini) {
    mTest.active = true;
    mTest.hasMove = ParseXZ(ini.Get("test", "moveto"), mTest.moveTo);
    mTest.run = ini.GetInt("test", "run", 0) != 0;
    mTest.board = ini.GetInt("test", "board", 0) != 0;
    mTest.hasDrive = ParseXZ(ini.Get("test", "driveto"), mTest.driveTo);
    mTest.unload = ini.GetInt("test", "unload", 0) != 0;
    mTest.selectCar = ini.GetInt("test", "selectcar", 0) != 0;
    mTest.follow = ini.GetInt("test", "followcamera", 0) != 0;
    mTest.steal = ini.GetInt("test", "stealcar", 0) != 0;
    mTest.reorder = ini.GetFloat("test", "reorder", 0.f);
    mTest.nextReorder = mTest.reorder;
    for (const std::string& phase : SplitList(ini.Get("test", "keydrive"), ';')) {
        std::array<float, 3> p{};
        if (std::sscanf(phase.c_str(), "%f,%f,%f", &p[0], &p[1], &p[2]) == 3) mTest.keyDrive.push_back(p);
    }
    mTest.step = TestStep::Walk;
    std::vector<Agent*> gang;
    if (mTest.hasMove)
        for (Agent& a : mWorld.Agents())
            if (a.team == Team::Player) {
                mWorld.MoveTo(a, mTest.moveTo, mTest.run);
                gang.push_back(&a);
            }
    // [Test] March = 1: they go as a group (P.7)
    if (ini.GetInt("test", "march", 0) != 0) StartMarch(gang, 0);
}

void TacticalMode::UpdateTestSequence(GameContext& ctx) {
    std::vector<Agent*> gang;
    for (Agent& a : mWorld.Agents())
        if (a.team == Team::Player && a.alive) gang.push_back(&a);
    Car* car = mTest.carId ? mWorld.FindCar(mTest.carId) : PlayerCar();
    auto everyone = [&](auto predicate) { return std::all_of(gang.begin(), gang.end(), predicate); };

    if (mTest.reorder > 0 && mWorldTime >= mTest.nextReorder && !gang.empty()) {   // orders as by the mouse
        mTest.nextReorder = mWorldTime + mTest.reorder;
        std::vector<Agent*> men;
        for (Agent* a : gang)
            if (!a->InVehicle()) men.push_back(a);
        const float side = ++mTest.reorders % 2 ? 8.f : -8.f;
        if (!men.empty()) MoveUnitsTo(men, men.front()->position + Vec3(side, 0, 0), false);
    }
    if (mTest.step == TestStep::Walk) {   // how far apart the gang gets on the way (P.7)
        float nearest = 1e9f, farthest = 0;
        for (const Agent* a : gang)
            if (a->IsMoving()) {
                const float d = DistanceXZ(a->position, mTest.moveTo);
                nearest = std::min(nearest, d);
                farthest = std::max(farthest, d);
            }
        if (farthest > 0 && farthest - nearest > mTest.widestGap) mTest.widestGap = farthest - nearest;
    }
    if (mTest.step == TestStep::Walk && everyone([](Agent* a) { return !a->IsMoving(); })) {
        LogInfo("test: the walk is over at %.1f s; the gang was at most %.1f m apart", mWorldTime, mTest.widestGap);
        mTest.step = TestStep::Board;
        if (mTest.steal && !gang.empty()) {   // the nearest car of the traffic
            float best = 1e9f;
            for (Car& c : mWorld.Cars())
                if (c.traffic && DistanceXZ(c.vehicle.position, gang.front()->position) < best) {
                    best = DistanceXZ(c.vehicle.position, gang.front()->position);
                    car = &c;
                }
            if (car) LogInfo("autotest: stealing the %s %.0f m away", car->vehicle.type->id.c_str(), best);
        }
        if (car) mTest.carId = car->id;
        if (mTest.board && car)
            for (Agent* a : gang) mWorld.Board(*a, *car);
    } else if (mTest.step == TestStep::Board &&
               everyone([](Agent* a) { return a->InVehicle() || (!a->IsMoving() && !a->boardingVehicleId); })) {
        mTest.step = TestStep::Drive;
        if (car)
            LogInfo("autotest: %zu of %zu men in the %s (%s)", car->passengers.size(), gang.size(), car->vehicle.type->id.c_str(),
                    car->npcDriver ? "a stranger still at the wheel" : "no stranger at the wheel");
        if (mTest.hasDrive && car) mWorld.DriveTo(*car, mTest.driveTo);
        if (mTest.selectCar && car) car->selected = true;
    } else if (mTest.step == TestStep::Drive && mTest.keyDrivePhase < mTest.keyDrive.size()) {
        // driving by the keys: UpdateKeyDriving reads the phases
    } else if (mTest.step == TestStep::Drive && car && car->routeIndex >= car->route.size() &&
               std::fabs(car->vehicle.speed) < 0.1f) {
        mTest.step = TestStep::Done;
        if (mTest.unload) {
            car->selected = true;
            UnloadSelectedCars();
            LogInfo("autotest: everybody out (%zu left inside)", car->passengers.size());
        }
    }
    if (mTest.follow) {
        Vec3 centre;
        if (car && !car->passengers.empty()) ctx.camera.target = car->vehicle.position;
        else if (SelectionCentre(centre, true)) ctx.camera.target = centre;
    }
}

// ================================================================================================ dynasty test

/// [Test] Dynasty = 1 (automated runs): the capo engages the nearest beauty, marries her at the nearest
/// priest and has a child with her - the whole chain without a player.
void TacticalMode::TestDynasty() {
    if (mTime - mTestDynastyAt < 2.f) return;   // real time: the proposal stops the world (P.9)
    mTestDynastyAt = mTime;
    Agent* capo = mWorld.FindAgent(CapoId());
    if (!capo || !capo->alive || capo->busy) return;
    if (mProposalBeauty) {
        if (mTime - mProposalOpenedAt < 3.f) return;   // (long enough for a screenshot)
        LogInfo("autotest dynasty: accepting the proposal");
        AcceptProposal();
        return;
    }
    auto nearest = [&](auto predicate) {
        Agent* best = nullptr;
        float d = 1e9f;
        for (Agent& a : mWorld.Agents())
            if (a.alive && predicate(a) && DistanceXZ(a.position, capo->position) < d) d = DistanceXZ(a.position, capo->position), best = &a;
        return best;
    };
    if (!mDynasty.SpouseId()) {
        if (mPendingBeauty) return;
        if (Agent* her = nearest([&](const Agent& a) { return mDynasty.BeautyOf(a.id) != nullptr; })) {
            LogInfo("autotest dynasty: walking to a beauty %.0f m away", DistanceXZ(her->position, capo->position));
            ApproachBeauty(*capo, *her, true);
        }
    } else if (!mDynasty.Married()) {
        Agent* priest = nearest([](const Agent& a) { return ToUpper(a.type->Id()) == "PRIEST"; });
        if (!priest || mDynasty.InCeremony(priest->id) || capo->IsMoving() || mPendingPriest) return;
        if (DistanceXZ(capo->position, priest->position) < Dynasty::kCeremonyDistance) return;   // the blessing
        OrderWedding(*capo, *priest, true);   // the player's way (P.9): into the church, then the wedding
        LogInfo("autotest dynasty: wedding ordered (%s)", mPendingPriest ? "walking into the church" : "started");
    } else if (mDynasty.Children().empty() && mDynasty.Grown().empty() && !capo->IsMoving()) {
        const std::string why = mDynasty.StartChild(DynastyView());
        if (!why.empty() && why != "Do not disturb!") LogInfo("autotest dynasty: child: %s", why.c_str());
    }
}

}  // namespace reborn
