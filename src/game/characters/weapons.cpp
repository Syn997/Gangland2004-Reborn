// SPDX-License-Identifier: GPL-3.0-or-later
// game/characters/weapons.cpp - see weapons.h
#include "game/characters/weapons.h"

#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"

#include <cctype>

namespace reborn {

namespace {
const char* const kWeaponDir = "data/text/weaponproperties/";
const char* const kWeaponModelDir = "data/models/general/items/";
constexpr float kDecimetres = 0.1f;
}  // namespace

WeaponLibrary& GetWeapons() {
    static WeaponLibrary library;
    return library;
}

const WeaponDef* WeaponLibrary::Get(const std::string& idIn) {
    const std::string id = ToUpper(Trim(idIn));
    auto it = mWeapons.find(id);
    if (it != mWeapons.end()) return it->second.get();

    std::unique_ptr<WeaponDef> weapon;
    IniFile ini;
    if (!id.empty() && ini.Load(kWeaponDir + ToLower(id) + ".ini")) {
        weapon = std::make_unique<WeaponDef>();
        weapon->id = id;
        weapon->name = Trim(ini.Get("display", "name"));
        if (weapon->name.empty()) {   // no display name (melee weapons): "BASEBALLBATSPIKED" -> "Baseballbatspiked"
            weapon->name = ToLower(id);
            weapon->name[0] = (char)std::toupper((unsigned char)weapon->name[0]);
        }
        weapon->damage = ini.GetFloat("properties", "damage", weapon->damage);
        weapon->range = ini.GetFloat("properties", "range", 15) * kDecimetres;
        weapon->accuracy = ini.GetFloat("properties", "accuracy", weapon->accuracy);
        weapon->magazine = ini.GetInt("properties", "cycles", 0);
        weapon->attackState = ToUpper(ini.Get("properties", "attackstate", "ATTACK"));
        weapon->type = ToUpper(ini.Get("properties", "weapontype", "BULLET"));
        const std::string object = ini.Get("properties", "object");
        if (!object.empty()) weapon->model = kWeaponModelDir + object;
        const std::string display = ini.Get("display", "object");
        if (!display.empty()) weapon->displayModel = kWeaponModelDir + display;
        weapon->sound = ini.Get("sound", "file");
        weapon->cost = ini.GetInt("properties", "cost", 0);
        weapon->ammoUsage = ini.GetInt("properties", "ammousage", 0);
        weapon->ammoPool = ini.Get("properties", "ammopool").empty() ? -1 : ini.GetInt("properties", "ammopool", -1);
        weapon->description = Trim(ini.Get("display", "descname"));
        weapon->usedBy = Trim(ini.Get("display", "usedby"));
        weapon->ammoIcon = ToLower(Trim(ini.Get("properties", "ammoicon")));
        weapon->category = ini.GetInt("display", "category", 0);
    } else if (!id.empty() && id != "NONE") {
        LogWarn("unknown weapon %s", id.c_str());
    }
    return mWeapons.emplace(id, std::move(weapon)).first->second.get();
}

}  // namespace reborn
