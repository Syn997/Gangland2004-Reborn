// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/world/world_police.cpp - The street cops and the families' wanted level (see world.h)
// =====================================================================================================
//  From gangland.exe (class StreetCop, vtable 0x6703fc; the civilian's handlers in vtable 0x670338):
//      wanted level   one number per family, 0 - 999 (Family+0x160; AddWanted 0x4f6320 caps it at 999)
//      shot at        a civilian or a cop a family's man attacks: +20 for his family (0x49c380, 0x49fae0)
//      hurt           a civilian hurt by a family's man: +1000, i.e. at once the highest level (0x49c250)
//      a cop is hit   he goes after the man who hit him (0x49fc00 -> 0x49f9f0)
//      the beat       every 45 - 52 ticks a cop looks at the men of all families within 4 tiles and goes
//                     after one with the chance  wanted level x 0.0005  (0x4a0d10; 999 -> one in two)
//  Reborn's choices until more is known:
//      * a pair of street cops (STREETCOP) walks from every police station; the second follows the first
//        (the original keeps mPoliceStationID and mFollowCopID per cop, the number per station is not known)
//      * a tick is 0.1 s; cops who see a civilian being hurt within their VisualRange step in at once
//      * the wanted level falls by 1 a second (the original's way down - bribing the Chief of Police - is
//        not in Reborn yet)
// =====================================================================================================
#include "core/log.h"
#include "game/characters/character_library.h"
#include "game/world/world.h"

#include <algorithm>

namespace reborn {

namespace {

constexpr float kMaxWanted = 999.f;
constexpr float kEngageChancePerWanted = 0.0005f;   // 0x4a0d10: [0x6703f0]
constexpr float kBeatRadius = 20.f;                 // 4 tiles
constexpr float kTick = 0.1f;
constexpr int kScanTicks = 45, kScanTicksRandom = 8;
constexpr float kWantedFallPerSecond = 1.f;         // Reborn
constexpr float kPartnerDistance = 4.f;
constexpr float kWitnessRadius = 40.f;              // nobody sees further (world_combat.cpp kMaxEngageDistance)

const char* const kCopTypes[] = {"STREETCOP", "STREET_COP", "COP"};

}  // namespace

float World::Wanted(int family) const {
    auto it = mWanted.find(family);
    return it == mWanted.end() ? 0.f : it->second;
}

void World::SetWanted(int family, float level) {
    if (family == FamilyRelations::kNone) return;
    mWanted[family] = std::clamp(level, 0.f, kMaxWanted);
}

int World::SpawnPolicePatrol(const Vec3& station) {
    Agent* first = nullptr;
    int spawned = 0;
    for (int i = 0; i < 2; ++i) {
        Agent* cop = nullptr;
        for (const char* type : kCopTypes)
            if ((cop = Spawn(type, Team::Civilian, station + Vec3(i * 0.9f, 0, 0), mRandom.Range(0, 2 * kPi)))) break;
        if (!cop) break;
        cop->police = true;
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
    Attack(cop, offender, true);   // ordered: he follows the man until one of them is down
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

void World::UpdatePolice(Agent& cop, float dt) {
    if (cop.InVehicle()) return;
    // walking the beat: now and then a look at the families' men around him
    cop.policeScan -= dt;
    if (cop.policeScan <= 0) {
        cop.policeScan = (kScanTicks + mRandom.Index(kScanTicksRandom)) * kTick;
        if (!cop.targetId) {
            Agent* suspect = nullptr;
            mGrid.ForEachNear(cop.position.x, cop.position.z, kBeatRadius, [&](Agent& man) {
                if (suspect || !man.alive || man.InVehicle() || man.removed) return;
                const int family = FamilyRelations::CombatFamily(man);
                if (family == FamilyRelations::kNone || DistanceXZ(cop.position, man.position) > kBeatRadius) return;
                if (mRandom.Next01() < Wanted(family) * kEngageChancePerWanted) suspect = &man;
            });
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
