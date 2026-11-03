// =====================================================================================================
//  game/weapons.h - Weapon types (data/text/weaponproperties/<weapon>.ini)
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
    std::string sound;
    int cost = 0;                // arms dealer price (0 = not for sale)
    int ammoPool = -1;           // family ammunition stock (-1 = none needed)
    int ammoUsage = 0;           // per shot
    std::string description;     // [Display] DescName
    std::string usedBy;          // [Display] UsedBy
    std::string ammoIcon;        // [Properties] AmmoIcon: its picture in the HUD (characterinfo/<icon>.png)
    int category = 0;            // [Display] Category: 0 handguns, 1 machine guns, 2 shotguns, 3 rifles, 4 not sold

    bool NeedsAmmo() const { return ammoPool >= 0 && ammoUsage > 0 && magazine > 0; }

    bool IsMelee() const { return type.compare(0, 3, "HIT") == 0; }   // HIT, HIT_PARALYZE, HIT_POISON
    bool IsGasGrenade() const { return type == "GASGRENADE"; }       // lands at the target: World::GasCloud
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
