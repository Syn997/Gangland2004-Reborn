// SPDX-License-Identifier: GPL-3.0-or-later
// modes/tactical/tactical_bombs.cpp - TacticalMode: the Bomber's time bomb (milestone 9D.9, see tactical_mode.h)
//
//  gangland.exe (docs/formats.md, "Time bombs"):
//    Bomber (class 0x4a2140, character type 0x17) right click on a building that is not his family's
//        (0x4a23c0): he walks to its door and plants the bomb (state machine 0x4a2680): kneels for PlaceBombTime
//        ms (bomber.ini [Specials], 10000 - the same key is read for all three levels), then takes 10
//        explosives (family ammo pool 4, 0x4f03b0) and leaves a TimeBomb (0x4ecb50) that goes off 10 s later.
//    on a bomb: he walks there and kneels for DisarmBombTime ms; the bomb is gone.
//    TimeBomb::Explode (0x4ece80): the bomb item goes, the planter gets experience, a BuildingExplosion
//        (0x4ecfd0: the house breaks up, shop_explosion fire ball, explosion.wav, building_collapse.wav), and
//        0x4ecc50 takes the people inside out of the game. Its own blast does no damage (damage 0, radius 0).
//    The car bomb ("Place carbomb", Character+0x2BC) is never switched on in the original.
//
//  Reborn: the house is left as a burnt-out shell (Renderer::SetRuins) and its business is closed for good
//  (Economy::Destroy). A right click plants the bomb at a rival's business; Ctrl + right click also at one that
//  nobody owns (the original allows any building - Reborn asks for Ctrl so that a walk is not a bomb by mistake).
#include "modes/tactical/tactical_mode.h"
#include "modes/tactical/tactical_internal.h"

#include "core/localization.h"
#include "core/log.h"
#include "core/original_text.h"
#include "core/strings.h"
#include "formats/fmp_map.h"
#include "game/characters/character_library.h"
#include "game/city/level.h"
#include "game/campaign/save_game.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace reborn {

namespace {
constexpr int kBombExplosives = 10;        // 0x4a2787: pool 4, 10 of them
constexpr int kExplosivesPool = 4;
constexpr float kBombSeconds = 10.f;       // 0x4a27c2: 10.0
constexpr float kWorkDistance = 1.6f;      // close enough to the door / the bomb to work
constexpr float kRuinAfter = 0.7f;         // seconds: the fire ball hides the house, then the shell shows

bool CanPlant(const Agent& a) {
    return a.alive && !a.removed && !a.InVehicle() && a.type->Stats().placeBombMs > 0;
}
}  // namespace

Business* TacticalMode::BombTarget(const Vec3& ground, int family, bool force) {
    if (!ActiveEconomy()) return nullptr;
    Business* b = PickedBusiness(ground);
    if (!b || b->destroyed || b->owner == family) return nullptr;
    if (b->owner == kNoFamily && !force) return nullptr;
    // one bomb a house
    for (const World::TimeBomb& bomb : mWorld.Bombs())
        if (bomb.business == b->index) return nullptr;
    return b;
}

std::string TacticalMode::BombCursor(const Vec3& ground, bool force) {
    const Agent* bomber = nullptr;
    for (const Agent& a : mWorld.Agents())
        if (a.selected && a.team == Team::Player && !a.busy && CanPlant(a)) {
            bomber = &a;
            break;
        }
    if (!bomber) return "";
    if (mWorld.BombAt(ground) && bomber->type->Stats().disarmBombMs > 0) return "disarmbomb";
    return BombTarget(ground, kPlayerFamily, force) ? "placetimebomb" : "";
}

bool TacticalMode::BombOrder(const Vec3& ground, std::vector<Agent*>& units, bool run, bool force) {
    for (Agent* a : units)
        if (CanPlant(*a)) return StartBombJob(*a, ground, force, run);
    return false;
}

bool TacticalMode::StartBombJob(Agent& bomber, const Vec3& ground, bool force, bool run) {
    BombJob job;
    job.agentId = bomber.id;
    const bool player = bomber.team == Team::Player;
    if (World::TimeBomb* bomb = mWorld.BombAt(ground); bomb && bomber.type->Stats().disarmBombMs > 0) {
        job.disarm = true;
        job.bombId = bomb->id;
        job.spot = bomb->position;
        if (player) Say(OriginalText(text::kDisarmBomb));
    } else if (Business* b = BombTarget(ground, Economy::FamilyOf(bomber), force)) {
        job.business = b->index;
        job.spot = b->entrance;
        if (player) Say(OriginalText(text::kPlaceTimebomb));
    } else {
        return false;
    }
    bomber.targetId = 0;
    bomber.orderedAttack = false;
    mWorld.MoveTo(bomber, job.spot, run);
    mBombJobs.erase(std::remove_if(mBombJobs.begin(), mBombJobs.end(), [&](const BombJob& j) { return j.agentId == bomber.id; }),
                    mBombJobs.end());
    mBombJobs.push_back(job);
    mMarker = job.spot;
    mMarkerTime = mTime;
    mMarkerTint = Vec3(1.f, 0.5f, 0.1f);
    return true;
}

void TacticalMode::UpdateBombs() {
    for (size_t i = 0; i < mBombJobs.size();) {
        BombJob& job = mBombJobs[i];
        Agent* a = mWorld.FindAgent(job.agentId);
        bool done = !a || !CanPlant(*a);
        World::TimeBomb* bomb = job.disarm ? mWorld.FindBomb(job.bombId) : nullptr;
        if (!done && job.disarm && !bomb) done = true;   // it went off, or somebody else defused it
        if (!done && !job.disarm) {
            const std::vector<Business>& list = mEconomy.Businesses();
            done = job.business < 0 || job.business >= (int)list.size() || list[(size_t)job.business].destroyed;
        }
        if (!done && job.workStart < 0) {
            // on his way: there, or given another order (he stopped somewhere else)
            if (!a->IsMoving()) {
                if (DistanceXZ(a->position, job.spot) <= kWorkDistance) {
                    job.workStart = mWorldTime;
                    if (a->Look()->HasAnimation("place_bomb")) a->idleState = "place_bomb";
                    const Vec3 to = job.spot - a->position;
                    if (Length(Vec3(to.x, 0, to.z)) > 0.2f) a->yaw = std::atan2(-to.x, -to.z);
                } else {
                    done = true;
                }
            }
        } else if (!done) {
            const auto& stats = a->type->Stats();
            const float seconds = (job.disarm ? stats.disarmBombMs : stats.placeBombMs) / 1000.f;
            if (a->IsMoving() || a->targetId) {
                done = true;   // another order, or a fight
            } else if (mWorldTime - job.workStart >= seconds) {
                done = true;
                if (job.disarm) {
                    mWorld.RemoveBomb(job.bombId);
                    LogInfo("bomb: %s defused bomb %d", a->name.c_str(), job.bombId);
                    if (a->team == Team::Player) Say(Tr("The bomb is defused"));
                } else {
                    // the explosives: the family's stock (your family only with the weapons system on)
                    const int family = Economy::FamilyOf(*a);
                    int* stock = nullptr;
                    if (a->team == Team::Player) {
                        if (mFeatures.recruiting) stock = &mFamily.ammo[kExplosivesPool];
                    } else if (Family* f = mFamilySystem.Find(family)) {
                        stock = &f->ammo[kExplosivesPool];
                    }
                    if (stock && *stock < kBombExplosives) {
                        LogInfo("bomb: %s has no explosives (%d)", a->name.c_str(), *stock);
                        if (a->team == Team::Player) Say(TrF("Not enough explosives - a bomb takes %1", {std::to_string(kBombExplosives)}));
                    } else {
                        if (stock) *stock -= kBombExplosives;
                        const Vec3 at = a->position + a->Facing() * 0.6f;
                        mWorld.PlaceTimeBomb(at, kBombSeconds, a, family, job.business);
                        mWorld.Say(*a, speech::kBombPlanted);   // the bomber's line (51)
                        LogInfo("bomb: %s planted a bomb at %s", a->name.c_str(), mEconomy.Businesses()[(size_t)job.business].Name().c_str());
                        if (a->team == Team::Player) Say(Tr("The bomb is ticking - 10 seconds!"));
                    }
                }
            }
            if (done && a->idleState == "place_bomb") a->idleState = "idle";
        }
        if (done) {
            if (a && a->idleState == "place_bomb") a->idleState = "idle";
            mBombJobs.erase(mBombJobs.begin() + (long)i);
        } else {
            ++i;
        }
    }
}

void TacticalMode::BombExploded(const World::TimeBomb& bomb) {
    std::vector<Business>& list = mEconomy.Businesses();
    const Level* level = mEconomy.GetLevel();
    if (!level || bomb.business < 0 || bomb.business >= (int)list.size() || list[(size_t)bomb.business].destroyed) {
        mWorld.BuildingExplosion(bomb.position, 5.f);
        return;
    }
    Business& b = list[(size_t)bomb.business];
    const LevelBuilding& front = level->Buildings()[(size_t)b.front];
    Vec3 centre = front.centre;
    float size = std::max(front.tilesX, front.tilesZ) * kTileSize;
    if (b.back >= 0) {
        const LevelBuilding& back = level->Buildings()[(size_t)b.back];
        centre = (centre + back.centre) * 0.5f;
        size += std::max(back.tilesX, back.tilesZ) * kTileSize * 0.5f;
    }
    mWorld.BuildingExplosion(centre, std::clamp(size * 0.7f, 6.f, 18.f));
    // nobody inside lives (0x4ecc50)
    Agent* planter = mWorld.FindAgent(bomb.planterId);
    int killed = 0;
    for (Agent& a : mWorld.Agents()) {
        if (!a.alive || a.removed || a.InVehicle() || !mEconomy.Contains(b, a.position)) continue;
        a.invulnerable = false;
        mWorld.Hurt(a, a.health + a.maxHealth * 10.f, planter && planter->alive && &a != planter ? planter : nullptr);
        ++killed;
    }
    const int owner = b.owner;
    const std::string name = b.Name();
    mEconomy.Destroy(b);
    mRuins.push_back({b.index, mWorldTime});
    LogInfo("bomb: %s is destroyed, %d killed inside", name.c_str(), killed);
    if (planter && planter->alive && bomb.family != kNoFamily) {
        mWorld.AddXp(*planter, 100.f);
        mWorld.Say(*planter, speech::kBuildingDown);   // the bomber's line when it falls (52)
    }
    if (owner == kPlayerFamily) Say(TrF("Your %1 was blown up!", {Tr(name)}));
    else if (bomb.family == kPlayerFamily) Say(TrF("%1 is destroyed", {Tr(name)}));
}

void TacticalMode::DoorsInUse(const std::vector<Vec3>& doors, const std::vector<uint8_t>& has, std::vector<uint8_t>& open) const {
    // polish milestone: a street door stands open while somebody is within 1.4 m of it (Reborn's rule; the original
    // plays dooropening / doorclosing.wav for whoever walks through, 0x5776e0 / 0x5788e0)
    open.assign(doors.size(), 0);
    constexpr float kReach = 1.4f;
    // the doors by squares, so that a man looks only at those beside him (the joined city: 2900 men, 800 buildings)
    constexpr float kSquare = 8.f;
    const auto square = [](float v) { return (int)std::floor(v / kSquare); };
    const auto key = [](int x, int z) { return (int64_t)x << 32 | (uint32_t)z; };
    std::unordered_map<int64_t, std::vector<size_t>> squares;
    for (size_t i = 0; i < doors.size(); ++i)
        if (has[i]) squares[key(square(doors[i].x), square(doors[i].z))].push_back(i);
    for (const Agent& a : mWorld.Agents()) {
        if (!a.alive || a.removed || a.InVehicle()) continue;
        const Vec3& p = a.position;
        for (int z = square(p.z - kReach); z <= square(p.z + kReach); ++z)
            for (int x = square(p.x - kReach); x <= square(p.x + kReach); ++x) {
                const auto here = squares.find(key(x, z));
                if (here == squares.end()) continue;
                for (const size_t i : here->second)
                    if (std::fabs(p.x - doors[i].x) < kReach && std::fabs(p.z - doors[i].z) < kReach) open[i] = 1;
            }
    }
}

void TacticalMode::DoorOpened(int building, const Vec3& door) {
    // 0x5788e0: one of your family coming through the door of your safehouse calls everybody to the mattresses
    // (event 11; only the family's own types have lines for it)
    const Economy* economy = ActiveEconomy();
    if (!economy) return;
    const bool own = std::any_of(economy->Businesses().begin(), economy->Businesses().end(), [&](const Business& b) {
        return b.kind == BusinessKind::Safehouse && b.owner == kPlayerFamily && (b.front == building || b.back == building);
    });
    if (!own) return;
    constexpr float kReach = 1.4f;   // as DoorsInUse
    for (const Agent& a : mWorld.Agents())
        if (a.alive && !a.removed && !a.InVehicle() && a.team == Team::Player &&
            std::fabs(a.position.x - door.x) < kReach && std::fabs(a.position.z - door.z) < kReach &&
            mWorld.Say(a, speech::kMattresses, true))
            return;
}

void TacticalMode::AppendRuins(std::vector<int>& out) const {
    if (!mEconomy.Ready()) return;
    for (const Business& b : mEconomy.Businesses()) {
        if (!b.destroyed) continue;
        // a house that just went up: still standing while the fire ball grows
        const auto ruin = std::find_if(mRuins.begin(), mRuins.end(), [&](const Ruin& r) { return r.business == b.index; });
        if (ruin != mRuins.end() && mWorldTime - ruin->since < kRuinAfter) continue;
        out.push_back(b.front);
        if (b.back >= 0) out.push_back(b.back);
    }
}

void TacticalMode::WriteBombs(SaveWriter& out) const {
    int n = 0;
    for (const World::TimeBomb& b : mWorld.Bombs()) {
        out.Section("Bomb" + std::to_string(++n));
        out.Set("X", b.position.x);
        out.Set("Y", b.position.y);
        out.Set("Z", b.position.z);
        out.Set("Left", b.left);
        out.Set("Planter", b.planterId);
        out.Set("Family", b.family);
        out.Set("Business", b.business);
    }
}

void TacticalMode::ReadBomb(const IniFile::Section& section) {
    const Vec3 at(section.GetFloat("x"), section.GetFloat("y"), section.GetFloat("z"));
    World::TimeBomb& b = mWorld.PlaceTimeBomb(at, std::max(0.1f, section.GetFloat("left", kBombSeconds)), nullptr,
                                              section.GetInt("family", kNoFamily), section.GetInt("business", -1));
    b.planterId = section.GetInt("planter", 0);
}

}  // namespace reborn
