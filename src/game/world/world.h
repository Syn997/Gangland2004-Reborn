// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/world/world.h - The living city: people (agents) and cars that move around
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
//    game/world/vehicles.h and brake for people and cars ahead. Traffic cars pick a new destination when
//    they arrive (or when stuck for a while).
//  * Milestone T.6 (world_driving.cpp, Reborn's own): the car driven with the keys is a body that slides, bounces
//    off walls and cars, takes kerbs with a bump, knocks over lamps, trees and hydrants (game/world/street_props.h)
//    and runs people over (WorldTuning::runOver); a car it hits is pushed. Your men in a car shoot out of it
//    (WorldTuning::driveBy, the car type's FiringPositions).
//
//  The world does not draw itself; AppendDraws() fills the renderer's per-frame lists.
// =====================================================================================================
#pragma once

#include "audio/audio.h"
#include "core/random.h"
#include "game/navigation/cover_map.h"
#include "game/families/family_relations.h"
#include "game/navigation/nav_grid.h"
#include "game/world/particles.h"
#include "game/world/speech.h"
#include "game/world/street_props.h"
#include "game/navigation/spatial_grid.h"
#include "game/world/vehicles.h"

#include <algorithm>
#include <array>
#include <deque>
#include <functional>
#include <unordered_map>
#include <set>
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

/// T.8: how one of your men fights by himself. Normal is the original's: he shoots who comes within his weapon's
/// reach and stays where he is. Aggressive: he goes after every enemy he sees. Defensive: he goes after attackers
/// up to World::kDefendLeash from where he was put, then back there.
enum class AgentStance : uint8_t { Normal, Aggressive, Defensive };

struct Agent {
    int id = 0;
    CharacterType* type = nullptr;
    std::string name;
    Team team = Team::Civilian;
    int family = -1;                // the family the agent belongs to (original scripts; -1 = by team)
    int combatFamily = -1;          // whom he fights for when that is not his family (FamilyRelations::kBossSide)
    std::string visualType;         // the look a script gave him (world.activatecharacter's third argument); his voice goes by it
    /// Whose model and animations he shows when that is not his own type's: the bosses the scripts dress (visualType),
    /// and a man for hire, who looks like the man he will be (World::SetLook). Null: his type's.
    CharacterType* look = nullptr;
    CharacterType* Look() const { return look ? look : type; }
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
    /// `startTime`: where it starts (the original's startframe / fps for walk and run).
    void SwitchAnimation(const std::string& next, float startTime = 0) {
        blendFrom = animation;   // the same one again (the next shot): fades from its end into its start
        blendFromTime = animationTime;
        blendLeft = kAnimationBlend;
        animation = next;
        animationTime = startTime;
    }
    static constexpr float kAnimationBlend = 0.15f;   // seconds

    // combat (see world_combat.cpp)
    float health = 100, maxHealth = 100;
    const WeaponDef* weapon = nullptr;   // null: unarmed
    int ammo = 0;                        // shots left in the magazine
    int bulletPool = 0;                  // ... of these bullets (0 normal, 1 dum-dum, 2 explosive; WeaponDef::UsesBulletType)
    int targetId = 0;                    // agent being attacked (0 = none)
    bool orderedAttack = false;          // the target was chosen by the player
    bool reloading = false;
    size_t nextAttackTime = 0;           // index into the attack animation's attackTimes
    float muzzleFlash = 0;               // seconds the muzzle flash is still shown
    float deadTime = 0;                  // seconds since death
    bool fleeing = false;                // civilians running from gunfire (or standing in fear: W.2c, panicUntil)
    float panicUntil = 0;                // W.2c: World::Clock() until which his panic lasts (no new alarm before)
    bool outOfAmmo = false;              // the family's stock for the weapon is empty: cannot reload
    bool tookCover = false;              // wounded, he has run for cover once (the AI, 0x59fdc0)
    bool steppedToCover = false;         // the fight began: he looked for cover close by (0x5a0070)
    bool seekingCover = false;           // on his way there: no shooting
    bool healInCover = false;            // and he heals once he is there
    float healUntil = 0;                 // healing stops above this many hit points (0: when healthy)
    float paralyzed = 0;                 // seconds left stunned (stun weapons, sprays): no moving, no fighting
    float stunImmune = 0;                // Reborn balance (T.5): seconds left in which he cannot be stunned again
    float stunLength = 0;                // how long the last stun was (the immunity after it is no longer)
    int lastAttackerId = 0;              // who hurt him last (a store manager's muscle goes after him)
    int medikits = -1;                   // his own medikits when he has no family stock (-1: not counted yet)
    Vec3 push;                           // a blast throws him back (0x4e1c70: 3 m/s away from it) ...
    float pushLeft = 0;                  // ... for this many seconds more
    int ownThrows = -1;                  // ... and his own explosives / gas (pools 4, 5) (-1: not counted yet)
    bool healing = false;                // using medikits on himself (World::StartHealing)
    float healTimer = 0;                 // seconds since the last 30 HP
    // standing orders (original: patrolclick = command 0x1A, fortify = guard a building); World::Patrol / Guard
    bool patrolling = false;             // walks between patrolA and patrolB; a guard has both at his post
    Vec3 patrolA, patrolB;
    bool patrolToB = true;
    bool patrolRun = false;
    bool guarding = false;               // at a guard post (Guard): "fortifying" - aims and takes hits better
    bool hasPostYaw = false;             // Q.11: at his post he faces this way (a window of the building he defends)
    float postYaw = 0;
    int guardOf = -1;                    // T.2: the business (economy index) he guards on your order (-1: none)
    std::vector<Vec3> route;             // T.2: a patrol over these stops in a loop (empty: patrolA - patrolB)
    size_t routeIndex = 0;               // ... the stop he goes to
    // the original's function bar (gangland.exe 0x428b20): F3 crouch / stand (Character+0x174)
    bool sitting = false;                // ordered to crouch: stays down, aims better (general.ini [Balancing]);
                                         // any walk stands him up
    int contractBy = -1;                 // Q.9: a family put out a contract on him (Character+0x108 = 1, +0x10C)
    int contractReward = 0;              // ... the bounty for whoever kills him (+0x110)
    bool holdFire = false;               // F5 in the original (Character+0x191, command 0x1E): picks no fight by
                                         // himself and does not shoot back - only at whom he is sent
    // T.8 (Reborn): your man's stance and his medikit (World::UpdateStance); the defaults behave as before
    AgentStance stance = AgentStance::Normal;
    Vec3 stancePost;                     // defensive: where he was put (he stands there idle) ...
    bool hasStancePost = false;
    bool leftPost = false;               // ... he went after an attacker and goes back when the fight is over
    float autoMedikit = 0;               // > 0: he uses a medikit by himself below this share of his health

    // the original's Healer behaviour (Big Mamma: character type STOREMANAGER), World::UpdateHealer
    bool healer = false;
    int patientId = 0;                   // the man she is walking to / treating
    bool treating = false;               // standing at the patient, healing him
    float healerTimer = 0;

    // the Dynasty (game/families/dynasty.h)
    bool busy = false;                   // "do not disturb": cannot be selected or ordered
    bool invulnerable = false;           // takes no damage (the wife while a child is on the way)
    int xp = 0;                          // experience: damage dealt, men hired (game/characters/character_levels.h)
    int level = 0;                       // 0-based (Character+0xA0): 3 levels, heroes 6
    int maxXp = 0;                       // > 0: experience stops here (the capo: the map's MaxCapoXP)
    int kills = 0;                       // men he killed (the HUD's skull; saved with the game)
    bool removed = false;                // taken out of the game (a child that grew up): not drawn, not hit

    // movement
    std::vector<Vec3> path;
    size_t pathIndex = 0;
    float farTime = 0;       // seconds not yet lived through, far from the camera (World::SetFullDetail)
    float blockedTime = 0;   // seconds walking without getting anywhere (World::UpdateAgent finds a new way)
    bool running = false;           // runs now
    bool wantsRun = false;          // was told to run (he walks while out of breath, then runs on)
    float stamina = 1.f;            // 0..1 (gangland.exe Character+0xB4)
    float speed = 0;                // m/s this frame
    float wanderTimer = 0;          // civilians: seconds until they think about strolling again
    bool stationary = false;        // civilians with something to do (store managers, customers): no strolling
    bool keepsShop = false;         // a store manager: in a panic he stays in his shop (World::ScareCivilians)
    // W.2d: two civilians who pass each other stop and talk (World::UpdateCivilianTalk; not saved)
    int talkTarget = 0;             // the man he talks with (or walks to, to talk), 0: none
    float talkEnd = -100.f;         // World::Clock() when the talk ends (once it has: when it ended)
    float nextTalkCheck = 0;        // World::Clock() of his next look for a partner
    Vec3 preTalkDestination;        // where his walk was heading: he walks on there after the talk
    bool talking = false;           // standing face to face with talkTarget
    // the police (world_police.cpp): a street cop is a neutral man who walks the streets with his partner
    bool police = false;
    int partnerId = 0;              // the cop he walks with (the original's mFollowCopID)
    int policeStation = -1;         // W.1b: his police station (the original's mPoliceStationID; World::policeStationAt's
                                    // numbers, -1: not known yet - the one he first stands in)
    // a store manager's muscle (game/economy/economy.h, the original's HOODLUM / HOODLUM_LEADER of a business): a neutral
    // armed man who defends the business; -1 = none, else the business index
    int muscleOf = -1;
    int workerOf = -1;            // a business's worker (game/economy/goods.h: distiller, ...), the business index
    // milestone P.5: a business's collector (the original's COLLECTER with its Skimmer 0x48dfe0): the business index,
    // the money he carries to his family's safehouse and the money bag he last dropped (World::DropMoney)
    int collectorOf = -1;
    int carryingMoney = 0;
    // W.2a: a prospect (World::ActivateCivilian 0x5bb5e0) - a man for hire who looks like a townsman: the type he grows
    // into when he is hired, called in as a worker or collector (0x497600 picks it); empty: no prospect
    std::string prospectType;
    float paceCap = 0;           // milestone P.7: > 0 the most m/s he walks or runs (his group's pace, TacticalMode)
    Vec3 lastPrint;               // milestone G.11: where his last footprint in the snow is ...
    bool printLeft = false;       // ... and which foot made it
    int droppedBag = 0;
    float stealSince = -1;        // a thief: game seconds since when he waits inside another family's business
    bool aiAvailable = true;      // an AI family's man its managers may send (charactercmd.setavailabletounitmanager)
    int aiTask = 0;               // the AI task he works on (modes/conquest/conquest_ai.cpp), 0: none
    float nextCloseIn = 0;        // world seconds: when he may look for a new way to his target (milestone 9.6)
    // the secondary attack and stealth (milestone 9D.8, world_combat.cpp)
    bool secondary = false;       // F4: he uses his secondary weapon (Character+0x241)
    std::string primaryWeapon;    // ... and goes back to this one with ...
    int primaryAmmo = 0;          // ... this much in its magazine
    bool hidden = false;          // the other families do not see him (Character+0x218)
    int bribedBy = -1;            // a civilian a family's businessman or lawyer paid: its eyes (Civilian+0x1D4)
    bool Muscle() const { return muscleOf >= 0; }
    bool Fights() const { return team != Team::Civilian || police || muscleOf >= 0; }
    float policeScan = 0;           // seconds until he looks around for wanted men again
    // a cop's chase (World::UpdatePoliceChase; the original's Character+0x1B8 target, +0x1C0 / +0x1C8)
    int chaseId = 0;                // the man the bookkeeping below is about
    Vec3 chaseSpot;                 // where he last saw him ...
    float chaseSeenAt = 0;          // ... and when (world clock)
    bool chaseSees = true;          // he sees him now (else he walks to chaseSpot)
    bool seated = false;            // on his chair (the boss in office, World::SitDown): nobody pushes him and
                                    // nobody walks through him until he stands up (any MoveTo)
    int boardRetries = 0;           // walking after a car that was still rolling when he reached it
    // milestone T.6 (world_driving.cpp)
    float carHitUntil = 0;          // world clock: a car that hit him does not hit him again before this
    float driveByReady = 0;         // world clock: in a car, his next shot out of it (or the end of his reload)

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
    float farTime = 0;              // as Agent::farTime
    float stuckTime = 0;
    bool reversing = false;         // backing up during a three-point turn
    float blockedByCarTime = 0;     // seconds waiting for another car (jam detection)
    float ignoreCarsTime = 0;       // > 0: squeezing past a jam
    float reverseTime = 0;
    std::array<Vec3, 4> lastWheels{};   // milestone G.11: where its wheels were when the last track was drawn
    bool wheelsKnown = false;
    float cruiseSpeed = 6.5f;       // m/s
    std::vector<int> passengers;    // agent ids inside
    int family = -1;                // the family that owns it (Lua world.activatevehicle's 5th argument)
    int seats = 4;
    bool npcDriver = false;         // a traffic car's own driver is still inside (he gets out when you take it)
    float stillTime = 0;            // seconds standing still
    bool obstacleOn = false;        // standing for long: its footprint blocks the walk grid (people walk around it)
    Vec3 obstaclePosition, obstacleForward;

    int engineSound = 0;            // the running engine's loop (Audio::StartLoop), 0 = silent
    bool engineOn = false;
    float exhaustDue = 0;           // milestone G.9: exhaust puffs owed (16 a second)

    bool HasDriver() const { return !wrecked && (traffic || npcDriver || !passengers.empty()); }
    // milestone Q.10: driven with the keys this frame (TacticalMode sets it before World::Update, which clears it)
    bool keyDriven = false;
    float throttle = 0, steer = 0;   // -1..1: W / S, A / D
    // damage (gangland.exe reads [GameLogic] Armor / CollisionArmor 0x4d3540; smoke at [Visual] SmokePos, the fire
    // frames data/effect_textures/fire, fire.wav, the explosion 0x4d6aa0 with vehicle/explosion.wav; the crash and
    // skid sounds car_crash1-3 / car_wheels 0x4dfcd0). Reborn: 1000 hit points, burns 6 s, then explodes.
    float health = 1000.f;
    float burnLeft = -1;             // > 0: on fire, explodes at 0
    bool wrecked = false;            // burnt out: a black wreck that stays
    float smokeDue = 0, lastSpeed = 0, skidSoundAt = -10, crashSoundAt = -10;
    // milestone T.6 (world_driving.cpp): the car moves as a body - driven with the keys, rolling out after them, or
    // pushed by a crash - with collisions instead of its route
    bool physics = false;
    float stallLeft = 0;             // seconds a car of the AI, hit hard, stands still before it drives on
    // T.6: one crash = the speed its contacts took within kImpactWindow (however many steps and passes that took, so the
    // force, the noise and the damage do not depend on the frame rate); where it began and what it hit
    Vec3 impactSum, impactAt, impactNormal;
    float impactLeft = 0;
    bool impactMetal = false;
    int impactCarId = 0;
    bool frontOnRoad = true, rearOnRoad = true, axlesKnown = false;   // kerbs: an axle crossed road <-> pavement
    float tyreSmokeDue = 0;
    float lookAheadIn = 0;           // seconds until it looks for people in its way again
    float flashLeft = 0;             // a drive-by shot's flash at ...
    Vec3 flashAt;                    // ... this point
};

struct WorldTuning {
    float damageScale = 1.f;        // scenario knob for the pace of fights
    float playerDamageTaken = 1.f;  // difficulty: damage the player's units take
    float enemyDamageTaken = 1.f;   // difficulty: damage enemies take
    float crateChance = 0.f;        // difficulty: chance that a man who dies leaves a crate (0x4ccc40; 0 = none)
    float personalSpace = 0.6f;     // metres agents keep between each other
    float laneOffset = 1.3f;        // metres right of the road centre
    float wanderRadius = 35.f;
    // W.2d: the chance that a civilian's look for a partner to talk with (every 30-45 s while he walks) searches;
    // the original's is 0.02
    float talkChance = 0.10f;
    // milestone T.6 (Settings, Keys and mouse): what a car driven with the keys does to people in its way -
    // 0 nobody is hit (it stops for them), 1 everybody but your men, 2 everybody; and men in your cars shoot
    int runOver = 1;
    bool driveBy = true;
};

class World {
public:
    static constexpr float kRunAgainStamina = 0.3f;   // 0x4ac8e0: [0x66f590]
    static constexpr float kStandingStaminaGain = 1.5f;   // Reborn: StaminaIncrease while standing still, times this
    /// Default spawn lists (scenario ini keys CivilianTypes / TrafficTypes override them).
    static const std::vector<std::string>& DefaultCivilianTypes();
    static const std::vector<std::string>& DefaultTrafficTypes();

    World() = default;
    World(const World&) = delete;
    World& operator=(const World&) = delete;
    ~World();
    void Init(const Level& level);
    void Clear();
    /// Q.6: how much of the way from a sound at (x, z) to the listener at (lx, lz) runs through buildings other
    /// than the ones the two stand in, 0 .. 1 (a whole building's depth, 4 m and more). Audio's occlusion.
    float SoundOcclusion(float x, float z, float lx, float lz) const;

    /// Spawned objects keep their address until Clear() (stored in deques).
    Agent* Spawn(const std::string& characterType, Team team, const Vec3& position, float yaw = 0);
    /// Puts somebody down at `target` (a script's setposition): exactly there on free ground, else on the nearest free
    /// cell within kPlaceRadius, so nobody starts inside a table, a wall or a parked car (Reborn: the scripts' safehouse
    /// points can fall on furniture, e.g. (5, 10), the middle of the Docks safehouse, lies 0.6 m from its dining table).
    void PlaceAgent(Agent& agent, const Vec3& target);
    static constexpr float kPlaceRadius = 3.f;   // metres
    Car* SpawnCar(const std::string& vehicleType, const Vec3& position, float yaw, bool traffic, ModelCache& models);
    /// `count` people on the pavements, of `types` in turn. W.2a (World::ActivateCivilian 0x5bb5e0): with a
    /// `prospectShare` (0..1) that many of them are prospects instead - a CIVILIAN_MALE who shows (SetLook) the
    /// hidden type `prospectType` picks for his spot (Agent::prospectType); the others are `types` as before.
    void SpawnCivilians(int count, uint32_t seed, float poorPercentage, const std::vector<std::string>& types,
                        float prospectShare = 0.f, const std::function<std::string(const Vec3&)>& prospectType = {});
    /// W.2a: the type a man is hired as - a prospect's hidden type (Agent::prospectType), else his own.
    static CharacterType* HireType(const Agent& agent);
    /// The townsman type a prospect of this hidden type lives as: CIVILIAN_MALE, or CIVILIAN_FEMALE for a woman's type.
    static const char* ProspectLook(const std::string& hiddenType);
    /// He shows the model of this character type from now on (unknown or his own: his type's).
    static void SetLook(Agent& agent, const std::string& characterType);
    /// W.2a: a prospect becomes his hidden type on the spot (0x497a65: a new character of that type where he
    /// stands, the prospect is removed). Returns the new man - the man himself if he is no prospect, null if the type
    /// is missing from the game files. It spawns: not from inside the agents' update (World::Update's loop).
    Agent* ConvertProspect(Agent& prospect);
    /// The weapon a man of this type starts with (Spawn), or null.
    static const WeaponDef* StartWeapon(const CharacterType& type);
    void SpawnTraffic(int count, uint32_t seed, ModelCache& models, const std::vector<std::string>& types);
    /// Two street cops at a police station's door, who walk the streets together (world_police.cpp). `stationId`:
    /// their station (policeStationAt's number; -1: the one they first stand in).
    int SpawnPolicePatrol(const Vec3& station, int stationId = -1);
    /// W.1b: the police station a point lies in (any number >= 0 the game mode chooses, -1: none). Unset: nobody is
    /// in a police station.
    std::function<int(const Vec3&)> policeStationAt;

    // --- speech (game/world/speech.h): the man says the original's line for the situation, if his type has one
    bool Say(const Agent& speaker, int event, bool forPlayer = false);
    /// The boss speaks for the family (events only hero types have lines for, 89 / 90): the first of your men
    /// with a line for it.
    bool BossSays(int event);
    bool CanSay(const Agent& speaker, int event) { return mSpeech.HasLine(speaker, event); }
    /// The texts of the lines being said (drawn over the speakers' heads; expired ones are skipped by the caller).
    const std::vector<Speech::Caption>& SpeechTexts() const { return mSpeech.Captions(); }
    float Clock() const { return mClock; }
    /// Your men are fighting: one of them attacked or was hurt in the last 6 s. The original keeps the time per player
    /// (Player+0x19c, set by 0x4f6c10 from the attack 0x4ab1bf and the hit 0x4bf9b0) and 0x4f6c30 asks "now < it +
    /// 6000 ms" for the battle music (0x5af967; App::UpdateMusic).
    bool PlayerInBattle() const { return mClock < mPlayerFightAt + kBattleSeconds; }
    /// Q.7: the news the newspaper boys shout (gangland.exe 0x4946d0 AddNews: a priority heap of {priority, expiry,
    /// event}, every item 10 s). The boys (World::AddNewsBoy, spawned by the mode at the map's NewspaperboyPositions)
    /// shout now and then (0x4942e4: a chance of 0.004 a think, one think every world tick of 64 ms) the most urgent
    /// item that has not expired - it stays in the heap, so every boy who shouts in its 10 s shouts it; with nothing
    /// new for 30 s a boy fills in the wanted level of the family owning the business nearest to him (0x494490:
    /// < 50 -> 101, < 100 -> 80, < 600 -> 81, else 82).
    void AddNews(int event, int priority);
    void AddNewsBoy(int agentId) { mNewsBoys.push_back({agentId, mClock - 25.f}); }
    size_t NewsBoyCount() const { return mNewsBoys.size(); }
    std::function<int(const Vec3&)> newsFamily;   // the family whose wanted level the boy at this place reads (-1: none)
    /// `answerer` says `event` once `first` has finished his line (at once if he says nothing): a dialog of two.
    void SayAfter(const Agent& answerer, int event, const Agent& first, bool forPlayer = false);
    /// Where the camera looks (and its yaw): the sounds are heard from here (audio/audio.h, the original's FMOD
    /// listener), the voices and noises further away are quieter or not started at all.
    void SetListener(const Vec3& position, float yaw);
    /// A sound of the world at `at` (gangland.exe 0x50a620): see Audio::PlaySoundAt. Heard about 1 m up.
    bool PlaySoundAt(const std::string& path, const Vec3& at, SoundKind kind, float minDistance = 1.f,
                     bool cull = true, float volume = 1.f) const;
    const Vec3& Listener() const { return mListener; }
    /// The joined city (some 2900 people): only what is within `radius` metres of where the camera looks lives every
    /// frame. Further off people and traffic live in steps of about an eighth of a second - the same lives, only
    /// coarser. Your men and whoever fights always live every frame. 0 (the campaign, single districts): everybody.
    void SetFullDetail(float radius) { mFullDetail = radius; }

    // --- the police's wanted level of each family (gangland.exe Family+0x160: 0-999)
    float Wanted(int family) const;
    void SetWanted(int family, float level);
    const std::unordered_map<int, float>& WantedLevels() const { return mWanted; }

    void Update(float dt);
    void AppendDraws(Renderer& renderer, bool night, float time);
    /// The man the mouse points at gets the original's corner brackets (0 = nobody).
    void SetHighlighted(int agentId) { mHighlighted = agentId; }
    int Highlighted() const { return mHighlighted; }
    /// The man's live portrait for the HUD (Renderer::PortraitTexture(agent.id) after drawing): the original's
    /// camera from his animation's crwcampos.
    void AppendPortrait(Renderer& renderer, const Agent& agent);

    // --- orders
    /// maxNodes: how far the path search may look (a short walk - a civilian's stroll, his flight - gives up early
    /// when there is no way: milestone 9.6).
    void MoveTo(Agent& agent, const Vec3& target, bool run, int maxNodes = 160000);
    static constexpr int kShortWalkNodes = 8000;
    void DriveTo(Car& car, const Vec3& target);
    void PlayOnce(Agent& agent, const std::string& animation);
    /// Attack an agent until it is dead (player orders set `ordered`, so the unit chases its target).
    void Attack(Agent& attacker, Agent& target, bool ordered);
    /// W.2c: the original's alarm (sender, radius) for the civilians. Every civilian on foot within `radius` of
    /// `noise` and in the same area (the same building, or both in the street: BuildingTileAt) panics, unless he
    /// still does: a coin decides - he runs silently to a spot 20 m away from the noise (outside any building), or
    /// he screams and stands in fear. Either way no new panic for kPanicSeconds.
    struct PanicCount {
        int nearby = 0;     // civilians on foot within the radius
        int sameArea = 0;   // ... of them in the noise's area
        int calm = 0;       // ... of those not panicking yet (the others are immune)
        int ran = 0, stayed = 0;
        int area = -1;      // the noise's area: the building it is in (-1: the street)
    };
    PanicCount ScareCivilians(const Vec3& noise, float radius);
    static constexpr float kPanicSeconds = 14.f;   // the original's fear states: 2 s, 10 s, 2 s
    /// He is in a panic (W.2c): fleeing, or within his kPanicSeconds.
    bool Panicking(const Agent& agent) const { return agent.fleeing || mClock < agent.panicUntil; }
    /// W.2d: ends the agent's talk and his partner's (a scare, an attack, ...); `why` goes to onTalk. The partner
    /// walks on to where he was going, the agent too if `walkOn` (not when something else has taken him over).
    void EndTalk(Agent& agent, const char* why, bool walkOn = false);
    static constexpr float kTalkDistance = 1.5f;     // within this they stop and talk (the original)
    /// ... and farther apart than this the talk ends: the original's 1.5 m again; Reborn gives it 0.5 m slack, so a
    /// nudge (a passer-by, his last step) does not end a talk the moment it began
    static constexpr float kTalkLeaveDistance = 2.f;
    static constexpr float kTalkSearchRadius = 6.f;  // Reborn: the partner within 6 m (the original: the same 5 m tile)
    static constexpr float kTalkRest = 10.f;         // no new talk within 10 s after the last one ended
    /// W.2d, for tests: a talk "start"s (agent, partner), a man stands "face" to face (agent alone), or a talk ends
    /// (agent, partner or null, the reason).
    std::function<void(const Agent& agent, const Agent* partner, const char* event)> onTalk;
    /// W.2d: the game mode may keep a civilian from talking (a dialog or info window about him is open, ...).
    std::function<bool(const Agent&)> talkAllowed;
    void GiveWeapon(Agent& agent, const std::string& weaponId);
    /// Weapon NONE: the fists (FIST) for a man whose character has the HANDS state (heroes); civilians stay unarmed.
    void ArmWithFists(Agent& agent);
    /// The secondary attack (family commands 0x1D on / 0x1C off): Mario, Sonny and the Bomber throw dynamite,
    /// Angelo and Romano gas grenades, ninjas fight with the sai (and sneak). Null: his type has none.
    static const char* SecondaryWeapon(const CharacterType* type);
    bool SetSecondary(Agent& agent, bool on);
    /// His stealth now (0 = never hidden): StealthN, for ninjas only with the secondary attack on.
    int Stealth(const Agent& agent) const;
    /// A ninja with the sai walks, he does not run (0x4a3ca0).
    bool Sneaks(const Agent& agent) const;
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
    /// A car is hit (bullets, a blast, a crash): x its Armor; at 0 it catches fire, everybody gets out, 6 s later it
    /// explodes (polish milestone).
    void DamageCar(Car& car, float amount, Agent* by = nullptr);
    /// Gives an object another id (restoring a saved game keeps the saved ids).
    void ChangeId(Agent& agent, int id);
    void ChangeId(Car& car, int id);
    std::deque<Agent>& Agents() { return mAgents; }
    const std::deque<Agent>& Agents() const { return mAgents; }
    std::deque<Car>& Cars() { return mCars; }
    const NavGrid& Nav() const { return mNav; }
    /// The level's seek-cover map (empty if the level has none).
    const CoverMap& Cover() const { return mCover; }
    /// Which families are at war (game/families/family_relations.h); AreEnemies asks it.
    /// Frames simulated so far (idle men look for enemies every 4th frame, staggered by id - as the original runs
    /// its AI players, 0x56d200).
    uint32_t Frame() const { return mFrame; }
    FamilyRelations& Relations() { return mRelations; }
    const FamilyRelations& Relations() const { return mRelations; }
    /// Everybody sorted into 8 m squares at the start of the last Update (game/navigation/spatial_grid.h).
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
    /// T.2: a standing patrol over the stops in a loop (two or more), beginning with the first.
    void PatrolRoute(Agent& agent, std::vector<Vec3> stops, bool run);
    /// A guard post: he walks there, and returns to it after every fight.
    void Guard(Agent& agent, const Vec3& post, bool run = false);
    /// Ends a standing patrol or guard post (a new order does it too).
    static void EndStandingOrder(Agent& agent);
    /// T.2: a guard you posted fights attackers up to this far from his post, and no further.
    static constexpr float kGuardLeash = 25.f;
    /// T.8: a defensive man goes after attackers up to this far from where he was put.
    static constexpr float kDefendLeash = 15.f;
    /// Takes the agent out of the game for good (no corpse; the original's DeActivateCharacter).
    void Remove(Agent& agent);
    /// Damage from outside the fight (scripts: charactercmd.damage); kills at 0 health.
    void Hurt(Agent& victim, float amount, Agent* attacker = nullptr) { Damage(victim, amount, attacker); }
    /// Experience for a man (game/characters/character_levels.h); a family's men level up, onLevelUp tells.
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
    /// W.4b: asked first when an agent is hit by another one; `amount` is the damage before armour. True: the victim
    /// (a man for hire) joined the attacker's family - the hit does no harm. Unset: nobody is won by a hit.
    std::function<bool(Agent& victim, Agent& attacker, float amount)> onHitForHire;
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

    /// Dynamite, a grenade or a rocket on its way (milestone 9D.9): it lands at `to` after `flight` seconds and
    /// explodes there (World::Explode).
    struct Projectile {
        Vec3 from, to;
        float age = 0, flight = 1;
        int throwerId = 0;
        const WeaponDef* weapon = nullptr;
    };
    /// An explosion's flash: data/effect_textures/grenade (20 frames), or a building blowing up (shop_explosion,
    /// 32 frames, and the dust of shop_explosion_01, 15 frames).
    struct Blast {
        Vec3 position;
        float radius = 4, age = 0;
        bool building = false;
    };
    /// The Bomber's time bomb (milestone 9D.9; gangland.exe TimeBomb, class 0x4ecb50): the nitro_bomb model at a
    /// business's door, ticking (bomb_tik.wav) until it goes off - World::Update then calls onBombExplodes and
    /// takes it away. The game mode destroys the building (TacticalMode::BombExploded).
    struct TimeBomb {
        int id = 0;
        Vec3 position;
        float left = 10;          // seconds until it goes off
        int planterId = 0;
        int family = -1;          // the planter's family
        int business = -1;        // the business it is meant for
        float nextTick = 0;
    };
    TimeBomb& PlaceTimeBomb(const Vec3& position, float seconds, const Agent* planter, int family, int business);
    std::vector<TimeBomb>& Bombs() { return mBombs; }
    const std::vector<TimeBomb>& Bombs() const { return mBombs; }
    TimeBomb* FindBomb(int id);
    /// The bomb near a ground point (within `radius`), or null.
    TimeBomb* BombAt(const Vec3& point, float radius = 1.5f);
    void RemoveBomb(int id);
    /// A crate a dead man leaves (milestone 9D.12; gangland.exe 0x4ccc40, item 0x487630): the Ammo_box model, there
    /// for 30 s; it holds some of one of the family stocks 0-4 (bullets, dumdum and explosive bullets, medikits,
    /// explosives). The game mode lets the player's men pick it up (TacticalMode, "pickupcrate").
    struct Crate {
        int id = 0;
        Vec3 position;
        float left = 30;
        std::array<int, 6> contents{};
        int money = 0;   // milestone P.5: a money bag (MoneyBag 0x4888c0, the briefcase model) instead of a crate
        std::string model;          // a "magic pack" (world.spawnmagicpack): its own model ...
        std::string script, scriptArg;   // ... and the script that runs when it is picked up
    };
    std::vector<Crate>& Crates() { return mCrates; }
    const std::vector<Crate>& Crates() const { return mCrates; }
    Crate* FindCrate(int id);
    /// The crate nearest a ground point within `radius`, or null.
    Crate* CrateAt(const Vec3& point, float radius = 1.f);
    void RemoveCrate(int id);
    /// A man carrying money is hit, stunned or killed (Skimmer 0x48e980): he drops it as a money bag that lies for
    /// 30 s (0x488a10) and whoever picks it up keeps it. Returns the bag's id (0: he carried nothing).
    int DropMoney(Agent& agent);
    /// A pack the scripts place (world.spawnammopack 0x58c090 / spawnmagicpack 0x58c1c0): it stays until picked up.
    int AddPack(const Vec3& at, const std::array<int, 6>& contents, int money, const std::string& model = "",
                const std::string& script = "", const std::string& scriptArg = "");
    /// family.setautoattack (0x5862a0): false - the family's men do not pick fights by themselves.
    /// Message 0x2B (0x4f4a80): the family's boss orders to fire at will (12) or to hold back (77).
    void SetAutoAttack(int family, bool on);
    bool AutoAttack(int family) const { return mNoAutoAttack.count(family) == 0; }
    /// How fast he walks or runs now (walk / run / limp speed of his type), without a group's pace (P.7).
    float BaseMoveSpeed(const Agent& agent) const;
    std::function<void(const TimeBomb&)> onBombExplodes;
    /// A building goes up (0x4ece80): the big flash and dust over `centre`, explosion.wav and building_collapse.wav,
    /// civilians run, the families around come to look.
    void BuildingExplosion(const Vec3& centre, float size);
    /// The blast (0x4e1c70): everybody within the radius whom the walls do not shield takes
    /// (radius - distance) x damage / radius - his own family too, then without counting it against the thrower.
    void Explode(const Vec3& at, const WeaponDef& weapon, Agent* thrower);

    /// Milestone T.5: the damage of each hit of the last 1.2 s, for the HUD's optional damage numbers.
    struct HitNumber {
        Vec3 position;      // over the man's head when he was hit
        float amount = 0;   // hit points he lost
        float age = 0;
        Team team = Team::Civilian;   // the victim's
        bool byPlayer = false;        // your men hit him
    };
    static constexpr float kHitNumberSeconds = 1.2f;
    const std::vector<HitNumber>& HitNumbers() const { return mHitNumbers; }

    /// Milestone T.6: the props a car can knock over.
    StreetProps& Props() { return mProps; }
    const StreetProps& Props() const { return mProps; }
    /// Saved games: the props knocked over before are gone (StreetProps::Save's list).
    void RestoreProps(const std::string& list) { mProps.Restore(list, mNav); }
    /// How hard the view shakes now (metres; crashes of the car driven with the keys), dying away.
    float CameraShake() const { return mShake; }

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
    float MoveSpeed(const Agent& agent) const;   // BaseMoveSpeed, held to his paceCap
    void UpdateHealing(Agent& agent, float dt);
    void UpdateHealer(Agent& agent, float dt);
    void UpdatePatrol(Agent& agent);
    /// T.8: a defensive man's post and his way back to it; the medikit below his autoMedikit share.
    void UpdateStance(Agent& agent);
    void MoveKeepingOrder(Agent& agent, const Vec3& target, bool run);   // MoveTo; the standing order goes on
    Agent* FindPatient(const Agent& healer);
    // combat (world_combat.cpp)
    void UpdateCombat(Agent& agent, float dt);
    Agent* FindVisibleEnemy(const Agent& agent);
    void UpdateStealth(Agent& agent);
    bool SpotsHidden(const Agent& looker, Agent& hidden);
    bool AreEnemies(const Agent& a, const Agent& b) const;
    void FireShot(Agent& shooter, Agent& target);
    /// A bullet aimed at the target with the shooter's aim error; the man it hits first (null: it missed).
    Agent* AimedShot(Agent& shooter, Agent& target);
    float AimError(const Agent& shooter, const Agent& target) const;
    void ThrowExplosive(Agent& shooter, Agent& target);
    /// Dum-dum and explosive bullets hit harder (Q.10, 0x4ab31c): x 1.5 / x 2 for guns of the bullet pools.
    static float ShotDamageFactor(const Agent& shooter);
    void UpdateProjectiles(float dt);
    /// `runOver`: by a car - that wins nobody for the driver's family (no hit to hire)
    void Damage(Agent& victim, float amount, Agent* attacker, bool runOver = false);
    void Kill(Agent& victim, Agent* killer);
    /// Enemies that hear a shot go after the shooter, even without seeing him.
    void AlertEnemies(const Agent& shooter, float radius);
    // the police (world_police.cpp)
    void UpdatePolice(Agent& cop, float dt);
    void UpdateCivilianTalk(Agent& agent);   // W.2d
    /// W.2d: what keeps him from talking (or from going on with it), null: nothing.
    const char* TalkBlocker(const Agent& agent) const;
    bool FreeToTalk(const Agent& agent) const { return !TalkBlocker(agent); }
    void UpdatePoliceChase(Agent& cop);
    void DecayWanted(float dt);
    /// A family's man attacked a civilian or a cop: the family's wanted level rises, the police answer.
    void ReportCrime(Agent& offender, Agent& victim, float wanted, bool hurt);
    void PoliceEngage(Agent& cop, Agent& offender);
    /// W.1b: a cop in a police station finds a family's man in it (0x4a1159) - true if he goes after him.
    bool PoliceStationCheck(Agent& cop);
    /// W.1b: the station's alarm (0x57d080): its free cops go after the man, at most every 30 s.
    void AlertStation(int station, Agent& man);
    /// Picks the variant of an animation that fits the agent: "_SITTING" behind cover, "_DETERIORATED"
    /// when wounded, falling back to the plain state.
    std::string AnimationVariant(const Agent& agent, const std::string& state, bool crouch) const;
    std::string AttackAnimation(const Agent& agent, bool crouch, bool reload) const;
    bool BehindCover(const Agent& agent, const Agent& target) const;
    /// The AI's wounded man runs to the best cover against the enemies around him; false if there is none.
    bool SeekCover(Agent& agent, float radius, int maxScore);
    void AppendWeaponDraw(Renderer& renderer, const Agent& agent);
    /// Milestone G.11: footprints and tyre tracks in the snow (Renderer::StampTrail) while snow lies.
    void StampTrails(Renderer& renderer);
    void TryEnterVehicle(Agent& agent);
    void UpdateCar(Car& car, float dt);
    void UpdateCarDamage(Car& car, float dt);
    /// A car that stands still is an obstacle in the walk grid (paths go around it); a moving one is not.
    void UpdateCarObstacle(Car& car, float dt);
    void UpdateCarSound(Car& car);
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
    // milestone T.6 (world_driving.cpp): the car as a body
    /// One frame of a car moving as a body (sub-steps of at most 1/120 s): the handling (Vehicle::Handle), then the
    /// city, the props, other cars and people.
    void DrivePhysics(Car& car, float throttle, float steer, bool brake, float dt);
    struct Contact {
        Vec3 point, normal;          // normal: out of what was hit, towards the car
        float depth = 0;
        Car* car = nullptr;          // another car
        StreetProp* prop = nullptr;  // a prop
    };
    /// The car at `pose` overlaps a wall, water or a building (the walk grid without its obstacles); props apart.
    bool CarHitsCity(const Vehicle& pose, Contact& contact) const;
    bool CarHitsProp(const Vehicle& pose, Contact& contact);
    /// Moves the car out of what its new pose overlaps (props it does not knock over, the city, cars) and bounces it;
    /// false when it is still wedged after every pass.
    bool ResolveContacts(Car& car, float wallBounce, float carBounce, bool& touched);
    /// The end of a crash's window: its noise, damage (to the other car too), sparks and shake.
    void FinishImpact(Car& car);
    bool CarHitsCar(const Car& car, const Vehicle& pose, Contact& contact);
    /// Bounces the car off a contact (`other` moves too: another car); returns the change of speed (m/s).
    float Bounce(Car& car, const Contact& contact, float restitution, Car* other);
    /// The noise, sparks, damage and shake of a crash of `force` m/s at `at`.
    void CrashEffects(Car& car, const Vec3& at, const Vec3& normal, float force, bool metal);
    /// People in the way: run over, pushed aside or the car stops against them; nobody is left inside its body.
    void CarMeetsPeople(Car& car);
    void KerbBumps(Car& car);
    /// Your men in a car shoot at enemies in reach (WorldTuning::driveBy).
    void UpdateDriveBy(Car& car, float dt);
    /// True if `point` lies in the strip the car is about to drive through.
    bool CarPathHits(const Car& car, bool reverse, const Vec3& point, float clearance) const;
    bool CarPathHitsCar(const Car& car, bool reverse, const Car& other) const;
    void StepAside(Agent& pedestrian, const Car& car);

    NavGrid mNav;
    const Level* mLevel = nullptr;   // for the office chairs (SitDown)
    CoverMap mCover;
    WorldTuning mTuning;
    std::deque<Agent> mAgents;
    uint32_t mFrame = 0;
    std::deque<Car> mCars;
    std::unordered_map<int, Agent*> mAgentById;   // deque elements keep their address
    std::unordered_map<int, Car*> mCarById;
    std::vector<BloodPool> mBlood;
    std::vector<HitNumber> mHitNumbers;
    std::vector<Shot> mShots;
    std::vector<Projectile> mProjectiles;
    std::vector<Blast> mBlasts;
    // milestone G.9: smoke, sparks and flames (game/world/particles.h)
    ParticleField mParticles;
    std::unordered_map<const VehicleType*, ParticleStyle> mExhaustStyles;   // from each car type's [Visual] Exhaust*
    struct RuinFire {
        Vec3 centre;
        float radius = 5, age = 0, due = 0;
    };
    std::vector<RuinFire> mRuinFires;   // a blown-up building burns 30 s and smokes 60 s (Reborn)
    void UpdateParticles(float dt);
    void EmitBlastParticles(const Vec3& at, float radius, bool building);
    std::vector<TimeBomb> mBombs;
    std::vector<Crate> mCrates;
    std::set<int> mNoAutoAttack;
    int mNextCrateId = 1;
    Random mCrateRandom{0x9d12};   // apart from mRandom: crates do not change the fights' dice
    Random mNewsRandom{0x4e57};    // the newspaper boys' shouts (apart from mRandom too)
    Random mTalkRandom{0x7a1c};    // W.2d: the civilians' talks (apart from mRandom too)
    int mNextBombId = 1;
    std::vector<GasCloud> mGas;
    int mHighlighted = 0;
    FamilyRelations mRelations;
    std::unordered_map<int, float> mWanted;   // family -> wanted level
    Speech mSpeech;
    Vec3 mListener;
    float mFullDetail = 0;
    uint32_t mFarStride = 1;   // this frame: how many frames a far man's step is long (a power of two)
    bool LivesCoarsely(const Agent& a) const;
    bool LivesCoarsely(const Car& car) const;
    struct LaterLine {
        int speakerId, event;
        float at;
        bool forPlayer;
    };
    std::vector<LaterLine> mLaterLines;   // SayAfter
    struct NewsItem {
        int priority, event;
        float expires;
    };
    struct NewsBoy {
        int agentId;
        float lastShout;
    };
    std::vector<NewsItem> mNews;
    std::vector<NewsBoy> mNewsBoys;
    int mCopsKilled = 0;                  // the sixth brings the FBI into the papers (0x57cfe0, per station there)
    std::unordered_map<int, float> mStationAlarmAt;   // W.1b: station -> mClock of its last alarm (0x57d080)
    void UpdateNews(float dt);
    std::vector<int16_t> mBuildingTiles;   // Q.6: per 5 m tile, the building on it (-1: none)
    int BuildingTileAt(float x, float z) const;   // the building on the 5 m tile at x, z (-1: none)
    int mTilesX = 0, mTilesZ = 0;
    float mClock = 0;                         // seconds since Init (speech intervals)
    static constexpr float kBattleSeconds = 6.f;   // 0x4f6c45: 6000 ms
    float mPlayerFightAt = -1000.f;           // mClock when one of your men last attacked or was hurt
    SpatialGrid mGrid;
    struct Seat {
        int agentId;
        Vec3 position;
    };
    std::vector<Seat> mSeats;             // the obstacles of World::SitDown
    std::vector<Vec3> mDriversToSpawn;    // car thieves' victims, spawned after the agents' update (deque safety)
    StreetProps mProps;                   // milestone T.6
    float mShake = 0;
    void UpdateGas(float dt);
    int mNextId = 1;
    Random mRandom;
};

}  // namespace reborn
