// =====================================================================================================
//  game/world_combat.cpp - The fighting part of World (see world.h for the overview)
// =====================================================================================================
//  One attack = one play of the weapon's attack animation (character.ini [SHOOTHANDGUN], [ATTACK] ...).
//  At every entry of the state's "attackframes" one shot is fired:
//
//      hit chance = weapon Accuracy % x character Accuracy %
//                   x (1 - 0.5 x distance / range)          (further = harder; guns only, not melee)
//                   x 0.5 if the target crouches behind furniture
//      damage     = weapon Damage x target Armor % x WorldTuning::damageScale
//
//  After "Cycles" shots the magazine is empty and the "<state>_RELOAD" animation plays.
//  Stun weapons (WeaponType HIT_PARALYZE: the Bouncer's fists and bats) also paralyze the victim for 1 s per
//  hit, sprays for 5 s and poison for 15 s (WeaponDef::ParalyzeSeconds): he stands still under spinning
//  stars and cannot fight, so a Bouncer keeps a man busy while the others shoot him.
// =====================================================================================================
#include "audio/audio.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/character_levels.h"
#include "game/character_library.h"
#include "game/level.h"
#include "game/weapons.h"
#include "game/world.h"
#include "render/renderer.h"

#include <algorithm>
#include <cmath>

namespace reborn {

namespace {

const char* const kDieSounds[] = {"data/sound/attack/die1.wav", "data/sound/attack/die2.wav", "data/sound/attack/die3.wav"};
constexpr float kMuzzleFlashSeconds = 0.07f;
constexpr float kScareRadius = 20.f;          // civilians this close to gunfire run away
constexpr float kHearingRadius = 20.f;        // enemies this close to gunfire come looking
constexpr float kMaxEngageDistance = 40.f;    // nobody starts a fight further away than this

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
}

bool World::OpenBuilding(const LevelBuilding& building) {
    return mNav.OpenBuilding(building);
}

void World::Attack(Agent& attacker, Agent& target, bool ordered) {
    if (!attacker.alive || !target.alive || &attacker == &target || !attacker.Armed()) return;
    attacker.targetId = target.id;
    attacker.orderedAttack = ordered;
    attacker.healing = false;
    attacker.boardingVehicleId = 0;
}

bool World::AreEnemies(const Agent& a, const Agent& b) const {
    // families at war (game/family_relations.h): rival families fight each other too
    return mRelations.Hostile(FamilyRelations::CombatFamily(a), FamilyRelations::CombatFamily(b));
}

// ------------------------------------------------------------------------------------------ animation choice

std::string World::AnimationVariant(const Agent& agent, const std::string& state, bool crouch) const {
    const std::string base = ToLower(state);
    const std::string sitting = crouch ? "_sitting" : "";
    const std::string wounded = agent.Wounded() ? "_deteriorated" : "";
    for (const std::string& name : {base + sitting + wounded, base + sitting, base + wounded})
        if (agent.type->HasAnimation(name)) return name;
    return base;
}

std::string World::AttackAnimation(const Agent& agent, bool crouch, bool reload) const {
    // the weapon names its state (SHOOTHANDGUN ...); generic characters only have ATTACK
    std::string state = ToLower(agent.weapon->attackState);
    if (!agent.type->HasAnimation(state)) state = agent.type->HasAnimation("attack") ? "attack" : "hands";
    return AnimationVariant(agent, reload ? state + "_reload" : state, crouch);
}

bool World::BehindCover(const Agent& agent, const Agent& target) const {
    // furniture right between us and the target: we can duck behind it
    Vec3 toTarget = target.position - agent.position;
    toTarget.y = 0;
    const float length = Length(toTarget);
    if (length < 2.f) return false;
    const Vec3 probe = agent.position + toTarget * (0.9f / length);
    return !mNav.WalkableAt(probe);
}

// ------------------------------------------------------------------------------------------ update

Agent* World::FindVisibleEnemy(const Agent& agent) {
    const float sight = std::min(agent.type->Stats().visualRange, kMaxEngageDistance);
    // player units only answer within their weapon's range; the enemy comes looking for a fight
    const float reach = agent.team == Team::Enemy ? sight : std::min(sight, agent.weapon->range);
    Agent* best = nullptr;
    float bestDistance = reach;
    mGrid.ForEachNear(agent.position.x, agent.position.z, reach, [&](Agent& other) {
        if (!other.alive || other.InVehicle() || !AreEnemies(agent, other)) return;
        const float d = DistanceXZ(agent.position, other.position);
        if (d < bestDistance && mNav.LineOfSight(agent.position, other.position)) {
            bestDistance = d;
            best = &other;
        }
    });
    return best;
}

void World::UpdateCombat(Agent& a, float dt) {
    a.muzzleFlash = std::max(0.f, a.muzzleFlash - dt);
    if (!a.Armed() || a.InVehicle() || a.team == Team::Civilian) return;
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
    Agent* target = a.targetId ? FindAgent(a.targetId) : nullptr;
    if (target && (!target->alive || target->InVehicle())) {
        target = nullptr;
        a.targetId = 0;
        a.orderedAttack = false;
    }
    // look for somebody to fight (player units only when they are not walking somewhere)
    if (!target && (a.team == Team::Enemy || !a.IsMoving())) {
        target = FindVisibleEnemy(a);
        if (target) a.targetId = target->id;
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
        if (a.orderedAttack || a.team == Team::Enemy) {
            if (!a.IsMoving() && !a.oneShotPlaying) MoveTo(a, target->position, true);   // close in
            a.targetId = target->id;   // MoveTo keeps the target
        } else {
            a.targetId = 0;   // lost sight of it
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
        const CharacterAnimation* anim = a.type->FindAnimation(a.animation);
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
    const bool crouch = BehindCover(a, *target);
    if (a.weapon->magazine > 0 && a.ammo <= 0) {
        const int rounds = onReload ? std::clamp(onReload(a, *a.weapon), 0, a.weapon->magazine) : a.weapon->magazine;
        if (rounds <= 0) {   // nothing left in the family's stock: stop fighting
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

void World::FireShot(Agent& shooter, Agent& target) {
    const WeaponDef& weapon = *shooter.weapon;
    if (weapon.magazine > 0) --shooter.ammo;
    shooter.muzzleFlash = kMuzzleFlashSeconds;
    if (!weapon.sound.empty()) GetAudio().PlaySound(weapon.sound, 0.6f);
    if (!weapon.IsMelee()) {
        ScareCivilians(shooter.position, kScareRadius);
        AlertEnemies(shooter, kHearingRadius);
    }

    if (weapon.IsGasGrenade()) {   // it lands at the target and lets the gas out: no hit roll, no damage
        AddGasCloud(target.position);
        return;
    }
    const float distance = DistanceXZ(shooter.position, target.position);
    // the shooter's aim error at his level (lower is better, 0x4aaf60): level 1 of a common man (100) aims as the
    // weapon says, better men hit more often. Reborn keeps a hit chance until milestone 9D aims the shots.
    float chance = weapon.accuracy / 100.f * 100.f / std::max(10.f, levels::Accuracy(shooter));
    // guns lose accuracy with distance; a punch or a swing either reaches or it does not
    if (!weapon.IsMelee()) chance *= 1.f - 0.5f * std::clamp(distance / std::max(0.1f, weapon.range), 0.f, 1.f);
    if (BehindCover(target, shooter)) chance *= 0.5f;
    chance = std::clamp(chance, 0.05f, 0.95f);
    if (!mRandom.Chance(chance)) return;
    Damage(target, weapon.damage, &shooter);
    // stun weapons and sprays paralyze (the original sets miParalyzeUntilTime = now + time, keeps the longer one)
    if (const float stun = weapon.ParalyzeSeconds(); stun > 0 && target.alive) {
        target.paralyzed = std::max(target.paralyzed, stun);
        target.oneShotPlaying = false;
    }
}

void World::Damage(Agent& victim, float amount, Agent* attacker) {
    if (!victim.alive) return;
    if (victim.invulnerable) {   // the wife while a child is on the way: told about, but unhurt
        if (attacker && onHit) onHit(victim, *attacker);
        return;
    }
    const float difficulty = victim.team == Team::Player ? mTuning.playerDamageTaken
                             : victim.team == Team::Enemy ? mTuning.enemyDamageTaken
                                                          : 1.f;
    const float before = victim.health;
    // his level's armour takes its share (0x4aa910: ArmorN percent of the damage hurts)
    victim.health -= amount * levels::Armor(victim) / 100.f * mTuning.damageScale * difficulty;
    // the attacker learns from it: experience = the damage, at most what the victim had left (0x4aa180)
    if (attacker && attacker != &victim) AddXp(*attacker, std::min(before, before - victim.health));
    if (attacker && onHit) onHit(victim, *attacker);
    // fight back when hit out of the blue
    if (attacker && victim.Armed() && victim.team != Team::Civilian && !victim.targetId) victim.targetId = attacker->id;
    if (victim.health <= 0) Kill(victim, attacker);
}

void World::AddXp(Agent& agent, float amount) {
    // a family's men level up (Character+0x1AC set); civilians only collect experience
    levels::AddXp(agent, amount, agent.team != Team::Civilian, onLevelUp);
}

void World::Kill(Agent& victim, Agent* killer) {
    victim.alive = false;
    victim.health = 0;
    victim.selected = false;
    victim.targetId = 0;
    victim.path.clear();
    victim.pathIndex = 0;
    victim.oneShotPlaying = false;
    victim.animation = AnimationVariant(victim, "die", false);
    victim.animationTime = 0;
    victim.deadTime = 0;
    GetAudio().PlaySound(kDieSounds[mRandom.Index(3)], 0.8f);
    if (killer && killer != &victim) ++killer->kills;
    if (onDeath) onDeath(victim, killer);
}

void World::AlertEnemies(const Agent& shooter, float radius) {
    mGrid.ForEachNear(shooter.position.x, shooter.position.z, radius, [&](Agent& e) {
        if (e.team != Team::Enemy || !e.alive || e.InVehicle() || e.targetId || !e.Armed()) return;
        if (!AreEnemies(e, shooter) || DistanceXZ(e.position, shooter.position) > radius) return;
        e.targetId = shooter.id;   // UpdateCombat walks him to a spot where he can shoot
    });
}

void World::ScareCivilians(const Vec3& noise, float radius) {
    mGrid.ForEachNear(noise.x, noise.z, radius, [&](Agent& c) {
        if (c.team != Team::Civilian || !c.alive || c.InVehicle() || c.fleeing) return;
        Vec3 away = c.position - noise;
        away.y = 0;
        const float d = Length(away);
        if (d > radius) return;
        away = d > 0.1f ? away * (1.f / d) : Vec3(1, 0, 0);
        MoveTo(c, mNav.NearestWalkable(c.position + away * 25.f, 10.f), true);
        c.fleeing = true;
    });
}

// ------------------------------------------------------------------------------------------ drawing

void World::AppendWeaponDraw(Renderer& renderer, const Agent& a) {
    if (!a.Armed() || a.weapon->model.empty() || !a.alive || a.InVehicle()) return;
    const CharacterAnimation* anim = a.type->FindAnimation(a.animation);
    if (!anim || anim->weapon != a.weapon->id) return;   // the state shows another weapon (e.g. walking unarmed)
    const GpuModel* model = renderer.Models().Get(a.weapon->model);
    if (!model) return;

    const Mat4 body = Mat4::Translate(a.position) * Mat4::RotateY(a.yaw);
    for (int hand = 0; hand < std::min(2, anim->sockets); ++hand) {
        Mat4 grip;
        if (!a.type->HandTransform(*anim, a.animationTime, hand == 0, grip)) return;
        if (const GpuLayer* gun = model->Layer("weapon")) {
            DynamicDraw d;
            d.model = model;
            d.layers = {gun};
            d.world = body * grip;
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
                renderer.dynamics.push_back(d);
            }
    }
}

}  // namespace reborn
