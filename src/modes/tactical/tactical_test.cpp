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
#include <map>

namespace reborn {

using namespace tactical;
// [Test] Prospects = seconds (W.2a): the street mix (prospects / townspeople / beauties, the prospects' hidden types),
// then for a minute every prospect who takes a place at a table, then your first man hits the nearest prospect in the
// street (not at a table) with 200 until he joins - and what he became
void TacticalMode::TestProspects() {
    if (mTestProspectsStep == 0) {
        int prospects = 0, town = 0, beauties = 0;
        std::map<std::string, int> hidden;
        for (const Agent& a : mWorld.Agents()) {
            if (!a.alive || a.removed || a.team != Team::Civilian || a.police || a.Muscle() || a.workerOf >= 0 ||
                a.collectorOf >= 0 || !a.type || mEconomy.ManagedBy(a.id))
                continue;
            const std::string id = ToUpper(a.type->Id());
            if (!a.prospectType.empty()) {
                ++prospects;
                ++hidden[a.prospectType];
            } else if (std::any_of(std::begin(kBeautyTypes), std::end(kBeautyTypes), [&](const char* t) { return id == t; })) {
                ++beauties;
            } else {
                ++town;
            }
        }
        std::string types;
        for (const auto& [type, n] : hidden) types += " " + type + " " + std::to_string(n);
        const int all = std::max(1, prospects + town + beauties);
        LogInfo("test: prospects - the street at %.0f s: %d prospects (%.1f %%), %d townspeople (%.1f %%), %d beauties (%.1f %%); "
                "hidden types:%s", mWorldTime, prospects, 100.f * prospects / all, town, 100.f * town / all, beauties,
                100.f * beauties / all, types.c_str());
        int seated = 0;
        for (const Business& b : mEconomy.Businesses())
            for (const Business::Recruit& r : b.recruits) {
                mTestTableMen.push_back(r.agentId);
                ++seated;
            }
        LogInfo("test: prospects - %d men at the tables now; watching them for a minute", seated);
        mTestProspectsStep = 1;
        mTestProspectsUntil = mWorldTime + 60.f;
        return;
    }
    if (mTestProspectsStep == 1) {
        for (const Business& b : mEconomy.Businesses())
            for (const Business::Recruit& r : b.recruits) {
                if (std::find(mTestTableMen.begin(), mTestTableMen.end(), r.agentId) != mTestTableMen.end()) continue;
                mTestTableMen.push_back(r.agentId);
                const Agent* a = mWorld.FindAgent(r.agentId);
                LogInfo("test: prospects - at %.0f s the prospect %d (%s) takes a place at the tables of %s (%s, for %s)", mWorldTime,
                        r.agentId, a ? a->prospectType.c_str() : "?", b.Name().c_str(), b.owner >= 0 ? "owned" : "extorted",
                        mEconomy.FamilyName(b.owner >= 0 ? b.owner : b.extortioner).c_str());
            }
        if (mWorldTime >= mTestProspectsUntil) {
            LogInfo("test: prospects - %zu men took table places in the minute (and before)", mTestTableMen.size());
            mTestProspectsStep = 2;
        }
        return;
    }
    Agent* lead = mPlayerIds.empty() ? nullptr : mWorld.FindAgent(mPlayerIds.front());
    if (!lead || !lead->alive) {
        LogInfo("test: prospects - no man of yours to hit one");
        mTestProspectsAt = -1;
        return;
    }
    Agent* man = mWorld.FindAgent(mTestProspectTarget);
    if (!man && !PlayerLeaders().CanAddMan()) {   // a full gang: a hit would only hurt him - wait for room (at most 2 minutes)
        if (mTestProspectsUntil < mWorldTime) {
            LogInfo("test: prospects - your leaders cannot lead another man yet; waiting");
            mTestProspectsUntil = mWorldTime + 120.f;
        } else if (mTestProspectsUntil - mWorldTime < 1.f) {
            LogInfo("test: prospects - your leaders could not lead another man for 2 minutes");
            mTestProspectsAt = -1;
        }
        return;
    }
    if (man && man->removed && !man->prospectType.empty()) {   // he joined: the newest of your men
        const Agent* joined = mWorld.FindAgent(mPlayerIds.back());
        LogInfo("test: prospects - the street prospect %d (hidden %s) joined your gang as %s (%d), %d men now", man->id,
                man->prospectType.c_str(), joined ? joined->type->Id().c_str() : "?", joined ? joined->id : 0, (int)mPlayerIds.size());
        mTestProspectsAt = -1;
        return;
    }
    if (!man || !man->alive || man->team != Team::Civilian) {
        mTestProspectTarget = 0;
        float best = 1e9f;
        for (const Agent& a : mWorld.Agents())
            if (a.alive && !a.removed && a.team == Team::Civilian && !a.prospectType.empty() && !mEconomy.HiringAt(a.id) &&
                !a.InVehicle() && DistanceXZ(a.position, lead->position) < best) {
                best = DistanceXZ(a.position, lead->position);
                mTestProspectTarget = a.id;
            }
        man = mWorld.FindAgent(mTestProspectTarget);
        if (!man) {
            LogInfo("test: prospects - no prospect in the street");
            mTestProspectsAt = -1;
            return;
        }
        LogInfo("test: prospects - %s hits the street prospect %d (%s to look at, hidden %s, %.0f m away; your leaders can "
                "lead him %d)", lead->name.c_str(), man->id, man->type->Id().c_str(), man->prospectType.c_str(), best,
                (int)CanLeadAnother(*man));
    }
    mWorld.Hurt(*man, 200.f, lead);
    mTestProspectsAt = mWorldTime + 0.5f;
}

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

// [Test] Crowd = seconds (W.2b): the clock is put to 20 h and runs 12 game hours in 3 minutes (the dusk and the night
// thin the crowd out, the morning fills it again); every 30 s the target, the count and who came and went
void TacticalMode::TestCrowd(GameContext& ctx) {
    constexpr float kLength = 180.f, kEvery = 30.f;
    if (mTestCrowdEnd <= 0) {
        if (!mCrowdOn) {
            LogInfo("test: crowd - off here (no prospects or not one of the original's maps)");
            mTestCrowdAt = -1;
            return;
        }
        mTestCrowdSpeed = ctx.clock.speed;
        ctx.clock.hour = 20.f;
        ctx.clock.speed = 12.f / kLength;   // game hours per second
        mTestCrowdEnd = mWorldTime + kLength;
        mTestCrowdNext = mWorldTime;
        mCrowdCame = mCrowdWent = 0;
        LogInfo("test: crowd - the clock at 20 h, 12 hours in %.0f s", kLength);
    }
    if (mWorldTime < mTestCrowdNext) return;
    mTestCrowdNext = mWorldTime + kEvery;
    LogInfo("test: crowd at %.1f h - target %d, count %d (%d came, %d went in, %zu on their way in, %zu doors queued)",
            ctx.clock.hour, CrowdTarget(ctx), CrowdCount(), mCrowdCame, mCrowdWent, mCrowdLeavers.size(), mCrowdDoors.size());
    mCrowdCame = mCrowdWent = 0;
    if (mWorldTime >= mTestCrowdEnd) {
        ctx.clock.speed = mTestCrowdSpeed;
        mTestCrowdAt = -1;
    }
}

// [Test] Panic = seconds (W.2c): your first man fires into the air - the alarm a gunshot raises (20 m round him); who
// was near, in his area, ran and stayed; 15 s later how many of them still panic
void TacticalMode::TestPanic() {
    if (mTestPanicFired) {
        int still = 0, moving = 0;
        for (int id : mTestPanicked)
            if (const Agent* a = mWorld.FindAgent(id); a && a->alive && mWorld.Panicking(*a)) {
                ++still;
                if (a->IsMoving()) {
                    ++moving;
                    LogInfo("test: panic - civilian %d still running at %.0f,%.0f, %.0f m from his spot", id, a->position.x,
                            a->position.z, DistanceXZ(a->position, a->path.back()));
                }
            }
        LogInfo("test: panic - 15 s later %d of the %zu panicked civilians still panic (%d still running)", still,
                mTestPanicked.size(), moving);
        mTestPanicAt = -1;
        return;
    }
    Agent* lead = mPlayerIds.empty() ? nullptr : mWorld.FindAgent(mPlayerIds.front());
    if (!lead || !lead->alive || lead->InVehicle()) {
        LogInfo("test: panic - no man of yours on foot to fire the shot");
        mTestPanicAt = -1;
        return;
    }
    constexpr float kShotRadius = 20.f;   // a gunshot's alarm (world_combat.cpp)
    std::vector<int> calm;
    for (const Agent& a : mWorld.Agents())
        if (a.alive && !a.removed && a.team == Team::Civilian && !mWorld.Panicking(a) &&
            DistanceXZ(a.position, lead->position) <= kShotRadius)
            calm.push_back(a.id);
    const World::PanicCount count = mWorld.ScareCivilians(lead->position, kShotRadius);
    for (int id : calm)
        if (const Agent* a = mWorld.FindAgent(id); a && mWorld.Panicking(*a)) mTestPanicked.push_back(id);
    LogInfo("test: panic - %s fires into the air at %.0f s (%.0f,%.0f, %s %d): %d civilians within 20 m, %d in his area "
            "(%d calm), %d ran, %d stayed", lead->name.c_str(), mWorldTime, lead->position.x, lead->position.z,
            count.area < 0 ? "street" : "building", count.area, count.nearby, count.sameArea, count.calm, count.ran, count.stayed);
    mTestPanicFired = true;
    mTestPanicAt = mWorldTime + 15.f;
}

// [Test] Talk = seconds (W.2d): for 90 s every civilian's look for a partner searches (talkChance 1); each talk's
// start (the two, how far apart), the men standing face to face (how far, how well they face each other) and its end
// (why, how long), then the summary. The camera looks at a pair standing face to face (for --shot; with
// --no-autopilot, else the autopilot moves it)
void TacticalMode::TestTalks(GameContext& ctx) {
    constexpr float kLength = 90.f;
    if (mTestTalkEnd <= 0) {
        mTestTalkChance = mWorld.Tuning().talkChance;
        mWorld.Tuning().talkChance = 1.f;
        mTestTalkEnd = mWorldTime + kLength;
        mWorld.onTalk = [this](const Agent& a, const Agent* partner, const char* event) {
            const std::string what = event;
            if (what == "start") {
                ++mTestTalkStarted;
                mTestTalks.push_back({a.id, partner ? partner->id : 0, mWorld.Clock()});
                LogInfo("test: talk - %d and %d start talking, %.1f m apart, until %.1f s (now %.1f s)", a.id,
                        partner ? partner->id : 0, partner ? DistanceXZ(a.position, partner->position) : 0.f, a.talkEnd,
                        mWorld.Clock());
            } else if (what == "face") {
                ++mTestTalkFaced;
                if (!mTestTalkWatch) mTestTalkWatch = a.id;
                const Agent* other = mWorld.FindAgent(a.talkTarget);
                float off = 0, d = 0;
                if (other) {
                    const Vec3 to(other->position.x - a.position.x, 0, other->position.z - a.position.z);
                    d = Length(to);
                    if (d > 1e-3f) off = std::acos(std::clamp(Dot(a.Facing(), to * (1.f / d)), -1.f, 1.f)) * 180.f / kPi;
                }
                LogInfo("test: talk - %d faces %d, %.2f m apart (talking %d, %.0f deg off, %s) at %.0f,%.0f, %.1f s", a.id,
                        a.talkTarget, d, (int)a.talking, off, a.idleState.c_str(), a.position.x, a.position.z, mWorld.Clock());
            } else {
                const auto it = std::find_if(mTestTalks.begin(), mTestTalks.end(), [&](const TestTalk& t) {
                    return t.a == a.id || t.b == a.id;
                });
                if (it == mTestTalks.end()) return;
                const float length = mWorld.Clock() - it->since;
                ++mTestTalkEnded;
                mTestTalkLongest = std::max(mTestTalkLongest, length);
                const Agent* other = mWorld.FindAgent(it->a == a.id ? it->b : it->a);
                LogInfo("test: talk - %d and %d end: %s after %.1f s (talking %d, %.2f m apart, moving %d)", it->a, it->b,
                        event, length, (int)a.talking, other ? DistanceXZ(a.position, other->position) : -1.f,
                        (int)a.IsMoving());
                mTestTalks.erase(it);
            }
        };
        LogInfo("test: talk - talkChance %.2f -> 1 for %.0f s", mTestTalkChance, kLength);
    }
    if (const Agent* w = mTestTalkWatch ? mWorld.FindAgent(mTestTalkWatch) : nullptr; w && w->talking) {
        if (const Agent* p = mWorld.FindAgent(w->talkTarget)) ctx.camera.target = (w->position + p->position) * 0.5f;
    } else {
        mTestTalkWatch = 0;
    }
    if (mWorldTime < mTestTalkEnd) return;
    LogInfo("test: talk - summary: %d started, %d ended, longest %.1f s, %d times face to face (%zu going on)",
            mTestTalkStarted, mTestTalkEnded, mTestTalkLongest, mTestTalkFaced, mTestTalks.size());
    mWorld.Tuning().talkChance = mTestTalkChance;
    mWorld.onTalk = nullptr;
    mTestTalkAt = -1;
}

// [Test] StationAlarm = seconds (W.1b): the family's wanted level 20, your first man (holding his fire) walks into the
// police station nearest to him; once he is in, the station's nearest cop walks in too - the cop attacks him there
// and alerts his station. Every 5 s for 2 minutes: who stands in the station
void TacticalMode::TestStationAlarm() {
    Agent* lead = mPlayerIds.empty() ? nullptr : mWorld.FindAgent(mPlayerIds.front());
    if (mTestStationLooks > 0) {   // every 5 s: where the man and the cop are
        Agent* cop = mWorld.FindAgent(mTestStationCop);
        const auto in = [&](const Agent* a) { return a && mWorld.policeStationAt ? mWorld.policeStationAt(a->position) : -1; };
        Vec3 copSpot;   // he is in: the cop comes in after him (a cop strolls out again by himself)
        if (in(lead) >= 0 && cop && cop->alive && !cop->targetId && in(cop) < 0 &&
            mEconomy.SpotInside(mEconomy.Businesses()[(size_t)in(lead)], false, copSpot)) {
            mWorld.MoveTo(*cop, copSpot, false);
            LogInfo("test: station alarm - %s is in, the cop %s walks in", lead->name.c_str(), cop->name.c_str());
        }
        LogInfo("test: station alarm - %s in station %d (%s), the cop in station %d (%s, after %d), wanted %.0f",
                lead ? lead->name.c_str() : "-", in(lead), lead && lead->alive ? "alive" : "down", in(cop),
                cop && cop->alive ? "alive" : "down", cop ? cop->targetId : 0, mWorld.Wanted(kPlayerFamily));
        mTestStationAlarmAt = --mTestStationLooks > 0 ? mWorldTime + 5.f : -1.f;
        return;
    }
    mTestStationAlarmAt = -1;
    if (!lead || !lead->alive || mPoliceStations.empty()) {
        LogInfo("test: station alarm - %s", lead ? "no police station here" : "no man of yours");
        return;
    }
    const Business* station = nullptr;
    for (int i : mPoliceStations) {
        const Business& b = mEconomy.Businesses()[(size_t)i];
        if (!b.destroyed && (!station || DistanceXZ(b.entrance, lead->position) < DistanceXZ(station->entrance, lead->position)))
            station = &b;
    }
    Vec3 spot;
    if (!station || !mEconomy.SpotInside(*station, false, spot)) {
        LogInfo("test: station alarm - no way into the police station");
        return;
    }
    mWorld.SetWanted(kPlayerFamily, 20.f);
    Agent* cop = nullptr;
    for (Agent& a : mWorld.Agents())
        if (a.police && a.alive && !a.removed && a.policeStation == station->index &&
            (!cop || DistanceXZ(a.position, station->entrance) < DistanceXZ(cop->position, station->entrance)))
            cop = &a;
    lead->holdFire = true;
    mWorld.MoveTo(*lead, spot, true);
    LogInfo("test: station alarm - wanted 20, %s walks into the police station %d (%s); its nearest cop: %s", lead->name.c_str(),
            station->index, station->Name().c_str(), cop ? cop->name.c_str() : "none");
    int cops = 0;
    for (const Agent& a : mWorld.Agents())
        if (a.police && a.alive && a.policeStation == station->index) ++cops;
    LogInfo("test: station alarm - the station has %d cops", cops);
    mTestStationCop = cop ? cop->id : 0;
    mTestStationLooks = 24;
    mTestStationAlarmAt = mWorldTime + 5.f;
}

}  // namespace reborn
