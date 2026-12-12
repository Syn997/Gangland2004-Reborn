// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/world/balance.h - Reborn's balance rules (milestone T.5)
// =====================================================================================================
//  Where the original plays unfairly, Reborn can play differently. Every such rule is here, switched by one
//  setting (Settings, Gameplay: Balance = Reborn | Original), and its numbers come from
//  data/text/reborn/balance.ini when that file exists (read through the VFS, so a mod can ship one):
//
//      [Stun]
//      Immunity = 3        ; after a stun ends the man cannot be stunned again for as long as it lasted, at most this
//      Spray    = 3        ; pepper / acid spray stuns this long (original 5)
//      Fist     = 1        ; stun fists and bats (original 1)
//      Poison   = 8        ; the poison (original 15)
//
//      [Damage]
//      Guns     = 2        ; guns (WeaponType BULLET) hit this many times as hard (original 1): with the original's
//                          ; spread (+-3.8 m at 12 m for the hero's handgun) and armour a 1:1 gunfight took minutes
//
//  With Balance = Original every rule is the original's (the numbers in the comments), whatever the file says.
// =====================================================================================================
#pragma once

namespace reborn {

struct BalanceRules {
    bool reborn = true;          // false: the original's rules
    // the stun lock: in the original a stunned man can be stunned again at once, and each hit starts the
    // time again (miParalyzeUntilTime = now + time, the longer one kept), so a pepper spray keeps him down
    float stunImmunity = 3.f;
    float sprayStun = 3.f;
    float fistStun = 1.f;
    float poisonStun = 8.f;
    float gunDamage = 2.f;   // a factor on the damage of guns (WeaponType BULLET)

    /// The factor on a weapon's damage (1: as the original).
    float DamageFactor(const char* weaponType) const;

    /// How long a weapon of this WeaponType stuns (0: it does not).
    float StunSeconds(const char* weaponType) const;
};

/// The rules of the running game (Reborn's numbers from balance.ini once, then switched by the setting).
const BalanceRules& GetBalance();
/// The setting: Reborn's rules or the original's (App, at the start of each game and when the setting changes).
void SetRebornBalance(bool reborn);

}  // namespace reborn
