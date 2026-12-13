// SPDX-License-Identifier: GPL-3.0-or-later
// game/world/balance.cpp - see balance.h
#include "game/world/balance.h"

#include "core/ini_file.h"
#include "core/log.h"

#include <algorithm>
#include <cstring>

namespace reborn {

namespace {

BalanceRules gReborn, gOriginal;
bool gUseReborn = true, gLoaded = false;

void Load() {
    if (gLoaded) return;
    gLoaded = true;
    gOriginal.reborn = false;
    gOriginal.stunImmunity = 0;
    // gangland.exe 0x4ab520, by WeaponType; every hit sets the time again
    gOriginal.sprayStun = 5;    // WeaponType ACIDSPRAY / PEPPERSPRAY
    gOriginal.fistStun = 1;     // HIT_PARALYZE
    gOriginal.poisonStun = 15;  // HIT_POISON
    gOriginal.gunDamage = 1;
    gOriginal.shotgunDamage = 1;
    IniFile ini;
    if (!ini.Load("data/text/reborn/balance.ini")) return;   // Reborn's own defaults (balance.h)
    gReborn.stunImmunity = ini.GetFloat("stun", "immunity", gReborn.stunImmunity);
    gReborn.sprayStun = ini.GetFloat("stun", "spray", gReborn.sprayStun);
    gReborn.fistStun = ini.GetFloat("stun", "fist", gReborn.fistStun);
    gReborn.poisonStun = ini.GetFloat("stun", "poison", gReborn.poisonStun);
    gReborn.gunDamage = std::max(0.f, ini.GetFloat("damage", "guns", gReborn.gunDamage));
    gReborn.shotgunDamage = std::max(0.f, ini.GetFloat("damage", "shotguns", gReborn.shotgunDamage));
    LogInfo("balance: data/text/reborn/balance.ini");
}

}  // namespace

float BalanceRules::StunSeconds(const char* type) const {
    if (std::strcmp(type, "HIT_PARALYZE") == 0) return fistStun;
    if (std::strcmp(type, "ACIDSPRAY") == 0 || std::strcmp(type, "PEPPERSPRAY") == 0) return sprayStun;
    if (std::strcmp(type, "HIT_POISON") == 0) return poisonStun;
    return 0;
}

float BalanceRules::DamageFactor(const char* type, const char* weaponId) const {
    const float gun = std::strcmp(type, "BULLET") == 0 ? gunDamage : 1.f;
    return gun * (std::strncmp(weaponId, "SHOTGUN", 7) == 0 ? shotgunDamage : 1.f);
}

const BalanceRules& GetBalance() {
    Load();
    return gUseReborn ? gReborn : gOriginal;
}

void SetRebornBalance(bool reborn) {
    gUseReborn = reborn;
}

}  // namespace reborn
