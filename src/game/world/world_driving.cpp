// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/world/world_driving.cpp - World: a car moving as a body, its crashes, people in its way, the drive-by
// =====================================================================================================
//  Milestone T.6 "Driving that is fun", Reborn's own (the original drives its cars along the roads only; its W A S D
//  driving is Q.10's). A car driven with the keys, a car rolling out after them and a car another one pushed move as
//  bodies (Car::physics):
//
//  * Steps of at most 1/120 s whatever the frame rate (a car at 12 m/s moves 0.1 m a step - a sixth of a walk grid
//    cell, so it never passes through a wall), each: the handling (Vehicle::Handle), the kerbs, then what it meets.
//  * The city: the walk grid's own cells (buildings, walls, water, furniture; not the obstacles on top of it) are
//    solid. The car's outline is tested every 0.3 m; a hit moves it out along the wall's normal (from the solid cells
//    around the contact) by as far as it went in, keeping its motion along the wall, and bounces it only while it still
//    moves into it - restitution 0.1 + 0.3 x [Collision] RoadEnginespeedDampening, friction 0.35 - so a car at an
//    angle slides along the wall, and one that brushes a pole slides past it (ResolveContacts, up to 4 passes a step).
//  * Street props (game/world/street_props.h): knocked over when hit fast enough, else a wall.
//  * Cars: two boxes (separating axes; the body's footprint - collisioncar's length, the drawn body's width - not the
//    origin-centred box of the walk grid); pushed apart by their masses, both get the impulse by their [Physics]
//    Mass. The other car moves as a body too; a car of the AI hit hard (more than 2.5 m/s) stands 2 s, then drives
//    on along its route.
//  * A crash's force is the change of speed its contacts make within 0.1 s of the first (one crash however many steps
//    it takes, so the same at any frame rate): car_crash1 / 2 / 3 from 2 / 4 / 7 m/s, damage as milestone 11's crash
//    rule (force^2 x 4 x CollisionArmor), sparks (dust off a tree), the view shakes near it.
//  * People: run over at 3.5 m/s and more towards them (damage 15 (v - 2)^2 + 20 v, thrown aside, the death
//    animations of World::Kill; a civilian hurt raises the police's wanted level as any attack does), pushed aside
//    between 1.2 and 3.5 m/s, and below that the car stops against them (Q.10). Nobody is left inside the body: a man
//    it brushes is moved out to its side. WorldTuning::runOver protects your men (they jump aside) or everybody.
//  * Drive-by: your men in a car (not the driver) shoot at enemies within their weapon's range and the arc of their
//    seat's FiringPosition (the car type's ini), at the pace of their attack animation, from the window.
// =====================================================================================================
#include "game/world/world.h"

#include "audio/audio.h"
#include "core/log.h"
#include "game/characters/character_library.h"
#include "game/characters/weapons.h"
#include "game/families/family_relations.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <vector>

namespace reborn {

namespace {

constexpr float kStep = 1.f / 120.f;       // the longest physics step
constexpr int kMaxSteps = 24;              // (a frame of 0.2 s)
constexpr float kSampleSpacing = 0.3f;     // metres between the points of the car's outline tested against the city
constexpr float kOffRoadTop = 0.8f;        // off the road (pavement, grass) the top speed is this share
constexpr float kWallFriction = 0.35f;
constexpr float kSkin = 0.005f;            // a contact is resolved this far clear of the surface
constexpr int kContactPasses = 4;
constexpr float kImpactWindow = 0.1f;      // contacts this close after the first are one crash
constexpr float kMaxWallDepth = 0.6f;      // deeper in a wall than this is not looked for (a pass moves at most this)
constexpr float kRunOverSpeed = 3.5f;      // m/s towards a man: faster, he is hit
constexpr float kStopForSpeed = 1.2f;      // slower: the car stops for him; between: he is pushed aside
constexpr float kPersonRadius = 0.3f;
constexpr float kPersonMass = 80.f;
constexpr float kHitAgainSeconds = 1.f;
constexpr float kAiStallSeconds = 2.f;     // a car of the AI hit hard stands this long
constexpr float kAiStallForce = 2.5f;
constexpr float kDriveByReach = 40.f;      // as World's kMaxEngageDistance
constexpr float kDriveByReload = 1.5f;     // seconds to change the magazine in the car
const char* const kCrashSounds[3] = {"data/sound/vehicle/car_crash1.wav", "data/sound/vehicle/car_crash2.wav",
                                     "data/sound/vehicle/car_crash3.wav"};
const char* const kSkidSound = "data/sound/vehicle/car_wheels.wav";

/// The yaw part of the cross product r x v in the ground plane (a positive yaw turns +X towards -Z): the turn an
/// impulse v at r gives, and (with w) the speed of a point: v + w x r = v + (w r.z, 0, -w r.x).
float CrossY(const Vec3& r, const Vec3& v) { return r.z * v.x - r.x * v.z; }
Vec3 PointVelocity(const Vehicle& v, const Vec3& r) { return v.Velocity() + Vec3(v.yawRate * r.z, 0, -v.yawRate * r.x); }
Vec3 Flat(const Vec3& v) { return {v.x, 0, v.z}; }
Vec3 FlatNormal(const Vec3& v, const Vec3& fallback) {
    const Vec3 f = Flat(v);
    const float l = Length(f);
    return l > 1e-4f ? f * (1.f / l) : fallback;
}

/// A car's footprint: centre, forward and right axes, half its length and width.
struct Box {
    Vec3 centre, forward, right;
    float halfLength, halfWidth;
};
Box BoxOf(const Vehicle& v) {
    const Vec3 forward = v.Forward();
    return {v.position + forward * v.type->bodyCentre, forward, v.Right(), v.type->bodyHalfLength, v.type->bodyHalfWidth};
}

Vec3 ClosestOnBox(const Box& b, const Vec3& p) {
    const Vec3 d = Flat(p - b.centre);
    const float along = std::clamp(Dot(d, b.forward), -b.halfLength, b.halfLength);
    const float across = std::clamp(Dot(d, b.right), -b.halfWidth, b.halfWidth);
    return b.centre + b.forward * along + b.right * across;
}
bool InsideBox(const Box& b, const Vec3& p) {
    const Vec3 d = Flat(p - b.centre);
    return std::fabs(Dot(d, b.forward)) < b.halfLength && std::fabs(Dot(d, b.right)) < b.halfWidth;
}
std::array<Vec3, 4> Corners(const Box& b) {
    const Vec3 f = b.forward * b.halfLength, r = b.right * b.halfWidth;
    return {b.centre + f + r, b.centre + f - r, b.centre - f - r, b.centre - f + r};
}

float Inertia(const VehicleType& t) {
    return t.mass * (t.bodyHalfLength * t.bodyHalfLength + t.bodyHalfWidth * t.bodyHalfWidth) / 3.f;
}

}  // namespace

// ------------------------------------------------------------------------------------------ the body

void World::DrivePhysics(Car& car, float throttle, float steer, bool brake, float dt) {
    Vehicle& v = car.vehicle;
    if (!v.type || dt <= 0) return;
    const VehicleType& t = *v.type;
    car.physics = true;
    if (car.obstacleOn) {   // it stood: its footprint on the walk grid goes before it moves
        mNav.AddObstacleBox(car.obstaclePosition, car.obstacleForward, t.halfLength, t.halfWidth, -1);
        car.obstacleOn = false;
    }
    const int steps = std::clamp((int)std::ceil(dt / kStep), 1, kMaxSteps);
    const float h = dt / (float)steps;
    const float wallBounce = 0.1f + 0.3f * t.roadDampening, carBounce = 0.1f + 0.3f * t.carDampening;
    for (int step = 0; step < steps; ++step) {
        const Vehicle before = v;
        v.Handle(throttle, steer, brake, mNav.RoadAt(v.position) ? 1.f : kOffRoadTop, h);
        KerbBumps(car);
        const Vec3 velocityBefore = v.Velocity();
        bool touched = false;
        Contact wedged;
        if (!ResolveContacts(car, wallBounce, carBounce, touched) && !CarHitsCity(before, wedged) &&
            !CarHitsCar(car, before, wedged)) {
            // still wedged after every pass (a gap narrower than the car): the pose of the step before, which was free,
            // with the motion that the contacts left
            v.position = before.position;
            v.yaw = before.yaw;
        }
        if (touched) {   // what the contacts took off its speed belongs to the crash that began within the window
            if (car.impactLeft <= 0) car.impactLeft = kImpactWindow;
            car.impactSum += v.Velocity() - velocityBefore;
        }
        if (car.impactLeft > 0) {
            car.impactLeft -= h;
            if (car.impactLeft <= 1e-5f) FinishImpact(car);
        }
        CarMeetsPeople(car);
    }
    // the tyres squeal and smoke while it slides (car_wheels.wav, 0x4dfcd0's skid sound)
    const bool seen = DistanceXZ(v.position, mListener) < 70.f;
    if (v.sliding && std::fabs(v.speed) + std::fabs(v.sideSpeed) > 3.f) {
        if (mClock - car.skidSoundAt > 1.1f) {
            car.skidSoundAt = mClock;
            PlaySoundAt(kSkidSound, v.position, SoundKind::Engine, 1.f, false);
        }
        car.tyreSmokeDue += seen ? dt * 14.f : 0.f;
        Random& dice = mParticles.Dice();
        for (; car.tyreSmokeDue >= 1.f; car.tyreSmokeDue -= 1.f) {
            const Vec3 wheel(t.rearPivot.x, 0.15f, dice.Chance(0.5f) ? t.frontLeftPivot.z : t.frontRightPivot.z);
            mParticles.Emit(particles::TyreSmoke(), v.World().TransformPoint(wheel),
                            Vec3(dice.Range(-0.4f, 0.4f), 0.3f, dice.Range(-0.4f, 0.4f)), dice.Range(0.6f, 1.f));
        }
    }
    car.lastSpeed = v.speed;
}

bool World::ResolveContacts(Car& car, float wallBounce, float carBounce, bool& touched) {
    // Each pass takes one contact at the new pose: the car is moved out of it along its normal by the depth it went in
    // (its motion along the surface stays, so it slides past a pole or along a wall), and it bounces only when it
    // still moves into it. Several passes settle a corner (two walls) or a wall and a car at once.
    Vehicle& v = car.vehicle;
    const VehicleType& t = *v.type;
    auto note = [&](const Contact& c, bool metal) {   // the first contact of a crash says where it was
        if (!touched && car.impactLeft <= 0) {
            car.impactSum = Vec3();
            car.impactAt = c.point;
            car.impactNormal = c.normal;
            car.impactMetal = metal;
            car.impactCarId = c.car ? c.car->id : 0;
        } else if (c.car && !car.impactCarId) {
            car.impactCarId = c.car->id;
        }
        touched = true;
    };
    for (int pass = 0; pass < kContactPasses; ++pass) {
        Contact c;
        if (CarHitsProp(v, c)) {
            StreetProp& prop = *c.prop;
            const float into = -Dot(PointVelocity(v, Flat(c.point - v.position)), c.normal);
            if (into >= prop.BreakSpeed()) {   // it goes over; the car loses some of its speed
                mProps.KnockOver(prop, FlatNormal(v.Velocity(), c.normal * -1.f), mNav);
                const float keep = prop.SpeedKept();
                v.speed *= keep;
                v.sideSpeed *= keep;
                CrashEffects(car, c.point, c.normal, into * (1.f - keep) + 1.5f, prop.Metal());
                LogInfo("car %d knocks over %s at %.1f m/s", car.id, prop.model.c_str(), into);
            } else {
                v.position += c.normal * (c.depth + kSkin);
                Bounce(car, c, wallBounce, nullptr);
                note(c, prop.Metal());
            }
            continue;
        }
        if (CarHitsCity(v, c)) {
            v.position += c.normal * (c.depth + kSkin);
            Bounce(car, c, wallBounce, nullptr);
            note(c, true);
            continue;
        }
        if (CarHitsCar(car, v, c)) {
            Car& other = *c.car;
            Vehicle& o = other.vehicle;
            // apart by the depth, shared by the masses; a car of the AI on its way is not shoved sideways
            const bool ownWay = other.routeIndex < other.route.size() && other.HasDriver() && !other.physics;
            const float share = ownWay ? 1.f : std::max(50.f, o.type->mass) / (t.mass + std::max(50.f, o.type->mass));
            v.position += c.normal * ((c.depth + kSkin) * share);
            if (share < 1.f) o.position = o.position - c.normal * ((c.depth + kSkin) * (1.f - share));
            Bounce(car, c, carBounce, &other);
            note(c, true);
            continue;
        }
        return true;   // free
    }
    Contact c;
    return !CarHitsCity(v, c) && !CarHitsCar(car, v, c);
}

void World::KerbBumps(Car& car) {
    Vehicle& v = car.vehicle;
    const Vec3 forward = v.Forward();
    const bool front = mNav.RoadAt(v.position + forward * v.type->frontLeftPivot.x);
    const bool rear = mNav.RoadAt(v.position + forward * v.type->rearPivot.x);
    if (!car.axlesKnown) {
        car.frontOnRoad = front;
        car.rearOnRoad = rear;
        car.axlesKnown = true;
        return;
    }
    // over the kerb between the road and the pavement: a bump for each axle, a little speed lost
    const float pace = std::min(1.f, std::fabs(v.speed) / 8.f);
    if (front != car.frontOnRoad && std::fabs(v.speed) > 0.8f) {
        v.Bump(0.35f + 0.65f * pace);
        v.speed *= 0.985f;
    }
    if (rear != car.rearOnRoad && std::fabs(v.speed) > 0.8f) {
        v.Bump(0.25f + 0.45f * pace);
        v.pitch += 0.05f * pace;   // the back comes down after the front
    }
    car.frontOnRoad = front;
    car.rearOnRoad = rear;
}

bool World::CarHitsCity(const Vehicle& pose, Contact& contact) const {
    const Box b = BoxOf(pose);
    const std::function<bool(int)> isProp = [this](int object) { return mProps.Has(object); };
    auto solid = [&](int cx, int cz) {   // a prop's footprint is not: the props are met apart (CarHitsProp)
        return !mNav.GroundWalkable(cx, cz) && !mNav.AccessoriesOnly(cx, cz, isProp);
    };
    // the outline, a point every 0.3 m (a cell is 0.625 m: no wall cell slips between two)
    const float halfL = b.halfLength - 0.02f, halfW = b.halfWidth - 0.02f;
    const int alongCount = std::max(2, (int)std::ceil(2.f * halfL / kSampleSpacing));
    const int acrossCount = std::max(2, (int)std::ceil(2.f * halfW / kSampleSpacing));
    Vec3 sum;
    int hits = 0;
    std::vector<Vec3> inWall;
    auto test = [&](float along, float across) {
        const Vec3 p = b.centre + b.forward * along + b.right * across;
        if (!solid(NavGrid::CellOf(p.x), NavGrid::CellOf(p.z))) return;
        sum += p;
        ++hits;
        inWall.push_back(p);
    };
    for (int i = 0; i <= acrossCount; ++i) {
        const float across = -halfW + 2.f * halfW * (float)i / (float)acrossCount;
        test(halfL, across);
        test(-halfL, across);
    }
    for (int i = 1; i < alongCount; ++i) {
        const float along = -halfL + 2.f * halfL * (float)i / (float)alongCount;
        test(along, halfW);
        test(along, -halfW);
    }
    if (!hits) return false;
    contact = Contact();
    contact.point = sum * (1.f / (float)hits);
    // the wall's normal: away from the solid cells around the contact
    Vec3 away;
    const int cx = NavGrid::CellOf(contact.point.x), cz = NavGrid::CellOf(contact.point.z);
    for (int z = cz - 1; z <= cz + 1; ++z)
        for (int x = cx - 1; x <= cx + 1; ++x) {
            if (!solid(x, z)) continue;
            const Vec3 centre((x + 0.5f) * NavGrid::kCellSize, 0, (z + 0.5f) * NavGrid::kCellSize);
            const Vec3 d = Flat(contact.point - centre);
            away += d * (1.f / std::max(0.05f, Dot(d, d)));
        }
    contact.normal = FlatNormal(away, FlatNormal(pose.position - contact.point, pose.Forward() * -1.f));
    // the car's centre must be on the open side (a thin wall can give the far side's normal)
    if (Dot(contact.normal, Flat(pose.position - contact.point)) < 0 && Length(Flat(pose.position - contact.point)) > 0.3f)
        contact.normal = FlatNormal(pose.position - contact.point, contact.normal);
    // how far in: the deepest outline point's way out along the normal (cells of 0.625 m, so in steps of 2.5 cm)
    contact.depth = 0;
    for (const Vec3& p : inWall) {
        float out = kMaxWallDepth;
        for (float d = 0.025f; d < kMaxWallDepth; d += 0.025f) {
            const Vec3 q = p + contact.normal * d;
            if (!solid(NavGrid::CellOf(q.x), NavGrid::CellOf(q.z))) {
                out = d;
                break;
            }
        }
        contact.depth = std::max(contact.depth, out);
    }
    return true;
}

bool World::CarHitsProp(const Vehicle& pose, Contact& contact) {
    const Box b = BoxOf(pose);
    bool hit = false;
    float deepest = 0;
    mProps.ForEachStandingNear(pose.position.x, pose.position.z, b.halfLength + 0.5f, [&](StreetProp& p) {
        const Vec3 closest = ClosestOnBox(b, p.base);
        const float d = DistanceXZ(closest, p.base);
        if (d >= p.radius || p.radius - d <= deepest) return;
        deepest = p.radius - d;
        hit = true;
        contact.point = closest;
        contact.normal = d > 1e-3f ? FlatNormal(closest - p.base, Vec3(1, 0, 0))
                                   : FlatNormal(pose.position - p.base, pose.Forward() * -1.f);
        contact.depth = deepest;
        contact.prop = &p;
        contact.car = nullptr;
    });
    return hit;
}

bool World::CarHitsCar(const Car& car, const Vehicle& pose, Contact& contact) {
    const Box a = BoxOf(pose);
    bool hit = false;
    float deepest = 0;
    for (Car& other : mCars) {
        if (&other == &car || !other.vehicle.type) continue;
        const Box b = BoxOf(other.vehicle);
        const float reach = a.halfLength + b.halfLength + 0.5f;
        if (std::fabs(b.centre.x - a.centre.x) > reach || std::fabs(b.centre.z - a.centre.z) > reach) continue;
        // separating axes: the four sides' directions; the least overlap gives the normal
        float least = 1e9f;
        Vec3 axis;
        bool apart = false;
        for (const Vec3& n : {a.forward, a.right, b.forward, b.right}) {
            const float ra = a.halfLength * std::fabs(Dot(a.forward, n)) + a.halfWidth * std::fabs(Dot(a.right, n));
            const float rb = b.halfLength * std::fabs(Dot(b.forward, n)) + b.halfWidth * std::fabs(Dot(b.right, n));
            const float overlap = ra + rb - std::fabs(Dot(Flat(b.centre - a.centre), n));
            if (overlap <= 0) {
                apart = true;
                break;
            }
            if (overlap < least) least = overlap, axis = n;
        }
        if (apart || least <= deepest) continue;
        deepest = least;
        hit = true;
        if (Dot(axis, Flat(a.centre - b.centre)) < 0) axis = axis * -1.f;   // from the other car towards this one
        // where they touch: the corners of either inside the other, else between the nearest points
        Vec3 sum;
        int count = 0;
        for (const Vec3& p : Corners(a))
            if (InsideBox(b, p)) sum += p, ++count;
        for (const Vec3& p : Corners(b))
            if (InsideBox(a, p)) sum += p, ++count;
        contact.point = count ? sum * (1.f / (float)count) : (ClosestOnBox(a, b.centre) + ClosestOnBox(b, a.centre)) * 0.5f;
        contact.normal = axis;
        contact.depth = least;
        contact.car = &other;
        contact.prop = nullptr;
    }
    return hit;
}

float World::Bounce(Car& car, const Contact& contact, float restitution, Car* other) {
    Vehicle& v = car.vehicle;
    const VehicleType& t = *v.type;
    const Vec3 n = contact.normal;
    const Vec3 r1 = Flat(contact.point - v.position);
    Vec3 relative = PointVelocity(v, r1);
    float invMass = 1.f / t.mass, inertia1 = Inertia(t);
    Vec3 r2;
    float inertia2 = 1.f, invMass2 = 0;
    if (other) {
        const VehicleType& o = *other->vehicle.type;
        r2 = Flat(contact.point - other->vehicle.position);
        relative = relative - PointVelocity(other->vehicle, r2);
        invMass2 = 1.f / o.mass;
        inertia2 = Inertia(o);
    }
    const float into = Dot(relative, n);
    if (into >= 0) return 0;   // already moving apart
    auto resistance = [&](const Vec3& direction) {   // 1 / the mass the impulse meets along `direction` at the contact
        const float a = CrossY(r1, direction), b = other ? CrossY(r2, direction) : 0.f;
        return invMass + a * a / inertia1 + (other ? invMass2 + b * b / inertia2 : 0.f);
    };
    const float j = -(1.f + restitution) * into / resistance(n);
    Vec3 impulse = n * j;
    // friction along the contact, at most kWallFriction x the push: a glancing car slides on
    const Vec3 slip = relative - n * into;
    const float slipSpeed = Length(slip);
    if (slipSpeed > 1e-3f) {
        const Vec3 along = slip * (1.f / slipSpeed);
        impulse += along * std::max(-slipSpeed / resistance(along), -kWallFriction * j);
    }
    const Vec3 velocity = v.Velocity() + impulse * invMass;
    v.speed = Dot(velocity, v.Forward());
    v.sideSpeed = Dot(velocity, v.Right());
    v.yawRate += CrossY(r1, impulse) / inertia1;
    if (other) {
        Vehicle& o = other->vehicle;
        const Vec3 velocity2 = o.Velocity() - impulse * invMass2;
        const float force2 = Length(impulse) * invMass2;
        const bool ownWay = other->routeIndex < other->route.size() && other->HasDriver();
        if (other->physics || !ownWay || force2 > kAiStallForce) {
            // it moves as a body now; a car of the AI that was hit hard stands a moment, then drives on
            other->physics = true;
            if (ownWay && !other->keyDriven) other->stallLeft = std::max(other->stallLeft, kAiStallSeconds);
            o.speed = Dot(velocity2, o.Forward());
            o.sideSpeed = Dot(velocity2, o.Right());
            o.yawRate -= CrossY(r2, impulse) / inertia2;
        } else {
            o.speed = Dot(velocity2, o.Forward());   // a nudge: it goes on along its route
        }
    }
    return Length(impulse) * invMass;
}

void World::FinishImpact(Car& car) {
    const float force = Length(car.impactSum);
    car.impactLeft = 0;
    CrashEffects(car, car.impactAt, car.impactNormal, force, car.impactMetal);
    // the car it hit takes the same blow, by the ratio of their masses
    Car* other = car.impactCarId ? FindCar(car.impactCarId) : nullptr;
    car.impactCarId = 0;
    if (!other || other->wrecked || !other->vehicle.type) return;
    const float otherForce = force * car.vehicle.type->mass / std::max(50.f, other->vehicle.type->mass);
    if (otherForce > 2.f)
        DamageCar(*other, otherForce * otherForce * 4.f * other->vehicle.type->collisionArmor /
                              std::max(0.05f, other->vehicle.type->armor),
                  car.passengers.empty() ? nullptr : FindAgent(car.passengers.front()));
}

void World::CrashEffects(Car& car, const Vec3& at, const Vec3& normal, float force, bool metal) {
    if (force < 1.2f) return;
    Vehicle& v = car.vehicle;
    const VehicleType& t = *v.type;
    // the noise by its force (car_crash1-3, gangland.exe 0x4dfcd0) - at most one every 0.3 s per car
    if (force >= 2.f && mClock - car.crashSoundAt > 0.3f) {
        LogInfo("car %d crashes at %.1f m/s at %.1f, %.1f (towards %.2f, %.2f; ground owner %d)", car.id, force, at.x, at.z,
                normal.x, normal.z, mNav.AccessoryOwner(NavGrid::CellOf(at.x), NavGrid::CellOf(at.z)));
        car.crashSoundAt = mClock;
        PlaySoundAt(kCrashSounds[force > 7.f ? 2 : force > 4.f ? 1 : 0], at, SoundKind::Attack, 1.f, false,
                    std::clamp(force / 5.f, 0.45f, 1.f));
    }
    // the damage: milestone 11's crash rule (the speed lost squared x 4 x CollisionArmor; DamageCar x Armor)
    if (force > 2.f && !car.wrecked)
        DamageCar(car, force * force * 4.f * t.collisionArmor / std::max(0.05f, t.armor),
                  car.passengers.empty() ? nullptr : FindAgent(car.passengers.front()));
    // sparks off metal, dust off wood and leaves; a hard one also raises smoke
    if (DistanceXZ(at, mListener) < 70.f) {
        Random& dice = mParticles.Dice();
        const int sparks = metal ? std::min(28, (int)(force * 3.f)) : 0;
        for (int i = 0; i < sparks; ++i) {
            const Vec3 out = normal * dice.Range(0.5f, 1.5f) + Vec3(dice.Range(-1.f, 1.f), dice.Range(0.3f, 1.2f), dice.Range(-1.f, 1.f));
            mParticles.Emit(particles::Sparks(), at + Vec3(0, 0.5f, 0), out * dice.Range(2.f, 5.f), 0.05f);
        }
        const int puffs = !metal ? 6 : force > 5.f ? 3 : 0;
        for (int i = 0; i < puffs; ++i)
            mParticles.Emit(particles::Dust(), at + Vec3(dice.Range(-0.4f, 0.4f), 0.4f, dice.Range(-0.4f, 0.4f)),
                            normal * dice.Range(0.3f, 1.2f) + Vec3(0, 0.6f, 0), dice.Range(0.5f, 1.f));
    }
    // the view shakes when it happens near where the camera looks; the car jolts on its springs
    const float closeness = std::clamp(1.f - DistanceXZ(at, mListener) / 30.f, 0.f, 1.f);
    mShake = std::max(mShake, std::min(0.35f, force * 0.035f) * closeness);
    v.Bump(std::min(1.f, force / 10.f));
}

// ------------------------------------------------------------------------------------------ people

void World::CarMeetsPeople(Car& car) {
    Vehicle& v = car.vehicle;
    const VehicleType& t = *v.type;
    const Box b = BoxOf(v);
    Agent* driver = car.passengers.empty() ? nullptr : FindAgent(car.passengers.front());
    // who is ahead: idle civilians step aside when it comes slowly; men it may not hurt jump aside when it is fast
    std::vector<Agent*> touching, ahead;
    const float lookAhead = b.halfLength + 2.5f + std::fabs(v.speed) * 0.5f;
    mGrid.ForEachNear(b.centre.x, b.centre.z, lookAhead + 1.f, [&](Agent& a) {
        if (!a.alive || a.InVehicle() || a.removed) return;
        const Vec3 closest = ClosestOnBox(b, a.position);
        if (DistanceXZ(closest, a.position) < kPersonRadius) touching.push_back(&a);
        else if (mClock >= car.lookAheadIn) ahead.push_back(&a);
    });
    if (mClock >= car.lookAheadIn) {
        car.lookAheadIn = mClock + 0.25f;
        const float direction = v.speed >= 0 ? 1.f : -1.f;
        for (Agent* a : ahead) {
            const Vec3 d = Flat(a->position - b.centre);
            const float along = Dot(d, b.forward) * direction, across = Dot(d, b.right);
            if (along < 0 || along > lookAhead || std::fabs(across) > b.halfWidth + 0.8f) continue;
            const bool spared = mTuning.runOver == 0 || (mTuning.runOver == 1 && a->team == Team::Player);
            if (spared && std::fabs(v.speed) > kRunOverSpeed && along < b.halfLength + 2.f && a->pushLeft <= 0) {
                a->push = b.right * ((across >= 0 ? 1.f : -1.f) * 5.f);   // he jumps out of the way
                a->pushLeft = 0.35f;
            } else if (a->team == Team::Civilian && !a->IsMoving() && std::fabs(v.speed) < kRunOverSpeed) {
                StepAside(*a, car);
            }
        }
    }
    for (Agent* a : touching) {
        const Vec3 closest = ClosestOnBox(b, a->position);
        const Vec3 r = Flat(closest - v.position);
        // car -> man, and how far he is in its body (inside it: out through the nearest side)
        Vec3 n = FlatNormal(a->position - closest, b.forward);
        float overlap = kPersonRadius - DistanceXZ(closest, a->position);
        if (InsideBox(b, a->position)) {
            const Vec3 d = Flat(a->position - b.centre);
            const float along = Dot(d, b.forward), across = Dot(d, b.right);
            const float toSide = b.halfWidth - std::fabs(across), toEnd = b.halfLength - std::fabs(along);
            n = toSide < toEnd ? b.right * (across >= 0 ? 1.f : -1.f) : b.forward * (along >= 0 ? 1.f : -1.f);
            overlap = kPersonRadius + std::min(toSide, toEnd);
        }
        const float into = Dot(PointVelocity(v, r), n);
        // nobody stays inside the body: he is moved out to its side (or, with a wall behind him, the car gives way)
        auto clear = [&] {
            if (overlap <= 0) return;
            const Vec3 to = a->position + n * (overlap + 0.01f);
            if (mNav.WalkableAt(to)) a->position = Vec3(to.x, mNav.HeightAt(to), to.z);
            else v.position = v.position - n * overlap;
        };
        if (into <= 0.2f) {   // moving away from him or past him: brushed aside
            clear();
            continue;
        }
        bool go = true;
        const bool spared = mTuning.runOver == 0 || (mTuning.runOver == 1 && a->team == Team::Player);
        const Vec3 heading = FlatNormal(v.Velocity(), b.forward);
        if (!spared && into >= kRunOverSpeed) {
            if (mClock < a->carHitUntil) continue;
            a->carHitUntil = mClock + kHitAgainSeconds;
            const float damage = 15.f * (into - 2.f) * (into - 2.f) + 20.f * into;
            const Vec3 thrown = FlatNormal(n * 0.6f + heading * 0.6f, n);
            LogInfo("%s is run over at %.1f m/s (%.0f damage)", a->name.c_str(), into, damage);
            PlaySoundAt(kCrashSounds[0], a->position, SoundKind::Attack, 1.f, false, 0.7f);
            mShake = std::max(mShake, 0.06f * std::clamp(1.f - DistanceXZ(a->position, mListener) / 30.f, 0.f, 1.f));
            Damage(*a, damage, driver && driver != a ? driver : nullptr, true);
            if (a->alive) {   // knocked aside and down for a moment
                a->push = thrown * std::min(9.f, 1.f + into * 0.8f);
                a->pushLeft = 0.35f;
                if (a->stunImmune <= 0) a->paralyzed = std::max(a->paralyzed, 0.8f), a->stunLength = 0.8f;
            } else {   // the body is thrown a little before it falls
                const Vec3 to = a->position + thrown * std::min(2.5f, into * 0.25f);
                if (mNav.WalkableAt(to)) a->position = Vec3(to.x, mNav.HeightAt(to), to.z);
            }
            const Vec3 velocity = v.Velocity() - n * (into * kPersonMass / (t.mass + kPersonMass) * 1.5f);
            v.speed = Dot(velocity, v.Forward());
            v.sideSpeed = Dot(velocity, v.Right());
        } else if (into >= kStopForSpeed || spared) {
            // pushed aside: away from the car's line, a little forward
            Vec3 aside = n - heading * Dot(n, heading);
            if (Length(aside) < 0.1f) aside = b.right * (Dot(Flat(a->position - v.position), b.right) >= 0 ? 1.f : -1.f);
            a->push = FlatNormal(Normalize(aside) + heading * 0.3f, aside) * (into + 2.f);
            a->pushLeft = 0.25f;
            const Vec3 velocity = v.Velocity() - n * (into * kPersonMass / (t.mass + kPersonMass));
            v.speed = Dot(velocity, v.Forward());
            v.sideSpeed = Dot(velocity, v.Right());
            if (spared && into < kStopForSpeed) go = false;   // nobody is pushed by a crawling car: it waits
        } else {
            go = false;   // slow: the car stops for him (Q.10)
        }
        if (!go) {   // it stops against him, not in him
            const Vec3 velocity = v.Velocity() - n * into;
            v.speed = Dot(velocity, v.Forward());
            v.sideSpeed = Dot(velocity, v.Right());
            if (overlap > 0) v.position = v.position - n * overlap;
            if (a->team == Team::Civilian && !a->IsMoving()) StepAside(*a, car);
        } else if (a->alive) {
            clear();
        }
    }
}

// ------------------------------------------------------------------------------------------ drive-by

void World::UpdateDriveBy(Car& car, float dt) {
    car.flashLeft = std::max(0.f, car.flashLeft - dt);
    if (!mTuning.driveBy || car.wrecked || car.burnLeft > 0 || car.passengers.size() < 2 || !car.vehicle.type) return;
    const Agent* driver = FindAgent(car.passengers.front());
    if (!driver || driver->team != Team::Player) return;
    const Vehicle& v = car.vehicle;
    const VehicleType& t = *v.type;
    const Mat4 body = v.World();
    const Mat4 turn = Mat4::RotateY(v.yaw);
    for (size_t seat = 1; seat < car.passengers.size(); ++seat) {
        Agent* a = FindAgent(car.passengers[seat]);
        if (!a || !a->alive || !a->weapon || a->holdFire || a->Paralyzed() || mClock < a->driveByReady) continue;
        const WeaponDef& w = *a->weapon;
        if (w.IsMelee() || w.IsExplosive() || w.IsGasGrenade()) continue;   // nothing thrown out of a car
        if (!mNoAutoAttack.empty() && !AutoAttack(FamilyRelations::CombatFamily(*a))) continue;
        if (w.magazine > 0 && a->ammo <= 0) {   // a new magazine from the family's stock
            const int rounds = onReload ? std::clamp(onReload(*a, w), 0, w.magazine) : w.magazine;
            a->outOfAmmo = rounds <= 0;
            a->ammo = rounds;
            a->driveByReady = mClock + (rounds > 0 ? kDriveByReload : 3.f);
            continue;
        }
        // his seat's window and the arc he covers from it (the type's FiringPositionN; else left / right in turn)
        VehicleType::FiringPosition fp;
        if (seat < t.firingPositions.size()) {
            fp = t.firingPositions[seat];
        } else {
            const bool right = seat % 2 == 1;
            fp.position = Vec3(0, 1.3f, (right ? 1.f : -1.f) * t.halfWidth * 0.8f);
            fp.direction = right ? 90.f : 270.f;
        }
        const Vec3 muzzle = body.TransformPoint(fp.position);
        const float dir = fp.direction * kPi / 180.f;
        const Vec3 aim = turn.TransformPoint(Vec3(std::cos(dir), 0, std::sin(dir)));
        const float cosArc = std::cos(std::min(180.f, fp.arc * 0.5f) * kPi / 180.f);
        const float reach = std::min({w.range, a->type->Stats().visualRange, kDriveByReach});
        auto fits = [&](const Agent& o) {
            if (!o.alive || o.removed || o.InVehicle() || !AreEnemies(*a, o)) return false;
            if (o.hidden) return false;
            const Vec3 to = Flat(o.position - muzzle);
            const float d = Length(to);
            if (d > reach || d < 0.5f || Dot(to, aim) < cosArc * d) return false;
            return mNav.LineOfSight(muzzle, o.position);
        };
        Agent* target = a->targetId ? FindAgent(a->targetId) : nullptr;
        if (target && !fits(*target)) target = nullptr;
        if (!target) {
            float best = reach;
            mGrid.ForEachNear(muzzle.x, muzzle.z, reach, [&](Agent& o) {
                const float d = DistanceXZ(o.position, muzzle);
                if (d < best && fits(o)) best = d, target = &o;
            });
        }
        a->targetId = target ? target->id : 0;
        if (!target) continue;
        // the shot leaves from the window (FireShot / AimedShot start at the shooter); he rides on with the car
        const Vec3 seatAt = a->position;
        a->position = Vec3(muzzle.x, v.position.y, muzzle.z);
        FireShot(*a, *target);
        a->position = seatAt;
        car.flashAt = muzzle;
        car.flashLeft = 0.07f;
        // the pace of his attack animation: its length over the shots in it
        const CharacterAnimation* anim = a->Look()->FindAnimation(AttackAnimation(*a, false, false));
        const float pace = anim && anim->gpu.duration > 0 ? anim->gpu.duration / (float)std::max<size_t>(1, anim->attackTimes.size()) : 0.8f;
        a->driveByReady = mClock + std::clamp(pace, 0.15f, 2.f);
    }
}

}  // namespace reborn
