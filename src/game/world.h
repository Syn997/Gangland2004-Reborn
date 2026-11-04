// =====================================================================================================
//  game/world.h - The living city: people (agents) and cars that move around
// =====================================================================================================
//  * Agents walk along NavGrid paths (their type's WalkSpeed / RunSpeed), keep a little distance from each
//    other and pick their animation (idle / walk / run) from what they are doing. Civilians without
//    orders stroll to random places on the pavement now and then.
//  * Stamina (gangland.exe 0x4ac8e0): running uses it up at the type's StaminaDecrease for his level, standing
//    gives it back at StaminaIncrease (walking at half that). Out of breath, a man walks; he runs on once he
//    has 30 % again. A wounded man with a limping walk (WALK_DETERIORATED) walks at WalkDeterioratedSpeed.
//  * Agents can board a car (Board): they walk to its door and disappear inside; Unload lets them
//    out beside it. A player car only drives with somebody inside.
//  * Combat (world_combat.cpp): armed agents of hostile teams attack what they can see within their
//    VisualRange and weapon range. An attack plays the weapon's attack animation; at its attack
//    frames a shot is fired (hit chance from weapon and character accuracy, distance and line of
//    sight). Empty magazines are reloaded, wounded agents switch to their "_DETERIORATED" animations,
//    agents behind furniture crouch ("_SITTING"), the dead fall and bleed. Civilians flee from gunfire.
//  * Cars follow chains of road tiles on the right-hand lane, steer with the bicycle model of
//    game/vehicles.h and brake for people and cars ahead. Traffic cars pick a new destination when
//    they arrive (or when stuck for a while).
//
//  The world does not draw itself; AppendDraws() fills the renderer's per-frame lists.
// =====================================================================================================
#pragma once

#include "core/random.h"
#include "game/cover_map.h"
#include "game/family_relations.h"
#include "game/nav_grid.h"
#include "game/speech.h"
#include "game/spatial_grid.h"
#include "game/vehicles.h"

#include <algorithm>
#include <deque>
#include <functional>
#include <unordered_map>
#include <string>
#include <vector>

namespace reborn {

class CharacterType;
class Level;
struct CharacterAnimation;
struct WeaponDef;
class ModelCache;
class Renderer;

enum class Team { Player, Civilian, Enemy, Ally };

struct Agent {
    int id = 0;
    CharacterType* type = nullptr;
    std::string name;
    Team team = Team::Civilian;
    int family = -1;                // the family the agent belongs to (original scripts; -1 = by team)
    Vec3 position;
    float yaw = 0;                  // the models face -Z: direction = (-sin yaw, 0, -cos yaw)
    int skin = 0;                   // clothing variant
    bool poor = false;              // poor clothing set
    bool alive = true;
    bool selected = false;
    int vehicleId = 0;              // car the agent sits in (0 = on foot)
    int boardingVehicleId = 0;      // car the agent walks to in order to get in

    // animation
    std::string animation = "idle";
    std::string idleState = "idle";  // what the agent does standing still ("in_office": the boss at work)
    float animationTime = 0;        // seconds
    bool oneShotPlaying = false;    // PlayOnce() animation running; movement does not override it
    // crossfade (milestone 9D.2): the pose the previous animation had is blended out over kAnimationBlend
    std::string blendFrom;
    float blendFromTime = 0, blendLeft = 0;
    /// Starts another animation from its beginning and fades the current pose out (the original cuts hard).
    void SwitchAnimation(const std::string& name) {
        blendFrom = animation;   // the same one again (the next shot): fades from its end into its start
        blendFromTime = animationTime;
        blendLeft = kAnimationBlend;
        animation = name;
        animationTime = 0;
    }
    static constexpr float kAnimationBlend = 0.15f;   // seconds

    // combat (see world_combat.cpp)
    float health = 100, maxHealth = 100;
    const WeaponDef* weapon = nullptr;   // null: unarmed
    int ammo = 0;                        // shots left in the magazine
    int targetId = 0;                    // agent being attacked (0 = none)
    bool orderedAttack = false;          // the target was chosen by the player
    bool reloading = false;
    size_t nextAttackTime = 0;           // index into the attack animation's attackTimes
    float muzzleFlash = 0;               // seconds the muzzle flash is still shown
    float deadTime = 0;                  // seconds since death
    bool fleeing = false;                // civilians running from gunfire
    bool outOfAmmo = false;              // the family's stock for the weapon is empty: cannot reload
    bool tookCover = false;              // wounded, he has run for cover once (the AI, 0x59fdc0)
    bool steppedToCover = false;         // the fight began: he looked for cover close by (0x5a0070)
    bool seekingCover = false;           // on his way there: no shooting
    bool healInCover = false;            // and he heals once he is there
    float healUntil = 0;                 // healing stops above this many hit points (0: when healthy)
    float paralyzed = 0;                 // seconds left stunned (stun weapons, sprays): no moving, no fighting
    int lastAttackerId = 0;              // who hurt him last (a store manager's muscle goes after him)
    int medikits = -1;                   // his own medikits when he has no family stock (-1: not counted yet)
    bool healing = false;                // using medikits on himself (World::StartHealing)
    float healTimer = 0;                 // seconds since the last 30 HP
    // standing orders (original: patrolclick = command 0x1A, fortify = guard a building); World::Patrol / Guard
    bool patrolling = false;             // walks between patrolA and patrolB; a guard has both at his post
    Vec3 patrolA, patrolB;
    bool patrolToB = true;
    bool patrolRun = false;
    bool guarding = false;               // at a guard post (Guard): "fortifying" - aims and takes hits better
    // the original's function bar (gangland.exe 0x428b20): F3 crouch / stand (Character+0x174)
    bool sitting = false;                // ordered to crouch: stays down, aims better (general.ini [Balancing]);
                                         // any walk stands him up

    // the original's Healer behaviour (Big Mamma: character type STOREMANAGER), World::UpdateHealer
    bool healer = false;
    int patientId = 0;                   // the man she is walking to / treating
    bool treating = false;               // standing at the patient, healing him
    float healerTimer = 0;

    // the Dynasty (game/dynasty.h)
    bool busy = false;                   // "do not disturb": cannot be selected or ordered
    bool invulnerable = false;           // takes no damage (the wife while a child is on the way)
    int xp = 0;                          // experience: damage dealt, men hired (game/character_levels.h)
    int level = 0;                       // 0-based (Character+0xA0): 3 levels, heroes 6
    int maxXp = 0;                       // > 0: experience stops here (the capo: the map's MaxCapoXP)
    int kills = 0;                       // men he killed (the HUD's skull; saved with the game)
    bool removed = false;                // taken out of the game (a child that grew up): not drawn, not hit

    // movement
    std::vector<Vec3> path;
    size_t pathIndex = 0;
    bool running = false;           // runs now
    bool wantsRun = false;          // was told to run (he walks while out of breath, then runs on)
    float stamina = 1.f;            // 0..1 (gangland.exe Character+0xB4)
    float speed = 0;                // m/s this frame
    float wanderTimer = 0;          // civilians: seconds until they think about strolling again
    bool stationary = false;        // civilians with something to do (store managers, customers): no strolling
    // the police (world_police.cpp): a street cop is a neutral man who walks the streets with his partner
    bool police = false;
    int partnerId = 0;              // the cop he walks with (the original's mFollowCopID)
    // a store manager's muscle (game/economy.h, the original's HOODLUM / HOODLUM_LEADER of a business): a neutral
    // armed man who defends the business; -1 = none, else the business index
    int muscleOf = -1;
    int workerOf = -1;            // a business's worker (game/goods.h: distiller, ...), the business index
    float stealSince = -1;        // a thief: game seconds since when he waits inside another family's business
    bool aiAvailable = true;      // an AI family's man its managers may send (charactercmd.setavailabletounitmanager)
    int aiTask = 0;               // the AI task he works on (modes/conquest_ai.cpp), 0: none
    bool Muscle() const { return muscleOf >= 0; }
    bool Fights() const { return team != Team::Civilian || police || muscleOf >= 0; }
    float policeScan = 0;           // seconds until he looks around for wanted men again
    bool seated = false;            // on his chair (the boss in office, World::SitDown): nobody pushes him and
                                    // nobody walks through him until he stands up (any MoveTo)
    int boardRetries = 0;           // walking after a car that was still rolling when he reached it

    bool IsMoving() const { return pathIndex < path.size(); }
    bool Paralyzed() const { return paralyzed > 0; }
    bool InVehicle() const { return vehicleId != 0; }
    bool Wounded() const;
    bool Armed() const { return weapon != nullptr; }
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
    bool reversing = false;         // backing up during a three-point turn
    float blockedByCarTime = 0;     // seconds waiting for another car (jam detection)
    float ignoreCarsTime = 0;       // > 0: squeezing past a jam
    float reverseTime = 0;
    float cruiseSpeed = 6.5f;       // m/s
    std::vector<int> passengers;    // agent ids inside
    int seats = 4;
    bool npcDriver = false;         // a traffic car's own driver is still inside (he gets out when you take it)
    float stillTime = 0;            // seconds standing still
    bool obstacleOn = false;        // standing for long: its footprint blocks the walk grid (people walk around it)
    Vec3 obstaclePosition, obstacleForward;

    bool HasDriver() const { return traffic || npcDriver || !passengers.empty(); }
};

struct WorldTuning {
    float damageScale = 1.f;        // scenario knob for the pace of fights
    float playerDamageTaken = 1.f;  // difficulty: damage the player's units take
    float enemyDamageTaken = 1.f;   // difficulty: damage enemies take
    float personalSpace = 0.6f;     // metres agents keep between each other
    float laneOffset = 1.3f;        // metres right of the road centre
    float wanderRadius = 35.f;
};

class World {
public:
    static constexpr float kRunAgainStamina = 0.3f;   // 0x4ac8e0: [0x66f590]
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
    /// Two street cops at a police station's door, who walk the streets together (world_police.cpp).
    int SpawnPolicePatrol(const Vec3& station);

    // --- speech (game/speech.h): the man says the original's line for the situation, if his type has one
    bool Say(const Agent& speaker, int event, bool forPlayer = false);
    /// Where the camera looks: voices and noises further away are quieter.
    void SetListener(const Vec3& position) { mListener = position; }
    const Vec3& Listener() const { return mListener; }

    // --- the police's wanted level of each family (gangland.exe Family+0x160: 0-999)
    float Wanted(int family) const;
    void SetWanted(int family, float level);
    const std::unordered_map<int, float>& WantedLevels() const { return mWanted; }

    void Update(float dt);
    void AppendDraws(Renderer& renderer, bool night, float time);
    /// The man the mouse points at gets the original's corner brackets (0 = nobody).
    void SetHighlighted(int agentId) { mHighlighted = agentId; }
    /// The man's live portrait for the HUD (Renderer::PortraitTexture(agent.id) after drawing): the original's
    /// camera from his animation's crwcampos.
    void AppendPortrait(Renderer& renderer, const Agent& agent);

    // --- orders
    void MoveTo(Agent& agent, const Vec3& target, bool run);
    void DriveTo(Car& car, const Vec3& target);
    void PlayOnce(Agent& agent, const std::string& animation);
    /// Attack an agent until it is dead (player orders set `ordered`, so the unit chases its target).
    void Attack(Agent& attacker, Agent& target, bool ordered);
    void GiveWeapon(Agent& agent, const std::string& weaponId);
    /// Makes a building's inside walkable (see NavGrid::OpenBuilding).
    bool OpenBuilding(const LevelBuilding& building);
    /// Sends the agent to the car's door; it gets in on arrival (if a seat is free). A car of the traffic stops
    /// and is taken: its driver gets out when the first man gets in and runs away.
    void Board(Agent& agent, Car& car);
    /// The original's boss at work: he sits where he is (his chair) - a round wall around him for the others'
    /// paths, nobody pushes him. StandUp (also every MoveTo) ends it.
    void SitDown(Agent& agent);
    void StandUp(Agent& agent);
    /// Lets everybody out on the kerb side of the car.
    void Unload(Car& car);
    /// Where people get in and out (driver's side, next to the car).
    Vec3 DoorPosition(const Car& car) const;

    // --- queries
    Agent* AgentAt(const Vec3& groundPoint, float radius = 0.9f);
    Car* CarAt(const Vec3& groundPoint);
    /// O(1): an id -> object index (the city has hundreds of people; this is asked for constantly).
    Agent* FindAgent(int id);
    const Agent* FindAgent(int id) const;
    Car* FindCar(int id);
    /// Gives an object another id (restoring a saved game keeps the saved ids).
    void ChangeId(Agent& agent, int id);
    void ChangeId(Car& car, int id);
    std::deque<Agent>& Agents() { return mAgents; }
    const std::deque<Agent>& Agents() const { return mAgents; }
    std::deque<Car>& Cars() { return mCars; }
    const NavGrid& Nav() const { return mNav; }
    /// The level's seek-cover map (empty if the level has none).
    const CoverMap& Cover() const { return mCover; }
    /// Which families are at war (game/family_relations.h); AreEnemies asks it.
    FamilyRelations& Relations() { return mRelations; }
    const FamilyRelations& Relations() const { return mRelations; }
    /// Everybody sorted into 8 m squares at the start of the last Update (game/spatial_grid.h).
    const SpatialGrid& Grid() const { return mGrid; }
    /// text 0x6858d0 (gangland.exe FUN_004bf8b0 / FUN_004bff90): a wounded unit with a HEAL animation
    /// stands still and heals 30 HP a second, one medikit (ammo pool 3) to start and one more every second,
    /// until he is healthy, out of medikits, or given another order. False if he cannot start.
    bool StartHealing(Agent& agent);
    /// Runs to the best cover within 30 m against the enemies around him (the seek-cover map) and, with `heal`,
    /// uses medikits there until he is no longer wounded. False if the map has no cover for him.
    bool TakeCover(Agent& agent, bool heal);
    /// A standing patrol between where the agent stands and `to` (he fights on the way and goes on after).
    void Patrol(Agent& agent, const Vec3& to, bool run);
    /// A guard post: he walks there, and returns to it after every fight.
    void Guard(Agent& agent, const Vec3& post);
    /// Takes the agent out of the game for good (no corpse; the original's DeActivateCharacter).
    void Remove(Agent& agent);
    /// Damage from outside the fight (scripts: charactercmd.damage); kills at 0 health.
    void Hurt(Agent& victim, float amount, Agent* attacker = nullptr) { Damage(victim, amount, attacker); }
    /// Experience for a man (game/character_levels.h); a family's men level up, onLevelUp tells.
    void AddXp(Agent& agent, float amount);
    std::function<void(Agent& agent, const char* kind, int level)> onLevelUp;
    WorldTuning& Tuning() { return mTuning; }

    // --- saved games: objects keep their ids, so missions can refer to them after loading
    int NextId() const { return mNextId; }
    /// New objects get ids from here on (set before spawning when restoring a saved game).
    void SetNextId(int id) { mNextId = std::max(mNextId, id); }

    /// Called when an agent reaches the end of its path (hook for game modes).
    std::function<void(Agent&)> onArrive;
    /// Called when an agent got into a car.
    std::function<void(Agent&, Car&)> onBoard;
    /// Asked when an agent reloads: how many shots it gets (<= magazine). Unset: always a full magazine.
    /// The game mode takes them from the family's ammunition stock.
    std::function<int(Agent&, const WeaponDef&)> onReload;
    /// Asked for every medikit an agent uses (StartHealing, then once a second): true if the family had one.
    /// Unset: medikits are free.
    std::function<bool(Agent&)> onUseMedikit;
    /// Called when an agent is hurt by another one (before onDeath if the hit kills).
    std::function<void(Agent& victim, Agent& attacker)> onHit;
    /// Called when an agent dies (killer may be null).
    std::function<void(Agent& victim, Agent* killer)> onDeath;

    /// A gas grenade's cloud (gangland.exe FUN_004e7480 / FUN_004e7500): for 8 s, every 0.7 s everybody
    /// within 6 m is paralyzed for 1-2 s - except THIEF, ROMANO and ANGELO (type numbers 0x19, 0x0A, 0x08).
    struct GasCloud {
        Vec3 position;
        float age = 0;
        float nextPulse = 0;
    };
    void AddGasCloud(const Vec3& position);

    /// A bullet's flight (milestone 9D): from the muzzle to where it stopped - a man it hit, a wall or the point it
    /// was aimed at. Kept for a moment for tracers and impacts.
    struct Shot {
        Vec3 from, to;
        float age = 0;
        bool hitSomebody = false;
    };
    const std::vector<Shot>& Shots() const { return mShots; }

    /// Blood pools left by the dead (drawn by AppendDraws).
    struct BloodPool {
        Vec3 position;
        float yaw = 0;
        float age = 0;
    };

private:
    void UpdateAgent(Agent& agent, float dt);
    void UpdateAgentAnimation(Agent& agent, float dt);
    void UpdateStamina(Agent& agent, float dt);
    /// Wounded with a limping walk (WALK_DETERIORATED): he walks at WalkDeterioratedSpeed.
    bool Limps(const Agent& agent) const;
    float MoveSpeed(const Agent& agent) const;
    void UpdateHealing(Agent& agent, float dt);
    void UpdateHealer(Agent& agent, float dt);
    void UpdatePatrol(Agent& agent);
    Agent* FindPatient(const Agent& healer);
    // combat (world_combat.cpp)
    void UpdateCombat(Agent& agent, float dt);
    Agent* FindVisibleEnemy(const Agent& agent);
    bool AreEnemies(const Agent& a, const Agent& b) const;
    void FireShot(Agent& shooter, Agent& target);
    /// A bullet aimed at the target with the shooter's aim error; the man it hits first (null: it missed).
    Agent* AimedShot(Agent& shooter, Agent& target);
    void Damage(Agent& victim, float amount, Agent* attacker);
    void Kill(Agent& victim, Agent* killer);
    void ScareCivilians(const Vec3& noise, float radius);
    /// Enemies that hear a shot go after the shooter, even without seeing him.
    void AlertEnemies(const Agent& shooter, float radius);
    // the police (world_police.cpp)
    void UpdatePolice(Agent& cop, float dt);
    void DecayWanted(float dt);
    /// A family's man attacked a civilian or a cop: the family's wanted level rises, the police answer.
    void ReportCrime(Agent& offender, Agent& victim, float wanted, bool hurt);
    void PoliceEngage(Agent& cop, Agent& offender);
    /// Picks the variant of an animation that fits the agent: "_SITTING" behind cover, "_DETERIORATED"
    /// when wounded, falling back to the plain state.
    std::string AnimationVariant(const Agent& agent, const std::string& state, bool crouch) const;
    std::string AttackAnimation(const Agent& agent, bool crouch, bool reload) const;
    bool BehindCover(const Agent& agent, const Agent& target) const;
    /// The AI's wounded man runs to the best cover against the enemies around him; false if there is none.
    bool SeekCover(Agent& agent, float radius, int maxScore);
    void AppendWeaponDraw(Renderer& renderer, const Agent& agent);
    void TryEnterVehicle(Agent& agent);
    void UpdateCar(Car& car, float dt);
    /// A car that stands still is an obstacle in the walk grid (paths go around it); a moving one is not.
    void UpdateCarObstacle(Car& car, float dt);
    /// True if the point lies on a car's body (people cannot walk through cars).
    bool OnCar(const Vec3& point) const;
    void PlanTrafficRoute(Car& car);
    /// Something in the car's way (behind it when `reverse`); `pedestrian` is set if a person blocks.
    struct Obstacle {
        bool blocked = false;
        bool blockedByCar = false;
        Agent* pedestrian = nullptr;
    };
    Obstacle FindObstacle(const Car& car, bool reverse);
    /// True if `point` lies in the strip the car is about to drive through.
    bool CarPathHits(const Car& car, bool reverse, const Vec3& point, float clearance) const;
    bool CarPathHitsCar(const Car& car, bool reverse, const Car& other) const;
    void StepAside(Agent& pedestrian, const Car& car);

    NavGrid mNav;
    CoverMap mCover;
    WorldTuning mTuning;
    std::deque<Agent> mAgents;
    std::deque<Car> mCars;
    std::unordered_map<int, Agent*> mAgentById;   // deque elements keep their address
    std::unordered_map<int, Car*> mCarById;
    std::vector<BloodPool> mBlood;
    std::vector<Shot> mShots;
    std::vector<GasCloud> mGas;
    int mHighlighted = 0;
    FamilyRelations mRelations;
    std::unordered_map<int, float> mWanted;   // family -> wanted level
    Speech mSpeech;
    Vec3 mListener;
    float mClock = 0;                         // seconds since Init (speech intervals)
    SpatialGrid mGrid;
    struct Seat {
        int agentId;
        Vec3 position;
    };
    std::vector<Seat> mSeats;             // the obstacles of World::SitDown
    std::vector<Vec3> mDriversToSpawn;    // car thieves' victims, spawned after the agents' update (deque safety)
    void UpdateGas(float dt);
    int mNextId = 1;
    Random mRandom;
};

}  // namespace reborn
