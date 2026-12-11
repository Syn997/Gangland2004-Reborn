// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/characters/weapons.h - Weapon types (data/text/weaponproperties/<weapon>.ini)
// =====================================================================================================
//      [Properties]
//      Damage = 20            hit points per hit
//      Range = 210            decimetres (21 m)
//      Accuracy = 40          percent
//      Cycles = 6             shots per magazine (0 = endless, e.g. fists)
//      AttackState = SHOOTHANDGUN     character animation used to attack (default ATTACK)
//      WeaponType = BULLET    BULLET, HIT (melee), ACIDSPRAY ...
//      Object = weapons/handgun.mmo   model in data/models/general/items/, held in the hand
//      Cost = 4000            price at an arms dealer
//      AmmoPool = 0           the family's ammunition stock it uses (0 bullets, 3 medikits, 4 explosives,
//                             5 chemicals; no key = needs no ammunition)
//      AmmoUsage = 1          taken from the stock per shot
//      [Display]  Name, DescName, UsedBy (texts), Category (4 = never sold)
//      [Sound]    File = data/sound/attack/barrel1.wav
//
//  Weapon models have a "weapon" layer (grip at the origin, barrel along -Z) and an "attack" layer
//  with the muzzle flash.
// =====================================================================================================
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace reborn {

struct WeaponDef {
    std::string id;              // file name without .ini, upper case: "HANDGUN"
    std::string name;            // display name
    float damage = 10;
    float range = 1.5f;          // metres
    float accuracy = 50;         // percent
    int magazine = 0;            // shots before reloading (0 = never reload)
    std::string attackState = "ATTACK";
    std::string type = "BULLET";
    std::string model;           // virtual path of the .mmo (may be empty)
    std::string displayModel;    // [Display] Object: the shop's model (weapons/<name>_ui.mmo; 0x4d0040), may be empty
    std::string sound;
    int cost = 0;                // arms dealer price (0 = not for sale)
    int ammoPool = -1;           // family ammunition stock (-1 = none needed)
    int ammoUsage = 0;           // per shot
    std::string description;     // [Display] DescName
    std::string usedBy;          // [Display] UsedBy
    std::string ammoIcon;        // [Properties] AmmoIcon: its picture in the HUD (characterinfo/<icon>.png)
    int category = 0;            // [Display] Category: 0 handguns, 1 machine guns, 2 shotguns, 3 rifles, 4 not sold

    bool NeedsAmmo() const { return ammoPool >= 0 && ammoUsage > 0 && magazine > 0; }
    /// Milestone Q.10: a gun of the bullet pools 0-2 fires the family's chosen bullets (0x4ab1c4: pool < 3 and a
    /// usage): normal, dum-dum or explosive; damage x (1 + 0.5 x pool) (0x4ab31c).
    bool UsesBulletType() const { return ammoPool >= 0 && ammoPool < 3 && ammoUsage > 0 && magazine > 0; }
    static float BulletDamageFactor(int pool) { return pool >= 0 && pool < 3 ? 1.f + 0.5f * (float)pool : 1.f; }

    bool IsMelee() const { return type.compare(0, 3, "HIT") == 0; }   // HIT, HIT_PARALYZE, HIT_POISON
    bool IsGasGrenade() const { return type == "GASGRENADE"; }       // lands at the target: World::GasCloud
    /// Explosives (milestone 9D.9, gangland.exe 0x4ab520 by weapon type): dynamite is thrown (0x4e5610), the bazooka
    /// fires a rocket (0x4e2170), grenades (0x4e7a00). The blast (0x4e1c70) has its own damage and radius, set by the
    /// thrown object, not the weapon's Damage: (radius - distance) x damage / radius. HANDGRENADE is no type the
    /// exe knows (0x4cfca0 makes it BULLET), so the Goombah's hand grenade stays a shot as in the original.
    bool IsExplosive() const { return type == "DYNAMITE" || type == "BAZOOKA" || type == "GRENADE" || type == "CLUSTERBOMB"; }
    float BlastDamage() const { return type == "DYNAMITE" ? 800.f : type == "BAZOOKA" ? 200.f : 150.f; }
    float BlastRadius() const { return type == "DYNAMITE" ? 4.f : type == "BAZOOKA" ? 7.f : 6.f; }   // metres
    /// Flight time per metre: thrown 0.2 s (0x4e56e0, at most the fuse, 1.5-2 s), the rocket 0.05 s (0x4e2390).
    float FlightSecondsPerMetre() const { return type == "BAZOOKA" ? 0.05f : 0.2f; }
    /// Seconds a hit paralyzes the victim (gangland.exe FUN_004ab520, by weapon type): HIT_PARALYZE 1 s
    /// (refreshed by every further hit), ACIDSPRAY / PEPPERSPRAY 5 s, HIT_POISON 15 s; others 0.
    float ParalyzeSeconds() const {
        return type == "HIT_PARALYZE" ? 1.f : (type == "ACIDSPRAY" || type == "PEPPERSPRAY") ? 5.f : type == "HIT_POISON" ? 15.f : 0.f;
    }
};

class WeaponLibrary {
public:
    /// "HANDGUN", "tommygun" ... (case-insensitive). Null if there is no such file.
    const WeaponDef* Get(const std::string& id);

private:
    std::map<std::string, std::unique_ptr<WeaponDef>> mWeapons;   // null entry = missing
};

/// The engine-wide weapon library.
WeaponLibrary& GetWeapons();

}  // namespace reborn
