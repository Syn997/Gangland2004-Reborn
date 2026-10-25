// game/family.cpp - see family.h
#include "game/family.h"

#include "core/ini_file.h"
#include "core/strings.h"
#include "game/save_game.h"

#include <cstdlib>

namespace reborn {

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
    name = scenario.Get("family", "name", "Mangano");
    money = scenario.GetInt("family", "money", kStartMoney);
    ammo = kStartAmmo;
    const std::vector<std::string> values = SplitList(scenario.Get("family", "ammo"));
    for (size_t i = 0; i < values.size() && i < ammo.size(); ++i) ammo[i] = std::atoi(values[i].c_str());
    bossMode = ToLower(scenario.Get("family", "bossmode", "all")) == "noboss" ? BossMode::NoBoss : BossMode::All;
}

void Family::Write(SaveWriter& out) const {
    out.Section("Family");
    out.Set("Name", name);
    out.Set("Money", money);
    std::string list;
    for (int a : ammo) list += (list.empty() ? "" : ",") + std::to_string(a);
    out.Set("Ammo", list);
    out.Set("BossMode", bossMode == BossMode::All ? "ALL" : "NOBOSS");
    out.Set("Boss", bossId);
    out.Set("BossIsNpc", bossIsNpc);
    std::string houses;
    for (int id : safehouses) houses += (houses.empty() ? "" : ",") + std::to_string(id);
    out.Set("Safehouses", houses);
}

void Family::Read(const IniFile& save) {
    const IniFile::Section* s = save.Find("family");
    if (!s) return;
    name = SaveValue(*s, "name", name);
    money = s->GetInt("money", money);
    const std::vector<std::string> values = SplitList(SaveValue(*s, "ammo"));
    for (size_t i = 0; i < values.size() && i < ammo.size(); ++i) ammo[i] = std::atoi(values[i].c_str());
    bossMode = SaveValue(*s, "bossmode") == "NOBOSS" ? BossMode::NoBoss : BossMode::All;
    bossId = s->GetInt("boss", 0);
    bossIsNpc = s->GetInt("bossisnpc", 0) != 0;
    safehouses.clear();
    for (const std::string& id : SplitList(SaveValue(*s, "safehouses"))) safehouses.push_back(std::atoi(id.c_str()));
}

}  // namespace reborn
