// SPDX-License-Identifier: GPL-3.0-or-later
// game/families/family.cpp - see family.h
#include "game/families/family.h"

#include "core/ini_file.h"
#include "core/strings.h"
#include "game/campaign/save_game.h"

#include <algorithm>
#include <cstdlib>

namespace reborn {

BossMode ParseBossMode(const std::string& name) {
    const std::string n = ToUpper(Trim(name));
    return n == "NOBOSS" ? BossMode::NoBoss : n == "PARTIAL" ? BossMode::Partial : n == "WAR" ? BossMode::War : BossMode::All;
}

const char* BossModeName(BossMode mode) {
    switch (mode) {
    case BossMode::NoBoss: return "NOBOSS";
    case BossMode::Partial: return "PARTIAL";
    case BossMode::War: return "WAR";
    default: return "ALL";
    }
}

namespace {
// the original's con1 setup: family.addammo(player, type, amount)
constexpr std::array<int, Family::kAmmoTypes> kStartAmmo = {100, 25, 0, 40, 0, 0};
constexpr int kStartMoney = 1000;   // family.addmoney(player, 1000)
}  // namespace

GameFeatures GameFeatures::FromScenario(const IniFile& scenario) {
    GameFeatures f;
    f.family = scenario.GetInt("features", "family", 0) != 0;
    f.economy = scenario.GetInt("features", "economy", 0) != 0;
    f.recruiting = scenario.GetInt("features", "recruiting", 0) != 0;
    f.phone = scenario.GetInt("features", "phone", 0) != 0;
    f.dynasty = scenario.GetInt("features", "dynasty", 0) != 0;
    // every other system builds on the family
    if (f.economy || f.recruiting || f.phone || f.dynasty) f.family = true;
    return f;
}

void Family::InitFromScenario(const IniFile& scenario) {
    name = scenario.Get("family", "name", "Your family");
    money = scenario.GetInt("family", "money", kStartMoney);
    ammo = kStartAmmo;
    const std::vector<std::string> values = SplitList(scenario.Get("family", "ammo"));
    for (size_t i = 0; i < values.size() && i < ammo.size(); ++i) ammo[i] = std::atoi(values[i].c_str());
    bossMode = ParseBossMode(scenario.Get("family", "bossmode", "ALL"));
}

void Family::Write(SaveWriter& out) const {
    out.Section("Family");
    out.Set("Name", name);
    out.Set("Money", money);
    std::string list;
    for (int a : ammo) list += (list.empty() ? "" : ",") + std::to_string(a);
    out.Set("Ammo", list);
    out.Set("BulletPool", bulletPool);
    std::string stock;
    for (int g : goods) stock += (stock.empty() ? "" : ",") + std::to_string(g);
    out.Set("Goods", stock);
    out.Set("BossMode", BossModeName(bossMode));
    out.Set("Boss", bossId);
    out.Set("BossIsNpc", bossIsNpc);
    std::string houses;
    for (int house : safehouses) houses += (houses.empty() ? "" : ",") + std::to_string(house);
    out.Set("Safehouses", houses);
    std::string leaders;
    for (int leader : caposottos) leaders += (leaders.empty() ? "" : ",") + std::to_string(leader);
    out.Set("Caposottos", leaders);
}

void Family::Read(const IniFile& save) {
    const IniFile::Section* s = save.Find("family");
    if (!s) return;
    name = SaveValue(*s, "name", name);
    money = s->GetInt("money", money);
    const std::vector<std::string> values = SplitList(SaveValue(*s, "ammo"));
    for (size_t i = 0; i < values.size() && i < ammo.size(); ++i) ammo[i] = std::atoi(values[i].c_str());
    bulletPool = std::clamp(s->GetInt("bulletpool", 0), 0, 2);
    goods = {};
    const std::vector<std::string> stock = SplitList(SaveValue(*s, "goods"));
    for (size_t i = 0; i < stock.size() && i < goods.size(); ++i) goods[i] = std::atoi(stock[i].c_str());
    bossMode = ParseBossMode(SaveValue(*s, "bossmode", "ALL"));
    bossId = s->GetInt("boss", 0);
    bossIsNpc = s->GetInt("bossisnpc", 0) != 0;
    safehouses.clear();
    for (const std::string& house : SplitList(SaveValue(*s, "safehouses"))) safehouses.push_back(std::atoi(house.c_str()));
    caposottos = {};
    const std::vector<std::string> leaders = SplitList(SaveValue(*s, "caposottos"));
    for (size_t i = 0; i < leaders.size() && i < caposottos.size(); ++i) caposottos[i] = std::atoi(leaders[i].c_str());
}

Family* FamilySystem::Find(int id) {
    for (Family& f : mFamilies)
        if (f.id == id) return &f;
    return nullptr;
}

Family& FamilySystem::Ensure(int id) {
    if (Family* f = Find(id)) return *f;
    Family& f = mFamilies.emplace_back();
    f.id = id;
    f.ai = id != 0;
    f.name = "Family " + std::to_string(id);
    return f;
}

}  // namespace reborn
