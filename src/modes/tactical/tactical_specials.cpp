// SPDX-License-Identifier: GPL-3.0-or-later
// modes/tactical/tactical_specials.cpp - TacticalMode: the Businessman and the Lawyer (milestone 9D.10, see tactical_mode.h)
//
//  gangland.exe (docs/formats.md, "Businessman and Lawyer"):
//    BUSINESSMAN (0x4a2e80, type 0x22) and LAWYER (0x4a69f0, type 0x0C) read [Specials] BoostRange, InOfficeBoost,
//    InShopBoost and BribeCost. Their update (0x4a3040 / 0x4a6bb0) works out the income boost every 20 ms
//    (Economy::UpdateBoosts) and finishes a bribe:
//    right click on a CIVILIAN_MALE / CIVILIAN_FEMALE nobody of the family has bribed (0x4a3250): he walks to 4 m of
//        him; the civilian stops for him with chance 0.9 + respect x 0.0001 (0x497ad0); within 5 m the family pays
//        BribeCost (0x4f3d60 - the low-on-cash line if it cannot) and the civilian is the family's (Civilian+0x1D4,
//        0x490810): its eyes - he uncovers the map around him (0x4adc90, VisualRange / 5 tiles) and shows the
//        bribe_civilian marker over his head to that family (0x4b6830).
//    In office (state 10): sitting at work in a building of the family, he raises every business of his family within
//        BoostRange (Reborn: the order is a right click on your safehouse - he takes a seat inside).
#include "modes/tactical/tactical_mode.h"
#include "game/city/building_cost_map.h"
#include "game/city/level.h"
#include "modes/tactical/tactical_internal.h"

#include "audio/audio.h"
#include "core/localization.h"
#include "core/log.h"
#include "core/original_text.h"
#include "core/strings.h"
#include "game/characters/character_library.h"

#include <algorithm>
#include <cmath>

namespace reborn {

namespace {
constexpr float kBribeApproach = 4.f;      // 0x66e770: he walks to this far from the civilian
constexpr float kBribeReach = 5.f;         // 0x670138: 25 = 5 m squared - close enough to pay
constexpr float kBribeGiveUp = 30.f;       // Reborn: seconds before a chase after a civilian is given up
constexpr float kStopChance = 0.9f;        // 0x66f7e0 ...
constexpr float kStopPerRespect = 0.0001f; // 0x670978 x the family's respect

bool CanBribe(const Agent& a) { return a.alive && !a.removed && !a.InVehicle() && a.type->Stats().bribeCost > 0; }
constexpr float kChairClick = 3.f;         // Reborn: your capo sits down on a click this near his office chair
}  // namespace

bool TacticalMode::CanSitInOffice(const Agent& a) const {
    // the original's businessman and lawyer; Reborn: also your capo - the setup without a boss seats him there
    // (charactercmd.inoffice), and he may take his chair again
    return a.alive && !a.removed && !a.InVehicle() &&
           (a.type->Stats().inOfficeBoost > 0 || a.type->Stats().inShopBoost > 0 || a.id == CapoId());
}

bool TacticalMode::OfficeChair(const Business& b, Vec3& chair) const {
    const Level* level = mEconomy.GetLevel();
    if (!level) return false;
    for (int id : {b.front, b.back}) {
        if (id < 0) continue;
        const LevelBuilding& part = level->Buildings()[(size_t)id];
        BuildingCostMap costMap;
        Vec3 spot;
        if (!costMap.Load(part) || !costMap.WorkSpot(spot)) continue;
        chair = BuildingCostMap::ToWorld(part, spot);
        return true;
    }
    return false;
}

const Agent* TacticalMode::SelectedBriber() const {
    for (const Agent& a : mWorld.Agents())
        if (a.selected && a.team == Team::Player && !a.busy && CanBribe(a)) return &a;
    return nullptr;
}

bool TacticalMode::CanBeBribed(const Agent& civilian) const {
    const std::string type = ToUpper(civilian.type->Id());
    return civilian.alive && !civilian.removed && !civilian.InVehicle() && civilian.team == Team::Civilian &&
           !civilian.police && !civilian.Muscle() && civilian.bribedBy != kPlayerFamily &&
           (type == "CIVILIAN_MALE" || type == "CIVILIAN_FEMALE");
}

std::string TacticalMode::SpecialCursor(const Agent* clicked, const Vec3& ground) {
    if (clicked) return CanBeBribed(*clicked) && SelectedBriber() ? "bribe" : "";
    // CursorAction checked: men are selected. Money bags (P.5) wherever there is an economy, crates in family play
    if (const World::Crate* crate = mWorld.CrateAt(ground)) {
        if (crate->money > 0 && ActiveEconomy()) return "pickupmoney";
        if (crate->money <= 0 && mFeatures.family) return "pickupcrate";
    }
    if (!ActiveEconomy()) return "";
    const Business* b = PickedBusiness(ground);
    if (!b || b->destroyed || b->owner != kPlayerFamily || b->kind != BusinessKind::Safehouse) return "";
    Vec3 chair;
    const bool atChair = OfficeChair(*b, chair) && DistanceXZ(chair, ground) < kChairClick;
    for (const Agent& a : mWorld.Agents())
        if (a.selected && a.team == Team::Player && !a.busy && CanSitInOffice(a) && (a.id != CapoId() || atChair)) return "inoffice";
    return "";
}

bool TacticalMode::SpecialOrder(Agent* clicked, const Vec3& ground, std::vector<Agent*>& units, bool run) {
    if (clicked) {
        if (!CanBeBribed(*clicked)) return false;
        auto briber = std::find_if(units.begin(), units.end(), [](const Agent* a) { return CanBribe(*a); });
        if (briber == units.end()) return false;
        Agent& a = **briber;
        mBribeJobs.erase(std::remove_if(mBribeJobs.begin(), mBribeJobs.end(), [&](const BribeJob& j) { return j.agentId == a.id; }),
                         mBribeJobs.end());
        a.targetId = 0;
        a.orderedAttack = false;
        mWorld.MoveTo(a, clicked->position, run);
        mBribeJobs.push_back({a.id, clicked->id, mWorldTime, mWorldTime + 1.f, false});
        Say(OriginalText(text::kBribeCivilian));
        return true;
    }
    // a crate (order 4 of the original's command handler, 0x4cad3b): the nearest of the men walks to it
    const World::Crate* crate = mWorld.CrateAt(ground);
    if (crate && !(crate->money > 0 ? ActiveEconomy() != nullptr : mFeatures.family)) crate = nullptr;
    if (crate) {
        Agent* nearest = nullptr;
        for (Agent* a : units)
            if (a->alive && !a->InVehicle() &&
                (!nearest || DistanceXZ(a->position, crate->position) < DistanceXZ(nearest->position, crate->position)))
                nearest = a;
        if (!nearest) return false;
        mCrateJobs.erase(std::remove_if(mCrateJobs.begin(), mCrateJobs.end(), [&](const CrateJob& j) { return j.agentId == nearest->id; }),
                         mCrateJobs.end());
        nearest->targetId = 0;
        nearest->orderedAttack = false;
        mWorld.MoveTo(*nearest, crate->position, run);
        mCrateJobs.push_back({nearest->id, crate->id, mWorldTime});
        return true;
    }
    if (!ActiveEconomy()) return false;
    Business* b = PickedBusiness(ground);
    if (!b || b->destroyed || b->owner != kPlayerFamily || b->kind != BusinessKind::Safehouse) return false;
    bool any = false;
    Vec3 officeChair;
    const bool hasChair = OfficeChair(*b, officeChair);
    for (Agent* a : units) {
        if (!CanSitInOffice(*a)) continue;
        Vec3 chair;
        if (a->id == CapoId()) {   // your capo: only his own chair, and only when you click there
            if (!hasChair || DistanceXZ(officeChair, ground) >= kChairClick) continue;
            chair = mWorld.Nav().NearestWalkable(officeChair, 2.f);
        } else if (!mEconomy.SpotInside(*b, false, chair)) {
            continue;
        }
        mWorld.MoveTo(*a, chair, run);
        mOfficeJobs.erase(std::remove_if(mOfficeJobs.begin(), mOfficeJobs.end(), [&](const OfficeJob& j) { return j.agentId == a->id; }),
                          mOfficeJobs.end());
        mOfficeJobs.push_back({a->id, chair});
        any = true;
    }
    if (any) Say(Tr("To the office"));
    return any;
}

bool TacticalMode::FetchCrate(Agent& a, int crateId, bool run) {
    const World::Crate* crate = mWorld.FindCrate(crateId);
    std::vector<Agent*> one = {&a};
    return crate && SpecialOrder(nullptr, crate->position, one, run);
}

bool TacticalMode::CrateWanted(int crateId) const {
    return std::none_of(mCrateJobs.begin(), mCrateJobs.end(), [&](const CrateJob& j) { return j.crateId == crateId; });
}

void TacticalMode::PickUpCrate(const World::Crate& crate) {
    if (!crate.script.empty()) {   // a magic pack (world.spawnmagicpack): its script runs
        PackScript(crate.script, crate.scriptArg);
        GetAudio().PlaySound("data/sound/fx/reward.wav", 0.8f);
        return;
    }
    if (crate.money > 0) {   // a money bag (0x488b90): the family gets it all, "You found $ %d!" and the slam
        mFamily.money += crate.money;
        Say(OriginalFormat(text::kFoundMoney, {std::to_string(crate.money)}));
        LogInfo("money bag %d: $%d picked up", crate.id, crate.money);
        GetAudio().PlaySound("data/sound/fx/logo_slam2.wav", 0.8f);
        return;
    }
    for (int pool = 0; pool < Family::kAmmoTypes; ++pool) {
        const int n = crate.contents[(size_t)pool];
        if (n <= 0) continue;
        mFamily.ammo[(size_t)pool] += n;
        std::string text = OriginalText(text::kCrateGot[pool]);
        if (const size_t at = text.find("%d"); at != std::string::npos) text.replace(at, 2, std::to_string(n));
        Say(text);
        LogInfo("crate %d: %d of stock %d picked up", crate.id, n, pool);
    }
    GetAudio().PlaySound("data/sound/fx/reward.wav", 0.8f);
}

void TacticalMode::UpdateSpecials() {
    // crates: picked up within 1.2 m; the order ends if he stops elsewhere or the crate is gone
    for (size_t i = 0; i < mCrateJobs.size();) {
        Agent* a = mWorld.FindAgent(mCrateJobs[i].agentId);
        const World::Crate* crate = mWorld.FindCrate(mCrateJobs[i].crateId);
        bool done = !a || !a->alive || a->InVehicle() || !crate || a->targetId;
        if (!done && DistanceXZ(a->position, crate->position) < 1.2f) {
            done = true;
            const World::Crate taken = *crate;
            mWorld.RemoveCrate(taken.id);
            PickUpCrate(taken);
        } else if (!done && !a->IsMoving() && mWorldTime - mCrateJobs[i].since > 1.f) {
            done = true;
        }
        if (done) mCrateJobs.erase(mCrateJobs.begin() + (long)i);
        else ++i;
    }
    // in office: a seat once he is there (a new order on the way ends it: he stops somewhere else)
    for (size_t i = 0; i < mOfficeJobs.size();) {
        Agent* a = mWorld.FindAgent(mOfficeJobs[i].agentId);
        bool done = !a || !CanSitInOffice(*a);
        if (!done && !a->IsMoving()) {
            done = true;
            if (DistanceXZ(a->position, mOfficeJobs[i].chair) < 1.2f && !a->targetId) {
                mWorld.SitDown(*a);
                if (a->id != CapoId()) mWorld.Say(*a, speech::kInOffice, true);   // the businessman sits down (53)
                LogInfo("office: %s works in the office", a->name.c_str());
            }
        }
        if (done) mOfficeJobs.erase(mOfficeJobs.begin() + (long)i);
        else ++i;
    }
    // bribes
    for (size_t i = 0; i < mBribeJobs.size();) {
        BribeJob& job = mBribeJobs[i];
        Agent* a = mWorld.FindAgent(job.agentId);
        Agent* civilian = mWorld.FindAgent(job.civilianId);
        bool done = !a || !CanBribe(*a) || !civilian || !CanBeBribed(*civilian) || civilian->fleeing ||
                    mWorldTime - job.since > kBribeGiveUp || a->targetId;
        if (!done && !a->IsMoving() && DistanceXZ(a->position, civilian->position) > kBribeReach + 1.5f &&
            mWorldTime > job.nextPath + 1.f)
            done = true;   // he stopped somewhere else: another order
        if (!done) {
            const int family = Economy::FamilyOf(*a);
            const float d = DistanceXZ(a->position, civilian->position);
            // the civilian sees him coming and waits (0x497ad0)
            if (!job.waits && d < kBribeApproach * 3.f && !civilian->stationary) {
                job.waits = true;
                if (mSpecialRandom.Next01() <= kStopChance + mEconomy.Respect(family) * kStopPerRespect) {
                    civilian->path.clear();
                    civilian->pathIndex = 0;
                    civilian->stationary = true;
                }
            }
            if (d <= kBribeReach) {
                done = true;
                a->path.clear();
                a->pathIndex = 0;
                const int cost = a->type->Stats().bribeCost;
                if (mFamily.money < cost) {
                    Say(OriginalText(text::kLowOnCash));
                    mWorld.BossSays(speech::kLowOnCash);
                } else {
                    mFamily.money -= cost;
                    civilian->bribedBy = family;
                    const Vec3 to = civilian->position - a->position;
                    a->yaw = std::atan2(-to.x, -to.z);
                    LogInfo("bribe: %s at %.0f,%.0f paid %s $%d at %.0f,%.0f", a->name.c_str(), a->position.x, a->position.z, civilian->name.c_str(), cost, civilian->position.x, civilian->position.z);
                    Say(Tr("The civilian works for us now - you see what he sees"));
                }
                if (job.waits) civilian->stationary = false;
            } else if (mWorldTime >= job.nextPath) {   // after him: he may still be walking
                job.nextPath = mWorldTime + 1.f;
                const Vec3 to = civilian->position - a->position;
                const Vec3 stop = civilian->position - to * (kBribeApproach * 0.5f / std::max(0.1f, d));
                mWorld.MoveTo(*a, stop, a->running);
            }
        }
        if (done) {
            if (civilian && job.waits && civilian->stationary) civilian->stationary = false;
            mBribeJobs.erase(mBribeJobs.begin() + (long)i);
        } else {
            ++i;
        }
    }
}

}  // namespace reborn
