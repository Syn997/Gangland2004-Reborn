// game/world.cpp - see world.h
#include "game/world.h"
#include "audio/audio.h"
#include "core/strings.h"

#include "core/log.h"
#include "game/character_levels.h"
#include "game/character_library.h"
#include "game/level.h"
#include "render/renderer.h"

#include <algorithm>
#include <cmath>

namespace reborn {

namespace {

const char* const kSelectionRingModel = "data/models/general/characters/character_selection/character_selection.mmo";
// the original's marks on the ground: a dashed ring in the family colour under the selected men
// (team_color_s.mmo, white texture tinted), corner brackets under the man the mouse points at
// (character_selection.mmo: layers "own" green, "npc" yellow, "enemy" red)
constexpr float kChairRadius = 0.7f;   // the round wall around a seated man (World::SitDown)
const char* const kSelectedRingModel = "data/models/general/characters/team_color/team_color_s.mmo";
const Vec3 kPlayerFamilyColour(1.f, 0.12f, 0.08f);
// sounds of the original's data: out of a car and the medikit (gangland.exe 0x68cf50, 0x68992c); car_enter.wav is
// in the data but not named in the exe - Reborn plays it when your man gets in
const char* const kCarEnterSound = "data/sound/vehicle/car_enter.wav";
const char* const kCarLeaveSound = "data/sound/vehicle/car_leave_last.wav";
const char* const kMedikitSound = "data/sound/ui/health_foley.wav";
const char* const kStunStarsModel = "data/models/general/effects/Stun_star/Stun_stars.mmo";
const char* const kBloodModel = "data/models/general/effects/blood/blood.mmo";
const char* const kBulletTexture = "data/effect_textures/particles/bullet.dds";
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

void World::Init(const Level& level) {
    Clear();
    mNav.Build(level);
    mCover.Load(level.Info().Get("maps", "seekcovermap"), level.Map().width, level.Map().height);
}

void World::Clear() {
    for (const Car& car : mCars)
        if (car.obstacleOn)
            mNav.AddObstacleBox(car.obstaclePosition, car.obstacleForward, car.vehicle.type->halfLength,
                                car.vehicle.type->halfWidth, -1);
    mAgents.clear();
    mCars.clear();
    mAgentById.clear();
    mCarById.clear();
    mBlood.clear();
    mShots.clear();
    for (const Seat& seat : mSeats) mNav.AddObstacle(seat.position, kChairRadius, -1);
    mSeats.clear();
    mDriversToSpawn.clear();
    mGrid.Clear();
    mRelations.Clear();
    mWanted.clear();
    mSpeech.Reset();
    mClock = 0;
    mNextId = 1;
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

void World::SpawnCivilians(int count, uint32_t seed, float poorPercentage, const std::vector<std::string>& types) {
    if (types.empty()) return;
    mRandom.Seed(seed);
    int spawned = 0;
    for (int attempt = 0; spawned < count && attempt < count * 50; ++attempt) {
        const Vec3 p(mRandom.Range(0, mNav.CellsX() * NavGrid::kCellSize), 0,
                     mRandom.Range(0, mNav.CellsZ() * NavGrid::kCellSize));
        if (!mNav.WalkableAt(p) || mNav.RoadAt(p)) continue;   // civilians start on the pavement
        Agent* a = Spawn(types[spawned % types.size()], Team::Civilian, p, mRandom.Range(0, 2 * kPi));
        if (!a) break;
        a->poor = mRandom.Chance(poorPercentage / 100.f);
        ++spawned;
    }
    LogInfo("World: %d civilians", spawned);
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

void World::MoveTo(Agent& agent, const Vec3& target, bool run) {
    if (!agent.alive) return;
    if (agent.seated) StandUp(agent);
    agent.healing = false;   // a new order ends healing
    agent.patrolling = false;   // ... and a standing patrol or guard post
    agent.patientId = 0;     // ... and a healer's round
    agent.treating = false;
    agent.guarding = false;  // ... and a guard post (Guard sets it again)
    agent.sitting = false;   // ... and crouching: he stands up to walk
    agent.path = mNav.FindPath(agent.position, target);
    agent.pathIndex = 0;
    agent.wantsRun = run;
    agent.running = run && agent.stamina > kRunAgainStamina;   // out of breath: he walks until he can run on
    agent.oneShotPlaying = false;
    agent.boardingVehicleId = 0;   // a new order cancels getting into a car
    agent.seekingCover = agent.healInCover = false;   // ... and running for cover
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
    if (!car || (int)car->passengers.size() >= car->seats) return;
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
    if (agent.team == Team::Player) GetAudio().PlaySound(kCarEnterSound, 0.6f);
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
    if (!car.passengers.empty()) GetAudio().PlaySound(kCarLeaveSound, 0.6f);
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

void World::Update(float dt) {
    for (BloodPool& b : mBlood) b.age += dt;
    for (Shot& s : mShots) s.age += dt;
    mShots.erase(std::remove_if(mShots.begin(), mShots.end(), [](const Shot& s) { return s.age > 0.25f; }), mShots.end());
    UpdateGas(dt);
    mGrid.Build(mAgents, mNav.CellsX() * NavGrid::kCellSize, mNav.CellsZ() * NavGrid::kCellSize);
    mClock += dt;
    DecayWanted(dt);
    for (Agent& a : mAgents) UpdateAgent(a, dt);
    for (Car& c : mCars) {
        UpdateCar(c, dt);
        UpdateCarObstacle(c, dt);
    }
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

void World::UpdateAgent(Agent& a, float dt) {
    if (a.removed) return;
    if (!a.alive) {   // the die animation plays once and holds; the blood pool spreads at its blood frame
        a.animationTime += dt;
        a.blendLeft = std::max(0.f, a.blendLeft - dt);   // the fade from his last pose into the fall
        const CharacterAnimation* die = a.type->FindAnimation(a.animation);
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
    if (a.paralyzed > 0) a.paralyzed = std::max(0.f, a.paralyzed - dt);
    if (a.healing) UpdateHealing(a, dt);
    if (a.healer) UpdateHealer(a, dt);
    if (a.patrolling) UpdatePatrol(a);
    if (a.police) UpdatePolice(a, dt);
    UpdateCombat(a, dt);
    if (a.fleeing && !a.IsMoving()) a.fleeing = false;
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
                else if (onArrive) onArrive(a);
                if (a.InVehicle()) return;
            }
        } else {
            const Vec3 direction = toWaypoint * (1.f / distance);
            velocity = direction * MoveSpeed(a);
            const float wantedYaw = CharacterYawFor(direction.x, direction.z);
            a.yaw += AngleDifference(a.yaw, wantedYaw) * std::min(1.f, dt * 10.f);   // turn smoothly
        }
    } else if (a.team == Team::Civilian && !a.oneShotPlaying && !a.fleeing && !a.stationary && !a.targetId) {
        a.wanderTimer -= dt;
        if (a.wanderTimer <= 0) {
            a.wanderTimer = mRandom.Range(4, 14);
            if (mRandom.Chance(0.75f)) {
                const Vec3 target = mNav.RandomWalkable(mRandom, a.position, mTuning.wanderRadius);
                if (!mNav.RoadAt(target)) MoveTo(a, target, false);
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
    if (free(next)) a.position = next;
    else if (free(Vec3(next.x, 0, a.position.z))) a.position.x = next.x;
    else if (free(Vec3(a.position.x, 0, next.z))) a.position.z = next.z;
    a.position.y = mNav.HeightAt(a.position);
    a.speed = Length(Vec3(velocity.x, 0, velocity.z));

    UpdateAgentAnimation(a, dt);
}

void World::AddGasCloud(const Vec3& position) {
    mGas.push_back({position, 0, 0});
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

void World::Guard(Agent& a, const Vec3& post) {
    MoveTo(a, post, false);
    a.patrolling = true;
    a.guarding = true;
    a.patrolA = a.patrolB = post;
    a.patrolToB = true;
    a.patrolRun = false;
}

void World::UpdatePatrol(Agent& a) {
    // busy: walking, fighting, stunned, healing - the patrol goes on afterwards
    if (!a.alive || a.InVehicle() || a.IsMoving() || a.targetId || a.Paralyzed() || a.healing || a.treating) return;
    const Vec3 next = a.patrolToB ? a.patrolB : a.patrolA;
    if (DistanceXZ(a.position, next) > 1.f) {
        const bool post = DistanceXZ(a.patrolA, a.patrolB) < 0.1f;
        MoveTo(a, next, a.patrolRun);
        a.patrolling = true;   // MoveTo ends standing orders: this one goes on
        a.guarding = post;
        if (a.path.empty()) a.patrolToB = !a.patrolToB;   // cannot get there: turn round
        return;
    }
    a.patrolToB = !a.patrolToB;   // arrived: back to the other end (a guard stays: both ends are his post)
}

bool World::StartHealing(Agent& a) {
    if (!a.alive || a.InVehicle() || a.healing || a.health >= a.maxHealth || !a.type->HasAnimation("heal")) return false;
    if (onUseMedikit && !onUseMedikit(a)) return false;
    a.healing = true;
    a.healTimer = 0;
    if (a.team == Team::Player) GetAudio().PlaySound(kMedikitSound, 0.6f);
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
    return a.Wounded() && a.type->HasAnimation("walk_deteriorated");
}

float World::MoveSpeed(const Agent& a) const {
    const CharacterStats& stats = a.type->Stats();
    if (a.running) return stats.runSpeed;
    return Limps(a) ? std::min(stats.walkSpeed, stats.walkWoundedSpeed) : stats.walkSpeed;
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
        }
    } else if (a.stamina < 1.f) {
        a.stamina = std::min(1.f, a.stamina + dt * levels::StaminaIncrease(a) * (moving ? 0.5f : 1.f));
    }
    if (!a.running && a.wantsRun && moving && a.stamina > kRunAgainStamina) a.running = true;
}

void World::UpdateAgentAnimation(Agent& a, float dt) {
    a.blendLeft = std::max(0.f, a.blendLeft - dt);
    if (a.oneShotPlaying) {
        a.animationTime += dt;
        const CharacterAnimation* anim = a.type->Animation(a.animation);
        if (!anim || a.animationTime >= anim->gpu.duration) {
            a.oneShotPlaying = false;
            // still fighting: hold the last frame, the next shot fades in from it (no idle pose in between)
            if (!a.targetId || !a.alive) a.SwitchAnimation("idle");
        }
        return;
    }
    std::string state = a.healing || a.treating ? "heal" : a.IsMoving() && !a.Paralyzed() ? (a.running ? "run" : "walk") : "idle";
    if (state == "idle" && a.idleState != "idle" && a.type->HasAnimation(a.idleState) && !a.targetId) state = a.idleState;
    if (state == "run" && !a.type->HasAnimation("run")) state = "walk";
    // between shots behind furniture he stays down (the _SITTING animations)
    bool crouch = state == "idle" && a.sitting;   // ordered down (F3 / C)
    if (state == "idle" && a.targetId && !crouch)
        if (const Agent* target = FindAgent(a.targetId); target && target->alive) crouch = BehindCover(a, *target);
    const std::string wanted = AnimationVariant(a, state, crouch);   // limps when wounded
    if (wanted != a.animation) a.SwitchAnimation(wanted);
    // play walk/run at the speed the agent actually moves, so feet do not slide
    const float nominal = state == "run" ? a.type->Stats().runSpeed : Limps(a) ? a.type->Stats().walkWoundedSpeed : a.type->Stats().walkSpeed;
    a.animationTime += state == "idle" ? dt : dt * std::max(0.5f, a.speed / nominal);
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

void World::UpdateCar(Car& car, float dt) {
    Vehicle& v = car.vehicle;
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
        if (a.InVehicle() || a.removed) return;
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
    const CharacterAnimation* anim = a.type->Animation(a.animation);
    if (!anim) return;
    PortraitDraw p;
    p.key = a.id;
    p.character.mesh = &a.type->Mesh();
    p.character.animation = &anim->gpu;
    p.character.animTime = a.animationTime;
    p.character.textures = &a.type->SkinTextures(a.skin, a.poor, renderer.Textures());
    // the state's own camera (it follows him down when he crouches), else the idle one
    const CharacterAnimation* withCamera = anim->hasPortraitCamera ? anim : a.type->FindAnimation("idle");
    if (withCamera && withCamera->hasPortraitCamera) p.eye = withCamera->portraitCamera;
    else p.eye = Vec3(0, a.type->Height() * 0.9f, 1.15f);
    p.eye.z = -p.eye.z;   // crwcampos counts +Z towards the face; Reborn's models face -Z
    p.target = Vec3(p.eye.x, p.eye.y - kPortraitLookDown, 0);
    p.fovY = kPortraitFov;
    renderer.portraits.push_back(p);
}

void World::AppendDraws(Renderer& renderer, bool night, float time) {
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
        const CharacterAnimation* anim = a.type->Animation(a.animation);
        CharacterDraw d;
        d.mesh = &a.type->Mesh();
        d.animation = anim ? &anim->gpu : nullptr;
        d.animTime = a.animationTime;
        if (a.blendLeft > 0)
            if (const CharacterAnimation* from = a.type->Animation(a.blendFrom)) {
                d.blendFrom = &from->gpu;
                d.blendFromTime = a.blendFromTime;
                d.blendWeight = a.blendLeft / Agent::kAnimationBlend;
            }
        d.position = a.position;
        d.yaw = a.yaw;
        d.textures = &a.type->SkinTextures(a.skin, a.poor, renderer.Textures());
        renderer.characters.push_back(d);
        AppendWeaponDraw(renderer, a);

        // a stunned man: the original's stars spin over his head (Stun_stars.mmo)
        if (a.alive && a.Paralyzed())
            if (const GpuModel* stars = renderer.Models().Get(kStunStarsModel)) {
                DynamicDraw s;
                s.model = stars;
                for (const GpuLayer& layer : stars->layers) s.layers.push_back(&layer);
                s.world = Mat4::Translate(a.position + Vec3(0, 2.1f + 0.05f * std::sin(time * 6.f), 0)) * Mat4::RotateY(time * 4.f);
                s.emissive = 1;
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
    for (Car& car : mCars) {
        car.vehicle.AppendDraws(renderer.dynamics, night);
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
