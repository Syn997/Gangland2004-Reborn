// SPDX-License-Identifier: GPL-3.0-or-later
// game/world/world.cpp - see world.h
#include "core/frame_probe.h"
#include "game/world/balance.h"
#include "game/world/world.h"
#include "audio/audio.h"
#include "core/strings.h"

#include "core/log.h"
#include "game/characters/character_levels.h"
#include "game/characters/character_library.h"
#include "game/city/level.h"
#include "game/characters/weapons.h"
#include "render/renderer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace reborn {

namespace {

constexpr float kFarStep = 0.14f;   // the longest step of a man far from the camera (World::SetFullDetail)
const char* const kSelectionRingModel = "data/models/general/characters/character_selection/character_selection.mmo";
// the original's marks on the ground: a ring in the family colour under the selected men (white texture tinted),
// corner brackets under the man the mouse points at (character_selection.mmo: layers "own" green, "npc" yellow,
// "enemy" red). Milestone Q.11: the ring is the solid team_color.mmo - gangland.exe 0x4b74d3 .. 0x4b7520 picks
// team_color_s2 (four arcs) or team_color_s (eight dashes) only for two states of the man (Character+0x1A8,
// +0x190, not traced yet), the plain ring otherwise; the side-by-side captures show the solid ring
constexpr float kChairRadius = 0.7f;   // the round wall around a seated man (World::SitDown)
const char* const kSelectedRingModel = "data/models/general/characters/team_color/team_color.mmo";
const Vec3 kPlayerFamilyColour(1.f, 0.12f, 0.08f);
// sounds of the original's data: the engine going off and the medikit (gangland.exe 0x68cf50, 0x68992c);
// car_enter.wav is in the data but not named in the exe - Reborn plays it when your man gets in
const char* const kCarEnterSound = "data/sound/vehicle/car_enter.wav";
const char* const kCarLeaveSound = "data/sound/vehicle/car_leave_last.wav";
// an engine is heard while it runs; Reborn stops the loop of a car this far from the view (the original keeps it,
// FMOD's rolloff makes it 1/30 at that distance) and starts it again when it comes back within 20 m
constexpr float kEngineDropDistance = 30.f;
constexpr float kTurnSlowdown = 0.381972f;   // 0x671d38 (1.2 / pi): per radian still to turn, 0x4c4660
const char* const kMedikitSound = "data/sound/ui/health_foley.wav";
const char* const kStunStarsModel = "data/models/general/effects/Stun_star/Stun_stars.mmo";
const char* const kBloodModel = "data/models/general/effects/blood/blood.mmo";
const char* const kBulletTexture = "data/effect_textures/particles/bullet.dds";
const char* const kTimeBombModel = "data/models/general/items/weapons/nitro_bomb.mmo";   // TimeBombItem
const char* const kCrateModel = "data/models/general/items/ammo_box/ammo_box.mmo";       // 0x689980
const char* const kMoneyBagModel = "data/models/general/items/briefcase/briefcase.mmo";   // 0x689aa0 (MoneyBag)
const char* const kRicochetTexture = "data/effect_textures/particles/ricochet.dds";
const char* const kBloodTexture = "data/effect_textures/particles/blood.dds";
constexpr float kPortraitLookDown = -0.02f;  // the portrait camera looks straight ahead (the head sits in the upper half)
constexpr float kPortraitFov = 0.56f;        // radians: head and shoulders, as in the original

/// Yaw that makes a character (facing -Z) look along (dx, dz).
float CharacterYawFor(float dx, float dz) { return std::atan2(-dx, -dz); }

}  // namespace

const std::vector<std::string>& World::DefaultCivilianTypes() {
    static const std::vector<std::string> types = {"CIVILIAN_FEMALE", "CIVILIAN_MALE", "CIVILIAN_MALE",
                                                   "CIVILIAN_FEMALE", "CONSTRUCTION_WORKER"};
    return types;
}

const std::vector<std::string>& World::DefaultTrafficTypes() {
    static const std::vector<std::string> types = {"chrysler", "towncar", "yellowcab", "mini",
                                                   "truck_01", "yellowcab", "chrysler", "policecruiser"};
    return types;
}

// ------------------------------------------------------------------------------------------ setup

World::~World() {
    GetAudio().ClearOcclusion(this);
}

void World::Init(const Level& level) {
    Clear();
    mLevel = &level;
    mNav.Build(level);
    mProps.Init(level);   // milestone T.6: after the walk grid, which knows their footprints
    mCover.Load(level.Info().Get("maps", "seekcovermap"), level.Map().width, level.Map().height);

    // Q.6: the buildings' footprints for the sounds (axis aligned, whole tiles)
    mTilesX = level.Map().width;
    mTilesZ = level.Map().height;
    mBuildingTiles.assign((size_t)std::max(0, mTilesX * mTilesZ), -1);
    const std::vector<LevelBuilding>& buildings = level.Buildings();
    for (size_t i = 0; i < buildings.size() && i < 32767; ++i) {
        const LevelBuilding& b = buildings[i];
        const int x0 = (int)std::lround(b.centre.x / kTileSize - b.tilesX * 0.5f);
        const int z0 = (int)std::lround(b.centre.z / kTileSize - b.tilesZ * 0.5f);
        for (int z = std::max(0, z0); z < std::min(mTilesZ, z0 + b.tilesZ); ++z)
            for (int x = std::max(0, x0); x < std::min(mTilesX, x0 + b.tilesX); ++x)
                mBuildingTiles[(size_t)(z * mTilesX + x)] = (int16_t)i;
    }
    GetAudio().SetOcclusion(this, [this](float x, float z, float lx, float lz) { return SoundOcclusion(x, z, lx, lz); });
}

int World::BuildingTileAt(float x, float z) const {
    const int tx = (int)std::floor(x / kTileSize), tz = (int)std::floor(z / kTileSize);
    if (tx < 0 || tz < 0 || tx >= mTilesX || tz >= mTilesZ) return -1;
    return mBuildingTiles[(size_t)(tz * mTilesX + tx)];
}

float World::SoundOcclusion(float x, float z, float lx, float lz) const {
    auto buildingAt = [&](float px, float pz) { return BuildingTileAt(px, pz); };
    const int source = buildingAt(x, z), listener = buildingAt(lx, lz);
    const float dx = lx - x, dz = lz - z, length = std::sqrt(dx * dx + dz * dz);
    constexpr float kStep = 0.5f, kWholeBuilding = 4.f;   // metres
    const int steps = std::min(200, (int)(length / kStep));
    float through = 0;
    for (int i = 1; i < steps; ++i) {
        const float t = (float)i / (float)steps;
        const int b = buildingAt(x + dx * t, z + dz * t);
        if (b >= 0 && b != source && b != listener) through += length / (float)steps;
    }
    return std::min(1.f, through / kWholeBuilding);
}

void World::Clear() {
    for (Car& car : mCars) GetAudio().StopLoop(car.engineSound);
    for (const Car& car : mCars)
        if (car.obstacleOn)
            mNav.AddObstacleBox(car.obstaclePosition, car.obstacleForward, car.vehicle.type->halfLength,
                                car.vehicle.type->halfWidth, -1);
    mAgents.clear();
    mCars.clear();
    mLaterLines.clear();
    mNews.clear();
    mNewsBoys.clear();
    mCopsKilled = 0;
    mStationAlarmAt.clear();
    mAgentById.clear();
    mCarById.clear();
    mBlood.clear();
    mHitNumbers.clear();
    mShots.clear();
    mParticles.Clear();
    mRuinFires.clear();
    mProjectiles.clear();
    mBlasts.clear();
    mBombs.clear();
    mCrates.clear();
    for (const Seat& seat : mSeats) mNav.AddObstacle(seat.position, kChairRadius, -1);
    mSeats.clear();
    mDriversToSpawn.clear();
    mProps.Clear();
    mShake = 0;
    mGrid.Clear();
    mRelations.Clear();
    mWanted.clear();
    mSpeech.Reset();
    mClock = 0;
    mPlayerFightAt = -1000.f;
    mNextId = 1;
}

void World::PlaceAgent(Agent& agent, const Vec3& target) {
    agent.path.clear();
    agent.pathIndex = 0;
    const Vec3 flat(target.x, 0, target.z);
    agent.position = mNav.NearestWalkable(flat, kPlaceRadius);
    agent.position.y = mNav.HeightAt(agent.position);
}

Agent* World::Spawn(const std::string& characterType, Team team, const Vec3& position, float yaw) {
    CharacterType* type = GetCharacters().Get(characterType);
    if (!type) return nullptr;
    Agent agent;
    agent.id = mNextId++;
    agent.type = type;
    // the name the original shows (from the locale), or the character file's
    agent.name = type->Stats().uiName.empty() ? type->Name() : type->Stats().uiName;
    agent.team = team;
    agent.position = mNav.NearestWalkable(position);
    agent.position.y = mNav.HeightAt(agent.position);
    agent.yaw = yaw;
    agent.skin = mRandom.Index(4);
    agent.animationTime = mRandom.Range(0, 3);   // so a crowd does not move in lockstep
    agent.wanderTimer = mRandom.Range(0, 6);
    agent.health = agent.maxHealth = type->Stats().hitPoints;
    mAgents.push_back(agent);
    mAgentById[mAgents.back().id] = &mAgents.back();
    // Big Mamma heals her family (gangland.exe: character type 0x1B STOREMANAGER carries a Healer)
    mAgents.back().healer = ToUpper(type->Id()) == "STOREMANAGER";
    // level 1 of the type's AvailableWeapons, like the original (Bouncer: FIST_STUN, Hero: none)
    const CharacterStats& stats = type->Stats();
    GiveWeapon(mAgents.back(), stats.hasStartWeapon ? stats.startWeapon : type->DefaultWeapon());
    return &mAgents.back();
}

const WeaponDef* World::StartWeapon(const CharacterType& type) {
    const CharacterStats& stats = type.Stats();
    const std::string id = stats.hasStartWeapon ? stats.startWeapon : type.DefaultWeapon();
    return id.empty() ? nullptr : GetWeapons().Get(id);
}

CharacterType* World::HireType(const Agent& agent) {
    if (agent.prospectType.empty()) return agent.type;
    CharacterType* hidden = GetCharacters().Get(agent.prospectType);
    return hidden ? hidden : agent.type;
}

const char* World::ProspectLook(const std::string& hiddenType) {
    // the original's prospect is always the townsman (0x496d10, look 0x30) - Reborn: one who becomes a woman is a
    // townswoman, so that the "Streetgirl" offered at a table is not a man in a suit
    static const char* const kWomen[] = {"STREETGIRL", "PROSTITUTE", "DANCER", "BLACKWIDOW", "SEDUCTRESS",
                                         "GIRLSEDUCTRESS", "STOREMANAGER", "RECEPTIONIST"};
    const std::string type = ToUpper(hiddenType);
    for (const char* woman : kWomen)
        if (type == woman) return "CIVILIAN_FEMALE";
    return "CIVILIAN_MALE";
}

void World::SetLook(Agent& agent, const std::string& characterType) {
    CharacterType* look = characterType.empty() ? nullptr : GetCharacters().Get(characterType);
    if (!look && !characterType.empty()) LogWarn("no character type %s to look like", characterType.c_str());
    agent.look = look == agent.type ? nullptr : look;
}

Agent* World::ConvertProspect(Agent& prospect) {
    if (prospect.prospectType.empty()) return &prospect;
    // 0x497a65: a new character of his hidden type where he stands; the prospect is gone
    Agent* man = Spawn(prospect.prospectType, prospect.team, prospect.position, prospect.yaw);
    if (!man) return nullptr;
    man->position = prospect.position;
    man->family = prospect.family;
    man->poor = prospect.poor;
    man->skin = prospect.skin;   // the same clothes: he looked like this all along (SetLook)
    LogInfo("World: the prospect %d becomes a %s (%d)", prospect.id, man->type->Id().c_str(), man->id);
    Remove(prospect);
    return man;
}

Car* World::SpawnCar(const std::string& vehicleType, const Vec3& position, float yaw, bool traffic,
                     ModelCache& models) {
    VehicleType* type = GetVehicles().Get(vehicleType, models);
    if (!type) return nullptr;
    Car car;
    car.id = mNextId++;
    car.vehicle.type = type;
    car.vehicle.position = position;
    car.vehicle.yaw = yaw;
    car.traffic = traffic;
    car.npcDriver = traffic;
    car.cruiseSpeed = std::min(type->maxSpeed * 0.75f, 7.5f);
    mCars.push_back(car);
    mCarById[mCars.back().id] = &mCars.back();
    return &mCars.back();
}

void World::SpawnCivilians(int count, uint32_t seed, float poorPercentage, const std::vector<std::string>& types,
                           float prospectShare, const std::function<std::string(const Vec3&)>& prospectType) {
    if (types.empty()) return;
    mRandom.Seed(seed);
    int spawned = 0, prospects = 0;
    for (int attempt = 0; spawned < count && attempt < count * 50; ++attempt) {
        const Vec3 p(mRandom.Range(0, mNav.CellsX() * NavGrid::kCellSize), 0,
                     mRandom.Range(0, mNav.CellsZ() * NavGrid::kCellSize));
        if (!mNav.WalkableAt(p) || mNav.RoadAt(p)) continue;   // civilians start on the pavement
        // W.2a (World::ActivateCivilian 0x5bb5e0): a prospect with prospectShare - Reborn: he looks like a townsman
        // (ProspectLook) and carries his hidden type (0x497600); the townspeople are `types` in turn as before
        const bool prospect = prospectShare > 0.f && prospectType && mRandom.Chance(prospectShare);
        const std::string hidden = prospect ? prospectType(p) : std::string();
        Agent* a = Spawn(hidden.empty() ? types[(size_t)(spawned - prospects) % types.size()] : ProspectLook(hidden),
                         Team::Civilian, p, mRandom.Range(0, 2 * kPi));
        if (!a) break;
        a->poor = mRandom.Chance(poorPercentage / 100.f);
        a->prospectType = hidden;
        SetLook(*a, hidden);
        prospects += hidden.empty() ? 0 : 1;
        ++spawned;
    }
    if (prospects) LogInfo("World: %d civilians, %d of them prospects", spawned, prospects);
    else LogInfo("World: %d civilians", spawned);
}

void World::SpawnTraffic(int count, uint32_t seed, ModelCache& models, const std::vector<std::string>& types) {
    const std::vector<TileCoord>& roads = mNav.RoadTiles();
    if (roads.empty() || types.empty()) return;
    mRandom.Seed(seed);
    int spawned = 0;
    for (int attempt = 0; spawned < count && attempt < count * 30; ++attempt) {
        const TileCoord tile = roads[mRandom.Index((int)roads.size())];
        const Vec3 p = TileCentre(tile);
        const bool clear = std::none_of(mCars.begin(), mCars.end(),
                                        [&](const Car& c) { return DistanceXZ(c.vehicle.position, p) < 12.f; });
        if (!clear) continue;
        // face along the road
        const bool eastWest = mNav.Road(tile.first + 1, tile.second) || mNav.Road(tile.first - 1, tile.second);
        const float yaw = eastWest ? (mRandom.Chance(0.5f) ? 0 : kPi) : (mRandom.Chance(0.5f) ? kPi / 2 : -kPi / 2);
        if (SpawnCar(types[spawned % types.size()], p, yaw, true, models)) ++spawned;
    }
    LogInfo("World: %d cars in traffic", spawned);
}

// ------------------------------------------------------------------------------------------ orders

Agent* World::FindAgent(int id) {
    auto it = mAgentById.find(id);
    return it == mAgentById.end() ? nullptr : it->second;
}

const Agent* World::FindAgent(int id) const {
    auto it = mAgentById.find(id);
    return it == mAgentById.end() ? nullptr : it->second;
}

void World::ChangeId(Agent& agent, int id) {
    if (agent.id == id) return;
    if (mAgentById[agent.id] == &agent) mAgentById.erase(agent.id);
    agent.id = id;
    mAgentById[id] = &agent;
}

void World::ChangeId(Car& car, int id) {
    if (car.id == id) return;
    if (mCarById[car.id] == &car) mCarById.erase(car.id);
    car.id = id;
    mCarById[id] = &car;
}

Car* World::FindCar(int id) {
    auto it = mCarById.find(id);
    return it == mCarById.end() ? nullptr : it->second;
}

void World::MoveTo(Agent& agent, const Vec3& target, bool run, int maxNodes) {
    if (!agent.alive) return;
    if (agent.seated) StandUp(agent);
    agent.healing = false;   // a new order ends healing
    EndStandingOrder(agent);   // ... and a standing patrol or guard post
    agent.patientId = 0;     // ... and a healer's round
    agent.treating = false;
    agent.sitting = false;   // ... and crouching: he stands up to walk
    agent.path = mNav.FindPath(agent.position, target, maxNodes);
    agent.pathIndex = 0;
    agent.wantsRun = run;
    agent.running = run && agent.stamina > kRunAgainStamina && !Sneaks(agent);   // out of breath: walks until he can run on
    agent.oneShotPlaying = false;
    agent.boardingVehicleId = 0;   // a new order cancels getting into a car
    agent.seekingCover = agent.healInCover = false;   // ... and running for cover
    agent.leftPost = false;   // T.8: ... and a defensive man's way back (where this order ends is his new post)
}

Vec3 World::DoorPosition(const Car& car) const {
    const Vehicle& v = car.vehicle;
    const Vec3 right(std::sin(v.yaw), 0, std::cos(v.yaw));   // right of the driving direction
    return v.position - right * (v.type->halfWidth + 0.7f);
}

void World::Board(Agent& agent, Car& car) {
    if (!agent.alive || agent.InVehicle()) return;
    if (car.traffic) {   // taking a car of the traffic: it stops (its driver is still inside)
        car.traffic = false;
        car.route.clear();
        car.routeIndex = 0;
    }
    MoveTo(agent, DoorPosition(car), agent.wantsRun);
    agent.boardingVehicleId = car.id;
    agent.boardRetries = 0;
    if (agent.path.empty()) TryEnterVehicle(agent);   // already standing at the door
}

void World::TryEnterVehicle(Agent& agent) {
    constexpr float kReach = 3.f;        // metres from the door
    constexpr int kMaxRetries = 3;       // the car was still rolling: walk after it again
    Car* car = FindCar(agent.boardingVehicleId);
    agent.boardingVehicleId = 0;
    if (!car || car->wrecked || car->burnLeft > 0 || (int)car->passengers.size() >= car->seats) return;
    if (DistanceXZ(agent.position, DoorPosition(*car)) > kReach) {
        if (agent.boardRetries++ < kMaxRetries && DistanceXZ(agent.position, car->vehicle.position) < 30.f) {
            agent.path = mNav.FindPath(agent.position, DoorPosition(*car));
            agent.pathIndex = 0;
            if (!agent.path.empty()) agent.boardingVehicleId = car->id;
        }
        return;
    }
    if (car->npcDriver) {   // the driver gets out and runs (spawned after this update)
        car->npcDriver = false;
        mDriversToSpawn.push_back(DoorPosition(*car));
    }
    agent.vehicleId = car->id;
    agent.selected = false;
    agent.path.clear();
    agent.pathIndex = 0;
    car->passengers.push_back(agent.id);
    car->parked = false;
    if (agent.team == Team::Player) PlaySoundAt(kCarEnterSound, car->vehicle.position, SoundKind::Engine, 1.f, false);
    if (onBoard) onBoard(agent, *car);
}

void World::Unload(Car& car) {
    const Vec3 door = DoorPosition(car);
    const Vec3 back = car.vehicle.Forward() * -1.f;
    int index = 0;
    for (int id : car.passengers) {
        Agent* a = FindAgent(id);
        if (!a) continue;
        a->vehicleId = 0;
        // line up along the car, starting at the door
        a->position = mNav.NearestWalkable(door + back * (1.1f * index++), 6.f);
        a->position.y = mNav.HeightAt(a->position);
        a->yaw = car.vehicle.yaw + kPi / 2;
        a->animation = "idle";   // out of the car: no pose to fade from
        a->animationTime = 0;
        a->blendLeft = 0;
    }
    car.passengers.clear();
    car.route.clear();
    car.routeIndex = 0;
}

void World::PlayOnce(Agent& agent, const std::string& animation) {
    agent.SwitchAnimation(animation);
    agent.oneShotPlaying = true;
}

void World::DriveTo(Car& car, const Vec3& target) {
    TileCoord goal = TileOf(target);
    if (!mNav.Road(goal.first, goal.second)) {   // snap to the nearest road tile
        int best = 1 << 30;
        for (const TileCoord& road : mNav.RoadTiles()) {
            const int d = std::abs(road.first - goal.first) + std::abs(road.second - goal.second);
            if (d < best) {
                best = d;
                goal = road;
            }
        }
    }
    car.route = mNav.RoadPath(TileOf(car.vehicle.position), goal);
    car.routeIndex = car.route.empty() ? 0 : 1;
    car.traffic = false;
    car.parked = false;
}

void World::PlanTrafficRoute(Car& car) {
    constexpr int kMinTripTiles = 8;
    const std::vector<TileCoord>& roads = mNav.RoadTiles();
    const TileCoord here = TileOf(car.vehicle.position);
    for (int attempt = 0; attempt < 8 && !roads.empty(); ++attempt) {
        const TileCoord goal = roads[mRandom.Index((int)roads.size())];
        if (std::abs(goal.first - here.first) + std::abs(goal.second - here.second) < kMinTripTiles) continue;
        car.route = mNav.RoadPath(here, goal);
        if (car.route.size() > 2) {
            car.routeIndex = 1;
            return;
        }
    }
    car.route.clear();
}

// ------------------------------------------------------------------------------------------ update

bool World::Say(const Agent& speaker, int event, bool forPlayer) {
    return mSpeech.Say(speaker, event, forPlayer || speaker.team == Team::Player, mListener, mClock);
}

void World::SetAutoAttack(int family, bool on) {
    if (on) mNoAutoAttack.erase(family);
    else mNoAutoAttack.insert(family);
    for (const Agent& a : mAgents)
        if (a.alive && a.team == Team::Player && FamilyRelations::CombatFamily(a) == family) {
            BossSays(on ? speech::kShootToKill : speech::kLayLow);
            break;
        }
}

void World::SayAfter(const Agent& answerer, int event, const Agent& first, bool forPlayer) {
    const float at = std::max(mClock, mSpeech.BusyUntil(first.id) + 0.3f);
    if (at <= mClock) Say(answerer, event, forPlayer);
    else mLaterLines.push_back({answerer.id, event, at, forPlayer});
}

void World::AddNews(int event, int priority) {
    if (mNewsBoys.empty()) return;
    mNews.push_back({priority, event, mClock + 10.f});
    LogInfo("news: event %d (priority %d)", event, priority);
}

void World::UpdateNews(float dt) {
    if (mNewsBoys.empty()) return;
    mNews.erase(std::remove_if(mNews.begin(), mNews.end(), [&](const NewsItem& n) { return n.expires <= mClock; }),
                mNews.end());
    // 0x4942e4: each think a boy shouts with a chance of 0.004. The think (0x4940c0, vtable 0x66fa7c slot 0x44) runs
    // once per world tick (0x4ac8e0 -> 0x4acb38, called for every character from 0x5bc081); the world ticks every
    // 64 ms of game time (0x5ba1c8 sets the timer 0x6aff88 to 64 ms, 0x4efb80 waits for it): 15.625 thinks a second,
    // one shout in about 16 s
    constexpr float kThinksPerSecond = 1000.f / 64.f;
    const float shoutChance = 1.f - std::pow(0.996f, kThinksPerSecond * dt);
    for (NewsBoy& boy : mNewsBoys) {
        const Agent* a = FindAgent(boy.agentId);
        if (!a || !a->alive || a->removed || mSpeech.BusyUntil(a->id) > mClock) continue;
        if (mNews.empty() && mClock - boy.lastShout >= 30.f) {   // 0x494490: the filler after 30 s of quiet
            const int family = newsFamily ? newsFamily(a->position) : -1;
            const float wanted = family >= 0 ? Wanted(family) : 0.f;
            const int event = wanted < 50 ? speech::kArmHurts : wanted < 100 ? speech::kNewsWanted1
                            : wanted < 600 ? speech::kNewsWanted2 : speech::kNewsWanted3;
            mNews.push_back({0, event, mClock + 10.f});
        }
        if (!mNewsRandom.Chance(shoutChance)) continue;
        boy.lastShout = mClock;
        if (mNews.empty()) continue;
        // the most urgent item stays for the other boys until it expires (heard only near the camera: Speech::Say)
        const auto top = std::max_element(mNews.begin(), mNews.end(),
                                          [](const NewsItem& x, const NewsItem& y) { return x.priority < y.priority; });
        const bool heard = Say(*a, top->event);
        if (top->priority > 0) LogInfo("news: event %d shouted%s", top->event, heard ? "" : " (too far from the camera)");
    }
}

bool World::BossSays(int event) {
    for (const Agent& a : mAgents)
        if (a.alive && a.team == Team::Player && !a.InVehicle() && mSpeech.HasLine(a, event)) return Say(a, event, true);
    return false;
}

void World::Update(float dt) {
    for (BloodPool& b : mBlood) b.age += dt;
    for (HitNumber& h : mHitNumbers) h.age += dt;
    mHitNumbers.erase(std::remove_if(mHitNumbers.begin(), mHitNumbers.end(),
                                     [](const HitNumber& h) { return h.age > kHitNumberSeconds; }),
                      mHitNumbers.end());
    for (Shot& s : mShots) s.age += dt;
    mShots.erase(std::remove_if(mShots.begin(), mShots.end(), [](const Shot& s) { return s.age > 0.25f; }), mShots.end());
    UpdateGas(dt);
    UpdateProjectiles(dt);
    probe::Mark("gas+projectiles");
    mGrid.Build(mAgents, mNav.CellsX() * NavGrid::kCellSize, mNav.CellsZ() * NavGrid::kCellSize);
    probe::Mark("grid");
    mClock += dt;
    ++mFrame;
    if ((int)(mClock / 60.f) != (int)((mClock - dt) / 60.f)) {   // what was heard (tests: no audio device needed)
        const Audio::Stats& st = GetAudio().GetStats();
        int nearCars = 0;
        for (const Car& c : mCars) nearCars += DistanceXZ(c.vehicle.position, mListener) < Audio::kCullDistance ? 1 : 0;
        LogInfo("sound: %d played (%d behind buildings), %d too far, %d too soon, %d engines running (%d started), "
                "heard from %.0f,%.0f (%d of %d cars within 20 m)", st.played, st.muffled, st.tooFar, st.tooSoon,
                GetAudio().RunningLoops(),
                st.loopsStarted, mListener.x, mListener.z, nearCars, (int)mCars.size());
        const Speech::Stats& sp = mSpeech.GetStats();
        auto list = [](const std::map<int, int>& counts) {
            std::string out;
            for (const auto& [event, n] : counts) out += " " + std::to_string(event) + "x" + std::to_string(n);
            return out;
        };
        LogInfo("speech: %d heard, %d too far, %d not the player's; not made: %d MinInterval, %d Probability, "
                "%d priority, %d pool full; heard:%s; too far:%s", sp.heard, sp.tooFar, sp.notPlayers, sp.interval,
                sp.roll, sp.priority, sp.poolFull, list(sp.heardByEvent).c_str(), list(sp.tooFarByEvent).c_str());
    }
    DecayWanted(dt);
    UpdateNews(dt);
    for (size_t i = 0; i < mLaterLines.size();) {   // SayAfter: the answers whose turn it is
        if (mLaterLines[i].at > mClock) {
            ++i;
            continue;
        }
        const LaterLine line = mLaterLines[i];
        mLaterLines.erase(mLaterLines.begin() + (long)i);
        if (const Agent* a = FindAgent(line.speakerId); a && a->alive) Say(*a, line.event, line.forPlayer);
    }
    mFarStride = 1;
    if (mFullDetail > 0)
        while (mFarStride < 16 && (float)(mFarStride * 2) * dt <= kFarStep) mFarStride *= 2;
    for (Agent& a : mAgents) {
        // (mFrame ^ id, as the staggered checks inside: a far man's turn is always one of theirs)
        a.farTime += dt;
        if (mFarStride > 1 && LivesCoarsely(a) && ((mFrame ^ (uint32_t)a.id) & (mFarStride - 1)) != 0) continue;
        const float lived = a.farTime;
        a.farTime = 0;
        UpdateAgent(a, lived);
    }
    probe::Mark("people");
    mShake = std::max(0.f, mShake - dt * std::max(0.6f, mShake * 4.f));   // T.6: a crash's shake dies away in 0.3 s
    for (Car& c : mCars) {
        c.farTime += dt;
        if (mFarStride > 1 && LivesCoarsely(c) && ((mFrame ^ (uint32_t)c.id) & (mFarStride - 1)) != 0) continue;
        const float lived = c.farTime;
        c.farTime = 0;
        UpdateCar(c, lived);
        UpdateCarDamage(c, lived);
        UpdateCarObstacle(c, lived);
        UpdateCarSound(c);
        UpdateDriveBy(c, lived);
    }
    mProps.Update(dt, mParticles, mListener);
    probe::Mark("cars");
    UpdateParticles(dt);
    // drivers thrown out of their cars run away, scared
    for (const Vec3& door : mDriversToSpawn) {
        const Vec3 at = mNav.NearestWalkable(door, 6.f);
        Agent* driver = Spawn("CIVILIAN_MALE", Team::Civilian, at, mRandom.Range(0, 2 * kPi));
        if (!driver) continue;
        const Vec3 away = mNav.RandomWalkable(mRandom, at, 30.f);
        MoveTo(*driver, DistanceXZ(away, at) > 8.f ? away : mNav.NearestWalkable(at + Vec3(20, 0, 0), 10.f), true);
        driver->fleeing = true;
    }
    mDriversToSpawn.clear();
}

void World::DamageCar(Car& car, float amount, Agent* by) {
    if (car.wrecked || car.burnLeft > 0 || amount <= 0) return;
    car.health -= amount * (car.vehicle.type ? car.vehicle.type->armor : 1.f);
    if (car.health > 0) return;
    car.health = 0;
    car.burnLeft = 6.f;
    car.traffic = false;
    car.engineOn = false;
    if (car.npcDriver) {   // the traffic car's own driver gets out and runs
        car.npcDriver = false;
        mDriversToSpawn.push_back(DoorPosition(car));
    }
    std::vector<int> riders = car.passengers;
    Unload(car);
    for (int id : riders)
        if (Agent* a = FindAgent(id); a && a->alive) {   // they get out singed, screaming (0x4dbb00: 94)
            if (!Say(*a, speech::kNoAirBags)) Say(*a, speech::kBurning);   // a bomber in a burning car (64)
            Damage(*a, 30.f, by);
        }
    PlaySoundAt("data/sound/vehicle/fire.wav", car.vehicle.position, SoundKind::Attack, 1.f, false);
    ScareCivilians(car.vehicle.position, 20.f);   // Reborn's radius (no counterpart found in the original)
    LogInfo("car %d is on fire", car.id);
}

void World::UpdateCarDamage(Car& car, float dt) {
    Vehicle& v = car.vehicle;
    if (!v.type) return;
    // a crash: the car lost a lot of speed at once (driven cars only; traffic brakes in time). A car moving as a body
    // (T.6, world_driving.cpp) has its crashes and skids told by its collisions instead.
    const float lost = std::fabs(car.lastSpeed) - std::fabs(v.speed);
    if (!car.physics && !car.traffic && !car.wrecked && lost > 4.f && mClock - car.crashSoundAt > 1.f) {
        car.crashSoundAt = mClock;
        const char* crash = lost > 8.f ? "data/sound/vehicle/car_crash3.wav" : lost > 6.f ? "data/sound/vehicle/car_crash2.wav"
                                                                                          : "data/sound/vehicle/car_crash1.wav";
        PlaySoundAt(crash, v.position, SoundKind::Attack, 1.f, false);
        DamageCar(car, lost * lost * 4.f * v.type->collisionArmor / std::max(0.05f, v.type->armor));
    }
    // skidding: a driven car turning hard at speed
    if (!car.physics && !car.traffic && std::fabs(v.speed) > 6.f && std::fabs(v.steerAngle) > v.type->maxSteerAngle * 0.5f &&
        mClock - car.skidSoundAt > 2.f) {
        car.skidSoundAt = mClock;
        PlaySoundAt("data/sound/vehicle/car_wheels.wav", v.position, SoundKind::Engine, 1.f, false);
    }
    car.lastSpeed = v.speed;
    if (car.wrecked) return;
    const Vec3 smoke = v.position + Vec3(0, v.type->smokePosition.y, 0) + v.Forward() * v.type->smokePosition.x;
    const bool seen = DistanceXZ(v.position, mListener) < 70.f;
    if (car.burnLeft > 0) {
        car.burnLeft -= dt;
        Random& dice = mParticles.Dice();
        if (seen && dice.Chance(0.7f)) mParticles.Emit(particles::RuinFire(), smoke + Vec3(dice.Range(-0.6f, 0.6f), 0, dice.Range(-0.6f, 0.6f)),
                                                        Vec3(0, 0.6f, 0), dice.Range(0.5f, 0.9f));
        if (seen && dice.Chance(0.3f)) mParticles.Emit(particles::RuinSmoke(), smoke + Vec3(0, 0.6f, 0), Vec3(0, 1.f, 0), 0.8f);
        if (car.burnLeft > 0) return;
        // it explodes (0x4d6aa0): the blast hurts whoever stands near, the wreck stays
        car.wrecked = true;
        car.burnLeft = -1;
        v.tint = Vec3(0.12f, 0.11f, 0.1f);
        mBlasts.push_back({v.position, 5.f, 0.f});
        EmitBlastParticles(v.position, 5.f, false);
        mRuinFires.push_back({v.position, 2.f});
        PlaySoundAt("data/sound/vehicle/explosion.wav", v.position, SoundKind::Attack, 30.f, false);
        ScareCivilians(v.position, 30.f);   // Reborn's radius (no counterpart found in the original)
        std::vector<std::pair<int, float>> hit;
        mGrid.ForEachNear(v.position.x, v.position.z, 5.f, [&](Agent& a) {
            if (!a.alive || a.removed || a.InVehicle()) return;
            const float d = DistanceXZ(a.position, v.position);
            if (d < 5.f) hit.push_back({a.id, (5.f - d) * 120.f});
        });
        for (const auto& [id, amount] : hit)
            if (Agent* a = FindAgent(id)) Damage(*a, amount, nullptr);
        for (Car& other : mCars)   // a chain reaction for cars parked close
            if (&other != &car && DistanceXZ(other.vehicle.position, v.position) < 4.f) DamageCar(other, 400.f);
        LogInfo("car %d explodes", car.id);
        return;
    }
    // badly damaged: it smokes
    if (seen && car.health < 400.f) {
        car.smokeDue += dt * (car.health < 200.f ? 8.f : 3.f);
        for (; car.smokeDue >= 1.f; car.smokeDue -= 1.f)
            mParticles.Emit(particles::RuinSmoke(), smoke, Vec3(0, 1.2f, 0), car.health < 200.f ? 0.9f : 0.6f);
    }
}

void World::UpdateCarObstacle(Car& car, float dt) {
    constexpr float kParkedSeconds = 1.5f;   // waiting at a crossing does not change the walk grid
    const Vehicle& v = car.vehicle;
    const bool still = std::fabs(v.speed) < 0.05f;
    car.stillTime = still ? car.stillTime + dt : 0.f;
    if (car.obstacleOn && !still) {
        mNav.AddObstacleBox(car.obstaclePosition, car.obstacleForward, v.type->halfLength, v.type->halfWidth, -1);
        car.obstacleOn = false;
    } else if (!car.obstacleOn && car.stillTime > kParkedSeconds) {
        car.obstaclePosition = v.position;
        car.obstacleForward = v.Forward();
        mNav.AddObstacleBox(car.obstaclePosition, car.obstacleForward, v.type->halfLength, v.type->halfWidth, +1);
        car.obstacleOn = true;
    }
}

bool World::OnCar(const Vec3& p) const {
    constexpr float kMargin = 0.25f;   // a man's half width
    for (const Car& car : mCars) {
        const Vehicle& v = car.vehicle;
        const Vec3 forward = v.Forward();
        const float dx = p.x - v.position.x, dz = p.z - v.position.z;
        if (std::fabs(dx) > 8.f || std::fabs(dz) > 8.f) continue;
        const float along = dx * forward.x + dz * forward.z, across = dx * -forward.z + dz * forward.x;
        if (std::fabs(along) < v.type->halfLength + kMargin && std::fabs(across) < v.type->halfWidth + kMargin) return true;
    }
    return false;
}

void World::SitDown(Agent& agent) {
    if (agent.seated) StandUp(agent);
    agent.path.clear();
    agent.pathIndex = 0;
    agent.seated = true;
    agent.stationary = true;
    agent.idleState = "in_office";
    // on the chair itself, facing the desk (Reborn: the work spot's cell left him 0.2 m back in the backrest)
    Vec3 seat;
    float yaw = agent.yaw;
    if (mLevel && mLevel->OfficeSeat(agent.position, seat, yaw)) {
        agent.position = Vec3(seat.x, mNav.HeightAt(seat), seat.z);
        agent.yaw = yaw;
    }
    mNav.AddObstacle(agent.position, kChairRadius, +1);
    mSeats.push_back({agent.id, agent.position});
}

void World::StandUp(Agent& agent) {
    agent.seated = false;
    agent.idleState = "idle";
    for (size_t i = 0; i < mSeats.size(); ++i)
        if (mSeats[i].agentId == agent.id) {
            mNav.AddObstacle(mSeats[i].position, kChairRadius, -1);
            mSeats.erase(mSeats.begin() + (long)i);
            return;
        }
}

void World::Remove(Agent& agent) {
    agent.removed = true;
    agent.alive = false;
    agent.selected = false;
    agent.targetId = 0;
    agent.path.clear();
    agent.pathIndex = 0;
}

bool World::LivesCoarsely(const Agent& a) const {
    return a.team != Team::Player && !a.targetId && !a.fleeing && !a.seekingCover && !a.selected && !a.oneShotPlaying &&
           a.pushLeft <= 0 && DistanceXZ(a.position, mListener) > mFullDetail;
}

bool World::LivesCoarsely(const Car& car) const {   // the traffic; a car somebody of the game drives does not
    return car.traffic && !car.physics && !car.keyDriven && car.burnLeft <= 0 && car.passengers.empty() &&
           DistanceXZ(car.vehicle.position, mListener) > mFullDetail;
}

void World::UpdateAgent(Agent& a, float dt) {
    if (a.removed) return;
    if (!a.alive) {   // the die animation plays once and holds; the blood pool spreads at its blood frame
        a.animationTime += dt;
        a.blendLeft = std::max(0.f, a.blendLeft - dt);   // the fade from his last pose into the fall
        const CharacterAnimation* die = a.Look()->FindAnimation(a.animation);
        const float bloodTime = die && die->bloodTime >= 0 ? die->bloodTime : 1.5f;
        if (a.deadTime < bloodTime && a.deadTime + dt >= bloodTime) {
            const float bx = die ? die->bloodX : 0, bz = die ? die->bloodZ : 0;
            const Vec3 offset = Mat4::RotateY(a.yaw).TransformPoint({bx, 0, bz});
            mBlood.push_back({a.position + offset, a.yaw, 0});
        }
        a.deadTime += dt;
        return;
    }
    if (a.InVehicle()) {   // ride along, invisible
        if (const Car* car = FindCar(a.vehicleId)) a.position = car->vehicle.position;
        return;
    }
    if (a.stunImmune > 0) a.stunImmune = std::max(0.f, a.stunImmune - dt);
    if (a.paralyzed > 0) {
        a.paralyzed = std::max(0.f, a.paralyzed - dt);
        if (a.paralyzed <= 0)   // T.5: no stun lock (0 in the original); a short stun gives a short immunity
            a.stunImmune = std::min(GetBalance().stunImmunity, a.stunLength);
    }
    if (a.pushLeft > 0) {   // thrown back by a blast: slides away, not through walls
        a.pushLeft -= dt;
        const Vec3 to = a.position + a.push * dt;
        if (mNav.WalkableAt(to) && !a.seated) a.position = Vec3(to.x, a.position.y, to.z);
    }
    if (a.healing) UpdateHealing(a, dt);
    if (a.healer) UpdateHealer(a, dt);
    if (a.patrolling) UpdatePatrol(a);
    if (a.stance != AgentStance::Normal || a.autoMedikit > 0) UpdateStance(a);   // T.8
    if (a.police) UpdatePolice(a, dt);
    if (a.Fights() && ((mFrame ^ (uint32_t)a.id) & 15u) == 0) UpdateStealth(a);   // a few times a second
    UpdateCombat(a, dt);
    // W.2c: the panic ends when he has arrived (ran) and its 14 s are over (stood in fear)
    if (a.fleeing && !a.IsMoving() && mClock >= a.panicUntil) a.fleeing = false;
    if ((a.team == Team::Civilian && !a.Fights()) || a.talkTarget) UpdateCivilianTalk(a);   // W.2d (hired: it ends)
    UpdateStamina(a, dt);
    Vec3 velocity;
    if (a.Paralyzed()) {
        // stunned: stands where he is; the path is kept and continued afterwards
    } else if (a.IsMoving()) {
        const Vec3 waypoint = a.path[a.pathIndex];
        const Vec3 toWaypoint(waypoint.x - a.position.x, 0, waypoint.z - a.position.z);
        const float distance = Length(toWaypoint);
        if (distance < 0.25f) {
            if (++a.pathIndex >= a.path.size()) {
                a.path.clear();
                a.pathIndex = 0;
                if (a.boardingVehicleId) TryEnterVehicle(a);
                else if (onArrive && !a.talkTarget) onArrive(a);   // W.2d: at the talk's meeting point he only waits
                if (a.InVehicle()) return;
            }
        } else {
            const Vec3 direction = toWaypoint * (1.f / distance);
            const float wantedYaw = CharacterYawFor(direction.x, direction.z);
            // the original slows a man while he turns (0x4c4660: x (1 - |turn| x 0.382), 0 from 150 degrees):
            // he turns on the spot at a sharp corner instead of sliding sideways
            const float turn = std::fabs(AngleDifference(a.yaw, wantedYaw));
            // (never past the waypoint: the steps of a man far from the camera are long)
            const float speed = MoveSpeed(a) * std::clamp(1.f - turn * kTurnSlowdown, 0.f, 1.f);
            velocity = direction * (dt > 0 ? std::min(speed, distance / dt) : speed);
            a.yaw += AngleDifference(a.yaw, wantedYaw) * std::min(1.f, dt * 10.f);   // turn smoothly
        }
    } else if (a.team == Team::Civilian && !a.oneShotPlaying && !a.fleeing && !a.stationary && !a.targetId) {
        // milestone Q.11, window shopping: the original's civilian idle (gangland.exe 0x490560) looks 2 m to -x, +x,
        // -z and +z (0x50ee60: the tile there); is a building there, he turns to it and leans in to look
        // (IDLE_WINDOW, 0x5b) instead of standing
        // (outdoors only: 0x490560 takes another branch for a man inside a building)
        // W.2d: talking (or waiting for his partner) he stands in idle facing him, no window shopping, no strolling
        if (a.talkTarget) {
            if (a.idleState == "idle_window") a.idleState = "idle";
        } else if ((a.idleState == "idle" || a.idleState == "idle_window") && a.Look()->HasAnimation("idle_window") &&
            BuildingTileAt(a.position.x, a.position.z) < 0) {
            static const float kLook[4][2] = {{-2.f, 0}, {2.f, 0}, {0, -2.f}, {0, 2.f}};
            const char* idle = "idle";
            for (const auto& look : kLook)
                if (BuildingTileAt(a.position.x + look[0], a.position.z + look[1]) >= 0) {
                    if (a.idleState != "idle_window") a.yaw = CharacterYawFor(look[0], look[1]);
                    idle = "idle_window";
                    break;
                }
            a.idleState = idle;
        }
        if (!a.talkTarget) a.wanderTimer -= dt;
        if (a.wanderTimer <= 0) {
            a.wanderTimer = mRandom.Range(4, 14);
            if (mRandom.Chance(0.75f)) {
                const Vec3 target = mNav.RandomWalkable(mRandom, a.position, mTuning.wanderRadius);
                if (!mNav.RoadAt(target)) {
                    MoveTo(a, target, false, kShortWalkNodes);
                    if (a.idleState == "idle_window") a.idleState = "idle";   // the next window: turn to it again
                }
            }
        }
    }

    // personal space: push away from anyone closer than personalSpace (a seated man is not pushed off his chair)
    const float space = mTuning.personalSpace;
    if (!a.seated)
        mGrid.ForEachNear(a.position.x, a.position.z, space, [&](const Agent& other) {
            if (&other == &a || !other.alive || other.InVehicle()) return;
            const float dx = a.position.x - other.position.x, dz = a.position.z - other.position.z;
            const float d2 = dx * dx + dz * dz;
            if (d2 < space * space && d2 > 1e-6f) {
                const float d = std::sqrt(d2);
                velocity += Vec3(dx / d, 0, dz / d) * ((space - d) * 3.f);
            }
        });

    // move, sliding along blocked cells and cars (a man a car stopped on may walk off it)
    const bool onCar = OnCar(a.position);
    auto free = [&](const Vec3& p) { return mNav.WalkableAt(p) && (onCar || !OnCar(p)); };
    const Vec3 next = a.position + velocity * dt;
    const Vec3 before = a.position;
    if (free(next)) a.position = next;
    else if (free(Vec3(next.x, 0, a.position.z))) a.position.x = next.x;
    else if (free(Vec3(a.position.x, 0, next.z))) a.position.z = next.z;
    a.position.y = mNav.HeightAt(a.position);
    // a car parked on the way after the path was found (or a man standing in a door): walking on the spot for a
    // second, he looks for a new way to the same place (the walk grid knows the car)
    const float wanted = Length(Vec3(velocity.x, 0, velocity.z)) * dt;
    if (a.IsMoving() && !a.Paralyzed() && wanted > 1e-3f && DistanceXZ(before, a.position) < 0.3f * wanted) {
        a.blockedTime += dt;
        if (a.blockedTime > 1.f) {
            a.blockedTime = 0;
            std::vector<Vec3> around = mNav.FindPath(a.position, a.path.back(), kShortWalkNodes * 4);
            if (!around.empty()) {
                a.path = std::move(around);
                a.pathIndex = 0;
            }
        }
    } else {
        a.blockedTime = 0;
    }
    a.speed = Length(Vec3(velocity.x, 0, velocity.z));

    UpdateAgentAnimation(a, dt);
}

// ------------------------------------------------------------------------------------------ W.2d: civilians talk
// The original: a civilian walking a path looks for a partner every 30-45 s (not while talking or in a panic, not
// within 10 s after his last talk); a roll above 0.98 searches. The partner, another man nearby walking a path, gets
// the same talk of 5-10 s; both walk to the midpoint, stop within 1.5 m facing each other and stand there (no talk
// animation: idle) until the time is up, then walk on to where they were going.

const char* World::TalkBlocker(const Agent& a) const {
    if (!a.alive || a.removed) return "dead";
    if (a.InVehicle() || a.boardingVehicleId) return "car";
    if (a.team != Team::Civilian || a.Fights()) return "no civilian";
    if (a.stationary) return "stationary";
    if (Panicking(a)) return "panic";
    if (a.targetId) return "fights";
    if (a.oneShotPlaying) return "animation";
    if (a.bribedBy >= 0) return "bribed";
    if (a.Paralyzed()) return "stunned";
    if (a.selected || a.busy || a.seated || a.patrolling) return "occupied";
    // the economy's men on their errands (a worker, a collector with the money) do not stop
    if (a.workerOf >= 0 || a.collectorOf >= 0 || a.carryingMoney > 0) return "errand";
    if (talkAllowed && !talkAllowed(a)) return "game";
    return nullptr;
}

void World::UpdateCivilianTalk(Agent& a) {
    if (a.talkTarget) {
        Agent* partner = FindAgent(a.talkTarget);
        if (!partner || !partner->alive || partner->removed || partner->talkTarget != a.id) {
            EndTalk(a, "partner gone", FreeToTalk(a));
            return;
        }
        if (const char* why = TalkBlocker(a)) {
            EndTalk(a, why);   // the partner walks on
            return;
        }
        if (const char* why = TalkBlocker(*partner)) {
            EndTalk(*partner, why);   // ... and so does he
            return;
        }
        if (mClock >= a.talkEnd) {
            EndTalk(a, "time", true);
            return;
        }
        const float d = DistanceXZ(a.position, partner->position);
        if (a.talking && d > kTalkLeaveDistance) {
            EndTalk(a, "apart", true);
            return;
        }
        if (!a.talking && d <= kTalkDistance) {   // met: he stops and starts talking
            a.path.clear();
            a.pathIndex = 0;
            a.running = a.wantsRun = false;
            a.talking = true;
            if (a.idleState == "idle_window") a.idleState = "idle";
            if (d > 1e-3f) a.yaw = CharacterYawFor(partner->position.x - a.position.x, partner->position.z - a.position.z);
            if (onTalk) onTalk(a, partner, "face");
        } else if (a.talking && d > 1e-3f) {
            a.yaw = CharacterYawFor(partner->position.x - a.position.x, partner->position.z - a.position.z);
        }
        return;
    }
    if (!a.IsMoving() || mClock < a.nextTalkCheck || mClock <= a.talkEnd + kTalkRest || !FreeToTalk(a)) return;
    a.nextTalkCheck = mClock + 30.f + mTalkRandom.Range(0, 15.f);
    if (!mTalkRandom.Chance(mTuning.talkChance)) return;
    Agent* partner = nullptr;
    mGrid.ForEachNear(a.position.x, a.position.z, kTalkSearchRadius, [&](Agent& o) {
        if (partner || &o == &a || o.talkTarget || !o.IsMoving()) return;
        if (DistanceXZ(o.position, a.position) > kTalkSearchRadius || !FreeToTalk(o)) return;
        if (!mNav.LineOfSight(a.position, o.position)) return;   // Reborn: not through a wall (6 m reach)
        partner = &o;
    });
    if (!partner) return;
    // Reborn: they meet on the pavement, not in the road between them
    Vec3 meet = (a.position + partner->position) * 0.5f;
    if (mNav.RoadAt(meet)) return;
    meet = mNav.NearestWalkable(meet, 2.f);
    const float end = mClock + 5.f + mTalkRandom.Range(0, 5.f);
    for (Agent* m : {&a, partner}) {
        m->talkTarget = m == &a ? partner->id : a.id;
        m->talkEnd = end;
        m->talking = false;
        m->preTalkDestination = m->path.back();
        MoveTo(*m, meet, false, kShortWalkNodes);
    }
    if (onTalk) onTalk(a, partner, "start");
}

void World::EndTalk(Agent& agent, const char* why, bool walkOn) {
    if (!agent.talkTarget) return;
    Agent* partner = FindAgent(agent.talkTarget);
    if (partner && partner->talkTarget != agent.id) partner = nullptr;
    if (onTalk) onTalk(agent, partner, why);
    const auto finish = [&](Agent& m, bool on) {
        m.talkTarget = 0;
        m.talking = false;
        m.talkEnd = mClock;   // his rest before the next talk counts from now
        if (on && FreeToTalk(m)) MoveTo(m, m.preTalkDestination, false, kShortWalkNodes);
    };
    finish(agent, walkOn);
    if (partner) finish(*partner, true);
}

void World::AddGasCloud(const Vec3& position) {
    mGas.push_back({position, 0, 0});
    PlaySoundAt("data/sound/fx/gasgrenade.wav", position, SoundKind::Attack);   // 0x4e7340: when it lands
    LogInfo("gas grenade at %.0f,%.0f", position.x, position.z);
}

void World::UpdateGas(float dt) {
    constexpr float kRadius = 6.f, kPulse = 0.7f, kLifetime = 8.f;
    for (GasCloud& g : mGas) {
        g.age += dt;
        while (g.nextPulse <= g.age && g.nextPulse <= kLifetime) {
            g.nextPulse += kPulse;
            mGrid.ForEachNear(g.position.x, g.position.z, kRadius, [&](Agent& a) {
                if (!a.alive || a.InVehicle() || DistanceXZ(a.position, g.position) > kRadius) return;
                const std::string type = ToUpper(a.type->Id());
                if (type == "THIEF" || type == "ROMANO" || type == "ANGELO") return;   // used to it
                a.paralyzed = std::max(a.paralyzed, 1.f + mRandom.Range(0.f, 1.f));
                a.stunLength = a.paralyzed;
                a.oneShotPlaying = false;
            });
        }
    }
    mGas.erase(std::remove_if(mGas.begin(), mGas.end(), [&](const GasCloud& g) { return g.age > kLifetime; }), mGas.end());
}

void World::Patrol(Agent& a, const Vec3& to, bool run) {
    const Vec3 from = a.position;
    MoveTo(a, to, run);   // ends any order he had
    a.patrolling = true;
    a.patrolA = from;
    a.patrolB = to;
    a.patrolToB = true;
    a.patrolRun = run;
}

void World::PatrolRoute(Agent& a, std::vector<Vec3> stops, bool run) {
    if (stops.empty()) return;
    MoveTo(a, stops.front(), run);   // ends any order he had
    a.patrolling = true;
    a.patrolA = a.patrolB = stops.front();
    a.route = std::move(stops);
    a.routeIndex = 0;
    a.patrolRun = run;
}

void World::EndStandingOrder(Agent& a) {
    a.patrolling = a.guarding = false;
    a.guardOf = -1;
    a.route.clear();
    a.routeIndex = 0;
}

void World::MoveKeepingOrder(Agent& a, const Vec3& target, bool run) {
    const bool patrolling = a.patrolling, guarding = a.guarding;
    const int guardOf = a.guardOf;
    std::vector<Vec3> route = std::move(a.route);
    const size_t routeIndex = a.routeIndex;
    MoveTo(a, target, run);
    a.patrolling = patrolling;
    a.guarding = guarding;
    a.guardOf = guardOf;
    a.route = std::move(route);
    a.routeIndex = routeIndex;
}

void World::Guard(Agent& a, const Vec3& post, bool run) {
    MoveTo(a, post, run);
    a.hasPostYaw = false;
    a.patrolling = true;
    a.guarding = true;
    a.patrolA = a.patrolB = post;
    a.patrolToB = true;
    a.patrolRun = false;
}

void World::UpdatePatrol(Agent& a) {
    // busy: walking, fighting, stunned, healing - the patrol goes on afterwards
    if (!a.alive || a.InVehicle() || a.IsMoving() || a.targetId || a.Paralyzed() || a.healing || a.treating) return;
    if (!a.route.empty()) {   // T.2: stop after stop, in a loop
        a.routeIndex %= a.route.size();
        const Vec3 stop = a.route[a.routeIndex];
        if (DistanceXZ(a.position, stop) > 1.f) {
            MoveKeepingOrder(a, stop, a.patrolRun);
            if (a.path.empty()) a.routeIndex = (a.routeIndex + 1) % a.route.size();   // cannot get there: the next
            return;
        }
        a.routeIndex = (a.routeIndex + 1) % a.route.size();
        return;
    }
    const Vec3 next = a.patrolToB ? a.patrolB : a.patrolA;
    if (DistanceXZ(a.position, next) > 1.f) {
        const bool post = DistanceXZ(a.patrolA, a.patrolB) < 0.1f;
        MoveKeepingOrder(a, next, a.patrolRun);   // the standing order goes on
        a.guarding = post;
        if (a.path.empty()) a.patrolToB = !a.patrolToB;   // cannot get there: turn round
        return;
    }
    a.patrolToB = !a.patrolToB;   // arrived: back to the other end (a guard stays: both ends are his post)
    if (a.guarding && a.hasPostYaw) a.yaw = a.postYaw;   // at his window, looking out
}

void World::UpdateStance(Agent& a) {
    // T.8: below his share of health he uses a medikit by himself (a few times a second; the family's stock pays)
    if (a.autoMedikit > 0 && !a.healing && a.health < a.autoMedikit * a.maxHealth && !a.Paralyzed() &&
        ((mFrame ^ (uint32_t)a.id) & 15u) == 0 && StartHealing(a))
        LogInfo("%s uses a medikit by himself (%.0f of %.0f)", a.name.c_str(), a.health, a.maxHealth);
    if (a.stance != AgentStance::Defensive || a.patrolling) return;   // a guard or a patrol keeps his own post
    if (a.IsMoving() || a.targetId || a.Paralyzed() || a.healing || a.oneShotPlaying || a.seekingCover) return;
    if (a.leftPost) {   // the fight is over: back to where he was put
        a.leftPost = false;
        if (a.hasStancePost && DistanceXZ(a.position, a.stancePost) > 1.5f) {
            LogInfo("%s goes back to his post (defensive)", a.name.c_str());
            MoveKeepingOrder(a, a.stancePost, true);
        }
        return;
    }
    a.stancePost = a.position;   // standing idle: where he is is where he was put
    a.hasStancePost = true;
}

bool World::StartHealing(Agent& a) {
    if (!a.alive || a.InVehicle() || a.healing || a.health >= a.maxHealth || !a.Look()->HasAnimation("heal")) return false;
    if (onUseMedikit && !onUseMedikit(a)) return false;
    a.healing = true;
    a.healTimer = 0;
    if (a.team == Team::Player) GetAudio().PlaySound(kMedikitSound, 0.6f);   // a UI sound (0x42a470): flat
    Say(a, speech::kHealed);
    a.path.clear();
    a.pathIndex = 0;
    a.targetId = 0;
    a.orderedAttack = false;
    a.oneShotPlaying = false;
    return true;
}

void World::UpdateHealing(Agent& a, float dt) {
    constexpr float kHealPerSecond = 30.f;
    a.healTimer += dt;
    if (a.healTimer < 1.f) return;
    a.healTimer -= 1.f;
    a.health = std::min(a.maxHealth, a.health + kHealPerSecond);
    // healthy (the AI: no longer wounded, 0x59fdc0 state 4), or no medikit for the next second: done
    const bool healed = a.health >= a.maxHealth || (a.healUntil > 0 && a.health >= a.healUntil);
    if (healed || (onUseMedikit && !onUseMedikit(a))) {
        a.healing = false;
        a.healUntil = 0;
        // healed up: wounded again, he may run for cover and heal once more (0x59fdc0, while there are medikits)
        if (healed) a.tookCover = false;
    }
}

// The original's Healer (gangland.exe 0x48bf20, a state machine run every frame):
//   find a patient (0x48c1f0): the nearest wounded member of her family within 20 m; none: look again in 0.3 s
//   walk to him; within 2 m: face him and heal (state 0x17, HEAL animation)
//   every 100 ms: +1 HP for him (free - no medikits) while he is alive, wounded and near; then the next one
// Reborn runs it while she is free: not fighting, not walking somewhere on an order, not stunned.
Agent* World::FindPatient(const Agent& healer) {
    constexpr float kSearchRadius = 20.f;
    Agent* best = nullptr;
    float bestDistance = kSearchRadius;
    mGrid.ForEachNear(healer.position.x, healer.position.z, kSearchRadius, [&](Agent& other) {
        if (&other == &healer || !other.alive || other.InVehicle() || other.health >= other.maxHealth) return;
        if (other.team != healer.team || other.team == Team::Civilian || other.family != healer.family) return;
        const float d = DistanceXZ(other.position, healer.position);
        if (d < bestDistance) {
            bestDistance = d;
            best = &other;
        }
    });
    return best;
}

void World::UpdateHealer(Agent& a, float dt) {
    constexpr float kReach = 2.f, kTick = 0.1f, kLookAgain = 0.3f;
    if (!a.alive || a.InVehicle() || a.Paralyzed() || a.healing || a.targetId || a.team == Team::Civilian) {
        a.patientId = 0;
        a.treating = false;
        return;
    }
    if (a.IsMoving() && !a.patientId) return;   // walking on an order
    a.healerTimer += dt;
    Agent* patient = a.patientId ? FindAgent(a.patientId) : nullptr;
    if (patient && (!patient->alive || patient->health >= patient->maxHealth || patient->InVehicle())) patient = nullptr;
    if (!patient) {
        a.patientId = 0;
        a.treating = false;
        if (a.healerTimer < kLookAgain) return;
        a.healerTimer = 0;
        if (Agent* next = FindPatient(a)) {
            MoveTo(a, next->position, false);
            a.patientId = next->id;   // after MoveTo, which clears it
        }
        return;
    }
    const float distance = DistanceXZ(a.position, patient->position);
    if (distance > kReach) {
        a.treating = false;
        if (!a.IsMoving()) {
            MoveTo(a, patient->position, false);
            a.patientId = patient->id;
        }
        return;
    }
    if (!a.treating) {   // arrived: stop and face him
        a.treating = true;
        LogInfo("%s heals %s (%.0f of %.0f hp)", a.name.c_str(), patient->name.c_str(), patient->health, patient->maxHealth);
        a.path.clear();
        a.pathIndex = 0;
        a.healerTimer = 0;
        a.yaw = std::atan2(-(patient->position.x - a.position.x), -(patient->position.z - a.position.z));
        return;
    }
    while (a.healerTimer >= kTick && patient->health < patient->maxHealth) {
        a.healerTimer -= kTick;
        patient->health = std::min(patient->maxHealth, patient->health + 1.f);
    }
}

bool World::Limps(const Agent& a) const {
    return a.Wounded() && a.Look()->HasAnimation("walk_deteriorated");
}

float World::BaseMoveSpeed(const Agent& a) const {
    const CharacterStats& stats = a.type->Stats();
    if (a.running) return stats.runSpeed;
    return Limps(a) ? std::min(stats.walkSpeed, stats.walkWoundedSpeed) : stats.walkSpeed;
}

float World::MoveSpeed(const Agent& a) const {
    const float speed = BaseMoveSpeed(a);
    return a.paceCap > 0 ? std::min(speed, a.paceCap) : speed;
}

void World::UpdateStamina(Agent& a, float dt) {
    // gangland.exe 0x4ac8e0: running costs StaminaDecreaseN, rest gives StaminaIncreaseN back (half while walking);
    // empty, he falls back to walking, and runs on when he has 30 % again and was told to run
    const bool moving = a.IsMoving() && !a.Paralyzed();
    if (a.running && moving) {
        a.stamina -= dt * levels::StaminaDecrease(a);
        if (a.stamina <= 0) {
            a.stamina = 0;
            a.running = false;
            Say(a, speech::kOutOfBreath);   // 0x4acdad: once, when he has to stop running
        }
    } else if (a.stamina < 1.f) {
        // Reborn: a man standing still gets his breath back half as fast again as the original's
        a.stamina = std::min(1.f, a.stamina + dt * levels::StaminaIncrease(a) * (moving ? 0.5f : kStandingStaminaGain));
    }
    if (!a.running && a.wantsRun && moving && a.stamina > kRunAgainStamina && !Sneaks(a)) a.running = true;
}

void World::UpdateAgentAnimation(Agent& a, float dt) {
    a.blendLeft = std::max(0.f, a.blendLeft - dt);
    if (a.oneShotPlaying) {
        a.animationTime += dt;
        const CharacterAnimation* anim = a.Look()->Animation(a.animation);
        if (!anim || a.animationTime >= anim->gpu.duration) {
            a.oneShotPlaying = false;
            // still fighting: hold the last frame, the next shot fades in from it (no idle pose in between)
            if (!a.targetId || !a.alive) a.SwitchAnimation("idle");
        }
        return;
    }
    std::string state = a.healing || a.treating ? "heal" : a.IsMoving() && !a.Paralyzed() ? (a.running ? "run" : "walk") : "idle";
    if (state == "idle" && a.idleState != "idle" && a.Look()->HasAnimation(a.idleState) && !a.targetId) state = a.idleState;
    if (state == "run" && !a.Look()->HasAnimation("run")) state = "walk";
    // a collector with money walks with the briefcase (CARRY_MONEY, the Skimmer's state 0x15 in place of walk and run)
    if (a.carryingMoney > 0 && (state == "walk" || state == "run") && a.Look()->HasAnimation("carry_money")) state = "carry_money";
    const bool stepping = state == "walk" || state == "run" || state == "carry_money";
    // between shots behind furniture he stays down (the _SITTING animations)
    bool crouch = state == "idle" && a.sitting;   // ordered down (F3 / C)
    if (state == "idle" && a.targetId && !crouch)
        if (const Agent* target = FindAgent(a.targetId); target && target->alive) crouch = BehindCover(a, *target);
    const std::string wanted = AnimationVariant(a, state, crouch);   // limps when wounded
    const CharacterAnimation* anim = a.Look()->Animation(wanted);
    if (wanted != a.animation) {
        // the original starts walk and run at their startframe (0x4b0a60: startframe / fps added to the time)
        const bool cycle = anim && anim->gpu.looping && stepping;
        a.SwitchAnimation(wanted, cycle ? anim->startFrame / std::max(1.f, anim->fps) : 0.f);
    }
    if (!stepping) {
        a.animationTime += dt;
        return;
    }
    // Milestone G.2: the original plays walk and run at the ini fps whatever the speed (0x4b0770), so a man
    // whose RunSpeed is faster than his run cycle skates. Reborn plays them at the speed he moves over the
    // speed his planted feet move in the animation (measured at load), so the feet stay where they step.
    // Without a measured cycle: his type's speed for the state, as before. Never below half speed, so a
    // man turning on the spot still steps.
    const CharacterStats& stats = a.type->Stats();
    const float typeSpeed = state == "run" ? stats.runSpeed : Limps(a) ? stats.walkWoundedSpeed : stats.walkSpeed;
    const float cycleSpeed = anim && anim->groundSpeed > 0 ? anim->groundSpeed : typeSpeed;
    a.animationTime += dt * std::clamp(a.speed / std::max(0.1f, cycleSpeed), 0.5f, 2.5f);
}

World::Obstacle World::FindObstacle(const Car& car, bool reverse) {
    Obstacle result;
    for (Agent& a : mAgents)
        if (a.alive && !a.InVehicle() && CarPathHits(car, reverse, a.position, 1.6f)) {
            result.blocked = true;
            result.pedestrian = &a;
            return result;
        }
    if (car.ignoreCarsTime > 0) return result;
    for (const Car& other : mCars) {
        if (&other == &car || !CarPathHitsCar(car, reverse, other)) continue;
        // two cars waiting for each other: the older one (lower id) has right of way
        if (car.id < other.id && CarPathHitsCar(other, other.reversing, car)) continue;
        result.blocked = true;
        result.blockedByCar = true;
    }
    return result;
}

bool World::CarPathHits(const Car& car, bool reverse, const Vec3& point, float clearance) const {
    const Vehicle& v = car.vehicle;
    const Vec3 direction = v.Forward() * (reverse ? -1.f : 1.f);
    const float lookAhead = v.type->halfLength + 4.f + std::fabs(v.speed) * 0.6f;
    Vec3 d = point - v.position;
    d.y = 0;
    const float ahead = Dot(d, direction);
    if (ahead < 0 || ahead > lookAhead) return false;
    return Length(d - direction * ahead) < clearance;
}

bool World::CarPathHitsCar(const Car& car, bool reverse, const Car& other) const {
    // sample the other car's body from its rear to its front
    const Vec3 forward = other.vehicle.Forward();
    const float halfLength = other.vehicle.type->halfLength * 0.8f;
    for (float t : {-1.f, -0.5f, 0.f, 0.5f, 1.f})
        if (CarPathHits(car, reverse, other.vehicle.position + forward * (halfLength * t), 2.0f)) return true;
    return false;
}

void World::StepAside(Agent& pedestrian, const Car& car) {
    // walk 3 m sideways, away from the car's line of travel
    const Vec3 forward = car.vehicle.Forward();
    const Vec3 side(-forward.z, 0, forward.x);
    const Vec3 offset = pedestrian.position - car.vehicle.position;
    const float away = Dot(offset, side) >= 0 ? 1.f : -1.f;
    MoveTo(pedestrian, pedestrian.position + side * (3.f * away), false);
}

void World::SetListener(const Vec3& position, float yaw) {
    mListener = position;
    GetAudio().SetListener(position.x, position.y, position.z, yaw);
}

bool World::PlaySoundAt(const std::string& path, const Vec3& at, SoundKind kind, float minDistance, bool cull,
                        float volume) const {
    return GetAudio().PlaySoundAt(path, at.x, at.y + 1.f, at.z, kind, minDistance, cull, volume);
}

// 0x4e0000: the engine runs while somebody drives or the car still rolls; its loop plays at 22050 Hz standing and
// up to 44100 Hz at top speed (22050 - |speed| / top speed * -22050). When it stops: car_leave_last.wav
void World::UpdateCarSound(Car& car) {
    const Vehicle& v = car.vehicle;
    const bool on = car.HasDriver() || std::fabs(v.speed) > 0.01f;
    const Vec3 at = v.position + Vec3(0, 1.f, 0);
    if (car.engineOn && !on) {
        if (car.engineSound) PlaySoundAt(kCarLeaveSound, v.position, SoundKind::Engine);
        GetAudio().StopLoop(car.engineSound);
        car.engineSound = 0;
    }
    car.engineOn = on;
    if (!on) return;
    if (car.engineSound && DistanceXZ(v.position, mListener) > kEngineDropDistance) {
        GetAudio().StopLoop(car.engineSound);
        car.engineSound = 0;
    }
    if (!car.engineSound) {   // tried again every frame until the car is near enough (the original does the same)
        car.engineSound = GetAudio().StartLoop(v.type->engineSound, at.x, at.y, at.z, SoundKind::Engine);
        if (!car.engineSound) return;
    }
    const float ratio = std::min(1.f, std::fabs(v.speed) / std::max(0.1f, v.type->maxSpeed));
    GetAudio().MoveLoop(car.engineSound, at.x, at.y, at.z, 22050.f * (1.f + ratio));
}

void World::UpdateCar(Car& car, float dt) {
    Vehicle& v = car.vehicle;
    if (car.keyDriven) {
        car.keyDriven = false;
        if (car.HasDriver() && (car.throttle != 0 || car.steer != 0 || car.routeIndex >= car.route.size())) {
            car.route.clear();   // the keys take over from a clicked destination
            car.routeIndex = 0;
            car.stallLeft = 0;
            DrivePhysics(car, car.throttle, car.steer, false, dt);   // milestone T.6 (world_driving.cpp)
            return;
        }
    }
    // T.6: a car moving as a body without the keys - rolling out after them, pushed by a crash, or a car of the AI
    // standing a moment after a hard hit - goes on so (with its collisions) until it stands
    if (car.physics) {
        car.stallLeft = std::max(0.f, car.stallLeft - dt);
        const bool moving = std::fabs(v.speed) > 0.05f || std::fabs(v.sideSpeed) > 0.05f || std::fabs(v.yawRate) > 0.02f;
        const bool ownWay = car.routeIndex < car.route.size() && car.HasDriver() && !car.wrecked && car.burnLeft <= 0;
        if (moving || car.stallLeft > 0) {
            // with nobody at the wheel, or a car of the AI that was hit: the brakes; a car you let go of rolls out
            DrivePhysics(car, 0.f, 0.f, !car.HasDriver() || ownWay || car.stallLeft > 0, dt);
            return;
        }
        car.physics = false;
        v.speed = v.sideSpeed = v.yawRate = 0;
    }
    if (car.wrecked || car.burnLeft > 0) {   // a burning car or a wreck does not drive
        v.speed = 0;
        return;
    }
    if (car.routeIndex >= car.route.size() || !car.HasDriver()) {
        if (car.traffic && car.routeIndex >= car.route.size()) PlanTrafficRoute(car);
        if (car.routeIndex >= car.route.size() || !car.HasDriver()) {   // nowhere to go: roll to a stop
            v.speed = std::max(0.f, v.speed - v.type->slowDown * 2 * dt);
            v.Integrate(dt);
            return;
        }
    }

    // travel direction between the previous and the current route tile
    const TileCoord current = car.route[car.routeIndex];
    const TileCoord previous = car.route[car.routeIndex > 0 ? car.routeIndex - 1 : 0];
    float dirX = (float)(current.first - previous.first), dirZ = (float)(current.second - previous.second);
    if (dirX == 0 && dirZ == 0) {
        dirX = std::cos(v.yaw);
        dirZ = -std::sin(v.yaw);
    }
    const float dirLength = std::sqrt(dirX * dirX + dirZ * dirZ);
    dirX /= dirLength;
    dirZ /= dirLength;

    // drive on the right: the right of travel direction (x, z) is (-z, x)
    const Vec3 tileCentre = TileCentre(current);
    const Vec3 target(tileCentre.x - dirZ * mTuning.laneOffset, 0, tileCentre.z + dirX * mTuning.laneOffset);
    Vec3 toTarget = target - v.position;
    toTarget.y = 0;
    const float distance = Length(toTarget);
    // reached: close enough, or already level with the tile along the travel direction (a car cannot
    // hit a point inside its turning circle, it would circle around it forever)
    const float pastTarget = (v.position.x - target.x) * dirX + (v.position.z - target.z) * dirZ;
    if (distance < 3.f || (pastTarget > -0.5f && distance < kTileSize)) {
        ++car.routeIndex;
        return;
    }

    // steer towards the target
    const float wantedYaw = std::atan2(-toTarget.z, toTarget.x);
    const float yawError = AngleDifference(v.yaw, wantedYaw);
    // full lock only at low speed (tight corners), gentler steering when fast
    const float maxSteer = v.type->maxSteerAngle * (std::fabs(v.speed) < 4.f ? 1.f : 0.6f);

    // three-point turn: when the target is behind, back up with the wheels turned the other way
    constexpr float kStartReversing = 2.0f, kStopReversing = 0.7f, kMaxReverseSeconds = 4.f;
    if (car.reversing) {
        car.reverseTime += dt;
        if (std::fabs(yawError) < kStopReversing || car.reverseTime > kMaxReverseSeconds) car.reversing = false;
    } else if (std::fabs(yawError) > kStartReversing && std::fabs(v.speed) < 1.f) {
        car.reversing = true;
        car.reverseTime = 0;
    }
    const float steerTarget = car.reversing ? (yawError > 0 ? -maxSteer : maxSteer)
                                            : std::clamp(yawError * 140.f, -maxSteer, maxSteer);
    v.steerAngle += (steerTarget - v.steerAngle) * std::min(1.f, dt * 6.f);

    // speed: slow in curves, stop at the destination and for obstacles
    float desired = car.reversing ? std::max(v.type->minSpeed, -2.f) : std::fabs(yawError) > 0.5f ? 3.f : car.cruiseSpeed;
    if (!car.reversing && !car.traffic && car.routeIndex + 1 >= car.route.size())
        desired = std::min(desired, std::max(1.5f, distance));
    car.ignoreCarsTime = std::max(0.f, car.ignoreCarsTime - dt);
    const Obstacle obstacle = FindObstacle(car, car.reversing);
    // jam breaker: after waiting long for other cars, squeeze past them for a moment
    car.blockedByCarTime = obstacle.blockedByCar ? car.blockedByCarTime + dt : 0.f;
    if (car.blockedByCarTime > 5.f) {
        car.ignoreCarsTime = 2.f;
        car.blockedByCarTime = 0;
    }
    if (obstacle.blocked) {
        desired = 0;
        // people do not stand in front of a waiting car forever
        if (obstacle.pedestrian && obstacle.pedestrian->team == Team::Civilian && !obstacle.pedestrian->IsMoving() &&
            std::fabs(v.speed) < 0.5f)
            StepAside(*obstacle.pedestrian, car);
    }
    if (v.speed < desired) v.speed = std::min(desired, v.speed + v.type->acceleration * 0.5f * dt);
    else v.speed = std::max(desired, v.speed - v.type->slowDown * 3.f * dt);
    v.Integrate(dt);

    // traffic that is stuck for long gives up and picks another destination
    if (std::fabs(v.speed) < 0.2f && desired != 0) {
        car.stuckTime += dt;
        if (car.stuckTime > 8.f && car.traffic) {
            car.route.clear();
            car.stuckTime = 0;
        }
    } else {
        car.stuckTime = 0;
    }
}

// ------------------------------------------------------------------------------------------ queries

Agent* World::AgentAt(const Vec3& p, float radius) {
    Agent* best = nullptr;
    float bestDistance = radius;
    mGrid.ForEachNear(p.x, p.z, radius, [&](Agent& a) {
        if (a.InVehicle() || a.removed || (a.hidden && a.alive && a.team != Team::Player)) return;   // not seen
        const float d = DistanceXZ(a.position, p);
        if (d < bestDistance) {
            bestDistance = d;
            best = &a;
        }
    });
    return best;
}

Car* World::CarAt(const Vec3& p) {
    for (Car& car : mCars) {
        Vec3 d = p - car.vehicle.position;
        d.y = 0;
        const Vec3 forward = car.vehicle.Forward();
        const float along = Dot(d, forward);
        const float across = std::fabs(d.x * -forward.z + d.z * forward.x);
        if (std::fabs(along) < car.vehicle.type->halfLength && across < car.vehicle.type->halfWidth + 0.3f) return &car;
    }
    return nullptr;
}

// ------------------------------------------------------------------------------------------ drawing

void World::AppendPortrait(Renderer& renderer, const Agent& a) {
    if (!a.type || a.removed) return;
    const CharacterAnimation* anim = a.Look()->Animation(a.animation);
    if (!anim) return;
    PortraitDraw p;
    p.key = a.id;
    p.character.mesh = &a.Look()->Mesh();
    p.character.animation = &anim->gpu;
    p.character.animTime = a.animationTime;
    p.character.textures = &a.Look()->SkinTextures(a.skin, a.poor, renderer.Textures());
    // the state's own camera (it follows him down when he crouches), else the idle one
    const CharacterAnimation* withCamera = anim->hasPortraitCamera ? anim : a.Look()->FindAnimation("idle");
    if (withCamera && withCamera->hasPortraitCamera) p.eye = withCamera->portraitCamera;
    else p.eye = Vec3(0, a.Look()->Height() * 0.9f, 1.15f);
    p.eye.z = -p.eye.z;   // crwcampos counts +Z towards the face; Reborn's models face -Z
    p.target = Vec3(p.eye.x, p.eye.y - kPortraitLookDown, 0);
    p.fovY = kPortraitFov;
    renderer.portraits.push_back(p);
}

// Milestone G.9: car exhaust (0x4ddf20: 16 puffs a second while the engine runs, 3 m/s backwards or 3.2 m/s up), the
// fires of blown-up buildings, then the particles' own movement. Only near the camera: nobody sees the rest.
void World::UpdateParticles(float dt) {
    constexpr float kSeen = 70.f;
    for (Car& c : mCars) {
        const Vehicle& v = c.vehicle;
        if (!c.engineOn || !v.type || DistanceXZ(v.position, mListener) > kSeen) {
            c.exhaustDue = 0;
            continue;
        }
        auto it = mExhaustStyles.find(v.type);
        if (it == mExhaustStyles.end()) {
            ParticleStyle s;
            s.texture = "data/effect_textures/particles/emission_0000.dds";
            s.gravity = v.type->exhaustGravity;
            s.decay = v.type->exhaustDecay;
            s.raise = v.type->exhaustRaise;
            s.growth = 1.4f;   // Reborn: the original passes it per call (not read out); puffs of about 0.5 m
            s.color = v.type->exhaustColor;
            s.alpha = v.type->exhaustAlpha * 2.f;   // a D3D vertex colour's alpha on a soft texture; stronger with ours
            it = mExhaustStyles.emplace(v.type, s).first;
        }
        c.exhaustDue += dt * 16.f;
        const Vec3 at = v.World().TransformPoint(v.type->exhaustPosition);
        const Vec3 out = v.type->exhaustVertical ? Vec3(0, 3.2f, 0) : v.Forward() * -3.f + Vec3(0, -0.1f, 0);
        for (; c.exhaustDue >= 1.f; c.exhaustDue -= 1.f) mParticles.Emit(it->second, at, out);
    }
    Random& dice = mParticles.Dice();
    for (RuinFire& f : mRuinFires) {
        f.age += dt;
        f.due += dt * (f.age < 30.f ? 14.f : 5.f);
        for (; f.due >= 1.f; f.due -= 1.f) {
            const Vec3 spot = f.centre + Vec3(dice.Range(-f.radius, f.radius) * 0.6f, 0.2f, dice.Range(-f.radius, f.radius) * 0.6f);
            if (f.age < 30.f && dice.Chance(0.6f)) mParticles.Emit(particles::RuinFire(), spot, Vec3(0, 0.5f, 0), dice.Range(0.7f, 1.3f));
            else mParticles.Emit(particles::RuinSmoke(), spot + Vec3(0, 1.5f, 0), Vec3(dice.Range(-0.3f, 0.3f), 1.f, dice.Range(-0.3f, 0.3f)));
        }
    }
    mRuinFires.erase(std::remove_if(mRuinFires.begin(), mRuinFires.end(), [](const RuinFire& f) { return f.age > 60.f; }),
                     mRuinFires.end());
    mParticles.Update(dt);
}

// Smoke and sparks of an explosion (0x4d6aa0 / 0x4e45b0: puffs sent out (2r - 1, -1 .. , 2r - 1)); a building also
// starts to burn.
void World::EmitBlastParticles(const Vec3& at, float radius, bool building) {
    Random& dice = mParticles.Dice();
    const int puffs = building ? 28 : 12, sparks = building ? 40 : 24;
    for (int i = 0; i < puffs; ++i) {
        const Vec3 out(dice.Range(-1.f, 1.f), dice.Range(0.4f, 1.4f), dice.Range(-1.f, 1.f));
        mParticles.Emit(particles::ExplosionSmoke(), at + Vec3(0, building ? radius * 0.3f : 0.6f, 0), out * (radius * 0.6f),
                        building ? 1.8f : 1.f);
    }
    for (int i = 0; i < sparks; ++i) {
        const Vec3 out(dice.Range(-1.f, 1.f), dice.Range(0.6f, 1.8f), dice.Range(-1.f, 1.f));
        mParticles.Emit(particles::Sparks(), at + Vec3(0, 0.8f, 0), out * dice.Range(5.f, 11.f), 0.05f);
    }
    if (building) mRuinFires.push_back({at, std::max(3.f, radius * 0.5f)});
}

void World::StampTrails(Renderer& renderer) {
    // a footprint every 0.7 m, left and right of his way; a car's four wheels draw lines
    for (Agent& a : mAgents) {
        if (!a.alive || a.removed || a.InVehicle()) {
            a.lastPrint = a.position;
            continue;
        }
        Vec3 step = a.position - a.lastPrint;
        step.y = 0;
        const float d = Length(step);
        if (d < 0.7f) continue;
        if (d > 3.f) {   // he was put somewhere else
            a.lastPrint = a.position;
            continue;
        }
        const Vec3 dir = step * (1.f / d), side(-dir.z, 0, dir.x);
        a.printLeft = !a.printLeft;
        // a shoe print: 0.28 x 0.11 m, so it reads as a print at the track map's 0.1 m texels (not a dot)
        renderer.StampTrail(a.position + side * (a.printLeft ? 0.12f : -0.12f), dir, 0.28f, 0.11f, 210);
        a.lastPrint = a.position;
    }
    for (Car& c : mCars) {
        const Vehicle& v = c.vehicle;
        if (!v.type) continue;
        const Mat4 world = v.World();
        const VehicleType& t = *v.type;
        const Vec3 local[4] = {t.frontLeftPivot, t.frontRightPivot, Vec3(t.rearPivot.x, 0, t.frontLeftPivot.z),
                               Vec3(t.rearPivot.x, 0, t.frontRightPivot.z)};
        std::array<Vec3, 4> now;
        for (int i = 0; i < 4; ++i) now[(size_t)i] = world.TransformPoint(Vec3(local[i].x, 0, local[i].z));
        if (!c.wheelsKnown || DistanceXZ(now[0], c.lastWheels[0]) > 6.f) {
            c.lastWheels = now;
            c.wheelsKnown = true;
            continue;
        }
        if (DistanceXZ(now[0], c.lastWheels[0]) < 0.25f && DistanceXZ(now[2], c.lastWheels[2]) < 0.25f) continue;
        for (int i = 0; i < 4; ++i) renderer.StampTrailLine(c.lastWheels[(size_t)i], now[(size_t)i], 0.13f, 235);
        c.lastWheels = now;
    }
}

void World::AppendDraws(Renderer& renderer, bool night, float time) {
    if (renderer.TrailsWanted()) StampTrails(renderer);   // milestone G.11
    const GpuModel* ring = renderer.Models().Get(kSelectionRingModel);
    const GpuModel* selectedRing = renderer.Models().Get(kSelectedRingModel);
    // gas clouds: a wide green ring on the ground that fades out (Reborn has no particles yet)
    if (ring)
        for (const GasCloud& g : mGas) {
            DynamicDraw d;
            d.model = ring;
            for (const GpuLayer& layer : ring->layers) d.layers.push_back(&layer);
            const float grow = std::min(1.f, g.age * 3.f), fade = std::max(0.f, 1.f - g.age / 8.f);
            d.world = Mat4::Translate(g.position + Vec3(0, 0.1f, 0)) * Mat4::RotateY(time * 0.3f) * Mat4::Scale(10.f * grow);
            d.blend = BlendMode::Additive;
            d.emissive = 1;
            d.tint = Vec3(0.45f, 0.75f, 0.2f) * fade;
            renderer.dynamics.push_back(d);
        }
    for (Agent& a : mAgents) {
        if (a.InVehicle() || a.removed) continue;
        // a hidden man of another family is not seen; one of yours is drawn darker (Reborn's sign)
        if (a.hidden && a.alive && a.team != Team::Player) continue;
        const CharacterAnimation* anim = a.Look()->Animation(a.animation);
        CharacterDraw d;
        d.mesh = &a.Look()->Mesh();
        d.animation = anim ? &anim->gpu : nullptr;
        d.animTime = a.animationTime;
        if (a.blendLeft > 0)
            if (const CharacterAnimation* from = a.Look()->Animation(a.blendFrom)) {
                d.blendFrom = &from->gpu;
                d.blendFromTime = a.blendFromTime;
                d.blendWeight = a.blendLeft / Agent::kAnimationBlend;
            }
        d.position = a.position;
        d.yaw = a.yaw;
        d.textures = &a.Look()->SkinTextures(a.skin, a.poor, renderer.Textures());
        if (a.hidden && a.alive) d.tint = Vec3(0.45f, 0.45f, 0.55f);
        d.indoors = BuildingTileAt(a.position.x, a.position.z) >= 0;
        d.motion = MotionKey(MotionKind::Character, a.id);
        renderer.characters.push_back(d);
        AppendWeaponDraw(renderer, a);

        // a stunned man: the original's stars spin over his head (Stun_stars.mmo)
        if (a.alive && a.Paralyzed())
            if (const GpuModel* stars = renderer.Models().Get(kStunStarsModel)) {
                DynamicDraw s;
                s.model = stars;
                for (const GpuLayer& layer : stars->layers) s.layers.push_back(&layer);
                s.world = Mat4::Translate(a.position + Vec3(0, 2.1f + 0.05f * std::sin(time * 6.f), 0)) * Mat4::RotateY(time * 4.f);
                // its material ("Gunfire", hit_effect_64: a blue glow on black, material alpha 0) is a flash like
                // the muzzle's: added to the picture, so the black disappears (drawn opaque it showed as white
                // shards); kept out of the modern look's bloom
                s.blend = BlendMode::Additive;
                s.emissive = 1;
                s.noGlow = true;
                renderer.dynamics.push_back(s);
            }

        if (a.selected && selectedRing) {
            DynamicDraw marker;
            marker.model = selectedRing;
            for (const GpuLayer& layer : selectedRing->layers) marker.layers.push_back(&layer);
            marker.world = Mat4::Translate(a.position + Vec3(0, 0.03f, 0));
            marker.blend = BlendMode::Alpha;
            marker.emissive = 1;
            marker.tint = a.team == Team::Player ? kPlayerFamilyColour : Vec3(1.f, 0.85f, 0.3f);
            renderer.dynamics.push_back(marker);
        }
        if (a.id == mHighlighted && a.alive && ring) {
            const char* layerName = a.team == Team::Player ? "own" : a.team == Team::Enemy || a.Muscle() ? "enemy" : "npc";
            if (const GpuLayer* layer = ring->Layer(layerName)) {
                DynamicDraw marker;
                marker.model = ring;
                marker.layers = {layer};
                marker.world = Mat4::Translate(a.position + Vec3(0, 0.02f, 0));
                marker.blend = BlendMode::Alpha;
                marker.emissive = 1;
                renderer.dynamics.push_back(marker);
            }
        }
    }
    // blood pools spread over two seconds
    // bullets in flight (milestone 9D): the original's bullet streak, a ricochet where one hits a wall, blood
    // where one hits a man (data/effect_textures/particles, as gangland.exe uses them)
    // explosives in flight (the weapon's model on its arc) and the explosions' flashes
    for (const Projectile& p : mProjectiles) {
        const GpuModel* model = p.weapon->model.empty() ? nullptr : renderer.Models().Get(p.weapon->model);
        const float t = std::clamp(p.age / std::max(0.01f, p.flight), 0.f, 1.f);
        const float arc = p.weapon->type == "BAZOOKA" ? 1.2f : 1.2f + 4.f * t * (1.f - t) * std::min(4.f, p.flight * 2.f);
        const Vec3 at = p.from + (p.to - p.from) * t + Vec3(0, arc, 0);
        if (model) {
            DynamicDraw d;
            d.model = model;
            for (const GpuLayer& layer : model->layers) d.layers.push_back(&layer);
            d.world = Mat4::Translate(at) * Mat4::RotateY(time * 9.f);
            renderer.dynamics.push_back(d);
        } else {
            renderer.sprites.push_back({kBulletTexture, at, at, 0.3f, {1.f, 0.8f, 0.5f}, 1.f});
        }
    }
    mParticles.Append(renderer.sprites);   // milestone G.9
    for (const RuinFire& f : mRuinFires) {   // a burning ruin lights its street, flickering (Reborn)
        if (f.age > 30.f) continue;
        PointLight fire;
        fire.position = f.centre + Vec3(0, 2.f, 0);
        const float flicker = 0.8f + 0.2f * std::sin(time * 23.f + f.centre.x) * std::sin(time * 17.f);
        fire.color = Vec3(1.f, 0.55f, 0.25f) * (flicker * std::clamp((30.f - f.age) / 5.f, 0.f, 1.f));
        fire.constant = 0.5f;
        fire.quadratic = 0.05f;
        renderer.lights.push_back(fire);
    }
    for (const Blast& b : mBlasts) {
        // the fire lights what is around it (0x4e6ff0: 1 / (0.5 + 0.5 d^2); a burning building 0x4ea4f0:
        // 1 / (0.1 + 0.004 d^2), fading) - Reborn's colour: the fire ball's orange, fading with the blast
        PointLight fire;
        const float life = b.building ? 2.4f : 0.6f;
        fire.position = b.position + Vec3(0, b.building ? b.radius * 0.45f : 1.2f, 0);
        fire.color = Vec3(1.f, 0.62f, 0.3f) * std::clamp(1.f - b.age / life, 0.f, 1.f);
        fire.constant = b.building ? 0.1f : 0.5f;
        fire.quadratic = b.building ? 0.004f : 0.5f;
        renderer.lights.push_back(fire);
        char frame[80];
        if (b.building) {
            // the fire ball (0.05 s a frame), the dust after it rising a little
            const int fireFrame = (int)(b.age / 0.05f);
            if (fireFrame < 32) {
                std::snprintf(frame, sizeof(frame), "data/effect_textures/shop_explosion/shop_explosion_%02d.dds", fireFrame);
                const Vec3 at = b.position + Vec3(0, b.radius * 0.45f, 0);
                renderer.sprites.push_back({frame, at, at, b.radius * 1.6f, {1, 1, 1}, 1.f});
            }
            const int dust = (int)((b.age - 0.6f) / 0.12f);
            if (dust >= 0 && dust < 15) {
                std::snprintf(frame, sizeof(frame), "data/effect_textures/shop_explosion_01/shop_explosion_%02d.dds", dust);
                const Vec3 at = b.position + Vec3(0, b.radius * 0.35f + (b.age - 0.6f) * 0.8f, 0);
                renderer.sprites.push_back({frame, at, at, b.radius * 2.f, {0.8f, 0.78f, 0.75f}, 0.9f});
            }
            continue;
        }
        std::snprintf(frame, sizeof(frame), "data/effect_textures/grenade/grenade_%02d.dds", std::min(19, (int)(b.age / 0.03f)));
        const Vec3 at = b.position + Vec3(0, 1.2f, 0);
        renderer.sprites.push_back({frame, at, at, b.radius * 1.4f, {1, 1, 1}, 1.f});
    }
    // time bombs at the doors: the original's nitro_bomb model, its light blinking with the ticks
    if (const GpuModel* bomb = mBombs.empty() ? nullptr : renderer.Models().Get(kTimeBombModel))
        for (const TimeBomb& b : mBombs) {
            DynamicDraw d;
            d.model = bomb;
            for (const GpuLayer& layer : bomb->layers) d.layers.push_back(&layer);
            d.world = Mat4::Translate(b.position + Vec3(0, 0.02f, 0)) * Mat4::RotateY((float)b.id);
            d.emissive = std::fmod(b.left, 1.f) > 0.85f ? 0.6f : 0.f;
            renderer.dynamics.push_back(d);
        }
    for (const Crate& c : mCrates) {
        // a money bag lies on its side, 7.5 cm up (0x488a40: RotateZ -pi/2, +0.075)
        const GpuModel* model = renderer.Models().Get(!c.model.empty() ? c.model : c.money > 0 ? kMoneyBagModel : kCrateModel);
        if (!model) continue;
        DynamicDraw d;
        d.model = model;
        for (const GpuLayer& layer : model->layers) d.layers.push_back(&layer);
        d.world = c.money > 0 ? Mat4::Translate(c.position + Vec3(0, 0.075f, 0)) * Mat4::RotateY((float)c.id * 1.3f) *
                                    Mat4::RotateZ(-kPi * 0.5f)
                              : Mat4::Translate(c.position + Vec3(0, 0.02f, 0)) * Mat4::RotateY((float)c.id * 1.3f);
        renderer.dynamics.push_back(d);
    }
    for (const Shot& s : mShots) {
        const float fade = std::clamp(1.f - s.age / 0.25f, 0.f, 1.f);
        if (s.age < 0.12f) renderer.sprites.push_back({kBulletTexture, s.from, s.to, 0.07f, {1.f, 0.9f, 0.6f}, 0.9f * fade});
        if (s.age < 0.2f)
            renderer.sprites.push_back({s.hitSomebody ? kBloodTexture : kRicochetTexture, s.to, s.to, s.hitSomebody ? 0.45f : 0.6f,
                                        s.hitSomebody ? Vec3(0.8f, 0.1f, 0.1f) : Vec3(1, 0.9f, 0.7f), fade});
    }
    if (const GpuModel* blood = mBlood.empty() ? nullptr : renderer.Models().Get(kBloodModel)) {
        for (const BloodPool& b : mBlood) {
            DynamicDraw d;
            d.model = blood;
            for (const GpuLayer& layer : blood->layers) d.layers.push_back(&layer);
            const float spread = std::min(1.f, 0.25f + b.age * 0.4f);
            d.world = Mat4::Translate(b.position + Vec3(0, 0.03f, 0)) * Mat4::RotateY(b.yaw) * Mat4::Scale(spread);
            d.blend = BlendMode::Alpha;
            renderer.dynamics.push_back(d);
        }
    }
    mProps.AppendDraws(renderer.dynamics, renderer.Models());   // T.6: the props knocked over, falling
    for (Car& car : mCars) {
        car.vehicle.AppendDraws(renderer.dynamics, night, MotionKey(MotionKind::Car, car.id));
        if (car.flashLeft > 0) {   // T.6: a drive-by shot's flash at the window and its light
            renderer.sprites.push_back({"data/effect_textures/particles/emission_0000.dds", car.flashAt, car.flashAt, 0.5f,
                                        {1.f, 0.8f, 0.45f}, std::min(1.f, car.flashLeft * 12.f)});
            PointLight flash;
            flash.position = car.flashAt;
            flash.color = Vec3(1.f, 0.75f, 0.4f);
            flash.constant = 0.5f;
            flash.quadratic = 0.5f;
            renderer.lights.push_back(flash);
        }
        // its headlights light the street while they are on and somebody drives (0x4ddf20): white, 1 / (0.5 + 0.3 d^2)
        if ((night || car.vehicle.lightsOn) && car.HasDriver()) {
            PointLight headlights;
            headlights.position = car.vehicle.World().TransformPoint(car.vehicle.type->lightPosition);
            headlights.constant = 0.5f;
            headlights.quadratic = 0.3f;
            headlights.headlight = true;
            renderer.lights.push_back(headlights);
        }
        if (!car.selected) continue;
        if (const GpuLayer* outline = car.vehicle.type->gpu->Layer("selectionhigh")) {
            DynamicDraw marker;
            marker.model = car.vehicle.type->gpu;
            marker.layers = {outline};
            marker.world = car.vehicle.World();
            marker.blend = BlendMode::Additive;
            marker.emissive = 1;
            marker.tint = Vec3(0.3f, 1.f, 0.3f);
            renderer.dynamics.push_back(marker);
        }
    }
}

}  // namespace reborn
