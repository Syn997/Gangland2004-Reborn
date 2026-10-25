// =====================================================================================================
//  game/world.h - The living city: people (agents) and cars that move around
// =====================================================================================================
//  * Agents walk along NavGrid paths (walk 1.55 m/s, run 4.3 m/s), keep a little distance from each
//    other and pick their animation (idle / walk / run) from what they are doing. Civilians without
//    orders stroll to random places on the pavement now and then.
//  * Cars follow chains of road tiles on the right-hand lane, steer with the bicycle model of
//    game/vehicles.h and brake for people and cars ahead. Traffic cars pick a new destination when
//    they arrive (or when stuck for a while).
//
//  The world does not draw itself; AppendDraws() fills the renderer's per-frame lists.
// =====================================================================================================
#pragma once

#include "core/random.h"
#include "game/nav_grid.h"
#include "game/vehicles.h"

#include <deque>
#include <functional>
#include <string>
#include <vector>

namespace reborn {

class CharacterType;
class Level;
class ModelCache;
class Renderer;

enum class Team { Player, Civilian, Enemy, Ally };

struct Agent {
    int id = 0;
    CharacterType* type = nullptr;
    std::string name;
    Team team = Team::Civilian;
    Vec3 position;
    float yaw = 0;                  // the models face -Z: direction = (-sin yaw, 0, -cos yaw)
    int skin = 0;                   // clothing variant
    bool poor = false;              // poor clothing set
    bool alive = true;
    bool selected = false;

    // animation
    std::string animation = "idle";
    float animationTime = 0;        // seconds
    bool oneShotPlaying = false;    // PlayOnce() animation running; movement does not override it

    // movement
    std::vector<Vec3> path;
    size_t pathIndex = 0;
    bool running = false;
    float speed = 0;                // m/s this frame
    float wanderTimer = 0;          // civilians: seconds until they think about strolling again

    bool IsMoving() const { return pathIndex < path.size(); }
    Vec3 Facing() const { return {-std::sin(yaw), 0, -std::cos(yaw)}; }
};

struct Car {
    int id = 0;
    Vehicle vehicle;
    std::vector<TileCoord> route;   // road tiles to drive along
    size_t routeIndex = 0;
    bool traffic = true;            // drives around on its own
    bool parked = false;
    bool selected = false;
    float stuckTime = 0;
    float cruiseSpeed = 6.5f;       // m/s
};

struct WorldTuning {
    float walkSpeed = 1.55f;        // m/s
    float runSpeed = 4.3f;
    float personalSpace = 0.6f;     // metres agents keep between each other
    float laneOffset = 1.3f;        // metres right of the road centre
    float wanderRadius = 35.f;
};

class World {
public:
    /// Default spawn lists (scenario ini keys CivilianTypes / TrafficTypes override them).
    static const std::vector<std::string>& DefaultCivilianTypes();
    static const std::vector<std::string>& DefaultTrafficTypes();

    void Init(const Level& level);
    void Clear();

    /// Spawned objects keep their address until Clear() (stored in deques).
    Agent* Spawn(const std::string& characterType, Team team, const Vec3& position, float yaw = 0);
    Car* SpawnCar(const std::string& vehicleType, const Vec3& position, float yaw, bool traffic, ModelCache& models);
    void SpawnCivilians(int count, uint32_t seed, float poorPercentage, const std::vector<std::string>& types);
    void SpawnTraffic(int count, uint32_t seed, ModelCache& models, const std::vector<std::string>& types);

    void Update(float dt);
    void AppendDraws(Renderer& renderer, bool night, float time);

    // --- orders
    void MoveTo(Agent& agent, const Vec3& target, bool run);
    void DriveTo(Car& car, const Vec3& target);
    void PlayOnce(Agent& agent, const std::string& animation);

    // --- queries
    Agent* AgentAt(const Vec3& groundPoint, float radius = 0.9f);
    Car* CarAt(const Vec3& groundPoint);
    Agent* FindAgent(int id);
    std::deque<Agent>& Agents() { return mAgents; }
    std::deque<Car>& Cars() { return mCars; }
    const NavGrid& Nav() const { return mNav; }
    WorldTuning& Tuning() { return mTuning; }

    /// Called when an agent reaches the end of its path (hook for game modes).
    std::function<void(Agent&)> onArrive;

private:
    void UpdateAgent(Agent& agent, float dt);
    void UpdateAgentAnimation(Agent& agent, float dt);
    void UpdateCar(Car& car, float dt);
    void PlanTrafficRoute(Car& car);
    bool IsPathBlockedAhead(const Car& car) const;

    NavGrid mNav;
    WorldTuning mTuning;
    std::deque<Agent> mAgents;
    std::deque<Car> mCars;
    int mNextId = 1;
    Random mRandom;
};

}  // namespace reborn
