// SPDX-License-Identifier: GPL-3.0-or-later
// game/characters/weapon_upgrades.cpp - see weapon_upgrades.h
#include "game/characters/weapon_upgrades.h"
#include "game/economy/price_rules.h"

#include "core/strings.h"
#include "game/characters/character_library.h"
#include "game/characters/weapons.h"
#include "game/world/world.h"

namespace reborn::upgrades {

int ListIndex(const CharacterType* type, const std::string& weaponId) {
    if (!type) return -1;
    const std::vector<std::string>& list = type->Stats().availableWeapons;
    const std::string id = ToUpper(weaponId);
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i] == id) return (int)i;
    return -1;
}

std::vector<const WeaponDef*> Offers(const CharacterType* type) {
    std::vector<const WeaponDef*> offers;
    if (!type) return offers;
    for (const std::string& id : type->Stats().availableWeapons)
        if (const WeaponDef* w = GetWeapons().Get(id); w && w->category != 4 && w->cost > 0) offers.push_back(w);
    return offers;
}

bool CanUpgrade(const Agent& man, const WeaponDef& weapon) {
    const int target = ListIndex(man.type, weapon.id);
    if (target < 0) return false;
    const int present = man.weapon ? ListIndex(man.type, man.weapon->id) : -1;
    const int presentCost = man.weapon ? man.weapon->cost : 0;
    return target > present && presentCost < weapon.cost;
}

int Price(const Agent& man, const WeaponDef& weapon) {
    if (!CanUpgrade(man, weapon)) return 0;
    return GamePrices().Weapon(weapon.cost - (man.weapon ? man.weapon->cost : 0));   // x the sandbox's price level
}

}  // namespace reborn::upgrades
