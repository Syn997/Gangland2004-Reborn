// SPDX-License-Identifier: GPL-3.0-or-later
// game/economy/economy.cpp - see economy.h
#include "core/frame_probe.h"
#include "game/economy/price_rules.h"
#include "game/economy/economy.h"

#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/city/building_cost_map.h"
#include "game/city/level.h"
#include "game/characters/character_library.h"
#include "game/economy/goods.h"
#include "game/campaign/save_game.h"
#include "game/world/world.h"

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
constexpr int kOwnerShare = 50;               // TAKE OVER: makes you a partner with half the takings
constexpr int kExtortShare = 25;              // "EXTORT - gives you 25%"
// --- the civilians' shopping (the civilian's update 0x48f440, milestone P.3)
constexpr float kStepSeconds = 0.064f;        // the original simulates in steps of 0x40 ms (0x556664)
constexpr float kIdleStay = 0.98f;            // standing about, he decides anew with 2 % a step (0x3f7ae148)
constexpr float kStayPerStep = 0.01f;         // in a business he stays a step with 0.5 ^ (step ms x 0.01 x factor / stay)
constexpr float kWorkerStay = 0.5f;           // ... the factor halves for every worker of the business (+0x14)
constexpr int kChooseTries = 35, kChooseCandidates = 4;   // random businesses looked at, at most 4 that would take him
constexpr float kShopRange = 50.f;            // ... within 50 m of his home spot (+0x1a8)
constexpr int kPartCapacity = 8;              // a part takes at most 8 customers (0x57c190)
constexpr float kScoreRandom = 0.3f, kScoreDistanceRandom = 8.f, kScoreDistance = 15.f;
// --- Reborn's pacing (not in the data files)
constexpr float kCustomerCheckSeconds = 0.6f; // how often the idle civilians are looked at
constexpr float kTableRange = 200.f;          // Reborn: how far a man for hire goes for a free table
constexpr float kWalkInSeconds = 40.f;        // give up if the way in takes longer
constexpr float kCollectionCheckSeconds = 0.5f;
// --- the original's (W.3)
constexpr float kManagerChance = 0.003f;       // a missing store manager comes back: per 64 ms world tick (0x574a40,
                                               // random > 0.997: about 21 s on average) ...
constexpr float kChurchManagerChance = 0.001f; // ... a church's (business kind 4) random > 0.999: about 64 s
constexpr float kCollectorPause = 40.f;        // the next collector 40000 ms after the last is gone (0x577010)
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
// W.2a: a prospect is called from anywhere in the city - Reborn: he has 60 s plus a second for every metre (as the
// crow flies) to get there
constexpr float kProspectSecondsPerMetre = 1.f;
constexpr float kCollectorArrive = 3.f;        // a collector this close to the door (or inside) has arrived
constexpr float kCollectorRetake = 1.f;        // he takes his dropped bag up again from this close (0x48e980: 0.3)
constexpr float kCollectorStagger = 1.5f;      // Reborn has no hit state: he stands this long before he goes on
constexpr float kCollectorRetry = 0.5f;        // no safehouse / no way: he looks again (Skimmer state 8: every 8th step)
constexpr uint16_t kWorkPlaceBits = 0x3C0;     // cost bits 6-9: places at tables, stills, seats (docs/formats.md)

int Percent(int amount, int percent) { return amount * percent / 100; }
float ProspectWalkSeconds(const Agent& a, const Vec3& to) {
    return kWorkerWalkSeconds + DistanceXZ(a.position, to) * kProspectSecondsPerMetre;
}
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
    mHome.clear();
    mCollectors.clear();
    mLastCustomerTime = 0;
    mIdleSteps = 0;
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
        // milestone P.1: the places at the tables (where the men for hire wait) - beside each side of every table of
        // the model (Level::Tables), facing it; whether a place is free on the walk grid is checked when it is used
        for (const bool back : {false, true}) {
            const int id = back ? b.back : b.front;
            // not a work place: the boss's desk, a counter (its "operate" / "workzone" layer), the store manager's desk
            std::vector<Vec3> work;
            Vec3 desk;
            for (const char* layer : {"operate", "workzone"})
                if (id >= 0 && level.LayerBoxCentre(id, layer, desk)) work.push_back(desk);
            if (b.hasCounter) work.push_back(b.counter);   // the store manager's place (his desk in an office)
            for (const std::array<float, 4>& t : level.Tables(id)) {
                if (std::any_of(work.begin(), work.end(), [&](const Vec3& w) {
                        return w.x > t[0] - 1.f && w.x < t[2] + 1.f && w.z > t[1] - 1.f && w.z < t[3] + 1.f;
                    }))
                    continue;
                const Vec3 centre((t[0] + t[2]) * 0.5f, buildings[id].centre.y, (t[1] + t[3]) * 0.5f);
                const float halfX = (t[2] - t[0]) * 0.5f, halfZ = (t[3] - t[1]) * 0.5f;
                const Vec3 sides[4] = {{halfX + 0.55f, 0, 0}, {-halfX - 0.55f, 0, 0}, {0, 0, halfZ + 0.55f}, {0, 0, -halfZ - 0.55f}};
                for (const Vec3& side : sides) {
                    Business::TablePlace place;
                    place.position = centre + side;
                    place.yaw = std::atan2(side.x, side.z);   // facing = (-sin, -cos): back towards the table centre
                    b.tables[back ? 1 : 0].push_back(place);
                }
            }
        }
        mBusinessOfBuilding[b.front] = b.index;
        if (b.back >= 0) mBusinessOfBuilding[b.back] = b.index;
        mBusinesses.push_back(b);
    }
    LogInfo("Economy: %zu businesses in this level", mBusinesses.size());
    for (const Business& b : mBusinesses)
        if ((b.frontPart && b.frontPart->tableRecruitSize > 0) || (b.backPart && b.backPart->tableRecruitSize > 0))
            LogInfo("economy: %s hires at %zu + %zu table places (front + back)", b.Name().c_str(), b.tables[0].size(),
                    b.tables[1].size());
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

bool Economy::AtTable(int agentId) const {
    return std::any_of(mBusinesses.begin(), mBusinesses.end(), [&](const Business& b) {
        return std::any_of(b.recruits.begin(), b.recruits.end(), [&](const Business::Recruit& r) { return r.agentId == agentId; });
    });
}

bool Economy::HirableHere(const Agent& agent) {
    if (AtTable(agent.id)) return true;
    if (agent.prospectType.empty()) return false;
    const Business* b = At(agent.position);
    if (!b || b->destroyed) return false;
    const auto hires = [](const BusinessPart* part) { return part && part->tableRecruitSize > 0 && !part->recruits.empty(); };
    return hires(b->frontPart) || hires(b->backPart);
}

Business* Economy::HiringAt(int agentId, int family) {
    Business* b = HiringAt(agentId);
    return b && CanHireIn(*b, family) && !b->destroyed ? b : nullptr;
}

void Economy::TakeRecruit(int agentId) {
    for (Business& b : mBusinesses) {
        auto& list = b.recruits;
        const size_t before = list.size();
        list.erase(std::remove_if(list.begin(), list.end(), [&](const Business::Recruit& r) { return r.agentId == agentId; }),
                   list.end());
        if (list.size() != before) return;
    }
}

Agent* Economy::TakeHired(Agent& man) {
    TakeRecruit(man.id);
    // out of the shop he was in (a customer's visit ends)
    mVisitors.erase(std::remove_if(mVisitors.begin(), mVisitors.end(), [&](const Visitor& v) { return v.agentId == man.id; }),
                    mVisitors.end());
    mHome.erase(man.id);
    man.stationary = false;
    return mWorld->ConvertProspect(man);
}

std::string Economy::PickProspectType(const Vec3& at, bool levelStart) {
    // 0x497600: a weighted pick - the five basic types 11 each, and the recruits of the businesses around
    constexpr int kBasicWeight = 11;
    constexpr float kAround = 50.f;
    static const char* const kBasic[] = {"GUNMAN", "HENCHMAN", "BOUNCER", "STREETGIRL", "COLLECTER"};
    std::vector<std::pair<std::string, int>> weights;
    for (const char* type : kBasic) weights.push_back({type, kBasicWeight});
    for (const Business& b : mBusinesses) {
        if (!levelStart && DistanceXZ(mLevel->Buildings()[(size_t)b.front].centre, at) > kAround) continue;
        for (const BusinessPart* part : {b.frontPart, b.backPart}) {
            if (!part) continue;
            for (const BusinessRecruit& r : part->recruits)
                if (r.attraction > 0 && !r.type.empty() && b.RecruitOn(r.type)) weights.push_back({ToUpper(r.type), r.attraction});
        }
    }
    int total = 0;
    for (const auto& w : weights) total += w.second;
    int pick = mRandom.Index(total);
    for (const auto& w : weights) {
        pick -= w.second;
        if (pick < 0) return w.first;
    }
    return kBasic[0];
}

Agent* Economy::NearestProspect(const std::string& type, const Vec3& from) {
    Agent* best = nullptr;
    float bestDistance = 1e9f;
    for (Agent& a : mWorld->Agents()) {
        if (a.prospectType.empty() || a.prospectType != type || a.team != Team::Civilian || !a.alive || a.removed ||
            a.fleeing || a.stationary || a.InVehicle() || a.family >= 0 || a.workerOf >= 0 || a.collectorOf >= 0)
            continue;
        const float d = DistanceXZ(a.position, from);
        if (d < bestDistance) {
            bestDistance = d;
            best = &a;
        }
    }
    return best;
}

namespace {
// a spot inside counts if it is among this many walkable cells nearest the door (as a path search limited to 20000
// cells did before milestone 9D.12)
constexpr int kNearDoorCells = 20000;
}  // namespace

bool Economy::RandomSpotInside(const Business& b, bool back, Vec3& out) {
    const int id = back && b.back >= 0 ? b.back : b.front;
    const LevelBuilding& building = mLevel->Buildings()[id];
    const float halfX = building.tilesX * kTileSize * 0.5f - 1.2f, halfZ = building.tilesZ * kTileSize * 0.5f - 1.2f;
    const NavGrid& nav = mWorld->Nav();
    for (int attempt = 0; attempt < 30; ++attempt) {
        const Vec3 p = building.centre + Vec3(mRandom.Range(-halfX, halfX), 0, mRandom.Range(-halfZ, halfZ));
        if (!nav.WalkableAt(p)) continue;
        if (nav.ReachableWithin(b.entrance, p, kNearDoorCells)) {   // reachable from the street
            out = p;
            return true;
        }
    }
    return false;
}

void Economy::UpdateRecruits(float time) {
    // a man for hire thinks once a world tick (64 ms of game time, 0x5ba1c8); waiting at his table he offers himself
    // to the player's boss each time (0x4970b0 -> 0x49725b, speech 37: Probability 0.05, MinInterval 60 s - about
    // once a minute, heard near the camera)
    constexpr float kWorldTick = 0.064f;
    const long long tick = (long long)(time / kWorldTick);
    const int thinks = (int)std::clamp<long long>(tick - mRecruitTick, 0, 4);
    mRecruitTick = tick;
    for (Business& b : mBusinesses) {
        // men leave their tables when they are hired, die or nobody owns or extorts the business any more. W.4a: the
        // tables are open for every family, not only yours - a computer family hires in its own businesses (the
        // leader's task Recruiting, modes/conquest/conquest_ai.cpp); the player only in his (CanHireIn). Only the
        // families that hire (SetHires) fill their tables: a mission's families do not
        const bool open = !b.destroyed && std::any_of(mHiringFamilies.begin(), mHiringFamilies.end(),
                                                     [&](int family) { return CanHireIn(b, family); });
        const bool yours = CanHireIn(b, kPlayerFamily);   // he offers himself to your boss only there
        for (size_t i = 0; i < b.recruits.size();) {
            Agent* a = mWorld->FindAgent(b.recruits[i].agentId);
            const bool gone = !a || !a->alive || a->team != Team::Civilian || a->fleeing || !b.RecruitOn(World::HireType(*a)->Id());
            if (gone || !open) {
                if (a && a->team == Team::Civilian) a->stationary = false;
                b.recruits.erase(b.recruits.begin() + i);
                continue;
            }
            // milestone P.1: arrived at his table - he turns to it and waits there
            Business::Recruit& r = b.recruits[i];
            if (!r.seated && a->pathIndex >= a->path.size()) {
                r.seated = true;
                const std::vector<Business::TablePlace>& places = b.tables[r.back ? 1 : 0];
                if (r.seat >= 0 && r.seat < (int)places.size()) {
                    const Business::TablePlace& place = places[(size_t)r.seat];
                    const float dx = a->position.x - place.position.x, dz = a->position.z - place.position.z;
                    if (dx * dx + dz * dz < 0.8f * 0.8f) a->yaw = place.yaw;
                }
            }
            for (int k = 0; yours && r.seated && k < thinks; ++k) mWorld->Say(*a, speech::kWantsToJoin, true);
            ++i;
        }
        if (!open) continue;
        // W.2a: a prospect who is a customer in a part with a free place at its tables takes it, if his hidden type is
        // one of the part's Recruit1..3 types and switched on there (RecruitOn; Reborn's reading - a collector who is
        // not on the list is no man to hire) - the original's table lists (business +0x90 / +0x9c)
        for (const bool back : {false, true}) {
            const BusinessPart* part = back ? b.backPart : b.frontPart;
            if (!part || part->recruits.empty() || part->tableRecruitSize <= 0) continue;
            const int seated = (int)std::count_if(b.recruits.begin(), b.recruits.end(),
                                                  [&](const Business::Recruit& r) { return r.back == back; });
            if (seated >= part->tableRecruitSize) continue;
            auto visitor = std::find_if(mVisitors.begin(), mVisitors.end(), [&](const Visitor& v) {
                if (v.business != b.index || v.back != back || !v.arrived) return false;
                const Agent* c = mWorld->FindAgent(v.agentId);
                if (!c || !c->alive || c->fleeing || c->prospectType.empty() || !b.RecruitOn(c->prospectType)) return false;
                return std::any_of(part->recruits.begin(), part->recruits.end(),
                                   [&](const BusinessRecruit& r) { return ToUpper(r.type) == ToUpper(c->prospectType); });
            });
            if (visitor == mVisitors.end()) continue;
            Agent* a = mWorld->FindAgent(visitor->agentId);
            // milestone P.1: he walks to a free place at a table (the business's spot, 0x510c30), where he waits
            Business::Recruit recruit;
            recruit.back = back;
            const std::vector<Business::TablePlace>& places = b.tables[back ? 1 : 0];
            std::vector<int> free;
            for (int i = 0; i < (int)places.size(); ++i)
                if (std::none_of(b.recruits.begin(), b.recruits.end(),
                                 [&](const Business::Recruit& r) { return r.back == back && r.seat == i; }) &&
                    mWorld->Nav().WalkableAt(places[(size_t)i].position) &&
                    std::none_of(mWorld->Agents().begin(), mWorld->Agents().end(), [&](const Agent& o) {
                        // not at a desk somebody sits at (the boss's: his desk is table high too)
                        const Vec3 d = o.position - places[(size_t)i].position;
                        return o.alive && o.seated && d.x * d.x + d.z * d.z < 2.5f * 2.5f;
                    }))
                    free.push_back(i);
            Vec3 spot;
            if (!free.empty()) {
                recruit.seat = free[(size_t)mRandom.Index((int)free.size())];
                spot = places[(size_t)recruit.seat].position;
            } else if (!RandomSpotInside(b, back, spot)) {   // as before W.2a: a spot inside, else he shops on
                continue;
            }
            mVisitors.erase(visitor);   // no customer any more (he pays no more rounds)
            a->stationary = true;
            mWorld->MoveTo(*a, spot, false);
            recruit.agentId = a->id;
            b.recruits.push_back(recruit);
            LogInfo("economy: a prospect (%s) takes %s in %s at %.0f s", a->prospectType.c_str(),
                    recruit.seat >= 0 ? "a table place" : "a place", b.Name().c_str(), time);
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
    if (b.destroyed) return DealState::NotPossible;
    if (b.extortioner != kNoFamily) return DealState::AlreadyDone;
    // nothing to take from: no customers, city buildings, safehouses, homes - or a family owns it
    if (!b.MakesMoney() || b.frontPart->npcBuilding || b.owner != kNoFamily) return DealState::NotPossible;
    (void)family;
    return DealState::Possible;
}

DealState Economy::CanTakeOver(const Business& b, int family, int money) const {
    if (b.owner == family) return DealState::AlreadyDone;
    if (b.destroyed || !b.CanBeOwned() || b.owner != kNoFamily) return DealState::NotPossible;
    if (b.extortioner != kNoFamily && b.extortioner != family) return DealState::NotPossible;
    if (money < b.Cost()) return DealState::TooExpensive;
    return DealState::Possible;
}

void Economy::SetOwner(Business& b, int family) {
    const int previous = b.owner;
    b.owner = family;
    if (previous != family && onOwnerChanged) onOwnerChanged(b, previous);
    if (family != kNoFamily && b.extortioner == family) StopExtortion(b);
    if (family != kNoFamily) DismissMuscle(b);   // the deal is made: the muscle leaves (0x574910)
}

void Economy::StartExtortion(Business& b, int family, int sharePercent) {
    b.extortioner = family;
    b.extortShare = std::clamp(sharePercent, 0, 100);
    if (family != kNoFamily) DismissMuscle(b);   // 0x5748b0
    if (family != kNoFamily && mWorld) mWorld->AddNews(speech::kNewsExtortion, 1);   // Q.7: 0x49560d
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
        mWorld->SayAfter(*manager, takeOver ? speech::kWontSell : speech::kWontPay, dealer, family == kPlayerFamily);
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

void Economy::Destroy(Business& b) {
    b.destroyed = true;
    b.locked = false;
    if (mWorld) mWorld->AddNews(speech::kNewsBombing, 1);   // Q.7: 0x4ecf77
    b.owner = b.extortioner = kNoFamily;
    b.ownerTill = b.extortTill = 0;
    DismissMuscle(b);
    DismissWorkers(b);
    for (const Business::Recruit& r : b.recruits)
        if (Agent* a = mWorld->FindAgent(r.agentId)) a->stationary = false;
    b.recruits.clear();
    for (Visitor& v : mVisitors)
        if (v.business == b.index)
            if (Agent* a = mWorld->FindAgent(v.agentId)) a->stationary = false;
    mVisitors.erase(std::remove_if(mVisitors.begin(), mVisitors.end(), [&](const Visitor& v) { return v.business == b.index; }),
                    mVisitors.end());
    if (Agent* m = mWorld->FindAgent(b.storeManagerId)) m->stationary = false;
    b.hasCounter = false;   // no store manager comes back
    b.serveLiquor = false;
}

// ================================================================================================ frame

void Economy::Update(float dt, float time) {
    if (!Ready() || dt <= 0) return;
    mTime = time;
    probe::Mark("economy");
    UpdateBoosts();
    UpdateStoreManagers(time);
    probe::Mark("store managers");
    for (Business& b : mBusinesses)
        if (b.hasCounter) UpdateMuscle(b, time);
    probe::Mark("muscle");
    if (time >= mNextRespect) {
        mNextRespect = time + kRespectSeconds;
        UpdateRespect();
    }
    probe::Mark("respect");
    UpdateCustomers(time);
    probe::Mark("customers");
    UpdateRecruits(time);
    probe::Mark("recruits");
    for (Business& b : mBusinesses) {
        if (b.destroyed) continue;
        UpdateProduction(b, time);
        if (!b.workerType.empty()) UpdateWorkers(b, time);
    }
    probe::Mark("production");
    if (time >= mNextCollection) {
        mNextCollection = time + kCollectionCheckSeconds;
        UpdateCollection(time);
    }
    UpdateCollectors(time);
    probe::Mark("collection");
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

void Economy::UpdateBoosts() {
    std::vector<float> before(mBusinesses.size());
    for (Business& b : mBusinesses) {
        before[(size_t)b.index] = b.boost;
        b.boost = 1.f;
    }
    for (const Agent& a : mWorld->Agents()) {
        const CharacterStats& stats = a.type->Stats();
        if (stats.inShopBoost <= 0 && stats.inOfficeBoost <= 0) continue;
        if (!a.alive || a.removed || a.InVehicle()) continue;
        const int family = FamilyOf(a);
        if (a.seated && a.idleState == "in_office") {
            // in his office: every business of his family within BoostRange
            if (family == kNoFamily) continue;
            for (Business& b : mBusinesses)
                if (b.owner == family && !b.destroyed &&
                    DistanceXZ(mLevel->Buildings()[(size_t)b.front].centre, a.position) < stats.boostRange)
                    b.boost += stats.inOfficeBoost;
        } else if (Business* b = At(a.position); b && !b->destroyed) {
            b->boost += stats.inShopBoost;   // in a shop: that one (whoever owns it)
        }
    }
    for (const Business& b : mBusinesses)
        if (std::fabs(b.boost - before[(size_t)b.index]) > 0.01f && (b.owner != kNoFamily || b.extortioner != kNoFamily))
            LogInfo("economy: %s earns x%.2f", b.Name().c_str(), b.boost);
}

void Economy::UpdateStoreManagers(float time) {
    if (mNoStoreManagers) return;   // [Logic] NoStoreManagers (the challenge maps)
    // the area update (0x574a40, every world tick of 64 ms): a business without its store manager gets him back by
    // chance (random > 0.997; a church, kind 4, 0.999 - the original's second test, for its manager types 0x2b /
    // 0x2c), at the start at once
    constexpr float kWorldTick = 0.064f;
    const long long tick = (long long)(time / kWorldTick);
    const int ticks = (int)std::clamp<long long>(tick - mManagerTick, 0, 16);
    mManagerTick = tick;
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
        if (manager) {   // dead or gone: each tick the chance
            bool back = false;
            const float chance = b.kind == BusinessKind::Church ? kChurchManagerChance : kManagerChance;
            for (int k = 0; k < ticks && !back; ++k) back = mRandom.Next01() < chance;
            if (!back) continue;
        }
        Agent* a = mWorld->Spawn(b.frontPart->storeManagerType, Team::Civilian, b.counter, b.counterYaw);
        if (!a) {
            b.hasCounter = false;   // character missing from the game files: no manager here
            continue;
        }
        a->position = Vec3(b.counter.x, a->position.y, b.counter.z);
        FindCustomerSpot(b);
        a->yaw = b.counterYaw;
        a->stationary = true;
        a->keepsShop = true;
        b.storeManagerId = a->id;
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
                    if (nav.ReachableWithin(b.entrance, p, kNearDoorCells)) {   // 9D.12: no path search per candidate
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
            if (nav.ReachableWithin(b.entrance, p, kNearDoorCells)) {
                best = radius;
                b.customerSpot = p;
            }
        }
}

void Economy::UpdateCustomers(float time) {
    // milestone P.3: the original's civilians (0x48f440) go from business to business. Standing about, one decides
    // anew with 2 % every 64 ms step; he looks at up to 35 random businesses within 50 m of his home spot and goes to
    // the best of the first 4 that would take him (a part takes 8). Inside he leaves with a chance per step set by the
    // part's CivilianStayProbability (half-life stay x 100 ms, longer for every worker) and at once picks the next.
    const float dt = std::clamp(time - mLastCustomerTime, 0.f, 1.f);
    mLastCustomerTime = time;
    const float steps = dt / kStepSeconds;
    std::vector<int> leaving;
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
            } else if (time > v.giveUpAt || (!a->IsMoving() && !InBusiness(b, a->position))) {
                EndVisit(v, false);
                done = true;
            }
        } else {
            const BusinessPart* part = v.back && b.backPart ? b.backPart : b.frontPart;
            if (time >= v.nextRound) {
                // money is only made where somebody owns or extorts the business
                if (b.owner != kNoFamily || b.extortioner != kNoFamily) {
                    const int base = part->baseRevenue * SpendFactor(b, v.back);
                    // x the boost of the businessmen and lawyers around (0x48f808: int(pay x building +0))
                    const int spent = (int)(base * (kSpendMin + mRandom.Index(kSpendRange)) / kSpendDivisor * b.boost);
                    if (spent > 0) {
                        Credit(b, spent, a->position);
                        ProduceForCustomer(b, v.back && b.backPart);
                    }
                }
                v.nextRound = time + kRoundSeconds;
            }
            float factor = 1.f;
            for (int w = Workers(b); w > 0; --w) factor *= kWorkerStay;
            const float stayed = part->civilianStay > 0
                                     ? std::pow(0.5f, steps * kStepSeconds * 1000.f * kStayPerStep * factor / part->civilianStay)
                                     : 0.f;
            if (!mRandom.Chance(stayed)) {
                leaving.push_back(a->id);
                a->stationary = false;
                done = true;
            }
        }
        if (done) mVisitors.erase(mVisitors.begin() + i);
        else ++i;
    }
    // somebody who leaves goes straight on to the next business, else out into the street
    for (int id : leaving) {
        Agent* a = mWorld->FindAgent(id);
        if (!a) continue;
        if (!ChooseBusiness(*a, time)) {
            Visitor gone;
            gone.agentId = id;
            gone.business = -1;
            for (const Business& b : mBusinesses)
                if (InBusiness(b, a->position)) gone.business = b.index;
            if (gone.business >= 0) EndVisit(gone, true);
        }
    }

    // civilians standing about
    mIdleSteps += steps;
    if (time < mNextCustomerCheck) return;
    mNextCustomerCheck = time + kCustomerCheckSeconds;
    const float decide = 1.f - std::pow(kIdleStay, mIdleSteps);
    mIdleSteps = 0;
    for (Agent& a : mWorld->Agents()) {
        if (a.team != Team::Civilian || a.police || a.Muscle() || !a.alive || a.removed || a.fleeing || a.stationary ||
            a.InVehicle() || a.IsMoving() || a.seated || a.targetId || a.talkTarget)   // W.2d: talking: not idle
            continue;
        if (mHome.find(a.id) == mHome.end()) mHome[a.id] = a.position;
        if (mRandom.Chance(decide)) ChooseBusiness(a, time);
    }
}

int Economy::VisitorsIn(const Business& b, bool back) const {
    return (int)std::count_if(mVisitors.begin(), mVisitors.end(),
                              [&](const Visitor& v) { return v.business == b.index && v.back == back; });
}

bool Economy::ChooseBusiness(Agent& civilian, float time) {
    // 0x48fc8f: up to 35 random businesses, the first 4 within 50 m of his home that have room; the score is
    // (workers + 1) x (1 - rand x 0.3) x enter probability / (rand x 8 + distance + 15). The back part is taken with
    // its share of the two enter probabilities.
    auto home = mHome.find(civilian.id);
    const Vec3 from = home != mHome.end() ? home->second : civilian.position;
    if (home == mHome.end()) mHome[civilian.id] = civilian.position;
    if (mBusinesses.empty()) return false;
    if (!civilian.prospectType.empty() && ChooseTable(civilian, time)) return true;
    Business* best = nullptr;
    bool bestBack = false;
    float bestScore = 0;
    int candidates = 0;
    for (int attempt = 0; attempt < kChooseTries && candidates < kChooseCandidates; ++attempt) {
        Business& b = mBusinesses[(size_t)mRandom.Index((int)mBusinesses.size())];
        if (!b.MakesMoney() || b.destroyed) continue;
        const float distance = DistanceXZ(from, mLevel->Buildings()[(size_t)b.front].centre);
        if (distance >= kShopRange) continue;
        const int frontEnter = b.frontPart->baseRevenue > 0 ? b.frontPart->civilianEnter : 0;
        const int backEnter = b.backPart && b.back >= 0 && b.backPart->baseRevenue > 0 ? b.backPart->civilianEnter : 0;
        if (frontEnter + backEnter <= 0) continue;
        const bool back = mRandom.Next01() < (float)backEnter / (float)(frontEnter + backEnter);
        const int enter = back ? backEnter : frontEnter;
        if (enter <= 0 || VisitorsIn(b, back) >= kPartCapacity) continue;
        ++candidates;
        const float score = (float)(Workers(b) + 1) * (1.f - mRandom.Next01() * kScoreRandom) * (float)enter /
                            (mRandom.Next01() * kScoreDistanceRandom + distance + kScoreDistance);
        if (score > bestScore) {
            bestScore = score;
            best = &b;
            bestBack = back;
        }
    }
    return best && StartVisit(civilian, *best, bestBack, time);
}

bool Economy::ChooseTable(Agent& prospect, float time) {
    Business* best = nullptr;
    bool bestBack = false;
    float bestDistance = kTableRange;
    for (Business& b : mBusinesses) {
        if (b.destroyed || !b.RecruitOn(prospect.prospectType) ||
            std::none_of(mHiringFamilies.begin(), mHiringFamilies.end(), [&](int family) { return CanHireIn(b, family); }))
            continue;
        const float distance = DistanceXZ(prospect.position, mLevel->Buildings()[(size_t)b.front].centre);
        if (distance >= bestDistance) continue;
        for (const bool back : {false, true}) {
            const BusinessPart* part = back ? b.backPart : b.frontPart;
            if (!part || (back && b.back < 0) || part->tableRecruitSize <= 0 ||
                std::none_of(part->recruits.begin(), part->recruits.end(),
                             [&](const BusinessRecruit& r) { return ToUpper(r.type) == prospect.prospectType; }))
                continue;
            // the men at the tables and those on their way to one
            const int taken = (int)std::count_if(b.recruits.begin(), b.recruits.end(),
                                                 [&](const Business::Recruit& r) { return r.back == back; }) +
                              (int)std::count_if(mVisitors.begin(), mVisitors.end(), [&](const Visitor& v) {
                                  const Agent* a = v.business == b.index && v.back == back ? mWorld->FindAgent(v.agentId) : nullptr;
                                  return a && !a->prospectType.empty();
                              });
            if (taken >= part->tableRecruitSize) continue;
            best = &b;
            bestBack = back;
            bestDistance = distance;
            break;
        }
    }
    if (!best || !StartVisit(prospect, *best, bestBack, time)) return false;
    mVisitors.back().giveUpAt = time + ProspectWalkSeconds(prospect, prospect.path.back());
    return true;
}

bool Economy::StartVisit(Agent& civilian, Business& b, bool back, float time) {
    const LevelBuilding& building = mLevel->Buildings()[back ? b.back : b.front];
    const float halfX = building.tilesX * kTileSize * 0.5f - 1.5f, halfZ = building.tilesZ * kTileSize * 0.5f - 1.5f;
    Vec3 target;
    bool found = false;
    for (int attempt = 0; attempt < 30 && !found; ++attempt) {
        target = building.centre + Vec3(mRandom.Range(-halfX, halfX), 0, mRandom.Range(-halfZ, halfZ));
        found = mWorld->Nav().WalkableAt(target);
    }
    if (!found) return false;
    mWorld->MoveTo(civilian, target, false);
    // the point may be unreachable (behind a bar): the path then ends somewhere else - stay outside
    if (civilian.path.empty() || !InBusiness(b, civilian.path.back())) {
        civilian.path.clear();
        civilian.pathIndex = 0;
        return false;
    }
    civilian.stationary = true;
    Visitor v;
    v.agentId = civilian.id;
    v.business = b.index;
    v.back = back;
    v.giveUpAt = time + kWalkInSeconds;
    mVisitors.push_back(v);
    return true;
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
    amount = GamePrices().Income(amount);   // the sandbox's income level (milestone U.5)
    int toOwner = 0, toExtortioner = 0;
    if (b.owner != kNoFamily) toOwner = Percent(amount, kOwnerShare);
    if (b.extortioner != kNoFamily) toExtortioner = std::max(1, Percent(amount, b.extortShare));
    b.ownerTill += toOwner;
    b.extortTill += toExtortioner;
    b.earnedPeriod += toOwner + toExtortioner;
    b.earnedTotal += toOwner + toExtortioner;
    const int playerShare = (b.owner == kPlayerFamily ? toOwner : 0) + (b.extortioner == kPlayerFamily ? toExtortioner : 0);
    if (playerShare > 0) mEvents.push_back({EconomyEvent::Kind::Spent, where, playerShare, kPlayerFamily, b.index});
}

void Economy::UpdateCollection(float time) {
    (void)time;
    for (Business& b : mBusinesses) {
        if (b.ownerTill <= 0 && b.extortTill <= 0) continue;
        for (const Agent& a : mWorld->Agents()) {
            if (!a.alive || a.InVehicle() || a.collectorOf >= 0) continue;   // collectors carry it home instead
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

// ================================================================================================ collectors

int Economy::NearestSafehouse(int family, const Vec3& from) const {
    // 0x48e870: the nearest building of the family whose kind is a safehouse
    int best = -1;
    float bestDistance = 1e9f;
    for (const Business& b : mBusinesses) {
        if (b.kind != BusinessKind::Safehouse || b.owner != family || b.destroyed) continue;
        const float d = DistanceXZ(b.entrance, from);
        if (d < bestDistance) {
            bestDistance = d;
            best = b.index;
        }
    }
    return best;
}

void Economy::DismissCollector(Business& b) {
    // 0x577050: he is a passer-by again and walks off; what he carried is lost
    if (Agent* c = b.collectorId ? mWorld->FindAgent(b.collectorId) : nullptr) {
        c->collectorOf = -1;
        c->family = -1;
        c->carryingMoney = 0;
        c->stationary = false;
        mWorld->MoveTo(*c, mWorld->Nav().RandomWalkable(mRandom, c->position, 20.f), false);
        mCollectors.erase(c->id);
        LogInfo("economy: the collector of %s leaves", b.Name().c_str());
    }
    if (Agent* called = b.collectorCalled ? mWorld->FindAgent(b.collectorCalled) : nullptr) called->stationary = false;
    b.collectorId = b.collectorCalled = 0;
}

void Economy::CallCollector(Business& b, int family, float time) {
    // the called passer-by walks in and becomes the collector (0x5776e0, World::RecruitWorker(COLLECTER) 0x5bb4d0:
    // the nearest free prospect whose hidden type is COLLECTER, anywhere in the city - W.2a; Reborn: else a townsman
    // within reach) -> he joins the family and is sent to the business
    if (b.collectorCalled) {
        Agent* p = mWorld->FindAgent(b.collectorCalled);
        if (!p || !p->alive || p->fleeing || p->team != Team::Civilian || time > b.collectorGiveUpAt) {
            if (p) p->stationary = false;
            b.collectorCalled = 0;
            return;
        }
        if (p->IsMoving()) return;
        b.collectorCalled = 0;
        if (!InBusiness(b, p->position) && DistanceXZ(p->position, b.entrance) > kCollectorArrive) {
            p->stationary = false;   // he could not get there
            return;
        }
        Agent* c = mWorld->Spawn("COLLECTER", Team::Civilian, p->position, p->yaw);
        if (!c) {
            p->stationary = false;
            b.collectorCallAt = time + 1e6f;   // the type is missing from the game files
            return;
        }
        c->position = p->position;
        c->family = family;
        c->collectorOf = b.index;
        c->stationary = true;
        b.collectorId = c->id;
        mWorld->Remove(*p);
        Collector job;
        job.business = b.index;
        mCollectors[c->id] = job;
        CollectorGoTo(*c, mCollectors[c->id], time);
        LogInfo("economy: %s takes on a collector for family %d at %.0f s (%s)", b.Name().c_str(), family, time,
                p->prospectType.empty() ? "a passer-by" : "a prospect");
        return;
    }
    const int till = (b.owner == family ? b.ownerTill : 0) + (b.extortioner == family ? b.extortTill : 0);
    if (till <= 0 || time < b.collectorCallAt || NearestSafehouse(family, b.entrance) < 0) return;
    b.collectorCallAt = time + kWorkerCallSeconds;
    if (Agent* prospect = NearestProspect("COLLECTER", b.entrance)) {
        mWorld->MoveTo(*prospect, b.entrance, false);
        if (!prospect->path.empty() || DistanceXZ(prospect->position, b.entrance) <= kCollectorArrive) {
            prospect->stationary = true;
            b.collectorCalled = prospect->id;
            b.collectorGiveUpAt = time + ProspectWalkSeconds(*prospect, b.entrance);
            return;
        }
    }
    Agent* best = nullptr;
    float bestDistance = kWorkerReach;
    for (Agent& a : mWorld->Agents()) {
        if (a.team != Team::Civilian || a.police || a.Muscle() || a.workerOf >= 0 || a.collectorOf >= 0 || !a.alive ||
            a.fleeing || a.stationary || a.InVehicle() || a.family >= 0 || a.removed)
            continue;
        const std::string type = ToUpper(a.type->Id());
        if (type != "CIVILIAN_MALE" && type != "CIVILIAN_FEMALE") continue;
        const float d = DistanceXZ(a.position, b.entrance);
        if (d < bestDistance) {
            bestDistance = d;
            best = &a;
        }
    }
    if (!best) return;
    mWorld->MoveTo(*best, b.entrance, false);
    if (best->path.empty() && DistanceXZ(best->position, b.entrance) > kCollectorArrive) return;
    best->stationary = true;
    b.collectorCalled = best->id;
    b.collectorGiveUpAt = time + kWorkerWalkSeconds;
}

void Economy::CollectorGoTo(Agent& a, Collector& c, float time) {
    // into his business (the Skimmer's states 2-3) or into the safehouse (4-5): a spot inside, else the door
    const int target = c.delivering ? c.safehouse : c.business;
    if (target < 0 || target >= (int)mBusinesses.size()) return;
    Business& b = mBusinesses[(size_t)target];
    Vec3 spot;
    c.goal = RandomSpotInside(b, false, spot) ? spot : b.entrance;
    mWorld->MoveTo(a, c.goal, false);
    if (a.path.empty() && DistanceXZ(a.position, c.goal) > kCollectorArrive) {
        mWorld->MoveTo(a, b.entrance, false);
        c.goal = b.entrance;
    }
    if (a.path.empty() && DistanceXZ(a.position, c.goal) > kCollectorArrive) c.retryAt = time + kCollectorRetry;
}

void Economy::UpdateCollectors(float time) {
    for (Business& b : mBusinesses) {
        const int family = b.owner != kNoFamily ? b.owner : b.extortioner;
        if (b.collectorId) {
            const Agent* c = mWorld->FindAgent(b.collectorId);
            if (!c || !c->alive || c->removed || c->collectorOf != b.index) {
                mCollectors.erase(b.collectorId);
                b.collectorId = 0;   // dead: the business calls a new one when there is money again,
                b.collectorCallAt = std::max(b.collectorCallAt, time + kCollectorPause);   // 40 s on (0x577010)
            } else if (family == kNoFamily || b.destroyed || c->family != family) {
                DismissCollector(b);
            }
        }
        if (family == kNoFamily || b.destroyed) {
            if (b.collectorCalled) DismissCollector(b);
            continue;
        }
        if (!b.collectorId && b.MakesMoney()) CallCollector(b, family, time);
    }
    for (auto& [id, c] : mCollectors) {
        Agent* a = mWorld->FindAgent(id);
        if (!a || !a->alive || c.business < 0) continue;
        Business& home = mBusinesses[(size_t)c.business];
        const int family = a->family;
        if (a->carryingMoney > 0 && a->Paralyzed()) mWorld->DropMoney(*a);   // stunned: he lets go of it as well
        if (a->droppedBag) {   // hit: World::DropMoney left the bag where he stood; he staggers (the hit state)
            c.bag = a->droppedBag;
            a->droppedBag = 0;
            a->path.clear();
            a->pathIndex = 0;
            c.retryAt = time + kCollectorStagger;
        }
        if (a->Paralyzed() || a->fleeing || time < c.retryAt) continue;
        // on his feet again where the bag lies: he takes it up (0x48e980), else it is lost to him
        if (c.bag) {
            const World::Crate* bag = mWorld->FindCrate(c.bag);
            if (bag && bag->money > 0 && DistanceXZ(bag->position, a->position) < kCollectorRetake) {
                a->carryingMoney += bag->money;
                mWorld->RemoveCrate(c.bag);
            }
            c.bag = 0;
        }
        if (a->IsMoving() || a->targetId) continue;
        if (c.delivering && (c.safehouse < 0 || mBusinesses[(size_t)c.safehouse].owner != family)) {
            c.delivering = false;   // the safehouse is no longer the family's: back to the business (state 0)
            CollectorGoTo(*a, c, time);
            continue;
        }
        const Business& target = mBusinesses[(size_t)(c.delivering ? c.safehouse : c.business)];
        const bool there = InBusiness(target, a->position) || DistanceXZ(a->position, target.entrance) < kCollectorArrive ||
                           DistanceXZ(a->position, c.goal) < 1.5f;
        if (!there) {
            CollectorGoTo(*a, c, time);
            continue;
        }
        if (!c.delivering) {
            // state 3: he empties the family's share of the till, then takes it to the nearest safehouse (state 4)
            int amount = 0;
            if (home.owner == family) std::swap(amount, home.ownerTill);
            if (home.extortioner == family) {
                amount += home.extortTill;
                home.extortTill = 0;
            }
            a->carryingMoney += amount;
            if (amount > 0)
                LogInfo("economy: the collector of %s takes $%d at %.0f s (at %.0f, %.0f)", home.Name().c_str(), amount, time,
                        a->position.x, a->position.z);
            c.safehouse = NearestSafehouse(family, a->position);
            if (c.safehouse < 0) {
                c.retryAt = time + kCollectorRetry;   // state 8: he waits for one
                continue;
            }
            c.delivering = true;
            CollectorGoTo(*a, c, time);
        } else {
            // state 5: the money goes to the family, a "$" over the safehouse for yours; back to the business
            const int amount = a->carryingMoney;
            a->carryingMoney = 0;
            if (amount > 0) {
                const int kept = onCollect ? onCollect(family, amount) : amount;
                if (kept > 0) mEvents.push_back({EconomyEvent::Kind::Collected, a->position, kept, family});
                LogInfo("economy: the collector of %s brings $%d to %s (family %d keeps $%d) at %.0f s", home.Name().c_str(), amount,
                        target.Name().c_str(), family, kept, time);
            }
            c.delivering = false;
            CollectorGoTo(*a, c, time);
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
                    LogInfo("economy: %s takes on a %s (%zu workers; %s)", b.Name().c_str(), b.workerType.c_str(), b.workers.size(),
                            c->prospectType.empty() ? "a passer-by" : "a prospect");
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
    // who comes: the worker type's WorkerReplacement (0x5773b0: a distiller was a GUNMAN, a dancer a STREETGIRL ...) -
    // W.2a: the nearest free prospect of that hidden type (Reborn: the worker type itself without a replacement),
    // anywhere in the city (0x579200); Reborn: else the nearest free one of that type within reach, else one who comes
    // along the street; without a replacement type the nearest passer-by who is free
    std::string replacement;
    if (const CharacterType* worker = GetCharacters().Get(b.workerType)) replacement = worker->Stats().workerReplacement;
    Vec3 spot;
    if (Agent* prospect = NearestProspect(replacement.empty() ? ToUpper(b.workerType) : replacement, b.entrance);
        prospect && RandomSpotInside(b, false, spot)) {
        mWorld->MoveTo(*prospect, spot, false);
        if (!prospect->path.empty()) {
            prospect->stationary = true;
            b.workerCalled = prospect->id;
            b.workerGiveUpAt = time + ProspectWalkSeconds(*prospect, spot);
            return;
        }
    }
    Agent* best = nullptr;
    float bestDistance = kWorkerReach;
    for (Agent& a : mWorld->Agents()) {
        if (a.team != Team::Civilian || a.police || a.Muscle() || a.workerOf >= 0 || !a.alive || a.fleeing || a.stationary ||
            a.InVehicle() || a.family >= 0)
            continue;
        if (!replacement.empty() && ToUpper(a.type->Id()) != replacement) continue;
        const float d = DistanceXZ(a.position, b.entrance);
        if (d < bestDistance) {
            bestDistance = d;
            best = &a;
        }
    }
    if (!best && !replacement.empty()) {
        const Vec3 street = mWorld->Nav().RandomWalkable(mRandom, b.entrance, kWorkerReach * 0.5f);
        if (!InBusiness(b, street, 1.f)) best = mWorld->Spawn(replacement, Team::Civilian, street, 0.f);
    }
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
        if (b.owner == kNoFamily && b.extortioner == kNoFamily && b.earnedTotal == 0 && !b.serveLiquor && !b.destroyed &&
            b.recruitOff.empty())
            continue;
        out.Section("Business" + std::to_string(b.front));   // keyed by the front's building id
        out.Set("Owner", b.owner);
        out.Set("Extortioner", b.extortioner);
        out.Set("Share", b.extortShare);
        // the money a collector is carrying goes back into the till (collectors are called again after loading)
        int carried = 0;
        if (const Agent* c = b.collectorId ? mWorld->FindAgent(b.collectorId) : nullptr; c && c->alive) carried = c->carryingMoney;
        const bool ownerCollects = b.owner != kNoFamily;
        out.Set("OwnerTill", b.ownerTill + (ownerCollects ? carried : 0));
        out.Set("ExtortTill", b.extortTill + (ownerCollects ? 0 : carried));
        out.Set("Earned", b.earnedPeriod);
        out.Set("Total", b.earnedTotal);
        if (b.serveLiquor) out.Set("Liquor", 1);
        if (b.locked) out.Set("Locked", 1);
        if (b.destroyed) out.Set("Destroyed", 1);
        if (!b.recruitOff.empty()) {
            std::string off;
            for (const std::string& t : b.recruitOff) off += (off.empty() ? "" : ",") + t;
            out.Set("RecruitOff", off);
        }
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
        b->locked = s.GetInt("locked") != 0;
        b->recruitOff.clear();
        for (const std::string& t : SplitList(s.Get("recruitoff"))) b->SetRecruit(t, false);
        if (s.GetInt("destroyed") != 0) {
            b->destroyed = true;
            b->hasCounter = false;
        }
    }
}

}  // namespace reborn
