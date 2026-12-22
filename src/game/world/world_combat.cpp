// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/world/world_combat.cpp - The fighting part of World (see world.h for the overview)
// =====================================================================================================
//  One attack = one play of the weapon's attack animation (character.ini [SHOOTHANDGUN], [ATTACK] ...).
//  At every entry of the state's "attackframes" one shot is fired:
//
//      guns       the bullet flies at the target, off by up to
//                   distance x weapon Accuracy x character AccuracyN x 0.0001 in x and z (0x4aaf60 -> 0x4ab520,
//                   evenly spread; both values are an error, lower is better), and hits the first man within
//                   kBodyRadius of its line (Map::TestLineOfFire) - the target, a bystander or nobody.
//                   Walls and furniture on the line stop it. Reborn: no friendly fire.
//      cover      behind furniture, or where the map's seek-cover data (game/navigation/cover_map.h) covers 8 of 15 or more
//                 towards the enemy, a man crouches. The AI steps into cover when a fight starts; its wounded
//                 run for cover and heal there.
//                 A crouching shooter's error is x SittingAccuracyMultiplier %, at a guard post x
//                 FortifyingAccuracyMultiplier % (general.ini [Balancing], 0x4ab3a6).
//      melee      hit chance = weapon Accuracy % x 100 / character AccuracyN, x 0.5 behind furniture
//      damage     = weapon Damage x target ArmorN % x WorldTuning::damageScale; a family's man also takes only
//                 StandingArmor % (crouching: SittingArmor %) of it, at a guard post x FortifyingArmor % (0x4aa910)
//
//  After "Cycles" shots the magazine is empty and the "<state>_RELOAD" animation plays.
//  Stun weapons (WeaponType HIT_PARALYZE: the Bouncer's fists and bats) also paralyze the victim for 1 s per
//  hit, sprays for 5 s and poison for 15 s (0x4ab520): he stands still under spinning stars and cannot fight,
//  so a Bouncer keeps a man busy while the others shoot him. Reborn balance (T.5, balance.h): shorter sprays and
//  poison, and no new stun while he is stunned or for as long again after it (at most 3 s).
//
//  The secondary attack and stealth (milestone 9D.8, family commands 0x1D / 0x1C, the function bar's F4):
//      Mario, Sonny, the Bomber   DYNAMITE        Angelo, Romano   GASGRENADE        ninjas   NINJASAI
//  (vfunc +0x4c gives the secondary weapon while Character+0x241 is set). A man with StealthN > 0 - the Bomber,
//  Thief, Assassin, Infiltrator, Fake cop, and ninjas only with the sai, who then walk (0x4a3fd0 / 0x4a3ca0) -
//  hides (Character+0x218, 0x4ca6c0) as soon as no man of a hostile family sees him. Hidden, he is not attacked:
//  a searching man (0x4cc3d0) finds him only with his RevealStealthN, chance reveal / (stealth + reveal) a look
//  (Bouncers and Goons have it; the Bouncer says what he found, speech 41-44). Shooting or being hit shows him.
// =====================================================================================================
#include "audio/audio.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/characters/character_levels.h"
#include "game/characters/character_library.h"
#include "game/city/level.h"
#include "game/characters/weapons.h"
#include "game/world/balance.h"
#include "game/world/world.h"
#include "render/renderer.h"

#include <algorithm>
#include <cmath>

namespace reborn {

namespace {

const char* const kDieSounds[] = {"data/sound/attack/die1.wav", "data/sound/attack/die2.wav", "data/sound/attack/die3.wav"};
// a bullet that hits a wall (gangland.exe 0x68bf68 ...: data/sound/fx/Ricochet1-8.wav; Reborn picks one by where it hits)
constexpr int kRicochets = 8;
const char* const kBombTickSound = "data/sound/fx/bomb_tik.wav";
const char* const kMoneyBagModel = "data/models/general/items/briefcase/briefcase.mmo";   // 0x689aa0
constexpr float kBombMinDistance = 30.f;   // 0x4edd40: explosion.wav and bomb_tik.wav at full volume within 30 m
constexpr float kMuzzleFlashSeconds = 0.07f;
constexpr float kScareRadius = 20.f;          // the original's alarm for a gunshot: 20 m (W.2c)
constexpr float kMeleeScareRadius = 10.f;     // ... for a melee attack: 10 m
constexpr float kBlastScareFactor = 5.f;      // ... for an explosion: the weapon's blast radius x 5
constexpr float kBlastPushSpeed = 3.f;        // 0x66ea08: a blast throws the survivors back this fast ...
constexpr float kBlastPushSeconds = 0.4f;     // ... Reborn: for this long (the original's duration is not known yet)
constexpr float kHearingRadius = 20.f;        // enemies this close to gunfire come looking
constexpr float kMaxEngageDistance = 40.f;    // nobody starts a fight further away than this
constexpr float kWantedShotAtCivilian = 20.f;    // world_police.cpp
constexpr float kWantedHurtCivilian = 1000.f;
constexpr float kBodyRadius = 0.4f;
constexpr float kCrouchCover = 8.f;            // seek-cover value (0-15) at which a man ducks
constexpr float kStepToCover = 6.f;            // 0x5a0070: cover sought when a fight starts (metres)
constexpr float kThreatRadius = 15.f;          // 3 tiles: the enemies a wounded man takes cover from           // a bullet passing this close to somebody hits him

float CharacterYawFor(float dx, float dz) { return std::atan2(-dx, -dz); }

}  // namespace

bool Agent::Wounded() const {
    return type && health < maxHealth * type->Stats().woundedBelow / 100.f;
}

// ------------------------------------------------------------------------------------------ setup

void World::GiveWeapon(Agent& agent, const std::string& weaponId) {
    agent.weapon = weaponId.empty() ? nullptr : GetWeapons().Get(weaponId);
    agent.ammo = agent.weapon ? agent.weapon->magazine : 0;
    agent.reloading = false;
    agent.outOfAmmo = false;
    agent.secondary = false;
    agent.primaryWeapon.clear();
}

const char* World::SecondaryWeapon(const CharacterType* type) {
    if (!type) return nullptr;
    const std::string id = ToUpper(type->Id());
    if (id == "MARIO" || id == "MARIO_1" || id == "MARIO_2" || id == "HERO" || id == "HERO_1" || id == "HERO_2" ||
        id == "SONNY" || id == "BOMBER")
        return "DYNAMITE";
    if (id == "ANGELO" || id == "ROMANO") return "GASGRENADE";
    if (id == "NINJA" || id == "SUPERNINJA") return "NINJASAI";
    return nullptr;
}

bool World::SetSecondary(Agent& a, bool on) {
    // 0x4ad9b0: the weapon changes, a new magazine; the thrown weapons come from the family's stock at the first throw
    const char* second = SecondaryWeapon(a.type);
    if (!second || !a.alive || a.secondary == on) return false;
    if (on) {
        const WeaponDef* weapon = GetWeapons().Get(second);
        if (!weapon) return false;
        a.primaryWeapon = a.weapon ? a.weapon->id : std::string();
        a.primaryAmmo = a.ammo;
        a.weapon = weapon;
        a.ammo = weapon->NeedsAmmo() ? 0 : weapon->magazine;
    } else {
        a.weapon = a.primaryWeapon.empty() ? nullptr : GetWeapons().Get(a.primaryWeapon);
        a.ammo = a.weapon ? std::clamp(a.primaryAmmo, 0, a.weapon->magazine) : 0;
        a.primaryWeapon.clear();
    }
    a.secondary = on;
    a.reloading = a.outOfAmmo = a.oneShotPlaying = false;
    a.nextAttackTime = 0;
    if (Sneaks(a)) a.running = false;
    if (Stealth(a) <= 0) a.hidden = false;
    return true;
}

int World::Stealth(const Agent& a) const {
    if (!a.type) return 0;
    const int stealth = levels::Stealth(a);
    if (stealth <= 0) return 0;
    const std::string id = ToUpper(a.type->Id());
    if ((id == "NINJA" || id == "SUPERNINJA") && !a.secondary) return 0;
    return stealth;
}

bool World::Sneaks(const Agent& a) const {
    if (!a.secondary || !a.type) return false;
    const std::string id = ToUpper(a.type->Id());
    return id == "NINJA" || id == "SUPERNINJA";
}

bool World::OpenBuilding(const LevelBuilding& building) {
    return mNav.OpenBuilding(building);
}

void World::ArmWithFists(Agent& a) {
    // a man with weapon NONE fights with his fists where his character has the HANDS state (character.ini: HANDS
    // weapon = FIST, e.g. hero_0_punch.vta; the HUD's weapon tooltip shows "Fist") - civilians stay unarmed
    if (a.weapon || a.team == Team::Civilian || !a.Look()->HasAnimation("hands")) return;
    if (const WeaponDef* fist = GetWeapons().Get("FIST")) {
        a.weapon = fist;
        a.ammo = fist->magazine;
        LogInfo("%s fights with his fists", a.name.c_str());
    }
}

void World::Attack(Agent& attacker, Agent& target, bool ordered) {
    ArmWithFists(attacker);
    if (!attacker.alive || !target.alive || &attacker == &target || !attacker.Armed()) return;
    attacker.targetId = target.id;
    attacker.orderedAttack = ordered;
    EndTalk(target, "attacked");   // W.2d: his partner walks on
    attacker.healing = false;
    attacker.boardingVehicleId = 0;
    attacker.seekingCover = attacker.healInCover = false;
}

bool World::TakeCover(Agent& a, bool heal) {
    if (!a.alive || a.InVehicle() || !mCover.Loaded() || !SeekCover(a, CoverMap::kSearchRadius, 15)) return false;
    a.seekingCover = true;
    a.healInCover = heal;
    return true;
}

bool World::AreEnemies(const Agent& a, const Agent& b) const {
    // families at war (game/families/family_relations.h): rival families fight each other too
    return mRelations.Hostile(FamilyRelations::CombatFamily(a), FamilyRelations::CombatFamily(b));
}

// ------------------------------------------------------------------------------------------ animation choice

std::string World::AnimationVariant(const Agent& agent, const std::string& state, bool crouch) const {
    const std::string base = ToLower(state);
    const std::string sitting = crouch ? "_sitting" : "";
    const std::string wounded = agent.Wounded() ? "_deteriorated" : "";
    for (const std::string& name : {base + sitting + wounded, base + sitting, base + wounded})
        if (agent.Look()->HasAnimation(name)) return name;
    return base;
}

std::string World::AttackAnimation(const Agent& agent, bool crouch, bool reload) const {
    // the weapon names its state (SHOOTHANDGUN ...); generic characters only have ATTACK
    std::string state = ToLower(agent.weapon->attackState);
    if (!agent.Look()->HasAnimation(state)) {
        state = agent.Look()->HasAnimation("attack") ? "attack" : "hands";
        // a boss in another boss's look only has that one's own shooting (RUSSIANBOSS: SHOOTSHOTGUN)
        if (!agent.Look()->HasAnimation(state))
            for (const char* own : {"shoot2handgun", "shoothandgun", "shootmachinegun", "shootshotgun"})
                if (agent.Look()->HasAnimation(own)) {
                    state = own;
                    break;
                }
    }
    return AnimationVariant(agent, reload ? state + "_reload" : state, crouch);
}

bool World::BehindCover(const Agent& agent, const Agent& target) const {
    // furniture right between us and the target: we can duck behind it
    Vec3 toTarget = target.position - agent.position;
    toTarget.y = 0;
    const float length = Length(toTarget);
    if (length < 2.f) return false;
    // the map's seek-cover data: good cover towards him (8 of 15 and more)
    if (mCover.CoverAgainst(agent.position, target.position) >= kCrouchCover) return true;
    const Vec3 probe = agent.position + toTarget * (0.9f / length);
    return !mNav.WalkableAt(probe);
}

bool World::SeekCover(Agent& a, float radius, int maxScore) {
    // the threats: his enemies within three tiles (0x51eac0), else whoever he fights
    std::vector<Vec3> threats;
    mGrid.ForEachNear(a.position.x, a.position.z, kThreatRadius, [&](Agent& other) {
        if (other.alive && !other.InVehicle() && AreEnemies(a, other) &&
            DistanceXZ(a.position, other.position) <= kThreatRadius)
            threats.push_back(other.position);
    });
    if (threats.empty())
        if (const Agent* target = a.targetId ? FindAgent(a.targetId) : nullptr) threats.push_back(target->position);
    Vec3 spot;
    if (!mCover.FindCover(a.position, threats, mNav, spot, radius, maxScore) || DistanceXZ(spot, a.position) < 1.f)
        return false;
    LogInfo("%s runs for cover (%.0f m)%s", a.name.c_str(), DistanceXZ(spot, a.position), a.Wounded() ? ", wounded" : "");
    a.oneShotPlaying = false;
    a.reloading = false;
    MoveTo(a, spot, true);
    return true;
}

// ------------------------------------------------------------------------------------------ update

void World::UpdateStealth(Agent& a) {
    if (Stealth(a) <= 0) {
        a.hidden = false;
        return;
    }
    if (a.hidden) return;   // once hidden he stays so until he acts, is hit or is found
    // 0x4ca6c0: he slips out of sight when no man of a hostile family sees where he stands
    bool seen = false;
    mGrid.ForEachNear(a.position.x, a.position.z, kMaxEngageDistance, [&](Agent& o) {
        if (seen || !o.alive || o.removed || o.InVehicle() || !o.Fights() || !AreEnemies(a, o)) return;
        const float range = std::min(o.type->Stats().visualRange, kMaxEngageDistance);
        if (DistanceXZ(o.position, a.position) <= range && mNav.LineOfSight(o.position, a.position)) seen = true;
    });
    if (!seen) {
        a.hidden = true;
        Say(a, speech::kSlipsBy);   // the infiltrator hides (48, 0x48c95b)
        LogInfo("%s hides", a.name.c_str());
    }
}

bool World::SpotsHidden(const Agent& looker, Agent& h) {
    // 0x4cc3d0: every look a chance of reveal / (stealth + reveal); without RevealStealth he is never found
    const int reveal = levels::RevealStealth(looker);
    if (reveal <= 0) return false;
    const float stealth = (float)std::max(1, Stealth(h));
    if (mRandom.Next01() >= (float)reveal / (stealth + (float)reveal)) return false;
    h.hidden = false;
    const std::string type = ToUpper(h.type->Id());
    const int line = type == "BOMBER" ? 43 : type == "THIEF" ? 44 : type == "INFILTRATOR" ? 41 : type == "NINJA" ? 42 : 0;
    if (line) Say(looker, line);
    LogInfo("%s finds %s, who was hidden", looker.name.c_str(), h.name.c_str());
    return true;
}

Agent* World::FindVisibleEnemy(const Agent& agent) {
    const float sight = std::min(agent.type->Stats().visualRange, kMaxEngageDistance);
    // player units only answer within their weapon's range; the enemy comes looking for a fight (T.8: and your men
    // who are not Normal: a defensive one only for those near his post or in his weapon's reach)
    const bool looks = agent.team == Team::Enemy || agent.stance != AgentStance::Normal;
    const float reach = looks ? sight : std::min(sight, agent.weapon->range);
    const bool leashed = agent.stance == AgentStance::Defensive && agent.hasStancePost && !agent.patrolling;
    Agent* best = nullptr;
    float bestDistance = reach;
    mGrid.ForEachNear(agent.position.x, agent.position.z, reach, [&](Agent& other) {
        if (!other.alive || !AreEnemies(agent, other)) return;
        if (other.InVehicle() && (agent.team != Team::Enemy || other.team != Team::Player)) return;   // they shoot at your cars
        const float d = DistanceXZ(agent.position, other.position);
        if (leashed && d > agent.weapon->range && DistanceXZ(other.position, agent.stancePost) > kDefendLeash) return;
        if (d < bestDistance && mNav.LineOfSight(agent.position, other.position)) {
            if (other.hidden && !SpotsHidden(agent, other)) return;
            bestDistance = d;
            best = &other;
        }
    });
    return best;
}

void World::UpdateCombat(Agent& a, float dt) {
    a.muzzleFlash = std::max(0.f, a.muzzleFlash - dt);
    if (!a.weapon && a.Fights() && ((mFrame ^ (uint32_t)a.id) & 31u) == 0) ArmWithFists(a);
    if (!a.Armed() || a.InVehicle() || !a.Fights()) return;
    if (a.healing) return;   // busy with the medikit (an attack order ends it)
    if (a.Paralyzed()) {   // stunned: the attack in progress is lost, the target is kept for later
        a.oneShotPlaying = false;
        a.reloading = false;
        return;
    }

    // an empty magazine and nothing left in the family's stock: no fighting until ammunition arrives
    if (a.outOfAmmo && a.weapon->magazine > 0 && a.ammo <= 0) {
        a.targetId = 0;
        a.orderedAttack = false;
        return;
    }
    // the AI and cover (0x59fdc0 / 0x5a0070): when a fight starts he steps into cover close by; wounded, he runs
    // to the best cover within 30 m and heals there with a medikit. No shooting on the way.
    if (a.seekingCover) {
        if (a.IsMoving()) return;
        a.seekingCover = false;
        if (a.healInCover) {
            a.healInCover = false;
            if (StartHealing(a)) {
                a.healUntil = a.maxHealth * a.type->Stats().woundedBelow / 100.f + 1.f;
                LogInfo("%s heals in cover", a.name.c_str());
                return;
            }
        }
    }
    if (a.team == Team::Enemy && a.targetId && mCover.Loaded()) {
        if (!a.tookCover && a.Wounded()) {
            a.tookCover = true;   // again after he healed up (the original repeats while the family has medikits)
            if (TakeCover(a, true)) return;
        } else if (!a.steppedToCover) {
            a.steppedToCover = true;
            if (SeekCover(a, kStepToCover, 14)) {
                a.seekingCover = true;
                return;
            }
        }
    }
    Agent* target = a.targetId ? FindAgent(a.targetId) : nullptr;
    // a man who got into a car: the enemy (and an ordered attack) shoots at the car (polish milestone)
    const bool carTarget = target && target->InVehicle() && (a.team == Team::Enemy || a.orderedAttack) && !a.weapon->IsMelee() &&
                           FindCar(target->vehicleId) && !FindCar(target->vehicleId)->wrecked;
    if (target && (!target->alive || target->removed || (target->InVehicle() && !carTarget) || (target->hidden && !a.orderedAttack))) {
        target = nullptr;
        a.targetId = 0;
        a.orderedAttack = false;
    }
    // look for somebody to fight (player units only when they are not walking somewhere)
    // (every 4th frame per man, staggered by his id: hundreds of idle men do not all search each frame)
    if (!target && !a.holdFire && (a.team == Team::Enemy || !a.IsMoving()) && ((mFrame ^ (uint32_t)a.id) & 3u) == 0 &&
        (mNoAutoAttack.empty() || AutoAttack(FamilyRelations::CombatFamily(a)))) {
        target = FindVisibleEnemy(a);
        if (target) {
            a.targetId = target->id;
            // a bouncer who picks out your capo / one of your leaders calls it (91 / 92; only bouncers have lines)
            if (target->team == Team::Player) {
                const std::string type = ToUpper(target->type->Id());
                if (target->maxXp > 0) Say(a, speech::kTheirBoss, true);
                else if (type == "LAWYER" || type == "SEDUCTRESS" || type == "FAMILYHENCHMAN") Say(a, speech::kTheirLeader, true);
            }
        }
    }
    if (!target) return;

    const float distance = DistanceXZ(a.position, target->position);
    bool canHit = distance <= a.weapon->range && mNav.LineOfSight(a.position, target->position);
    if (!canHit && a.orderedAttack) {
        // on the way to the ordered target: whoever is in the way and in reach gets shot first
        // (the order is kept: a.targetId stays, the walk goes on when he is down)
        if (Agent* blocker = FindVisibleEnemy(a)) {
            target = blocker;
            canHit = true;
        }
    }
    if (!canHit) {
        if (a.sitting && !a.orderedAttack) {   // crouching: he stays where he is and waits for a target in reach
            a.targetId = 0;
            return;
        }
        // T.2: a guard you posted goes for attackers near his building, never further than the leash
        const bool nearPost = a.guardOf >= 0 && a.patrolling && DistanceXZ(target->position, a.patrolA) <= kGuardLeash;
        // T.8: an aggressive man goes after whoever he fights; a defensive one after those near where he was put
        const bool defends = a.stance == AgentStance::Defensive && !a.patrolling && a.hasStancePost &&
                             DistanceXZ(target->position, a.stancePost) <= kDefendLeash;
        const bool chases = (a.stance == AgentStance::Aggressive && !a.patrolling) || defends;
        if (a.orderedAttack || a.team == Team::Enemy || nearPost || chases) {
            // close in (a new way at most every 0.5 s, 1 s after finding none: hundreds of men fighting must not
            // search paths every frame); a guard or a patrol goes back to it after the fight
            if (!a.IsMoving() && !a.oneShotPlaying && mClock >= a.nextCloseIn) {
                const bool leftPost = a.leftPost || defends;
                if (defends && !a.leftPost && !a.orderedAttack)
                    LogInfo("%s leaves his post for %s (defensive)", a.name.c_str(), target->name.c_str());
                // a cop who lost sight of his man goes to where he last saw him (World::UpdatePoliceChase)
                const bool blind = a.police && a.chaseId == target->id && !a.chaseSees;
                MoveKeepingOrder(a, blind ? a.chaseSpot : target->position, true);
                a.leftPost = leftPost && !a.orderedAttack;   // he goes back after the fight (World::UpdateStance)
                a.nextCloseIn = mClock + (a.path.empty() ? 1.f : 0.5f);
            }
            a.targetId = target->id;   // MoveTo keeps the target
        } else {
            a.targetId = 0;   // lost sight of it
            if ((a.guardOf >= 0 && a.patrolling) || a.leftPost) {   // past the leash: back to his post (UpdatePatrol,
                if (a.IsMoving()) {                                    // T.8 UpdateStance)
                    a.path.clear();
                    a.pathIndex = 0;
                }
            }
        }
        return;
    }

    // in range: stand still, turn towards the target and shoot
    if (a.IsMoving()) {
        a.path.clear();
        a.pathIndex = 0;
    }
    const float wantedYaw = CharacterYawFor(target->position.x - a.position.x, target->position.z - a.position.z);
    a.yaw += AngleDifference(a.yaw, wantedYaw) * std::min(1.f, dt * 12.f);

    if (a.oneShotPlaying) {
        // an attack or reload is running: fire at its attack frames
        if (a.reloading) return;
        const CharacterAnimation* anim = a.Look()->FindAnimation(a.animation);
        const std::vector<float> fallback = {0.f};
        const std::vector<float>& times = anim && !anim->attackTimes.empty() ? anim->attackTimes : fallback;
        while (a.nextAttackTime < times.size() && a.animationTime >= times[a.nextAttackTime]) {
            ++a.nextAttackTime;
            if (a.weapon->magazine > 0 && a.ammo <= 0) break;
            FireShot(a, *target);
        }
        return;
    }

    // start the next action: reload an empty magazine, otherwise attack again
    const bool crouch = a.sitting || BehindCover(a, *target);
    if (a.weapon->magazine > 0 && a.ammo <= 0) {
        const int rounds = onReload ? std::clamp(onReload(a, *a.weapon), 0, a.weapon->magazine) : a.weapon->magazine;
        if (rounds <= 0) {   // nothing left in the family's stock: stop fighting
            if (!a.outOfAmmo && a.team == Team::Player) BossSays(speech::kNoAmmo);
            a.outOfAmmo = true;
            a.targetId = 0;
            a.orderedAttack = false;
            return;
        }
        a.outOfAmmo = false;
        PlayOnce(a, AttackAnimation(a, crouch, true));
        a.reloading = true;
        a.ammo = rounds;
    } else {
        PlayOnce(a, AttackAnimation(a, crouch, false));
        a.reloading = false;
        a.nextAttackTime = 0;
    }
}

float World::ShotDamageFactor(const Agent& shooter) {
    return shooter.weapon && shooter.weapon->UsesBulletType() ? WeaponDef::BulletDamageFactor(shooter.bulletPool) : 1.f;
}

void World::FireShot(Agent& shooter, Agent& target) {
    const WeaponDef& weapon = *shooter.weapon;
    if (weapon.magazine > 0) --shooter.ammo;
    shooter.hidden = false;   // 0x4ca5a0: an attack shows him
    if (shooter.team == Team::Player) mPlayerFightAt = mClock;   // 0x4ab1bf: attacking, the battle music
    shooter.muzzleFlash = kMuzzleFlashSeconds;
    // the weapon's [Sound] File at the shooter (type 1, not started 20 m from the view; 0.1 s apart)
    // Reborn balance (T.5): your own men's shots are heard at full volume further off (4 m), so your fire is heard
    // over the enemy's
    const float soundReach = GetBalance().reborn && shooter.team == Team::Player ? 4.f : 1.f;
    if (!weapon.sound.empty()) PlaySoundAt(weapon.sound, shooter.position, SoundKind::Attack, soundReach);
    Say(shooter, speech::kTaunt);
    // the original's alarm round the attacker (W.2c): a gunshot 20 m, a melee attack 10 m
    ScareCivilians(shooter.position, weapon.IsMelee() ? kMeleeScareRadius : kScareRadius);
    if (!weapon.IsMelee()) AlertEnemies(shooter, kHearingRadius);

    // shooting at a civilian or a cop: the shooter's family is wanted a little more (0x49c380 / 0x49fae0);
    // a store manager's muscle is no case for the police (the hoodlum's own handlers, 0x493700)
    if (target.team == Team::Civilian && !target.Muscle()) ReportCrime(shooter, target, kWantedShotAtCivilian, false);
    if (weapon.IsExplosive()) {   // thrown or fired: it explodes where it lands (World::UpdateProjectiles)
        ThrowExplosive(shooter, target);
        return;
    }
    if (weapon.IsGasGrenade()) {   // it lands at the target and lets the gas out: no hit roll, no damage
        AddGasCloud(target.position);
        return;
    }
    if (target.InVehicle()) {   // the shot hits the car (most of them: it is big)
        if (Car* car = FindCar(target.vehicleId)) {
            const float chance = std::clamp(1.f - AimError(shooter, target) / 6.f, 0.3f, 0.95f);
            if (mRandom.Chance(chance))
                DamageCar(*car, weapon.damage * ShotDamageFactor(shooter) * levels::DamageFactor(shooter) * GetBalance().DamageFactor(weapon.type.c_str(), weapon.id.c_str()), &shooter);
        }
        return;
    }
    Agent* victim = &target;
    if (weapon.IsMelee()) {
        // a punch or a swing either reaches or it does not (the original's HIT weapons have no bullet)
        float chance = weapon.accuracy / 100.f * 100.f / std::max(10.f, levels::Accuracy(shooter));
        if (BehindCover(target, shooter)) chance *= 0.5f;
        if (!mRandom.Chance(std::clamp(chance, 0.05f, 0.95f))) return;
    } else {
        victim = AimedShot(shooter, target);
        if (!victim) return;
    }
    // Reborn balance (T.5): guns hit harder (balance.h)
    Damage(*victim, weapon.damage * ShotDamageFactor(shooter) * levels::DamageFactor(shooter) * GetBalance().DamageFactor(weapon.type.c_str(), weapon.id.c_str()), &shooter);
    // stun weapons and sprays paralyze (the original sets miParalyzeUntilTime = now + time, keeps the longer one,
    // so every hit starts the time again: a pepper spray keeps a man down for good). Reborn balance (T.5): a hit
    // while he is stunned, or as long again after it (at most Immunity), does not stun him (balance.h).
    const BalanceRules& rules = GetBalance();
    if (const float stun = rules.StunSeconds(weapon.type.c_str()); stun > 0 && victim->alive) {
        const bool lockedOut = rules.reborn && (victim->Paralyzed() || victim->stunImmune > 0);
        if (!lockedOut) {
            victim->paralyzed = std::max(victim->paralyzed, stun);
            victim->stunLength = victim->paralyzed;
            victim->oneShotPlaying = false;
        }
    }
}

float World::AimError(const Agent& shooter, const Agent& target) const {
    float error = DistanceXZ(shooter.position, target.position) * shooter.weapon->accuracy * levels::Accuracy(shooter) * 0.0001f;
    // crouching behind cover or at a guard post he aims better (general.ini [Balancing], 0x4ab3a6 / 0x4ab3c4)
    if (shooter.sitting || BehindCover(shooter, target)) error *= Balancing().sittingAccuracy / 100.f;
    if (shooter.guarding) error *= Balancing().fortifyingAccuracy / 100.f;
    // milestone T.6: out of a moving car (a drive-by) he aims worse, the faster it goes the worse (x 1.7 at 9 m/s)
    if (shooter.InVehicle())
        if (const Car* car = mCarById.count(shooter.vehicleId) ? mCarById.at(shooter.vehicleId) : nullptr)
            error *= 1.f + 0.08f * std::fabs(car->vehicle.speed);
    return error;
}

void World::ThrowExplosive(Agent& shooter, Agent& target) {
    // 0x4e56e0 / 0x4e2390: it flies at a point beside the target (the same spread as a bullet's) and lands there
    const WeaponDef& weapon = *shooter.weapon;
    const float error = AimError(shooter, target);
    Vec3 to = target.position;
    to.x += (mRandom.Next01() - 0.5f) * 2.f * error;
    to.z += (mRandom.Next01() - 0.5f) * 2.f * error;
    // it flies over furniture, not through walls: a throw that strays behind one lands at the target
    if (!mNav.LineOfSight(shooter.position, to)) to = target.position;
    Projectile p;
    p.from = shooter.position;
    p.to = Vec3(to.x, shooter.position.y, to.z);
    p.flight = DistanceXZ(p.from, p.to) * weapon.FlightSecondsPerMetre();
    if (weapon.type != "BAZOOKA") p.flight = std::min(p.flight, 1.5f + 0.5f * mRandom.Next01());   // the fuse
    p.flight = std::max(0.15f, p.flight);
    p.throwerId = shooter.id;
    p.weapon = &weapon;
    mProjectiles.push_back(p);
    if (weapon.type == "BAZOOKA") Say(shooter, speech::kBazookaFired);   // "Badaboom!!" (54)
}

void World::UpdateProjectiles(float dt) {
    for (Blast& b : mBlasts) b.age += dt;
    mBlasts.erase(std::remove_if(mBlasts.begin(), mBlasts.end(), [](const Blast& b) { return b.age > (b.building ? 2.4f : 0.6f); }),
                  mBlasts.end());
    // crates lie for 30 s (the item's time stamp, 0x487630)
    for (Crate& c : mCrates) c.left -= dt;
    mCrates.erase(std::remove_if(mCrates.begin(), mCrates.end(), [](const Crate& c) { return c.left <= 0; }), mCrates.end());
    // time bombs tick (a tick a second, bomb_tik.wav) and go off
    std::vector<TimeBomb> goneOff;
    for (TimeBomb& b : mBombs) {
        b.left -= dt;
        b.nextTick -= dt;
        if (b.nextTick <= 0 && b.left > 0) {
            b.nextTick += 1.f;
            PlaySoundAt(kBombTickSound, b.position, SoundKind::Attack, kBombMinDistance);
        }
        if (b.left <= 0) goneOff.push_back(b);
    }
    mBombs.erase(std::remove_if(mBombs.begin(), mBombs.end(), [](const TimeBomb& b) { return b.left <= 0; }), mBombs.end());
    for (const TimeBomb& b : goneOff) {
        LogInfo("time bomb %d goes off at %.0f,%.0f", b.id, b.position.x, b.position.z);
        if (onBombExplodes) onBombExplodes(b);
        else BuildingExplosion(b.position, 6.f);
    }
    std::vector<Projectile> landed;
    for (Projectile& p : mProjectiles) {
        p.age += dt;
        if (p.age >= p.flight) landed.push_back(p);
    }
    mProjectiles.erase(std::remove_if(mProjectiles.begin(), mProjectiles.end(), [](const Projectile& p) { return p.age >= p.flight; }),
                       mProjectiles.end());
    for (const Projectile& p : landed) Explode(p.to, *p.weapon, FindAgent(p.throwerId));
}

World::TimeBomb& World::PlaceTimeBomb(const Vec3& position, float seconds, const Agent* planter, int family, int business) {
    TimeBomb b;
    b.id = mNextBombId++;
    b.position = position;
    b.left = seconds;
    b.planterId = planter ? planter->id : 0;
    b.family = family;
    b.business = business;
    mBombs.push_back(b);
    // the first tick at once (the constructor plays bomb_tik.wav)
    PlaySoundAt(kBombTickSound, position, SoundKind::Attack, kBombMinDistance);
    mBombs.back().nextTick = 1.f;
    return mBombs.back();
}

World::TimeBomb* World::FindBomb(int id) {
    for (TimeBomb& b : mBombs)
        if (b.id == id) return &b;
    return nullptr;
}

World::TimeBomb* World::BombAt(const Vec3& point, float radius) {
    TimeBomb* best = nullptr;
    for (TimeBomb& b : mBombs)
        if (const float d = DistanceXZ(point, b.position); d < radius) {
            radius = d;
            best = &b;
        }
    return best;
}

void World::RemoveBomb(int id) {
    mBombs.erase(std::remove_if(mBombs.begin(), mBombs.end(), [&](const TimeBomb& b) { return b.id == id; }), mBombs.end());
}

void World::BuildingExplosion(const Vec3& centre, float size) {
    Blast blast;
    blast.position = centre;
    blast.radius = size;
    blast.building = true;
    mBlasts.push_back(blast);
    EmitBlastParticles(centre, size, true);
    // 0x4ece80 / 0x4ea750: heard everywhere (no 20 m limit); the explosion at full volume within 30 m
    PlaySoundAt("data/sound/fx/explosion.wav", centre, SoundKind::Attack, kBombMinDistance, false);
    PlaySoundAt("data/sound/fx/building_collapse.wav", centre, SoundKind::Attack, 1.f, false);
    ScareCivilians(centre, kScareRadius * 2.f);   // Reborn's 40 m (no counterpart found in the original)
}

void World::Explode(const Vec3& at, const WeaponDef& weapon, Agent* thrower) {
    const float radius = weapon.BlastRadius(), damage = weapon.BlastDamage();
    LogInfo("%s explodes at %.0f,%.0f", weapon.id.c_str(), at.x, at.z);
    mBlasts.push_back({at, radius, 0.f});
    EmitBlastParticles(at, radius, false);
    // the thrown ones: grenade.wav (0x4e5820), the rocket: bazooka_explo.wav
    PlaySoundAt(weapon.type == "BAZOOKA" ? "data/sound/fx/bazooka_explo.wav" : "data/sound/fx/grenade.wav", at,
                SoundKind::Attack);
    // the original's alarm for an explosion: its blast radius x 5 (Reborn: at least a gunshot's 20 m)
    ScareCivilians(at, std::max(kScareRadius, radius * kBlastScareFactor));
    if (thrower && thrower->alive) AlertEnemies(*thrower, kHearingRadius);
    for (Car& car : mCars)   // cars in the blast
        if (const float d = DistanceXZ(at, car.vehicle.position); d < radius + 1.f)
            DamageCar(car, (radius + 1.f - d) * damage / radius * 2.f, thrower);
    // who is hit: within the radius, not behind a wall (the original: in the same building or both outside)
    std::vector<std::pair<int, float>> hit;
    mGrid.ForEachNear(at.x, at.z, radius, [&](Agent& v) {
        if (!v.alive || v.removed || v.InVehicle()) return;
        const float d = DistanceXZ(at, v.position);
        if (d >= radius || !mNav.LineOfSight(at, v.position)) return;
        hit.push_back({v.id, (radius - d) * damage / radius});
    });
    for (const auto& [id, amount] : hit) {
        Agent* v = FindAgent(id);
        if (!v || !v->alive) continue;
        // his own family and its friends are hurt as well, but it is not held against the thrower (0x4e1c70)
        const bool friendly = thrower && (v == thrower || (!AreEnemies(*thrower, *v) && v->team != Team::Civilian));
        Damage(*v, amount, friendly ? nullptr : thrower);
        // the survivors are thrown back: 3 m/s away from the centre (0x4e1c70, Character +0x1C / +0x20)
        Vec3 away(v->position.x - at.x, 0, v->position.z - at.z);
        const float length = Length(away);
        if (v->alive && length > 0.01f) {
            v->push = away * (kBlastPushSpeed / length);
            v->pushLeft = kBlastPushSeconds;
        }
    }
}

Agent* World::AimedShot(Agent& shooter, Agent& target) {
    // the original's bullet (0x4aaf60 -> 0x4ab520): it flies at a point beside the target - the aim error is
    //   distance x weapon Accuracy x the shooter's AccuracyN x 0.0001 (both lower = better),
    // spread evenly over a square of twice that size around the target - and hits whoever stands on its line
    // first (Map::TestLineOfFire, 0x4c69a0), or the wall / furniture in the way.
    const WeaponDef& weapon = *shooter.weapon;
    const Vec3 from = shooter.position;
    const float error = AimError(shooter, target);
    Vec3 aim = target.position;
    aim.x += (mRandom.Next01() - 0.5f) * 2.f * error;
    aim.z += (mRandom.Next01() - 0.5f) * 2.f * error;
    Vec3 dir = aim - from;
    dir.y = 0;
    const float length = Length(dir);
    if (length < 0.05f) return &target;
    dir = dir * (1.f / length);
    // the line ends at the aim point (the original's) or at the first obstacle: walls, furniture, closed doors
    float end = length;
    constexpr float kStep = 0.25f, kFreeAtEnds = 0.6f;
    for (float t = kFreeAtEnds; t < length - kFreeAtEnds; t += kStep)
        if (!mNav.WalkableAt(from + dir * t)) {
            end = t;
            break;
        }
    // whoever stands on it first (Reborn: never the shooter's own side - the original's rule is not known yet)
    Agent* hit = nullptr;
    float hitAt = end;
    const Vec3 mid = from + dir * (end * 0.5f);
    mGrid.ForEachNear(mid.x, mid.z, end * 0.5f + kBodyRadius, [&](Agent& other) {
        if (&other == &shooter || !other.alive || other.InVehicle() || other.removed) return;
        if (&other != &target && !AreEnemies(shooter, other) && other.team != Team::Civilian) return;
        Vec3 to = other.position - from;
        to.y = 0;
        const float along = to.x * dir.x + to.z * dir.z;
        if (along < 0.3f || along > end + kBodyRadius) return;
        const float side = std::fabs(to.x * dir.z - to.z * dir.x);
        if (side > kBodyRadius || along >= hitAt) return;
        hitAt = along;
        hit = &other;
    });
    mShots.push_back({from + Vec3(0, 1.3f, 0), from + dir * (hit ? hitAt : end) + Vec3(0, hit ? 1.2f : 0.9f, 0), 0.f, hit != nullptr});
    if (!weapon.IsMelee() && DistanceXZ(from, mListener) < 70.f) {   // milestone G.9: 3 puffs at the muzzle (0x4b3f40)
        Random& dice = mParticles.Dice();
        for (int i = 0; i < 3; ++i)
            mParticles.Emit(particles::GunSmoke(), from + Vec3(0, 1.3f, 0) + dir * 0.7f,
                            Vec3(dice.Range(-0.5f, 0.5f), dice.Range(-0.5f, 0.5f), dice.Range(-0.5f, 0.5f)));
    }
    if (!hit && end < length && !weapon.IsMelee()) {   // stopped by a wall or furniture: it whines off
        PlaySoundAt("data/sound/fx/Ricochet" + std::to_string(1 + (int)(end * 37.f) % kRicochets) + ".wav",
                    from + dir * end, SoundKind::Attack);
    }
    return hit;
}

void World::Damage(Agent& victim, float amount, Agent* attacker, bool runOver) {
    if (!victim.alive) return;
    if (victim.invulnerable) {   // the wife while a child is on the way: told about, but unhurt
        if (attacker && onHit) onHit(victim, *attacker);
        return;
    }
    // W.4b: a man for hire hit by a family's man may join that family for nothing (the game mode decides, see
    // onHitForHire); then the hit does no harm - no wound, no crime reported
    if (attacker && attacker != &victim && !runOver && onHitForHire && onHitForHire(victim, *attacker, amount)) {
        if (attacker->targetId == victim.id) {   // one of his own now: he stops
            attacker->targetId = 0;
            attacker->orderedAttack = false;
        }
        return;
    }
    const float difficulty = victim.team == Team::Player ? mTuning.playerDamageTaken
                             : victim.team == Team::Enemy ? mTuning.enemyDamageTaken
                                                          : 1.f;
    const float before = victim.health;
    victim.hidden = false;
    EndTalk(victim, "attacked");   // W.2d: his partner walks on
    if (victim.team == Team::Player) mPlayerFightAt = mClock;   // 0x4bf9b0: hit, the battle music (PlayerInBattle)
    // his level's armour takes its share (0x4aa910: ArmorN percent of the damage hurts); a family's man also
    // the [Balancing] armour: standing or crouching, and more at a guard post
    float armour = levels::Armor(victim) / 100.f;
    if (FamilyRelations::CombatFamily(victim) != FamilyRelations::kNone) {
        const Agent* aim = victim.targetId ? FindAgent(victim.targetId) : nullptr;
        const bool crouched = victim.sitting || (aim && aim->alive && BehindCover(victim, *aim));
        armour *= (crouched ? Balancing().sittingArmor : Balancing().standingArmor) / 100.f;
        if (victim.guarding) armour *= Balancing().fortifyingArmor / 100.f;
    }
    victim.health -= amount * armour * mTuning.damageScale * difficulty;
    if (const float lost = before - std::max(0.f, victim.health); lost > 0 && mHitNumbers.size() < 64)   // T.5
        mHitNumbers.push_back({victim.position + Vec3(0, victim.type ? victim.Look()->Height() : 1.8f, 0), lost, 0,
                               victim.team, attacker && attacker->team == Team::Player});
    if (victim.carryingMoney > 0) DropMoney(victim);   // hit: the collector lets go of the money (P.5)
    if (attacker && attacker != &victim) victim.lastAttackerId = attacker->id;
    // the attacker learns from it: experience = the damage, at most what the victim had left (0x4aa180)
    if (attacker && attacker != &victim) AddXp(*attacker, std::min(before, before - victim.health));
    if (attacker && onHit) onHit(victim, *attacker);
    // fight back when hit out of the blue (a store manager's muscle goes after him, 0x493700)
    if (attacker && victim.Armed() && !victim.targetId && attacker != &victim && !victim.holdFire) {   // 0x4bfd87
        if (victim.team != Team::Civilian) victim.targetId = attacker->id;
        else if (victim.Muscle()) Attack(victim, *attacker, true);
    }
    // a civilian hurt: the attacker's family is wanted at once (0x49c250); a cop hit goes after him (0x49fc00),
    // a cop killed counts like a civilian hurt
    if (attacker && victim.team == Team::Civilian && !victim.Muscle())
        ReportCrime(*attacker, victim, victim.police && victim.health > 0 ? 0.f : kWantedHurtCivilian, true);
    if (victim.health <= 0) Kill(victim, attacker);
    // a store manager shot at by your men begs (0x494be6); everybody else cries out
    else if (!(attacker && attacker->team == Team::Player && Say(victim, speech::kDontShoot, true)))
        Say(victim, speech::kHit);
}

void World::AddXp(Agent& agent, float amount) {
    // a family's men level up (Character+0x1AC set); civilians only collect experience
    levels::AddXp(agent, amount, agent.team != Team::Civilian, onLevelUp);
}

void World::Kill(Agent& victim, Agent* killer) {
    if (victim.carryingMoney > 0) DropMoney(victim);   // the collector's money falls with him (P.5)
    // shot down behind cover: he falls from the crouch (DIE_SITTING)
    const Agent* aim = victim.targetId ? FindAgent(victim.targetId) : nullptr;
    const bool crouched = victim.sitting || (aim && aim->alive && BehindCover(victim, *aim));
    victim.alive = false;
    victim.health = 0;
    victim.selected = false;
    victim.targetId = 0;
    victim.path.clear();
    victim.pathIndex = 0;
    victim.oneShotPlaying = false;
    victim.SwitchAnimation(AnimationVariant(victim, "die", crouched));
    victim.deadTime = 0;
    // his own last words if his type has them (speech event 7), else one of the general cries
    const int cry = mRandom.Index(3);   // drawn either way: the fight's dice do not depend on what is heard
    if (!Say(victim, speech::kDie)) PlaySoundAt(kDieSounds[cry], victim.position, SoundKind::Attack);
    if (killer && killer != &victim) ++killer->kills;
    if (killer && killer != &victim && killer->team != Team::Civilian && !killer->police && !mNewsBoys.empty()) {
        // Q.7: what the newspaper boys shout about (the AddNews calls of gangland.exe)
        std::string type = victim.type ? ToUpper(victim.type->Id()) : std::string();
        type.erase(std::remove(type.begin(), type.end(), '_'), type.end());   // "fbi_agent" -> FBIAGENT
        if (type == "CHIEFOFPOLICE") AddNews(speech::kNewsChiefMurdered, 1);                    // 0x49c371
        else if (victim.police || type == "STREETCOP" || type == "FBIAGENT") {
            if (++mCopsKilled == 6) AddNews(speech::kNewsFbi, 1);                               // 0x57d004
        } else if (type == "NPCBOSS" || (victim.team == Team::Player && victim.maxXp > 0))
            AddNews(speech::kNewsBossKilled, 10);                                                // 0x4bcbe0
        else if (victim.team == Team::Civilian && victim.muscleOf < 0) AddNews(speech::kNewsCiviliansKilled, 1);   // 0x48f207
    }
    // sometimes he leaves a crate (0x4ccc40): one stock of 0-4, random * the most of it + 5
    if (mTuning.crateChance > 0 && mCrateRandom.Next01() <= mTuning.crateChance) {
        static constexpr int kMost[5] = {40, 35, 25, 20, 7};   // bullets, dumdum, explosive bullets, medikits, explosives
        Crate c;
        c.id = mNextCrateId++;
        c.position = mNav.NearestWalkable(victim.position, 2.f);
        const int pool = mCrateRandom.Index(5);
        c.contents[(size_t)pool] = (int)(mCrateRandom.Next01() * kMost[pool] + 5.f);
        mCrates.push_back(c);
        LogInfo("crate %d: %s leaves %d of stock %d", c.id, victim.name.c_str(), c.contents[(size_t)pool], pool);
    }
    if (onDeath) onDeath(victim, killer);
}

int World::AddPack(const Vec3& at, const std::array<int, 6>& contents, int money, const std::string& model,
                   const std::string& script, const std::string& scriptArg) {
    Crate c;
    c.id = mNextCrateId++;
    c.position = mNav.NearestWalkable(at, 3.f);
    c.contents = contents;
    c.money = money;
    c.left = 1e9f;   // the scripts' packs lie until somebody takes them
    c.model = model;
    c.script = script;
    c.scriptArg = scriptArg;
    mCrates.push_back(c);
    return c.id;
}

int World::DropMoney(Agent& agent) {
    if (agent.carryingMoney <= 0) return 0;
    Crate c;
    c.id = mNextCrateId++;
    c.position = mNav.NearestWalkable(agent.position, 2.f);
    c.money = agent.carryingMoney;
    c.left = 30.f;   // 0x488a10: gone after 30000 ms
    agent.carryingMoney = 0;
    agent.droppedBag = c.id;
    mCrates.push_back(c);
    LogInfo("money bag %d: %s drops $%d", c.id, agent.name.c_str(), c.money);
    return c.id;
}

World::Crate* World::FindCrate(int id) {
    for (Crate& c : mCrates)
        if (c.id == id) return &c;
    return nullptr;
}

World::Crate* World::CrateAt(const Vec3& point, float radius) {
    Crate* best = nullptr;
    for (Crate& c : mCrates)
        if (const float d = DistanceXZ(point, c.position); d < radius) {
            radius = d;
            best = &c;
        }
    return best;
}

void World::RemoveCrate(int id) {
    mCrates.erase(std::remove_if(mCrates.begin(), mCrates.end(), [&](const Crate& c) { return c.id == id; }), mCrates.end());
}

void World::AlertEnemies(const Agent& shooter, float radius) {
    mGrid.ForEachNear(shooter.position.x, shooter.position.z, radius, [&](Agent& e) {
        if (e.team != Team::Enemy || !e.alive || e.InVehicle() || e.targetId || !e.Armed()) return;
        if (!AreEnemies(e, shooter) || DistanceXZ(e.position, shooter.position) > radius) return;
        e.targetId = shooter.id;   // UpdateCombat walks him to a spot where he can shoot
    });
}

World::PanicCount World::ScareCivilians(const Vec3& noise, float radius) {
    PanicCount count;
    // the original walks the world grid round the sender and alerts whom it finds in the sender's area: not through
    // walls into a building, not out of one into the street (Reborn: the building on the 5 m tile, -1 the street)
    const int area = count.area = BuildingTileAt(noise.x, noise.z);
    mGrid.ForEachNear(noise.x, noise.z, radius, [&](Agent& c) {
        if (c.team != Team::Civilian || c.police || c.Muscle() || !c.alive || c.removed || c.InVehicle()) return;
        Vec3 away = c.position - noise;
        away.y = 0;
        const float d = Length(away);
        if (d > radius) return;
        ++count.nearby;
        if (BuildingTileAt(c.position.x, c.position.z) != area) return;
        ++count.sameArea;
        if (Panicking(c)) return;   // no new panic while one lasts (14 s)
        ++count.calm;
        EndTalk(c, "scared");   // W.2d: his partner walks on (unless the noise scares him too)
        c.fleeing = true;
        c.panicUntil = mClock + kPanicSeconds;   // run or stay: the 14 s count from now
        if (c.keepsShop) {
            // Reborn (the user's request): a store manager does not leave his shop - he ducks behind his counter or
            // runs to another corner of it, and goes back to the counter when the panic is over (Economy)
            const int shop = BuildingTileAt(c.position.x, c.position.z);
            Vec3 spot = c.position;
            bool found = false;
            if (shop >= 0 && mRandom.Chance(0.5f))
                for (int attempt = 0; attempt < 12 && !found; ++attempt) {
                    spot = mNav.RandomWalkable(mRandom, c.position, 4.f);
                    found = BuildingTileAt(spot.x, spot.z) == shop && DistanceXZ(spot, c.position) > 1.5f;
                }
            if (found) {
                MoveTo(c, spot, true, kShortWalkNodes);
                ++count.ran;
            } else {
                if (c.seated) StandUp(c);
                c.path.clear();
                c.pathIndex = 0;
                c.wantsRun = c.running = false;
                c.sitting = true;   // crouched
                ++count.stayed;
            }
            Say(c, speech::kPanic);
            return;
        }
        if (mRandom.Chance(0.5f)) {
            // RUN (silent): 20 m away from the noise, plus +-r/2 on x and z, r = 20, 25 ... 45; the first spot outside
            // any building that is walkable, else the last one tried, snapped to the nearest walkable point
            away = d > 0.1f ? away * (1.f / d) : Vec3(1, 0, 0);
            const Vec3 base = c.position + away * 20.f;
            Vec3 spot;
            bool found = false;
            for (float r = 20.f; r <= 45.f && !found; r += 5.f) {
                spot = base + Vec3(mRandom.Range(-r / 2, r / 2), 0, mRandom.Range(-r / 2, r / 2));
                found = BuildingTileAt(spot.x, spot.z) < 0 && mNav.WalkableAt(spot);
            }
            if (!found) spot = mNav.NearestWalkable(spot, 10.f);
            MoveTo(c, spot, true, kShortWalkNodes);
            ++count.ran;
        } else {
            // STAY: he screams and stands in fear (the original's 2 s, 10 s, 2 s; no animation of their own: idle)
            if (c.seated) StandUp(c);
            EndStandingOrder(c);
            c.path.clear();
            c.pathIndex = 0;
            c.wantsRun = c.running = false;
            c.boardingVehicleId = 0;
            if (c.idleState == "idle_window") c.idleState = "idle";
            Say(c, speech::kPanic);
            ++count.stayed;
        }
    });
    return count;
}

// ------------------------------------------------------------------------------------------ drawing

void World::AppendWeaponDraw(Renderer& renderer, const Agent& a) {
    // the collector's briefcase in his hand while he carries money (CARRY_MONEY: weapon = SUITCASE)
    if (a.carryingMoney > 0 && a.alive && !a.InVehicle()) {
        const CharacterAnimation* anim = a.Look()->FindAnimation(a.animation);
        const GpuModel* model = anim && anim->weapon == "SUITCASE" ? renderer.Models().Get(kMoneyBagModel) : nullptr;
        Mat4 grip;
        if (model && a.Look()->HandTransform(*anim, a.animationTime, true, grip))
            if (const GpuLayer* bag = model->Layer("weapon")) {
                DynamicDraw d;
                d.model = model;
                d.layers = {bag};
                d.world = Mat4::Translate(a.position) * Mat4::RotateY(a.yaw) * grip;
                d.motion = MotionKey(MotionKind::Weapon, a.id, 4);
                renderer.dynamics.push_back(d);
            }
        return;
    }
    if (!a.Armed() || a.weapon->model.empty() || !a.alive || a.InVehicle()) return;
    const CharacterAnimation* anim = a.Look()->FindAnimation(a.animation);
    if (!anim || anim->weapon.empty()) return;   // the state shows no weapon (e.g. walking unarmed)
    // the state names a weapon of a kind (weapon = HANDGUN); every weapon of that kind shows in it - the scope and
    // silencer versions, two pistols, the semi-automatic, the uzi: the same attack state without its "2"
    const WeaponDef* drawn = a.weapon;
    if (anim->weapon != a.weapon->id) {
        const WeaponDef* shown = GetWeapons().Get(anim->weapon);
        auto kind = [](std::string state) {
            state = ToUpper(state);
            if (const size_t two = state.find('2'); two != std::string::npos) state.erase(two, 1);
            return state;
        };
        if (!shown || shown->attackState.empty() || kind(shown->attackState) != kind(a.weapon->attackState)) {
            // in another boss's look he only has that one's shooting (AttackAnimation): the gun it is made for
            if (!a.look || !shown || shown->model.empty()) return;
            drawn = shown;
        }
    }
    const GpuModel* model = renderer.Models().Get(drawn->model);
    if (!model) return;

    const Mat4 body = Mat4::Translate(a.position) * Mat4::RotateY(a.yaw);
    for (int hand = 0; hand < std::min(2, anim->sockets); ++hand) {
        Mat4 grip;
        if (!a.Look()->HandTransform(*anim, a.animationTime, hand == 0, grip)) return;
        // the shot lights its surroundings for a moment (ShotsLighting, 0x4b3cc0): white, 1 / (0.5 + 0.5 d^2)
        if (a.muzzleFlash > 0 && hand == 0) {
            PointLight flash;
            flash.position = (body * grip).TransformPoint(Vec3());
            flash.constant = flash.quadratic = 0.5f;
            renderer.lights.push_back(flash);
        }
        if (const GpuLayer* gun = model->Layer("weapon")) {
            DynamicDraw d;
            d.model = model;
            d.layers = {gun};
            d.world = body * grip;
            d.motion = MotionKey(MotionKind::Weapon, a.id, hand);
            renderer.dynamics.push_back(d);
        }
        if (a.muzzleFlash > 0)
            if (const GpuLayer* flash = model->Layer("attack")) {
                DynamicDraw d;
                d.model = model;
                d.layers = {flash};
                d.world = body * grip;
                d.blend = BlendMode::Additive;
                d.emissive = 1;
                // a punch's blue hit flash (fist_01.mmo is only this layer): no bloom blob around the fighters
                d.noGlow = a.weapon && a.weapon->IsMelee();
                d.motion = MotionKey(MotionKind::Weapon, a.id, 2 + hand);
                renderer.dynamics.push_back(d);
            }
    }
}

}  // namespace reborn
