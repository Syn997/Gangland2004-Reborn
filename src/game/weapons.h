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
//      [Display]  Name = Revolver ...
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

    bool IsMelee() const { return type == "HIT"; }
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
