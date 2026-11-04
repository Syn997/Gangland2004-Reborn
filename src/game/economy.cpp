// game/economy.cpp - see economy.h
#include "game/economy.h"

#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/building_cost_map.h"
#include "game/level.h"
#include "game/character_library.h"
#include "game/goods.h"
#include "game/save_game.h"
#include "game/world.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace reborn {

namespace {
// --- the original's numbers (gangland.exe)
constexpr float kRoundSeconds = 5.f;          // a customer spends every 5000 ms
constexpr int kSpendMin = 73, kSpendRange = 128, kSpendDivisor = 200;   // base * (73 + rand & 127) / 200
constexpr float kCollectDistance = 2.f;       // a family member this close to the door collects
constexpr float kPeriodSeconds = 600.f;       // statistics period (600000 ms)
constexpr int kOwnerShare = 50;               // "TAKE OVER - makes you partner, gives you 50%"
constexpr int kExtortShare = 25;              // "EXTORT - gives you 25%"
// --- Reborn's pacing (not in the data files)
constexpr float kCustomerCheckSeconds = 0.6f; // how often a passer-by is considered
constexpr float kNoticeDistance = 7.f;        // passers-by this close to a door may go in
constexpr float kReconsiderSeconds = 25.f;    // ... and think about it again after this long
constexpr float kShoppingDistance = 30.f;     // civilians standing around go to a business this close ...
constexpr float kShoppingChance = 0.5f;       // ... with half the enter probability
constexpr float kMaxVisitSeconds = 120.f;
constexpr float kWalkInSeconds = 40.f;        // give up if the way in takes longer
constexpr float kManagerRespawnSeconds = 120.f;
constexpr float kCollectionCheckSeconds = 0.5f;
constexpr float kRecruitSeconds = 20.f;        // a free table gets a new man for hire this often
// --- the store manager's muscle and respect (gangland.exe 0x494c40, 0x493100, 0x4954f0, 0x495620, 0x4f6370)
constexpr float kMuscleHireSeconds = 60.f;     // a new man 60000 ms after the last one is gone
constexpr int kMuscleMen = 1;                  // one man per business (the original's first jobs; MaxHoodlums is the
                                               // most - the original's own limit for a business is not found yet)
constexpr float kMuscleScanSeconds = 10.f;     // a look round every 10000 + rand & 0x7ff ms ...
constexpr float kMuscleScanRandom = 2.047f;
constexpr float kMuscleWarnSeconds = 30.f;     // ... 30000 ms after a warning
constexpr float kMuscleFightPause = 50.f;      // ... 50000 ms after an attack
constexpr float kExtortDemand = 50.f;          // the dialog asks with 50 (0x4ba79f)
constexpr float kRefuseDemand = 0.01f, kRefuseRespect = 0.0005f, kRefuseRandom = 0.4f;
constexpr float kTakeOverRefusal = 0.8f;
constexpr float kRespectStart = 200.f, kRespectMax = 999.f, kRespectPerBusiness = 16.f;   // 800 / 50
constexpr float kRespectPerCustomer = 2.f, kRespectSeconds = 5.f;
constexpr float kMuscleLeash = 30.f;           // Reborn: the muscle does not chase anybody further from the door
// --- workers (0x579200 calls a free prospect at once; Reborn: one at a time, the nearest within reach)
constexpr float kWorkerCallSeconds = 8.f;
constexpr float kWorkerReach = 50.f;
constexpr float kWorkerWalkSeconds = 60.f;
constexpr uint16_t kWorkPlaceBits = 0x3C0;     // cost bits 6-9: places at tables, stills, seats (docs/formats.md)

int Percent(int amount, int percent) { return amount * percent / 100; }
}  // namespace

bool Business::CanServeLiquor() const {
    return goods::ServesLiquor(frontPart->type) || (backPart && goods::ServesLiquor(backPart->type));
}

std::string Business::Name() const {
    std::string name = frontPart->name.empty() ? frontPart->type : frontPart->name;
    if (backPart && !backPart->name.empty() && backPart->baseRevenue > 0 && backPart->name != frontPart->name)
        name += " / " + backPart->name;
    return name;
}

int Economy::FamilyOf(const Agent& agent) {
    if (agent.family >= 0) return agent.family;   // set by the original scripts' family system
    switch (agent.team) {
    case Team::Player:
    case Team::Ally: return kPlayerFamily;   // the gang and the boss's household
    case Team::Enemy: return 1;              // rivals (one rival family for now)
    default: return kNoFamily;
    }
}

// ================================================================================================ setup

void Economy::Init(const Level& level, World& world, uint32_t seed) {
    mLevel = &level;
    mWorld = &world;
    mRandom.Seed(seed);
    mBusinesses.clear();
    mVisitors.clear();
    const BusinessCatalog& catalog = level.Businesses();
    if (mFamilyNames.empty()) mFamilyNames = {"Your family", "Rivals"};

    const std::vector<LevelBuilding>& buildings = level.Buildings();
    mBusinessOfBuilding.assign(buildings.size(), -1);
    for (const LevelBuilding& building : buildings) {
        if (mBusinessOfBuilding[building.id] >= 0) continue;
        const BusinessPart* part = catalog.PartForTile(building.tileId);
        if (!part) continue;
        Business b;
        b.index = (int)mBusinesses.size();
        // the front part decides which business file it is (backs such as SPEAK_EASY_1 are shared)
        const int partner = level.BuildingPartner(building.id);
        const BusinessPart* partnerPart = partner >= 0 ? catalog.PartForTile(buildings[partner].tileId) : nullptr;
        const bool thisIsFront = part->front || !partnerPart || !partnerPart->front;
        b.front = thisIsFront ? building.id : partner;
        b.back = thisIsFront ? (partnerPart ? partner : -1) : building.id;
        const BusinessDef* def = catalog.DefOf(thisIsFront ? part : partnerPart);
        b.frontPart = thisIsFront ? part : partnerPart;
        b.backPart = b.back >= 0 ? &def->back : nullptr;
        b.kind = def->kind;
        level.BuildingEntrance(b.front, b.entrance);
        // the store manager stands in front of the business's work point (the counter), facing it
        Vec3 point;
        int partWithPoint = b.front;
        if (!b.frontPart->storeManagerType.empty() && level.BusinessWorkPoint(b.front, point, &partWithPoint)) {
            const Vec3 room = buildings[partWithPoint].centre;
            Vec3 toRoom(room.x - point.x, 0, room.z - point.z);
            const float length = std::max(0.001f, Length(toRoom));
            toRoom = toRoom * (1.f / length);
            b.counter = point + toRoom * 0.75f;
            b.counterYaw = std::atan2(-toRoom.x, -toRoom.z);   // looks into the room (facing = (-sin, -cos))
            // the original's own spot for him: the marked cell of the front part's cost map (behind the counter)
            BuildingCostMap costMap;
            Vec3 spot;
            const LevelBuilding& front = buildings[b.front];
            if (costMap.Load(front) && costMap.WorkSpot(spot)) {
                b.counter = BuildingCostMap::ToWorld(front, spot);
                b.counterFromCostMap = true;
                Vec3 toEntrance(b.entrance.x - b.counter.x, 0, b.entrance.z - b.counter.z);   // he looks at the door
                b.counterYaw = std::atan2(-toEntrance.x, -toEntrance.z);
            }
            b.customerSpot = b.counter;   // found on the walk grid once the building is open (FindCustomerSpot)
            b.hasCounter = true;
        }
        // workers: the type of the part that hires them, as many as the building has work places
        b.workerType = goods::WorkerType(b.frontPart->type);
        if (b.workerType.empty() && b.backPart) b.workerType = goods::WorkerType(b.backPart->type);
        if (!b.workerType.empty()) {
            for (const int id : {b.front, b.back}) {
                BuildingCostMap places;
                if (id < 0 || !places.Load(buildings[id])) continue;
                for (int r = 0; r < places.Rows(); ++r)
                    for (int c = 0; c < places.Columns(); ++c)
                        if (places.Cost(c, r) & kWorkPlaceBits) ++b.workerSpots;
            }
            b.workerSpots = std::max(1, b.workerSpots);
        }
        mBusinessOfBuilding[b.front] = b.index;
        if (b.back >= 0) mBusinessOfBuilding[b.back] = b.index;
        mBusinesses.push_back(b);
    }
    LogInfo("Economy: %zu businesses in this level", mBusinesses.size());
}

std::vector<int> Economy::BuildingsToOpen() const {
    std::vector<int> ids;
    for (const Business& b : mBusinesses) {
        // businesses people walk into, safehouses (the bosses live there; the original lets you storm them),
        // and the city's public buildings with an interior: the police station and the churches
        const bool publicBuilding = b.kind == BusinessKind::PoliceStation || b.kind == BusinessKind::Church;
        if (!b.MakesMoney() && !b.hasCounter && b.kind != BusinessKind::Safehouse && !publicBuilding) continue;
        ids.push_back(b.front);
        if (b.back >= 0) ids.push_back(b.back);
    }
    return ids;
}

// ================================================================================================ queries

Business* Economy::OfBuilding(int buildingId) {
    if (buildingId < 0 || buildingId >= (int)mBusinessOfBuilding.size() || mBusinessOfBuilding[buildingId] < 0)
        return nullptr;
    return &mBusinesses[mBusinessOfBuilding[buildingId]];
}

const Business* Economy::OfBuilding(int buildingId) const {
    return const_cast<Economy*>(this)->OfBuilding(buildingId);
}

bool Economy::InBusiness(const Business& b, const Vec3& p, float margin) const {
    return mLevel->InsideBuilding(b.front, p, margin) || (b.back >= 0 && mLevel->InsideBuilding(b.back, p, margin));
}

Business* Economy::At(const Vec3& point) {
    for (Business& b : mBusinesses)
        if (InBusiness(b, point)) return &b;
    return nullptr;
}

Business* Economy::HiringAt(int agentId) {
    if (agentId == 0) return nullptr;
    for (Business& b : mBusinesses)
        for (const Business::Recruit& r : b.recruits)
            if (r.agentId == agentId) return &b;
    return nullptr;
}

void Economy::TakeRecruit(int agentId) {
    for (Business& b : mBusinesses) {
        auto& list = b.recruits;
        const size_t before = list.size();
        list.erase(std::remove_if(list.begin(), list.end(), [&](const Business::Recruit& r) { return r.agentId == agentId; }),
                   list.end());
        if (list.size() != before) {
            b.nextRecruit = std::max(b.nextRecruit, mTime + kRecruitSeconds);
            return;
        }
    }
}

bool Economy::RandomSpotInside(const Business& b, bool back, Vec3& out) {
    const int id = back && b.back >= 0 ? b.back : b.front;
    const LevelBuilding& building = mLevel->Buildings()[id];
    const float halfX = building.tilesX * kTileSize * 0.5f - 1.2f, halfZ = building.tilesZ * kTileSize * 0.5f - 1.2f;
    const NavGrid& nav = mWorld->Nav();
    for (int attempt = 0; attempt < 30; ++attempt) {
        const Vec3 p = building.centre + Vec3(mRandom.Range(-halfX, halfX), 0, mRandom.Range(-halfZ, halfZ));
        if (!nav.WalkableAt(p)) continue;
        const std::vector<Vec3> path = nav.FindPath(b.entrance, p, 20000);   // reachable from the street
        if (!path.empty() && DistanceXZ(path.back(), p) < 0.8f) {
            out = p;
            return true;
        }
    }
    return false;
}

void Economy::UpdateRecruits(float time) {
    for (Business& b : mBusinesses) {
        // men leave their tables when they are hired, die or the business is no longer the family's
        const bool open = CanHireIn(b, kPlayerFamily);
        for (size_t i = 0; i < b.recruits.size();) {
            Agent* a = mWorld->FindAgent(b.recruits[i].agentId);
            const bool gone = !a || !a->alive || a->team != Team::Civilian || a->fleeing;
            if (gone || !open) {
                if (a && a->team == Team::Civilian) a->stationary = false;
                b.recruits.erase(b.recruits.begin() + i);
            } else {
                ++i;
            }
        }
        if (!open || time < b.nextRecruit) continue;
        // a free table in the front or the back part
        for (const bool back : {false, true}) {
            const BusinessPart* part = back ? b.backPart : b.frontPart;
            if (!part || part->recruits.empty() || part->tableRecruitSize <= 0) continue;
            const int seated = (int)std::count_if(b.recruits.begin(), b.recruits.end(),
                                                  [&](const Business::Recruit& r) { return r.back == back; });
            if (seated >= part->tableRecruitSize) continue;
            // the type by Attraction
            int total = 0;
            for (const BusinessRecruit& r : part->recruits) total += std::max(1, r.attraction);
            int pick = mRandom.Index(std::max(1, total));
            const BusinessRecruit* chosen = &part->recruits.front();
            for (const BusinessRecruit& r : part->recruits) {
                pick -= std::max(1, r.attraction);
                if (pick < 0) {
                    chosen = &r;
                    break;
                }
            }
            Vec3 spot;
            b.nextRecruit = time + kRecruitSeconds;
            if (!RandomSpotInside(b, back, spot)) break;
            Agent* a = mWorld->Spawn(chosen->type, Team::Civilian, spot, mRandom.Range(0, 2 * kPi));
            if (!a) break;
            a->position = Vec3(spot.x, a->position.y, spot.z);
            a->stationary = true;
            b.recruits.push_back({a->id, back});
            break;   // one at a time
        }
    }
}

Business* Economy::ManagedBy(int agentId) {
    if (agentId == 0) return nullptr;
    for (Business& b : mBusinesses)
        if (b.storeManagerId == agentId) return &b;
    return nullptr;
}

void Economy::SetFamilyName(int family, const std::string& name) {
    if (family < 0) return;
    if ((int)mFamilyNames.size() <= family) mFamilyNames.resize(family + 1, "Family");
    mFamilyNames[family] = name;
}

std::string Economy::FamilyName(int family) const {
    if (family < 0) return "nobody";
    return family < (int)mFamilyNames.size() ? mFamilyNames[family] : "Family " + std::to_string(family);
}

// ================================================================================================ dealing

DealState Economy::CanExtort(const Business& b, int family) const {
    if (b.extortioner != kNoFamily) return DealState::AlreadyDone;
    // nothing to take from: no customers, city buildings, safehouses, homes - or a family owns it
    if (!b.MakesMoney() || b.frontPart->npcBuilding || b.owner != kNoFamily) return DealState::NotPossible;
    (void)family;
    return DealState::Possible;
}

DealState Economy::CanTakeOver(const Business& b, int family, int money) const {
    if (b.owner == family) return DealState::AlreadyDone;
    if (!b.CanBeOwned() || b.owner != kNoFamily) return DealState::NotPossible;
    if (b.extortioner != kNoFamily && b.extortioner != family) return DealState::NotPossible;
    if (money < b.Cost()) return DealState::TooExpensive;
    return DealState::Possible;
}

void Economy::SetOwner(Business& b, int family) {
    b.owner = family;
    if (family != kNoFamily && b.extortioner == family) StopExtortion(b);
    if (family != kNoFamily) DismissMuscle(b);   // the deal is made: the muscle leaves (0x574910)
}

void Economy::StartExtortion(Business& b, int family, int sharePercent) {
    b.extortioner = family;
    b.extortShare = std::clamp(sharePercent, 0, 100);
    if (family != kNoFamily) DismissMuscle(b);   // 0x5748b0
}

int Economy::MuscleReady(const Business& b) const {
    int n = 0;
    for (int id : b.muscle)
        if (const Agent* m = mWorld->FindAgent(id); m && m->alive && !m->Paralyzed() &&
                                                    (InBusiness(b, m->position, 1.f) || DistanceXZ(m->position, b.entrance) < 6.f))
            ++n;
    return n;
}

bool Economy::Agrees(Business& b, Agent& dealer, bool takeOver) {
    const int family = FamilyOf(dealer);
    bool refuses = false;
    if (MuscleReady(b) > 0) {
        refuses = takeOver ? mRandom.Next01() < kTakeOverRefusal
                           : kExtortDemand * kRefuseDemand - Respect(family) * kRefuseRespect >= mRandom.Next01() * kRefuseRandom;
    }
    LogInfo("economy: %s %s %s (%d muscle, respect %d)", b.Name().c_str(), refuses ? "refuses" : "agrees to",
            takeOver ? "the take-over" : "the extortion", MuscleReady(b), Respect(family));
    if (!refuses) return true;
    if (Agent* manager = mWorld->FindAgent(b.storeManagerId); manager && manager->alive)
        mWorld->Say(*manager, takeOver ? speech::kWontSell : speech::kWontPay, family == kPlayerFamily);
    MuscleAttack(b, dealer);
    return false;
}

int Economy::Respect(int family) const {
    auto it = mRespect.find(family);
    return (int)(it == mRespect.end() ? kRespectStart : it->second);
}

void Economy::UpdateRespect() {
    // 0x48f440 -> 0x4f6370: a civilian at a business a family owns gives it 2 (every 5000 + rand & 0x3ff ms)
    std::unordered_map<int, int> businesses;
    for (const Business& b : mBusinesses) {
        if (b.owner != kNoFamily) ++businesses[b.owner];
        if (b.extortioner != kNoFamily && b.extortioner != b.owner) ++businesses[b.extortioner];
    }
    for (const Business& b : mBusinesses) {
        if (b.owner == kNoFamily) continue;
        const int customers = Customers(b.index);
        if (customers <= 0) continue;
        const float cap = std::min(kRespectMax, kRespectStart + kRespectPerBusiness * businesses[b.owner]);
        float& respect = mRespect.try_emplace(b.owner, kRespectStart).first->second;
        if (respect < cap) respect = std::min(cap, respect + kRespectPerCustomer * customers);
    }
}

void Economy::MuscleAttack(Business& b, Agent& target) {
    for (int id : b.muscle)
        if (Agent* m = mWorld->FindAgent(id); m && m->alive && m->targetId != target.id) {
            m->stationary = false;
            mWorld->Attack(*m, target, true);
        }
}

void Economy::DismissMuscle(Business& b) {
    // 0x492e50: they walk out and go about their business (Reborn: as ordinary passers-by)
    for (int id : b.muscle)
        if (Agent* m = mWorld->FindAgent(id); m && m->alive) {
            m->muscleOf = -1;
            m->targetId = 0;
            m->orderedAttack = false;
            m->stationary = false;
            mWorld->MoveTo(*m, mWorld->Nav().RandomWalkable(mRandom, b.entrance, 12.f), false);
        }
    b.muscle.clear();
    b.muscleHireTimer = -1;
    b.muscleWarned = false;
}

void Economy::HireMuscle(Business& b) {
    // the first one leads (HOODLUM_LEADER), the others are HOODLUMs - or the business's own HoodlumType
    bool leader = false;
    for (int id : b.muscle)
        if (const Agent* m = mWorld->FindAgent(id); m && m->alive && ToUpper(m->type->Id()) == "HOODLUM_LEADER") leader = true;
    const std::string type = !b.frontPart->hoodlumType.empty() ? b.frontPart->hoodlumType : leader ? "HOODLUM" : "HOODLUM_LEADER";
    Vec3 spot;
    if (!RandomSpotInside(b, false, spot)) return;
    Agent* a = mWorld->Spawn(type, Team::Civilian, spot, mRandom.Range(0, 2 * kPi));
    if (!a) return;
    a->position = Vec3(spot.x, a->position.y, spot.z);
    a->muscleOf = b.index;
    a->stationary = true;
    b.muscle.push_back(a->id);
    LogInfo("economy: %s hires a %s (%zu muscle)", b.Name().c_str(), type.c_str(), b.muscle.size());
}

void Economy::UpdateMuscle(Business& b, float time) {
    // who is still there
    b.muscle.erase(std::remove_if(b.muscle.begin(), b.muscle.end(), [&](int id) {
                       const Agent* m = mWorld->FindAgent(id);
                       return !m || !m->alive || m->removed || m->muscleOf != b.index;
                   }),
                   b.muscle.end());
    Agent* manager = mWorld->FindAgent(b.storeManagerId);
    const bool managed = manager && manager->alive;
    const bool neutral = b.owner == kNoFamily && b.extortioner == kNoFamily;
    if (!b.muscle.empty() && !neutral) DismissMuscle(b);   // a deal made by a script
    if (!managed || !neutral || b.frontPart->maxHoodlums <= 0) return;

    // the store manager hires (0x494c40): not while a family's man is inside. In the original's first jobs one man
    // waits in the arms dealer's shop and in the bistro when you come (the user's play of the original): Reborn hires
    // the first one at the start and a new one 60 s after the last is gone
    const bool first = b.muscleHireTimer < 0;
    const bool full = (int)b.muscle.size() >= std::min(kMuscleMen, b.frontPart->maxHoodlums);
    if (full) b.muscleHireTimer = time;   // the minute counts from when one is missing
    if (!full && (first || time - b.muscleHireTimer > kMuscleHireSeconds)) {
        b.muscleHireTimer = time;
        bool familyInside = false;
        for (const Agent& a : mWorld->Agents())
            if (a.alive && !a.InVehicle() && FamilyOf(a) != kNoFamily && InBusiness(b, a.position)) {
                familyInside = true;
                break;
            }
        if (!familyInside) HireMuscle(b);
    }
    if (b.muscle.empty()) return;

    // somebody hurt the store manager: they go after him (0x495250)
    if (manager->lastAttackerId)
        if (Agent* attacker = mWorld->FindAgent(manager->lastAttackerId); attacker && attacker->alive) {
            MuscleAttack(b, *attacker);
            manager->lastAttackerId = 0;
        }
    // one of them fights: the others help (0x493100)
    Agent* fighting = nullptr;
    for (int id : b.muscle)
        if (Agent* m = mWorld->FindAgent(id); m && m->targetId)
            if (Agent* t = mWorld->FindAgent(m->targetId); t && t->alive) fighting = t;
    if (fighting) MuscleAttack(b, *fighting);

    // a look round: a family's man inside is warned first, attacked at the next look (0x493100)
    if (time >= b.muscleScanAt) {
        Agent* intruder = nullptr;
        for (Agent& a : mWorld->Agents())
            if (a.alive && !a.InVehicle() && FamilyOf(a) != kNoFamily && !a.busy && InBusiness(b, a.position)) {
                intruder = &a;
                break;
            }
        const bool warned = b.muscleWarned;
        b.muscleWarned = false;
        b.muscleScanAt = time + kMuscleScanSeconds + mRandom.Range(0, kMuscleScanRandom);
        if (intruder && !warned) {
            b.muscleWarned = true;
            b.muscleScanAt = time + kMuscleWarnSeconds;
            if (Agent* m = mWorld->FindAgent(b.muscle.front())) mWorld->Say(*m, speech::kTaunt, FamilyOf(*intruder) == kPlayerFamily);
            LogInfo("economy: the muscle of %s warns %s", b.Name().c_str(), intruder->name.c_str());
        } else if (intruder) {
            b.muscleScanAt = time + kMuscleFightPause;
            LogInfo("economy: the muscle of %s attacks %s", b.Name().c_str(), intruder->name.c_str());
            MuscleAttack(b, *intruder);
        }
    }
    // back to the business after a fight (Reborn: they stop chasing 30 m from the door)
    for (int id : b.muscle) {
        Agent* m = mWorld->FindAgent(id);
        if (!m) continue;
        if (m->targetId) {
            const Agent* t = mWorld->FindAgent(m->targetId);
            if (t && t->alive && DistanceXZ(t->position, b.entrance) < kMuscleLeash) continue;
            m->targetId = 0;
            m->orderedAttack = false;
        }
        if (!m->IsMoving() && !m->Paralyzed() && !InBusiness(b, m->position)) {
            Vec3 spot;
            if (RandomSpotInside(b, false, spot)) mWorld->MoveTo(*m, spot, false);
            m->stationary = true;
        }
    }
}

void Economy::StopExtortion(Business& b) {
    b.extortioner = kNoFamily;
    b.extortTill = 0;
}

// ================================================================================================ frame

void Economy::Update(float dt, float time) {
    if (!Ready() || dt <= 0) return;
    mTime = time;
    UpdateStoreManagers(time);
    for (Business& b : mBusinesses)
        if (b.hasCounter) UpdateMuscle(b, time);
    if (time >= mNextRespect) {
        mNextRespect = time + kRespectSeconds;
        UpdateRespect();
    }
    UpdateCustomers(time);
    UpdateRecruits(time);
    for (Business& b : mBusinesses) {
        UpdateProduction(b, time);
        if (!b.workerType.empty()) UpdateWorkers(b, time);
    }
    if (time >= mNextCollection) {
        mNextCollection = time + kCollectionCheckSeconds;
        UpdateCollection(time);
    }
    for (Business& b : mBusinesses)
        if (time - b.periodStart > kPeriodSeconds) {
            b.periodStart = time;
            b.earnedPeriod = 0;
        }
}

int Economy::Customers(int business) const {
    return (int)std::count_if(mVisitors.begin(), mVisitors.end(), [&](const Visitor& v) { return v.business == business; });
}

std::vector<EconomyEvent> Economy::TakeEvents() {
    std::vector<EconomyEvent> events;
    events.swap(mEvents);
    return events;
}

void Economy::UpdateStoreManagers(float time) {
    for (Business& b : mBusinesses) {
        if (!b.hasCounter) continue;
        Agent* manager = mWorld->FindAgent(b.storeManagerId);
        if (manager && manager->alive) {
            // back to the counter once the shooting is over
            if (!manager->fleeing && !manager->IsMoving() && DistanceXZ(manager->position, b.counter) > 1.f)
                mWorld->MoveTo(*manager, b.counter, false);
            else if (!manager->IsMoving() && DistanceXZ(manager->position, b.counter) <= 1.f)
                manager->yaw = b.counterYaw;
            continue;
        }
        if (manager && !manager->alive && b.storeManagerRespawn <= 0) b.storeManagerRespawn = time + kManagerRespawnSeconds;
        if (manager && time < b.storeManagerRespawn) continue;
        Agent* a = mWorld->Spawn(b.frontPart->storeManagerType, Team::Civilian, b.counter, b.counterYaw);
        if (!a) {
            b.hasCounter = false;   // character missing from the game files: no manager here
            continue;
        }
        a->position = Vec3(b.counter.x, a->position.y, b.counter.z);
        FindCustomerSpot(b);
        a->yaw = b.counterYaw;
        a->stationary = true;
        b.storeManagerId = a->id;
        b.storeManagerRespawn = 0;
    }
}

void Economy::FindCustomerSpot(Business& b) {
    // the manager usually stands behind his bar: the spot is the nearest place in front of it that can be
    // reached from the street
    const NavGrid& nav = mWorld->Nav();
    if (b.counterFromCostMap) {
        // he stands on the original's work spot facing the door: the customer stands across the counter, on the
        // way to the door (not in the staff area behind it, which is also reachable)
        Vec3 toDoor(b.entrance.x - b.counter.x, 0, b.entrance.z - b.counter.z);
        const float length = Length(toDoor);
        if (length > 0.5f) {
            toDoor = toDoor * (1.f / length);
            const Vec3 side(-toDoor.z, 0, toDoor.x);
            for (float d = 1.5f; d <= std::min(6.f, length); d += 0.25f)
                for (float s : {0.f, 0.6f, -0.6f}) {
                    const Vec3 p = b.counter + toDoor * d + side * s;
                    if (!nav.WalkableAt(p) || !InBusiness(b, p)) continue;
                    const std::vector<Vec3> path = nav.FindPath(b.entrance, p, 20000);
                    if (!path.empty() && DistanceXZ(path.back(), p) < 0.8f) {
                        b.customerSpot = p;
                        return;
                    }
                }
        }
    }
    float best = 1e9f;
    for (float radius = 1.f; radius <= 4.f; radius += 0.5f)
        for (int step = 0; step < 16; ++step) {
            const float angle = step * (2 * kPi / 16);
            const Vec3 p = b.counter + Vec3(std::cos(angle) * radius, 0, std::sin(angle) * radius);
            if (!nav.WalkableAt(p) || !InBusiness(b, p) || radius >= best) continue;
            const std::vector<Vec3> path = nav.FindPath(b.entrance, p, 20000);
            if (!path.empty() && DistanceXZ(path.back(), p) < 0.8f) {
                best = radius;
                b.customerSpot = p;
            }
        }
}

void Economy::UpdateCustomers(float time) {
    // visitors: walking in, spending, leaving
    for (size_t i = 0; i < mVisitors.size();) {
        Visitor& v = mVisitors[i];
        Agent* a = mWorld->FindAgent(v.agentId);
        Business& b = mBusinesses[v.business];
        bool done = false;
        if (!a || !a->alive || a->fleeing) {
            done = true;
            if (a) a->stationary = false;
        } else if (!v.arrived) {
            if (!a->IsMoving() && InBusiness(b, a->position)) {
                v.arrived = true;
                v.nextRound = time + kRoundSeconds;
                v.giveUpAt = time + kMaxVisitSeconds;
            } else if (time > v.giveUpAt || (!a->IsMoving() && !InBusiness(b, a->position))) {
                EndVisit(v, false);
                done = true;
            }
        } else if (time >= v.nextRound) {
            const BusinessPart* part = v.back && b.backPart ? b.backPart : b.frontPart;
            // money is only made where somebody owns or extorts the business
            if (b.owner != kNoFamily || b.extortioner != kNoFamily) {
                const int base = part->baseRevenue * SpendFactor(b, v.back);
                const int spent = base * (kSpendMin + mRandom.Index(kSpendRange)) / kSpendDivisor;
                if (spent > 0) {
                    Credit(b, spent, a->position);
                    ProduceForCustomer(b, v.back && b.backPart);
                }
            }
            v.nextRound = time + kRoundSeconds;
            if (time > v.giveUpAt || !mRandom.Chance(b.frontPart->civilianStay / 100.f)) {
                EndVisit(v, true);
                done = true;
            }
        }
        if (done) mVisitors.erase(mVisitors.begin() + i);
        else ++i;
    }

    // passers-by: a civilian walking past an open door goes in with CivilianEnterProbability
    if (time < mNextCustomerCheck) return;
    mNextCustomerCheck = time + kCustomerCheckSeconds;
    for (Agent& a : mWorld->Agents()) {
        if (a.team != Team::Civilian || a.police || a.Muscle() || !a.alive || a.fleeing || a.stationary || a.InVehicle()) continue;
        float& next = mNextConsidered[a.id];
        if (time < next) continue;
        // a passer-by notices the door he walks past; somebody standing around picks a place to go to
        Business* best = nullptr;
        const float reach = a.IsMoving() ? kNoticeDistance : kShoppingDistance;
        float bestScore = 1e9f;
        for (Business& b : mBusinesses) {
            if (!b.MakesMoney()) continue;
            const float d = DistanceXZ(a.position, b.entrance);
            if (d > reach) continue;
            const float score = d * mRandom.Range(0.5f, 1.5f);
            if (score < bestScore) {
                bestScore = score;
                best = &b;
            }
        }
        if (!best) continue;
        next = time + kReconsiderSeconds;
        const int enter = std::max(best->frontPart->civilianEnter, best->backPart ? best->backPart->civilianEnter : 0);
        if (mRandom.Chance(enter / 100.f * (a.IsMoving() ? 1.f : kShoppingChance))) StartVisit(a, *best, time);
    }
}

void Economy::StartVisit(Agent& civilian, Business& b, float time) {
    // the part he goes to: the front, or the back if it earns money too (half of the customers)
    const bool backEarns = b.backPart && b.backPart->baseRevenue > 0 && b.back >= 0;
    const bool frontEarns = b.frontPart->baseRevenue > 0;
    const bool back = backEarns && (!frontEarns || mRandom.Chance(0.5f));
    const LevelBuilding& building = mLevel->Buildings()[back ? b.back : b.front];
    const float halfX = building.tilesX * kTileSize * 0.5f - 1.5f, halfZ = building.tilesZ * kTileSize * 0.5f - 1.5f;
    Vec3 target;
    bool found = false;
    for (int attempt = 0; attempt < 30 && !found; ++attempt) {
        target = building.centre + Vec3(mRandom.Range(-halfX, halfX), 0, mRandom.Range(-halfZ, halfZ));
        found = mWorld->Nav().WalkableAt(target);
    }
    if (!found) return;
    mWorld->MoveTo(civilian, target, false);
    // the point may be unreachable (behind a bar): the path then ends somewhere else - stay outside
    if (civilian.path.empty() || !InBusiness(b, civilian.path.back())) {
        civilian.path.clear();
        civilian.pathIndex = 0;
        return;
    }
    civilian.stationary = true;
    Visitor v;
    v.agentId = civilian.id;
    v.business = b.index;
    v.back = back;
    v.giveUpAt = time + kWalkInSeconds;
    mVisitors.push_back(v);
}

void Economy::EndVisit(Visitor& v, bool walkOut) {
    Agent* a = mWorld->FindAgent(v.agentId);
    if (!a) return;
    a->stationary = false;
    if (walkOut) {
        const Business& b = mBusinesses[v.business];
        const Vec3 outside = mWorld->Nav().RandomWalkable(mRandom, b.entrance, 6.f);
        mWorld->MoveTo(*a, InBusiness(b, outside) ? b.entrance : outside, false);
    }
}

void Economy::Credit(Business& b, int amount, const Vec3& where) {
    int toOwner = 0, toExtortioner = 0;
    if (b.owner != kNoFamily) toOwner = Percent(amount, kOwnerShare);
    if (b.extortioner != kNoFamily) toExtortioner = std::max(1, Percent(amount, b.extortShare));
    b.ownerTill += toOwner;
    b.extortTill += toExtortioner;
    b.earnedPeriod += toOwner + toExtortioner;
    b.earnedTotal += toOwner + toExtortioner;
    const int playerShare = (b.owner == kPlayerFamily ? toOwner : 0) + (b.extortioner == kPlayerFamily ? toExtortioner : 0);
    if (playerShare > 0) mEvents.push_back({EconomyEvent::Kind::Spent, where, playerShare, kPlayerFamily});
}

void Economy::UpdateCollection(float time) {
    (void)time;
    for (Business& b : mBusinesses) {
        if (b.ownerTill <= 0 && b.extortTill <= 0) continue;
        for (const Agent& a : mWorld->Agents()) {
            if (!a.alive || a.InVehicle()) continue;
            const int family = FamilyOf(a);
            if (family == kNoFamily || (family != b.owner && family != b.extortioner)) continue;
            if (!InBusiness(b, a.position) && DistanceXZ(a.position, b.entrance) > kCollectDistance) continue;
            int amount = 0;
            if (family == b.owner) std::swap(amount, b.ownerTill);
            if (family == b.extortioner) {
                amount += b.extortTill;
                b.extortTill = 0;
            }
            if (amount <= 0) continue;
            const int kept = onCollect ? onCollect(family, amount) : amount;
            if (kept > 0) mEvents.push_back({EconomyEvent::Kind::Collected, a.position, kept, family});
        }
    }
}

// ================================================================================================ goods

std::vector<int> Economy::AvailableGoods() const {
    bool has[goods::kTypes] = {};
    for (const Business& b : mBusinesses)
        for (const BusinessPart* part : {b.frontPart, b.backPart})
            if (part) {
                const int type = goods::Parse(part->production.type);
                if (goods::Valid(type)) has[type] = true;
            }
    std::vector<int> types;
    for (int t = 1; t < goods::kTypes; ++t)
        if (has[t]) types.push_back(t);
    return types;
}

int Economy::Workers(const Business& b) const {
    int n = 0;
    for (int id : b.workers)
        if (const Agent* w = mWorld->FindAgent(id); w && w->alive && !w->removed) ++n;
    return n;
}

int Economy::Production(const Business& b, int& type) const {
    // 0x5722d0: Base + Worker x workers, divided by 2 for an extortioner; parts that live off customers make
    // theirs per paid round instead (counted here as nothing)
    type = 0;
    int divisor = 1;
    if (b.GoodsFamily(divisor) == kNoFamily) return 0;
    int amount = 0;
    for (const BusinessPart* part : {b.frontPart, b.backPart}) {
        if (!part || part->production.civilianDependent) continue;
        const int t = goods::Parse(part->production.type);
        if (!goods::Valid(t)) continue;
        type = t;
        amount += part->production.base / divisor;
        if (!b.workerType.empty()) amount += part->production.worker * Workers(b) / divisor;
    }
    return amount;
}

void Economy::UpdateProduction(Business& b, float time) {
    // the arms dealer's deliveries: every 60000 ms, whether or not anybody gets them (0x571cd0)
    if (b.kind == BusinessKind::ArmsDealer && time >= b.nextDelivery) {
        b.nextDelivery = time + goods::kDeliverySeconds;
        int divisor = 1;
        const int family = b.GoodsFamily(divisor);
        const int factor = ToUpper(b.frontPart->type) == "ARMS_DEALER_2" ? 2 : 1;
        if (family != kNoFamily && onAmmo)
            for (int pool = 0; pool < 6; ++pool)
                if (const int n = factor * goods::kArmsDelivery[pool] / divisor; n > 0) onAmmo(family, pool, n);
    }
    // goods every 3000 ms (0x572370), front and back
    if (time < b.nextProduction) return;
    b.nextProduction = time + goods::kProductionSeconds;
    int divisor = 1;
    const int family = b.GoodsFamily(divisor);
    if (family == kNoFamily || !onGoods) return;
    for (const BusinessPart* part : {b.frontPart, b.backPart}) {
        if (!part || part->production.civilianDependent) continue;
        const int type = goods::Parse(part->production.type);
        if (!goods::Valid(type)) continue;
        int amount = part->production.base / divisor;
        if (!b.workerType.empty()) amount += part->production.worker * Workers(b) / divisor;
        if (amount > 0) onGoods(family, type, amount);
    }
}

void Economy::ProduceForCustomer(const Business& b, bool back) {
    // 0x5723e0: a customer paid in this part - a part that lives off its customers makes its Base
    const BusinessPart* part = back ? b.backPart : b.frontPart;
    int divisor = 1;
    const int family = b.GoodsFamily(divisor);
    if (!part || !part->production.civilianDependent || family == kNoFamily || !onGoods) return;
    const int type = goods::Parse(part->production.type);
    if (goods::Valid(type) && part->production.base / divisor > 0) onGoods(family, type, part->production.base / divisor);
}

int Economy::SpendFactor(Business& b, bool back) {
    // 0x572970: in the back of a speak-easy or gambling den the owner's liquor doubles what a customer pays
    if (!back || !b.serveLiquor || b.owner == kNoFamily || !b.backPart || !goods::ServesLiquor(b.backPart->type)) return 1;
    return onUseGoods && onUseGoods(b.owner, goods::kLiquor, goods::kLiquorPerRound) ? 2 : 1;
}

void Economy::DismissWorkers(Business& b) {
    for (int id : b.workers)
        if (Agent* w = mWorld->FindAgent(id); w && w->alive) {
            w->workerOf = -1;
            w->stationary = false;
            mWorld->MoveTo(*w, mWorld->Nav().RandomWalkable(mRandom, b.entrance, 15.f), false);
        }
    b.workers.clear();
    if (Agent* c = mWorld->FindAgent(b.workerCalled)) c->stationary = false;
    b.workerCalled = 0;
}

void Economy::UpdateWorkers(Business& b, float time) {
    b.workers.erase(std::remove_if(b.workers.begin(), b.workers.end(), [&](int id) {
                        const Agent* w = mWorld->FindAgent(id);
                        return !w || !w->alive || w->removed || w->workerOf != b.index;
                    }),
                    b.workers.end());
    if (b.owner == kNoFamily && b.extortioner == kNoFamily) {
        if (!b.workers.empty() || b.workerCalled) DismissWorkers(b);
        return;
    }
    // the called prospect walks in and starts work: the worker type takes his place (World::RecruitWorker)
    if (b.workerCalled) {
        Agent* c = mWorld->FindAgent(b.workerCalled);
        if (!c || !c->alive || c->fleeing || c->team != Team::Civilian || time > b.workerGiveUpAt) {
            if (c) c->stationary = false;
            b.workerCalled = 0;
        } else if (!c->IsMoving()) {
            if (InBusiness(b, c->position)) {
                Agent* w = mWorld->Spawn(b.workerType, Team::Civilian, c->position, c->yaw);
                if (w) {
                    w->position = c->position;
                    w->workerOf = b.index;
                    w->stationary = true;
                    b.workers.push_back(w->id);
                    mWorld->Remove(*c);
                    LogInfo("economy: %s takes on a %s (%zu workers)", b.Name().c_str(), b.workerType.c_str(), b.workers.size());
                } else {
                    c->stationary = false;
                    b.workerSpots = 0;   // the type is missing from the game files
                }
            } else {
                c->stationary = false;   // he could not get in
            }
            b.workerCalled = 0;
        }
        return;
    }
    if ((int)b.workers.size() >= b.workerSpots || time < b.workerCallAt) return;
    b.workerCallAt = time + kWorkerCallSeconds;
    // the nearest passer-by who is free
    Agent* best = nullptr;
    float bestDistance = kWorkerReach;
    for (Agent& a : mWorld->Agents()) {
        if (a.team != Team::Civilian || a.police || a.Muscle() || a.workerOf >= 0 || !a.alive || a.fleeing || a.stationary ||
            a.InVehicle() || a.family >= 0)
            continue;
        const float d = DistanceXZ(a.position, b.entrance);
        if (d < bestDistance) {
            bestDistance = d;
            best = &a;
        }
    }
    Vec3 spot;
    if (!best || !RandomSpotInside(b, false, spot)) return;
    mWorld->MoveTo(*best, spot, false);
    if (best->path.empty()) return;
    best->stationary = true;
    b.workerCalled = best->id;
    b.workerGiveUpAt = time + kWorkerWalkSeconds;
}

// ================================================================================================ saving

void Economy::Write(SaveWriter& out) const {
    out.Section("Economy");
    std::string names;
    for (const std::string& n : mFamilyNames) names += (names.empty() ? "" : ",") + n;
    out.Set("Families", names);
    std::string respect;
    for (const auto& [family, value] : mRespect) respect += (respect.empty() ? "" : ",") + std::to_string(family) + ":" + std::to_string((int)value);
    out.Set("Respect", respect);
    for (const Business& b : mBusinesses) {
        if (b.owner == kNoFamily && b.extortioner == kNoFamily && b.earnedTotal == 0 && !b.serveLiquor) continue;
        out.Section("Business" + std::to_string(b.front));   // keyed by the front's building id
        out.Set("Owner", b.owner);
        out.Set("Extortioner", b.extortioner);
        out.Set("Share", b.extortShare);
        out.Set("OwnerTill", b.ownerTill);
        out.Set("ExtortTill", b.extortTill);
        out.Set("Earned", b.earnedPeriod);
        out.Set("Total", b.earnedTotal);
        if (b.serveLiquor) out.Set("Liquor", 1);
    }
}

void Economy::Read(const IniFile& save) {
    const std::vector<std::string> names = SplitList(SaveValue(save, "economy", "families"));
    if (!names.empty()) mFamilyNames = names;
    mRespect.clear();
    for (const std::string& entry : SplitList(SaveValue(save, "economy", "respect"))) {
        const size_t colon = entry.find(':');
        if (colon != std::string::npos) mRespect[std::atoi(entry.c_str())] = (float)std::atof(entry.c_str() + colon + 1);
    }
    for (const IniFile::Section& s : save.Sections()) {
        if (!StartsWith(s.name, "business")) continue;
        Business* b = OfBuilding(std::atoi(s.name.c_str() + 8));
        if (!b) continue;
        b->owner = s.GetInt("owner", kNoFamily);
        b->extortioner = s.GetInt("extortioner", kNoFamily);
        b->extortShare = s.GetInt("share", kExtortShare);
        b->ownerTill = s.GetInt("ownertill");
        b->extortTill = s.GetInt("extorttill");
        b->earnedPeriod = s.GetInt("earned");
        b->earnedTotal = s.GetInt("total");
        b->serveLiquor = s.GetInt("liquor") != 0;
    }
}

}  // namespace reborn
