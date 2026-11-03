// =====================================================================================================
//  game/world_combat.cpp - The fighting part of World (see world.h for the overview)
// =====================================================================================================
//  One attack = one play of the weapon's attack animation (character.ini [SHOOTHANDGUN], [ATTACK] ...).
//  At every entry of the state's "attackframes" one shot is fired:
//
//      guns       the bullet flies at the target, off by up to
//                   distance x weapon Accuracy x character AccuracyN x 0.0001 in x and z (0x4aaf60 -> 0x4ab520,
//                   evenly spread; both values are an error, lower is better), and hits the first man within
//                   kBodyRadius of its line (Map::TestLineOfFire) - the target, a bystander or nobody.
//                   Walls and furniture on the line stop it. Reborn: no friendly fire.
//      cover      behind furniture, or where the map's seek-cover data (game/cover_map.h) covers 8 of 15 or more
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
// a bullet that hits a wall (gangland.exe 0x68bf68 ...: data/sound/fx/Ricochet1-8.wav; Reborn picks one by where it hits)
constexpr int kRicochets = 8;
constexpr float kNoiseDistance = 45.f;   // metres from where the camera looks: beyond this nothing is heard
constexpr float kMuzzleFlashSeconds = 0.07f;
constexpr float kScareRadius = 20.f;          // civilians this close to gunfire run away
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
    attacker.seekingCover = attacker.healInCover = false;
}

bool World::TakeCover(Agent& a, bool heal) {
    if (!a.alive || a.InVehicle() || !mCover.Loaded() || !SeekCover(a, CoverMap::kSearchRadius, 15)) return false;
    a.seekingCover = true;
    a.healInCover = heal;
    return true;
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
        if (a.sitting && !a.orderedAttack) {   // crouching: he stays where he is and waits for a target in reach
            a.targetId = 0;
            return;
        }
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
    const bool crouch = a.sitting || BehindCover(a, *target);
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
    Say(shooter, speech::kTaunt);
    if (!weapon.IsMelee()) {
        ScareCivilians(shooter.position, kScareRadius);
        AlertEnemies(shooter, kHearingRadius);
    }

    // shooting at a civilian or a cop: the shooter's family is wanted a little more (0x49c380 / 0x49fae0);
    // a store manager's muscle is no case for the police (the hoodlum's own handlers, 0x493700)
    if (target.team == Team::Civilian && !target.Muscle()) ReportCrime(shooter, target, kWantedShotAtCivilian, false);
    if (weapon.IsGasGrenade()) {   // it lands at the target and lets the gas out: no hit roll, no damage
        AddGasCloud(target.position);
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
    Damage(*victim, weapon.damage, &shooter);
    // stun weapons and sprays paralyze (the original sets miParalyzeUntilTime = now + time, keeps the longer one)
    if (const float stun = weapon.ParalyzeSeconds(); stun > 0 && victim->alive) {
        victim->paralyzed = std::max(victim->paralyzed, stun);
        victim->oneShotPlaying = false;
    }
}

Agent* World::AimedShot(Agent& shooter, Agent& target) {
    // the original's bullet (0x4aaf60 -> 0x4ab520): it flies at a point beside the target - the aim error is
    //   distance x weapon Accuracy x the shooter's AccuracyN x 0.0001 (both lower = better),
    // spread evenly over a square of twice that size around the target - and hits whoever stands on its line
    // first (Map::TestLineOfFire, 0x4c69a0), or the wall / furniture in the way.
    const WeaponDef& weapon = *shooter.weapon;
    const Vec3 from = shooter.position;
    const float distance = DistanceXZ(from, target.position);
    float error = distance * weapon.accuracy * levels::Accuracy(shooter) * 0.0001f;
    // crouching behind cover or at a guard post he aims better (general.ini [Balancing], 0x4ab3a6 / 0x4ab3c4)
    if (shooter.sitting || BehindCover(shooter, target)) error *= Balancing().sittingAccuracy / 100.f;
    if (shooter.guarding) error *= Balancing().fortifyingAccuracy / 100.f;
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
    if (!hit && end < length && !weapon.IsMelee()) {   // stopped by a wall or furniture: it whines off
        const float distance = DistanceXZ(from + dir * end, mListener);
        if (distance < kNoiseDistance)
            GetAudio().PlaySound("data/sound/fx/Ricochet" + std::to_string(1 + (int)(end * 37.f) % kRicochets) + ".wav",
                                 0.5f * (1.f - distance / kNoiseDistance));
    }
    return hit;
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
    if (attacker && attacker != &victim) victim.lastAttackerId = attacker->id;
    // the attacker learns from it: experience = the damage, at most what the victim had left (0x4aa180)
    if (attacker && attacker != &victim) AddXp(*attacker, std::min(before, before - victim.health));
    if (attacker && onHit) onHit(victim, *attacker);
    // fight back when hit out of the blue (a store manager's muscle goes after him, 0x493700)
    if (attacker && victim.Armed() && !victim.targetId && attacker != &victim) {
        if (victim.team != Team::Civilian) victim.targetId = attacker->id;
        else if (victim.Muscle()) Attack(victim, *attacker, true);
    }
    // a civilian hurt: the attacker's family is wanted at once (0x49c250); a cop hit goes after him (0x49fc00),
    // a cop killed counts like a civilian hurt
    if (attacker && victim.team == Team::Civilian && !victim.Muscle())
        ReportCrime(*attacker, victim, victim.police && victim.health > 0 ? 0.f : kWantedHurtCivilian, true);
    if (victim.health <= 0) Kill(victim, attacker);
    else Say(victim, speech::kHit);
}

void World::AddXp(Agent& agent, float amount) {
    // a family's men level up (Character+0x1AC set); civilians only collect experience
    levels::AddXp(agent, amount, agent.team != Team::Civilian, onLevelUp);
}

void World::Kill(Agent& victim, Agent* killer) {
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
    if (!Say(victim, speech::kDie)) GetAudio().PlaySound(kDieSounds[cry], 0.8f);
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
        if (c.team != Team::Civilian || c.police || c.Muscle() || !c.alive || c.InVehicle() || c.fleeing) return;
        Vec3 away = c.position - noise;
        away.y = 0;
        const float d = Length(away);
        if (d > radius) return;
        away = d > 0.1f ? away * (1.f / d) : Vec3(1, 0, 0);
        MoveTo(c, mNav.NearestWalkable(c.position + away * 25.f, 10.f), true);
        c.fleeing = true;
        Say(c, speech::kPanic);
    });
}

// ------------------------------------------------------------------------------------------ drawing

void World::AppendWeaponDraw(Renderer& renderer, const Agent& a) {
    if (!a.Armed() || a.weapon->model.empty() || !a.alive || a.InVehicle()) return;
    const CharacterAnimation* anim = a.type->FindAnimation(a.animation);
    if (!anim || anim->weapon.empty()) return;   // the state shows no weapon (e.g. walking unarmed)
    // the state names a weapon of a kind (weapon = HANDGUN); every weapon of that kind shows in it - the scope and
    // silencer versions, two pistols, the semi-automatic, the uzi: the same attack state without its "2"
    if (anim->weapon != a.weapon->id) {
        const WeaponDef* shown = GetWeapons().Get(anim->weapon);
        auto kind = [](std::string state) {
            state = ToUpper(state);
            if (const size_t two = state.find('2'); two != std::string::npos) state.erase(two, 1);
            return state;
        };
        if (!shown || shown->attackState.empty() || kind(shown->attackState) != kind(a.weapon->attackState)) return;
    }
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
