// game/weapons.cpp - see weapons.h
#include "game/weapons.h"

#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"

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
        weapon->name = ini.Get("display", "name", id);
        weapon->damage = ini.GetFloat("properties", "damage", weapon->damage);
        weapon->range = ini.GetFloat("properties", "range", 15) * kDecimetres;
        weapon->accuracy = ini.GetFloat("properties", "accuracy", weapon->accuracy);
        weapon->magazine = ini.GetInt("properties", "cycles", 0);
        weapon->attackState = ToUpper(ini.Get("properties", "attackstate", "ATTACK"));
        weapon->type = ToUpper(ini.Get("properties", "weapontype", "BULLET"));
        const std::string object = ini.Get("properties", "object");
        if (!object.empty()) weapon->model = kWeaponModelDir + object;
        weapon->sound = ini.Get("sound", "file");
    } else if (!id.empty() && id != "NONE") {
        LogWarn("unknown weapon %s", id.c_str());
    }
    return mWeapons.emplace(id, std::move(weapon)).first->second.get();
}

}  // namespace reborn
