// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/world/world_police.cpp - The street cops and the families' wanted level (see world.h)
// =====================================================================================================
//  From gangland.exe (class StreetCop, vtable 0x6703fc; the civilian's handlers in vtable 0x670338):
//      wanted level   one number per family, 0 - 999 (Family+0x160; AddWanted 0x4f6320 caps it at 999)
//      shot at        a civilian or a cop a family's man attacks: +20 for his family (0x49c380, 0x49fae0)
//      hurt           a civilian hurt by a family's man: +1000, i.e. at once the highest level (0x49c250)
//      a cop is hit   he goes after the man who hit him (0x49fc00 -> 0x49f9f0)
//      a tick         the world thinks every 64 ms of game time
//      the beat       every 45 + rand(0..7) ticks (2.88 - 3.33 s) a cop looks at the men of all families (not the
//                     wife and children, BloodFamily below) within
//                     4 tiles and goes after one with the chance  wanted level x 0.0005  (StreetCop update
//                     0x4a0d10, at 0x4a0f0a; 999 -> one in two); a car with a driver of a family: wanted level
//                     x 0.0001 ([0x670580]; the cars of his area, its list +0x18) - W.1b
//      his station    a cop whose area is a police station (area kind 9, +0x1c / 0x572fc0) attacks a family's man in
//                     the same area at once, no chance (0x4a1159 -> 0x49f9f0), and alerts his station (0x57d080):
//                     at most every 30000 ms, every living cop of the station not in state 4 goes to state 3
//                     (+0x1cc) - W.1b
//      the give-up    his state machine 0x4a02a0 (attack state 0x4a07b8): while he is after a man (Character+0x1B8)
//                     he keeps where and when he last saw him (+0x1C0, +0x1C8), updated each think while he has a
//                     line of sight to him (0x50df60). He drops him (0x4a09f6: target cleared, he stops) when the
//                     man is dead, not seen for 300 ticks (19.2 s), or when he stands within 1 m of the last-seen
//                     spot and the man is more than 10 m from it. Then he walks his beat again.
//  Reborn's choices until more is known:
//      * a pair of street cops (STREETCOP) walks from every police station; the second follows the first
//        (the original keeps mPoliceStationID and mFollowCopID per cop, the number per station is not known)
//      * cops who see a civilian being hurt within their VisualRange step in at once
//      * the chase: "seen" is his VisualRange and the walk grid's line of sight (as for the witnesses); a cop
//        who does not see his man walks to where he last saw him
//      * W.1b: "in the station" is the game mode's police station business (World::policeStationAt): a cop standing
//        in one checks it every world tick (the original's beat code, Reborn's reading of "at once") for a family's
//        man inside, alive and on foot; any police station counts, the alarm goes to the cop's own (the one he spawned
//        at, else the one he first stood in). The original's "state 3" is read as: the station's free cops (after
//        nobody) go after the same man (PoliceEngage). A man in a car: the cop goes after the driver - on foot he
//        runs after the car and shoots at it (World::UpdateCombat's car target: an ordered attack), the give-up
//        rules as for a man on foot
//      * the wanted level falls by 1 a second (999 to 0 in about 17 minutes). The original never lowers it: only
//        the five raises change Family+0x160 (AddWanted 0x4f6320, +20 / +1000), no shipped script calls
//        setwantedlevel, paying the chief only takes the money. Kept as a Reborn extra by the user's choice
//        (2026-12-13, milestone W.1); the original's "losing interest" is the cop's give-up rule above
// =====================================================================================================
#include "core/log.h"
#include "game/characters/character_library.h"
#include "game/world/world.h"

#include <algorithm>

namespace reborn {

namespace {

constexpr float kMaxWanted = 999.f;
constexpr float kEngageChancePerWanted = 0.0005f;   // 0x4a0d10: [0x6703f0]
constexpr float kEngageChanceInCar = 0.0001f;       // ... a car with a family's driver: [0x670580] (W.1b)
constexpr float kStationAlarmSeconds = 30.f;        // 0x57d080: at most every 30000 ms per station
constexpr float kStationReach = 40.f;               // Reborn: who stands in the station is looked for this far
constexpr float kBeatRadius = 20.f;                 // 4 tiles
constexpr float kTick = 0.064f;                     // the original's world tick: 64 ms
constexpr int kScanTicks = 45, kScanTicksRandom = 8;  // 45 + rand(0..7) ticks (0x4a0f0a)
constexpr float kGiveUpSeconds = 300 * kTick;       // 0x4a07b8: not seen for 300 ticks (19.2 s)
constexpr float kLostSpot = 1.f;                    // ... or he stands within 1 m of the last-seen spot ...
constexpr float kLostDistance = 10.f;               // ... and the man is more than 10 m from it
constexpr float kWantedFallPerSecond = 1.f;         // Reborn
constexpr float kPartnerDistance = 4.f;
constexpr float kWitnessRadius = 40.f;              // nobody sees further (world_combat.cpp kMaxEngageDistance)

const char* const kCopTypes[] = {"STREETCOP", "STREET_COP", "COP"};

// 0x4a0fb1: a cop looks only at the family characters of kind 1 (the leaders, with experience) and 2 (the men);
// kind 0 is the blood family (0x4a82d0 "BloodFamily": the wife and the children), never suspected
bool BloodFamily(const Agent& a) {
    if (!a.type) return false;
    const std::string& id = a.type->Id();
    return id == "SPOUSE" || id == "BOYLAWYER" || id == "GIRLSEDUCTRESS" || id == "BOYENFORCER";
}

}  // namespace

float World::Wanted(int family) const {
    auto it = mWanted.find(family);
    return it == mWanted.end() ? 0.f : it->second;
}

void World::SetWanted(int family, float level) {
    if (family == FamilyRelations::kNone) return;
    mWanted[family] = std::clamp(level, 0.f, kMaxWanted);
}

int World::SpawnPolicePatrol(const Vec3& station, int stationId) {
    Agent* first = nullptr;
    int spawned = 0;
    for (int i = 0; i < 2; ++i) {
        Agent* cop = nullptr;
        for (const char* type : kCopTypes)
            if ((cop = Spawn(type, Team::Civilian, station + Vec3(i * 0.9f, 0, 0), mRandom.Range(0, 2 * kPi)))) break;
        if (!cop) break;
        cop->police = true;
        cop->policeStation = stationId;
        cop->policeScan = mRandom.Range(0, kScanTicks * kTick);
        if (first) {   // the second walks with the first
            cop->partnerId = first->id;
            cop->stationary = true;
            first->partnerId = cop->id;
        }
        first = first ? first : cop;
        ++spawned;
    }
    return spawned;
}

void World::DecayWanted(float dt) {
    for (auto& [family, level] : mWanted) level = std::max(0.f, level - kWantedFallPerSecond * dt);
}

void World::PoliceEngage(Agent& cop, Agent& offender) {
    if (!cop.alive || !cop.police || !cop.Armed() || cop.targetId == offender.id) return;
    LogInfo("police: %s goes after %s", cop.name.c_str(), offender.name.c_str());
    cop.stationary = false;
    cop.fleeing = false;
    Attack(cop, offender, true);   // ordered: he follows the man until he is down or lost (UpdatePoliceChase)
    if (cop.targetId == offender.id) {
        cop.chaseId = offender.id;
        cop.chaseSpot = offender.position;
        cop.chaseSeenAt = mClock;
        cop.chaseSees = true;
    }
}

void World::UpdatePoliceChase(Agent& cop) {
    Agent* man = FindAgent(cop.targetId);
    if (cop.chaseId != cop.targetId) {   // a target he did not get through PoliceEngage (he saw him just now)
        cop.chaseId = cop.targetId;
        cop.chaseSpot = man ? man->position : cop.position;
        cop.chaseSeenAt = mClock;
        cop.chaseSees = true;
    }
    const auto drop = [&](const char* why) {   // 0x4a09f6: target cleared, he stops
        if (why) LogInfo("police: %s gives up on %s (%s)", cop.name.c_str(), man->name.c_str(), why);
        cop.targetId = cop.chaseId = 0;
        cop.orderedAttack = false;
        cop.chaseSees = true;
        cop.path.clear();
        cop.pathIndex = 0;
    };
    if (!man || !man->alive || man->removed) return drop(nullptr);
    // the original thinks every 64 ms: a look about every 4th frame, staggered by his id
    if (((mFrame ^ (uint32_t)cop.id) & 3u) != 0) return;
    const Vec3 at = man->position;   // in a car: the car's (World::UpdateAgent)
    cop.chaseSees = !man->hidden && DistanceXZ(cop.position, at) <= cop.type->Stats().visualRange &&
                    mNav.LineOfSight(cop.position, at);
    if (cop.chaseSees) {
        cop.chaseSpot = at;
        cop.chaseSeenAt = mClock;
    }
    if (cop.chaseSeenAt < mClock - kGiveUpSeconds) return drop("not seen 19 s");
    if (DistanceXZ(cop.position, cop.chaseSpot) <= kLostSpot && DistanceXZ(at, cop.chaseSpot) > kLostDistance)
        return drop("lost him");
}

void World::ReportCrime(Agent& offender, Agent& victim, float wanted, bool hurt) {
    const int family = FamilyRelations::CombatFamily(offender);
    if (family == FamilyRelations::kNone || &offender == &victim || !offender.alive) return;
    if (wanted > 0) SetWanted(family, Wanted(family) + wanted);
    if (victim.police) {
        // hit, he turns on the man who hit him (0x49fc00); shot at, only when he is not after somebody yet
        // (0x49fae0). Reborn: his partner joins in when he is free.
        if (hurt || !victim.targetId) PoliceEngage(victim, offender);
        if (Agent* partner = victim.partnerId ? FindAgent(victim.partnerId) : nullptr; partner && !partner->targetId)
            PoliceEngage(*partner, offender);
        return;
    }
    if (!hurt) return;
    // a civilian hurt: cops who see it step in (and he calls for them, event 55)
    bool helped = false;
    mGrid.ForEachNear(offender.position.x, offender.position.z, kWitnessRadius, [&](Agent& cop) {
        if (!cop.police || !cop.alive || cop.targetId) return;
        const float range = cop.type->Stats().visualRange;
        const bool seesOffender = DistanceXZ(cop.position, offender.position) <= range &&
                                  mNav.LineOfSight(cop.position, offender.position);
        const bool seesVictim = DistanceXZ(cop.position, victim.position) <= range &&
                                mNav.LineOfSight(cop.position, victim.position);
        if (seesOffender || seesVictim) {
            PoliceEngage(cop, offender);
            helped = true;
        }
    });
    if (helped && victim.alive && victim.health > 0) Say(victim, speech::kCallsPolice);
}

bool World::PoliceStationCheck(Agent& cop) {
    // 0x4a1159: in a police station he attacks a family's man in the same station at once (no chance)
    const int station = policeStationAt(cop.position);
    if (station < 0) return false;
    if (cop.policeStation < 0) cop.policeStation = station;   // Reborn: a cop without one belongs to this one
    Agent* man = nullptr;
    mGrid.ForEachNear(cop.position.x, cop.position.z, kStationReach, [&](Agent& a) {
        if (man || !a.alive || a.removed || a.InVehicle() || a.police || BloodFamily(a)) return;
        if (FamilyRelations::CombatFamily(a) == FamilyRelations::kNone || policeStationAt(a.position) != station) return;
        man = &a;
    });
    if (!man) return false;
    LogInfo("police: %s finds %s (family %d) in the police station %d", cop.name.c_str(), man->name.c_str(),
            FamilyRelations::CombatFamily(*man), station);
    PoliceEngage(cop, *man);
    AlertStation(cop.policeStation, *man);
    return cop.targetId == man->id;
}

void World::AlertStation(int station, Agent& man) {
    // 0x57d080: at most every 30 s per station; every living cop of the station who is not after somebody already
    // (state 4) goes after the man (state 3, Reborn's reading)
    auto last = mStationAlarmAt.find(station);
    if (last != mStationAlarmAt.end() && mClock < last->second + kStationAlarmSeconds) return;
    mStationAlarmAt[station] = mClock;
    int sent = 0;
    for (Agent& c : mAgents) {
        if (!c.police || !c.alive || c.removed || c.InVehicle() || c.policeStation != station || c.targetId) continue;
        PoliceEngage(c, man);
        if (c.targetId == man.id) ++sent;
    }
    LogInfo("police: station %d alerted - %d more cops go after %s", station, sent, man.name.c_str());
}

void World::UpdatePolice(Agent& cop, float dt) {
    if (cop.InVehicle()) return;
    if (cop.targetId) UpdatePoliceChase(cop);
    // W.1b: in a police station - a look every world tick (the original thinks every 64 ms: every 4th frame,
    // staggered by his id)
    if (!cop.targetId && policeStationAt && ((mFrame ^ (uint32_t)cop.id) & 3u) == 0) PoliceStationCheck(cop);
    // walking the beat: now and then a look at the families' men around him
    cop.policeScan -= dt;
    if (cop.policeScan <= 0) {
        cop.policeScan = (kScanTicks + mRandom.Index(kScanTicksRandom)) * kTick;
        if (!cop.targetId) {
            Agent* suspect = nullptr;
            mGrid.ForEachNear(cop.position.x, cop.position.z, kBeatRadius, [&](Agent& man) {
                if (suspect || !man.alive || man.removed || BloodFamily(man)) return;
                // W.1b: a car counts with its driver ([0x670580]); the passengers are not looked at
                const Car* car = man.InVehicle() ? FindCar(man.vehicleId) : nullptr;
                if (man.InVehicle() && (!car || car->wrecked || car->passengers.empty() || car->passengers.front() != man.id))
                    return;
                const int family = FamilyRelations::CombatFamily(man);
                if (family == FamilyRelations::kNone || DistanceXZ(cop.position, man.position) > kBeatRadius) return;
                if (mRandom.Next01() < Wanted(family) * (car ? kEngageChanceInCar : kEngageChancePerWanted)) suspect = &man;
            });
            if (suspect && suspect->InVehicle())
                LogInfo("police: %s suspects the driver %s (wanted %.0f)", cop.name.c_str(), suspect->name.c_str(),
                        Wanted(FamilyRelations::CombatFamily(*suspect)));
            if (suspect) PoliceEngage(cop, *suspect);
        }
    }
    // the second cop keeps up with his partner
    if (cop.targetId || cop.IsMoving()) return;
    Agent* partner = cop.partnerId ? FindAgent(cop.partnerId) : nullptr;
    if (!partner || !partner->alive) {
        cop.partnerId = 0;
        cop.stationary = false;   // alone now: he walks the beat himself
        return;
    }
    if (cop.id < partner->id) return;   // the first of the two leads (strolls like the civilians)
    cop.stationary = true;              // the second never strolls off alone
    if (DistanceXZ(cop.position, partner->position) > kPartnerDistance)
        MoveTo(cop, mNav.NearestWalkable(partner->position + Vec3(0.9f, 0, 0), 3.f), partner->running);
}

}  // namespace reborn
