// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/characters/weapon_upgrades.h - Buying better weapons for your men (milestone 9.7)
// =====================================================================================================
//  The original (gangland.exe, the arms dealer's BuyWeapons window 0x406310 / 0x4078d0 / 0x407fe0 / 0x408490):
//    * A man carries one weapon: an index into his character type's [AvailableWeapons] list (Character+0x100,
//      FUN_004a9c90). The list is the type's upgrade path (gunman: the handguns, from the plain one up).
//    * The window shows the character types of your men there, with how many of each; for the chosen type up to
//      three weapons of its list (weapons of [Display] Category 4 - fists, specials - are never sold).
//    * A weapon's price is paid for every man of that type who does not have it yet: its Cost minus the Cost of
//      the weapon he carries now ("Price: $%d"); when nobody needs it the card says "Bought".
//    * Buying gives it to each of those men whose list has it after his present weapon (charactercmd.buyweapon,
//      family command 0x1B): a man is never given a worse weapon.
//    * Each owned arms dealer also delivers ammunition by the minute ("Deliver: %d / minute") - milestone 9b.
// =====================================================================================================
#pragma once

#include <string>
#include <vector>

namespace reborn {

class CharacterType;
struct Agent;
struct WeaponDef;

namespace upgrades {

/// Position of a weapon in the type's [AvailableWeapons] list, -1 if it is not in it.
int ListIndex(const CharacterType* type, const std::string& weaponId);
/// The weapons the arms dealer offers this type: its list without Category 4 and unpriced ones.
std::vector<const WeaponDef*> Offers(const CharacterType* type);
/// The man can take this weapon: it is in his list after the one he carries and costs more.
bool CanUpgrade(const Agent& man, const WeaponDef& weapon);
/// What the weapon costs for him: its Cost minus the Cost of his present weapon (0 if he cannot take it).
int Price(const Agent& man, const WeaponDef& weapon);

}  // namespace upgrades
}  // namespace reborn
