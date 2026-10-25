// game/world.cpp - see world.h
#include "game/world.h"

#include "core/log.h"
#include "game/character_library.h"
#include "game/level.h"
#include "render/renderer.h"

#include <algorithm>
#include <cmath>

namespace reborn {

namespace {

const char* const kSelectionRingModel = "data/models/general/characters/character_selection/character_selection.mmo";
const char* const kBloodModel = "data/models/general/effects/blood/blood.mmo";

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
}

void World::Clear() {
    mAgents.clear();
    mCars.clear();
    mBlood.clear();
    mNextId = 1;
}

Agent* World::Spawn(const std::string& characterType, Team team, const Vec3& position, float yaw) {
    CharacterType* type = GetCharacters().Get(characterType);
    if (!type) return nullptr;
    Agent agent;
    agent.id = mNextId++;
    agent.type = type;
    agent.name = type->Name();
    agent.team = team;
    agent.position = mNav.NearestWalkable(position);
    agent.position.y = mNav.HeightAt(agent.position);
    agent.yaw = yaw;
    agent.skin = mRandom.Index(4);
    agent.animationTime = mRandom.Range(0, 3);   // so a crowd does not move in lockstep
    agent.wanderTimer = mRandom.Range(0, 6);
    agent.health = agent.maxHealth = type->Stats().hitPoints;
    mAgents.push_back(agent);
    GiveWeapon(mAgents.back(), type->DefaultWeapon());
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
    car.cruiseSpeed = std::min(type->maxSpeed * 0.75f, 7.5f);
    mCars.push_back(car);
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
    for (Agent& a : mAgents)
        if (a.id == id) return &a;
    return nullptr;
}

Car* World::FindCar(int id) {
    for (Car& c : mCars)
        if (c.id == id) return &c;
    return nullptr;
}

void World::MoveTo(Agent& agent, const Vec3& target, bool run) {
    if (!agent.alive) return;
    agent.path = mNav.FindPath(agent.position, target);
    agent.pathIndex = 0;
    agent.running = run;
    agent.oneShotPlaying = false;
    agent.boardingVehicleId = 0;   // a new order cancels getting into a car
}

Vec3 World::DoorPosition(const Car& car) const {
    const Vehicle& v = car.vehicle;
    const Vec3 right(std::sin(v.yaw), 0, std::cos(v.yaw));   // right of the driving direction
    return v.position - right * (v.type->halfWidth + 0.7f);
}

void World::Board(Agent& agent, Car& car) {
    if (!agent.alive || agent.InVehicle()) return;
    MoveTo(agent, DoorPosition(car), agent.running);
    agent.boardingVehicleId = car.id;
    if (agent.path.empty()) TryEnterVehicle(agent);   // already standing at the door
}

void World::TryEnterVehicle(Agent& agent) {
    constexpr float kReach = 3.f;   // metres from the door
    Car* car = FindCar(agent.boardingVehicleId);
    agent.boardingVehicleId = 0;
    if (!car || (int)car->passengers.size() >= car->seats) return;
    if (DistanceXZ(agent.position, DoorPosition(*car)) > kReach) return;
    agent.vehicleId = car->id;
    agent.selected = false;
    agent.path.clear();
    agent.pathIndex = 0;
    car->passengers.push_back(agent.id);
    car->parked = false;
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
        a->animation = "idle";
        a->animationTime = 0;
    }
    car.passengers.clear();
    car.route.clear();
    car.routeIndex = 0;
}

void World::PlayOnce(Agent& agent, const std::string& animation) {
    agent.animation = animation;
    agent.animationTime = 0;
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

void World::Update(float dt) {
    for (BloodPool& b : mBlood) b.age += dt;
    for (Agent& a : mAgents) UpdateAgent(a, dt);
    for (Car& c : mCars) UpdateCar(c, dt);
}

void World::UpdateAgent(Agent& a, float dt) {
    if (!a.alive) {   // the die animation plays once and holds; the blood pool spreads at its blood frame
        a.animationTime += dt;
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
    UpdateCombat(a, dt);
    if (a.fleeing && !a.IsMoving()) a.fleeing = false;
    Vec3 velocity;
    if (a.IsMoving()) {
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
            const CharacterStats& stats = a.type->Stats();
            velocity = direction * (a.running ? stats.runSpeed : stats.walkSpeed);
            const float wantedYaw = CharacterYawFor(direction.x, direction.z);
            a.yaw += AngleDifference(a.yaw, wantedYaw) * std::min(1.f, dt * 10.f);   // turn smoothly
        }
    } else if (a.team == Team::Civilian && !a.oneShotPlaying && !a.fleeing && !a.stationary) {
        a.wanderTimer -= dt;
        if (a.wanderTimer <= 0) {
            a.wanderTimer = mRandom.Range(4, 14);
            if (mRandom.Chance(0.75f)) {
                const Vec3 target = mNav.RandomWalkable(mRandom, a.position, mTuning.wanderRadius);
                if (!mNav.RoadAt(target)) MoveTo(a, target, false);
            }
        }
    }

    // personal space: push away from anyone closer than personalSpace
    const float space = mTuning.personalSpace;
    for (const Agent& other : mAgents) {
        if (&other == &a || !other.alive || other.InVehicle()) continue;
        const float dx = a.position.x - other.position.x, dz = a.position.z - other.position.z;
        const float d2 = dx * dx + dz * dz;
        if (d2 < space * space && d2 > 1e-6f) {
            const float d = std::sqrt(d2);
            velocity += Vec3(dx / d, 0, dz / d) * ((space - d) * 3.f);
        }
    }

    // move, sliding along blocked cells
    const Vec3 next = a.position + velocity * dt;
    if (mNav.WalkableAt(next)) a.position = next;
    else if (mNav.WalkableAt(Vec3(next.x, 0, a.position.z))) a.position.x = next.x;
    else if (mNav.WalkableAt(Vec3(a.position.x, 0, next.z))) a.position.z = next.z;
    a.position.y = mNav.HeightAt(a.position);
    a.speed = Length(Vec3(velocity.x, 0, velocity.z));

    UpdateAgentAnimation(a, dt);
}

void World::UpdateAgentAnimation(Agent& a, float dt) {
    if (a.oneShotPlaying) {
        a.animationTime += dt;
        const CharacterAnimation* anim = a.type->Animation(a.animation);
        if (!anim || a.animationTime >= anim->gpu.duration) {
            a.oneShotPlaying = false;
            a.animation = "idle";
            a.animationTime = 0;
        }
        return;
    }
    std::string state = a.IsMoving() ? (a.running ? "run" : "walk") : "idle";
    if (state == "idle" && a.idleState != "idle" && a.type->HasAnimation(a.idleState) && !a.targetId) state = a.idleState;
    if (state == "run" && !a.type->HasAnimation("run")) state = "walk";
    const std::string wanted = AnimationVariant(a, state, false);   // limps when wounded
    if (wanted != a.animation) {
        a.animation = wanted;
        a.animationTime = 0;
    }
    // play walk/run at the speed the agent actually moves, so feet do not slide
    const float nominal = state == "run" ? a.type->Stats().runSpeed : a.type->Stats().walkSpeed;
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
    for (Agent& a : mAgents) {
        if (a.InVehicle()) continue;
        const float d = DistanceXZ(a.position, p);
        if (d < bestDistance) {
            bestDistance = d;
            best = &a;
        }
    }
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

void World::AppendDraws(Renderer& renderer, bool night, float time) {
    const GpuModel* ring = renderer.Models().Get(kSelectionRingModel);
    for (Agent& a : mAgents) {
        if (a.InVehicle()) continue;
        const CharacterAnimation* anim = a.type->Animation(a.animation);
        CharacterDraw d;
        d.mesh = &a.type->Mesh();
        d.animation = anim ? &anim->gpu : nullptr;
        d.animTime = a.animationTime;
        d.position = a.position;
        d.yaw = a.yaw;
        d.textures = &a.type->SkinTextures(a.skin, a.poor, renderer.Textures());
        renderer.characters.push_back(d);
        AppendWeaponDraw(renderer, a);

        if (a.selected && ring) {
            DynamicDraw marker;
            marker.model = ring;
            for (const GpuLayer& layer : ring->layers) marker.layers.push_back(&layer);
            marker.world = Mat4::Translate(a.position + Vec3(0, 0.05f, 0)) * Mat4::RotateY(time * 1.5f);
            marker.blend = BlendMode::Additive;
            marker.emissive = 1;
            marker.tint = a.team == Team::Player ? Vec3(0.3f, 1.f, 0.3f) : Vec3(1.f, 0.3f, 0.2f);
            renderer.dynamics.push_back(marker);
        }
    }
    // blood pools spread over two seconds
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
