// modes/tactical_mode.cpp - TacticalMode: setup, saving, the frame, selection and orders, features (see tactical_mode.h, tactical_internal.h)
#include "modes/tactical_mode.h"
#include "modes/tactical_internal.h"

#include "audio/audio.h"
#include "core/localization.h"
#include "core/original_text.h"
#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/weapon_upgrades.h"
#include "game/character_library.h"
#include "game/level.h"
#include "game/profiles.h"
#include "game/save_game.h"
#include "game/scenario.h"
#include "game/weapons.h"
#include "modes/view_helpers.h"
#include "render/camera.h"
#include "render/lighting.h"
#include "render/renderer.h"
#include "ui/ui.h"

#include <algorithm>
#include <map>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace reborn {

using namespace tactical;

REBORN_REGISTER_GAME_MODE("movement", TacticalMode);

// ================================================================================================ setup

bool TacticalMode::Start(GameContext& ctx) {
    const IniFile& ini = ctx.scenario.ini;
    mWorld.Init(ctx.level);
    OpenBuildings(ctx, ini);
    mFeatures = GameFeatures::FromScenario(ini);
    // a saved game remembers which systems the mission had switched on by then
    if (ctx.restore && ctx.restore->Find("features")) mFeatures = GameFeatures::FromScenario(*ctx.restore);
    if (mFeatures.family) {
        mFamily.InitFromScenario(ini);
        if (ctx.restore) mFamily.Read(*ctx.restore);
    }
    WorldTuning& tuning = mWorld.Tuning();
    tuning.damageScale = ini.GetFloat("combat", "damagescale", 1.f);
    const Difficulty difficulty = (Difficulty)std::clamp(ctx.difficulty, 0, 2);
    tuning.playerDamageTaken = PlayerDamageTaken(difficulty);
    tuning.enemyDamageTaken = EnemyDamageTaken(difficulty);
    // automated runs only: [Test] PlayerDamageTaken scales what your men take, so a test can check a
    // mission's script flow (its end) without depending on how the autopilot fights
    if (ctx.automatedTest) {
        tuning.playerDamageTaken *= ini.GetFloat("test", "playerdamagetaken", 1.f);
        const std::vector<std::string> hurt = SplitList(ini.Get("test", "hurtleader"));
        if (hurt.size() == 2) {
            mTestHurtAt = (float)std::atof(hurt[0].c_str());
            mTestHurtDamage = (float)std::atof(hurt[1].c_str());
        }
        mTestAttackCivilianAt = ini.GetFloat("test", "attackcivilian", -1);
        for (const std::string& t : SplitList(ini.Get("test", "extort"))) mTestExtortAt.push_back((float)std::atof(t.c_str()));
        mTestCrouchAt = ini.GetFloat("test", "crouch", -1);
        const std::vector<std::string> hurtType = SplitList(ini.Get("test", "hurttype"));
        if (hurtType.size() == 4) mTestHurtFamily = std::atoi(hurtType[3].c_str());   // optional: of this family
        if (hurtType.size() >= 3) {
            mTestHurtTypeAt = (float)std::atof(hurtType[0].c_str());
            mTestHurtType = ToUpper(hurtType[1]);
            mTestHurtTypeDamage = (float)std::atof(hurtType[2].c_str());
        }
    }

    if (ctx.restore) {   // a saved game: buildings opened during play, and ids above the saved ones
        for (const std::string& idText : SplitList(ctx.restore->Get("world", "openbuildings")))
            OpenBuildingNow(ctx, std::atoi(idText.c_str()));
        mWorld.SetNextId(ctx.restore->GetInt("world", "nextid", 1));
        mTime = ctx.restore->GetFloat("world", "time", 0);
        mWorldTime = ctx.restore->GetFloat("world", "worldtime", mTime);
        mRestoredFog = ctx.restore->Get("world", "explored");
        mWorld.Relations().Load(ctx.restore->Get("world", "alliances"));
        mCapoXpCap = ctx.restore->GetInt("world", "capoxpcap", -1);
    }
    mFogOfWar = ini.GetInt("scenario", "fogofwar", 1) != 0;
    if (mFeatures.economy) StartEconomy(ctx, ctx.restore);

    const uint32_t seed = (uint32_t)ini.GetInt("units", "seed", 7);
    const float poorPercentage = ctx.level.Info().GetFloat("environment", "poorpercentage", 20.f);
    mWorld.SpawnCivilians(ini.GetInt("units", "civilians", 40), seed, poorPercentage,
                          ListOrDefault(ini.Get("units", "civiliantypes"), World::DefaultCivilianTypes()));
    if (mFeatures.dynasty) SpawnBeauties(ctx);   // before the traffic: it reseeds the world's dice again
    mWorld.SpawnTraffic(ini.GetInt("units", "traffic", 6), seed + 1, ctx.renderer.Models(),
                        ListOrDefault(ini.Get("units", "traffictypes"), World::DefaultTrafficTypes()));
    if (ini.GetInt("units", "police", 1) != 0) SpawnPolice(ctx);
    if (ctx.restore) {
        for (const std::string& entry : SplitList(ctx.restore->Get("world", "wanted"))) {   // "family:level"
            const size_t colon = entry.find(':');
            if (colon != std::string::npos)
                mWorld.SetWanted(std::atoi(entry.c_str()), (float)std::atof(entry.c_str() + colon + 1));
        }
        RestoreUnits(ctx, *ctx.restore);
    } else {
        SpawnPlayerUnits(ini);
        SpawnEnemies(ini);
        SpawnPlayerCar(ctx, ini);
    }
    if (mFeatures.dynasty) StartDynasty(ctx, ctx.restore);
    mTestDynasty = ctx.automatedTest && ini.GetInt("test", "dynasty", 0) != 0;
    mTestReportFamiliesAt = ctx.automatedTest ? ini.GetFloat("test", "reportfamilies", -1) : -1.f;
    mTestReportXpAt = ctx.automatedTest ? ini.GetFloat("test", "reportxp", -1) : -1.f;
    if (std::vector<std::string> buy = SplitList(ini.Get("test", "buyweapon")); ctx.automatedTest && buy.size() >= 2) {
        mTestBuyAt = (float)std::atof(buy[0].c_str());
        mTestBuy.assign(buy.begin() + 1, buy.end());
    }
    mTestShopAt = ctx.automatedTest ? ini.GetFloat("test", "openshop", -1) : -1.f;
    if (const std::vector<std::string> add = SplitList(ini.Get("test", "addxp")); ctx.automatedTest && add.size() == 2) {
        mTestAddXpAt = (float)std::atof(add[0].c_str());
        mTestAddXp = (float)std::atof(add[1].c_str());
    }

    mWorld.onBoard = [this](Agent& agent, Car& car) {
        if (agent.team != Team::Player) return;
        car.selected = true;
        Say(TrF("%1 gets into the %2", {Tr(agent.name), car.vehicle.type->id}));
    };
    mWorld.onReload = [this](Agent& agent, const WeaponDef& weapon) { return ReloadFromStock(agent, weapon); };
    mWorld.onUseMedikit = [this](Agent& agent) {
        // your family's medikits (ammo pool 3) with the weapons system on
        if (agent.team == Team::Player) {
            if (!mFeatures.recruiting) return true;
            int& medikits = mFamily.ammo[Family::kMedikitPool];
            if (medikits <= 0) return false;
            --medikits;
            return true;
        }
        // everybody else: his family's stock (the original's AI families use theirs), else a few of his own
        // (Reborn: kOwnMedikits) - nobody heals for ever
        if (int* stock = FamilyMedikits(agent)) {
            if (*stock <= 0) return false;
            --*stock;
            return true;
        }
        if (agent.medikits < 0) agent.medikits = kOwnMedikits;
        if (agent.medikits <= 0) return false;
        --agent.medikits;
        return true;
    };
    mWorld.onDeath = [this](Agent& victim, Agent*) {
        if (victim.team == Team::Player) Say(TrF("%1 is down!", {Tr(victim.name)}));
        if (mDynastyStarted) mDynasty.OnDeath(victim);
    };
    mWorld.onHit = [this](Agent& victim, Agent&) {
        if (mDynastyStarted) mDynasty.OnHit(victim, mWorldTime);
    };
    // your men's level-ups are announced with the reward sound (0x4c9d60)
    mWorld.onLevelUp = [this](Agent& agent, const char* kind, int level) {
        LogInfo("levels: %s (%s) %s level %d, %d XP", agent.name.c_str(), agent.type->Id().c_str(), kind, level, agent.xp);
        if (agent.team != Team::Player) return;
        const bool hero = leaders::KindOf(agent.type) == leaders::Kind::Hero;
        const std::string kindText = kind;
        const uint32_t message = !hero ? text::kGainedLevel
                              : kindText == "business"   ? text::kBusinessLevel
                              : kindText == "leadership" ? text::kLeadershipLevel
                                                         : text::kCombatLevel;
        Say(OriginalFormat(message, {agent.name, std::to_string(level)}));
        GetAudio().PlaySound(kCollectSound, 0.7f);
    };
    if (ctx.automatedTest && !ctx.restore) StartTestSequence(ini);
    return true;
}

// ================================================================================================ saving

bool TacticalMode::CanSave(std::string& reason) const {
    if (!PlayerInputEnabled()) {
        reason = "You cannot save right now.";
        return false;
    }
    return true;
}

void TacticalMode::WriteSave(SaveWriter& out) {
    out.Section("Features");
    out.Set("Family", mFeatures.family);
    out.Set("Economy", mFeatures.economy);
    out.Set("Recruiting", mFeatures.recruiting);
    out.Set("Phone", mFeatures.phone);
    out.Set("Dynasty", mFeatures.dynasty);
    if (mFeatures.family) mFamily.Write(out);
    if (mEconomy.Ready()) mEconomy.Write(out);
    if (mDynastyStarted) mDynasty.Write(out);
    out.Section("World");
    out.Set("NextId", mWorld.NextId());
    out.Set("Time", mTime);
    out.Set("WorldTime", mWorldTime);
    std::string open;
    for (int id : mOpenBuildings) open += (open.empty() ? "" : ",") + std::to_string(id);
    out.Set("OpenBuildings", open);
    if (mMinimap.HasMap()) out.Set("Explored", mMinimap.SaveFog());
    out.Set("Alliances", mWorld.Relations().Save());
    std::string wanted;
    for (const auto& [family, level] : mWorld.WantedLevels())
        if (level > 0) wanted += (wanted.empty() ? "" : ",") + std::to_string(family) + ":" + std::to_string((int)level);
    out.Set("Wanted", wanted);
    out.Set("CapoXpCap", mCapoXpCap);

    // the gang first (in order: the first one leads), then everybody else who matters
    std::vector<const Agent*> units;
    for (int id : mPlayerIds)
        if (const Agent* a = mWorld.FindAgent(id)) units.push_back(a);
    for (const Agent& a : mWorld.Agents())
        if (a.team != Team::Civilian && std::find(units.begin(), units.end(), &a) == units.end()) units.push_back(&a);
    int n = 0;
    for (const Agent* a : units) {
        if (!a->alive) continue;
        out.Section("Unit" + std::to_string(++n));
        out.Set("Id", a->id);
        out.Set("Type", a->type->Id());
        out.Set("Team", TeamName(a->team));
        out.Set("Name", a->name);
        out.Set("X", a->position.x);
        out.Set("Z", a->position.z);
        out.Set("Yaw", a->yaw);
        out.Set("Health", a->health);
        out.Set("Weapon", a->weapon ? a->weapon->id : std::string());
        out.Set("Ammo", a->ammo);
        out.Set("Vehicle", a->vehicleId);
        out.Set("Skin", a->skin);
        out.Set("Selected", a->selected);
        out.Set("Idle", a->idleState);
        out.Set("Family", a->family);
        out.Set("Stationary", a->stationary);
        out.Set("Xp", a->xp);
        if (a->level) out.Set("Level", a->level);
        if (a->kills) out.Set("Kills", a->kills);
        if (a->stamina < 1.f) out.Set("Stamina", a->stamina);
        if (a->sitting) out.Set("Sitting", 1);
        const bool gang = std::find(mPlayerIds.begin(), mPlayerIds.end(), a->id) != mPlayerIds.end();
        const bool enemy = std::find(mEnemyIds.begin(), mEnemyIds.end(), a->id) != mEnemyIds.end();
        out.Set("List", gang ? "player" : enemy ? "enemy" : "");
    }
    n = 0;
    for (const Car& car : mWorld.Cars()) {
        if (car.traffic) continue;
        out.Section("Car" + std::to_string(++n));
        out.Set("Id", car.id);
        out.Set("Type", car.vehicle.type->id);
        out.Set("X", car.vehicle.position.x);
        out.Set("Z", car.vehicle.position.z);
        out.Set("Yaw", car.vehicle.yaw);
        out.Set("Parked", car.parked);
        out.Set("Selected", car.selected);
        std::string passengers;
        for (int id : car.passengers) passengers += (passengers.empty() ? "" : ",") + std::to_string(id);
        out.Set("Passengers", passengers);
    }
}

void TacticalMode::RestoreUnits(GameContext& ctx, const IniFile& save) {
    for (const IniFile::Section& section : save.Sections()) {
        if (StartsWith(section.name, "unit")) {
            const Vec3 position(section.GetFloat("x"), 0, section.GetFloat("z"));
            Agent* a = mWorld.Spawn(SaveValue(section, "type"), ParseTeam(SaveValue(section, "team")), position,
                                    section.GetFloat("yaw"));
            if (!a) continue;
            mWorld.ChangeId(*a, section.GetInt("id", a->id));
            a->name = SaveValue(section, "name", a->name);
            a->health = std::min(a->maxHealth, section.GetFloat("health", a->health));
            mWorld.GiveWeapon(*a, SaveValue(section, "weapon"));
            a->ammo = section.GetInt("ammo", a->ammo);
            a->vehicleId = section.GetInt("vehicle", 0);
            a->skin = section.GetInt("skin", a->skin);
            a->selected = section.GetInt("selected", 0) != 0;
            a->idleState = SaveValue(section, "idle", "idle");
            a->family = section.GetInt("family", -1);
            a->stationary = section.GetInt("stationary", 0) != 0;
            a->stamina = std::clamp(section.GetFloat("stamina", 1.f), 0.f, 1.f);
            a->sitting = section.GetInt("sitting", 0) != 0;
            if (a->idleState == "in_office") mWorld.SitDown(*a);   // back on his chair
            a->xp = section.GetInt("xp", 0);
            a->level = section.GetInt("level", 0);
            a->kills = section.GetInt("kills", 0);
            const std::string list = SaveValue(section, "list");
            if (list == "player") mPlayerIds.push_back(a->id);
            if (list == "enemy") mEnemyIds.push_back(a->id);
        } else if (StartsWith(section.name, "car")) {
            const Vec3 position(section.GetFloat("x"), 0, section.GetFloat("z"));
            Car* car = mWorld.SpawnCar(SaveValue(section, "type"), position, section.GetFloat("yaw"), false,
                                       ctx.renderer.Models());
            if (!car) continue;
            mWorld.ChangeId(*car, section.GetInt("id", car->id));
            car->parked = section.GetInt("parked", 1) != 0;
            car->selected = section.GetInt("selected", 0) != 0;
            for (const std::string& id : SplitList(SaveValue(section, "passengers")))
                car->passengers.push_back(std::atoi(id.c_str()));
        }
    }
    LogInfo("restored %zu gang members, %zu enemies", mPlayerIds.size(), mEnemyIds.size());
}

void TacticalMode::SpawnPolice(GameContext& ctx) {
    // a pair of street cops at the door of every police station (game/world_police.cpp)
    int cops = 0;
    for (const LevelBuilding& b : ctx.level.Buildings()) {
        if (!StartsWith(ToLower(b.name), "policestation") || ToLower(b.name).find("front") == std::string::npos) continue;
        Vec3 door;
        if (ctx.level.BuildingEntrance(b.id, door)) cops += mWorld.SpawnPolicePatrol(door);
    }
    if (cops) LogInfo("police: %d street cops", cops);
}

void TacticalMode::OpenBuildings(GameContext& ctx, const IniFile& ini) {
    for (const std::string& idText : SplitList(ini.Get("city", "openbuildings")))
        OpenBuildingNow(ctx, std::atoi(idText.c_str()));
}

bool TacticalMode::OpenBuildingNow(GameContext& ctx, int buildingId) {
    const std::vector<LevelBuilding>& buildings = ctx.level.Buildings();
    if (buildingId < 0 || buildingId >= (int)buildings.size()) {
        LogWarn("OpenBuildings: no building %d in this level", buildingId);
        return false;
    }
    if (std::find(mOpenBuildings.begin(), mOpenBuildings.end(), buildingId) != mOpenBuildings.end()) return true;
    if (!mWorld.OpenBuilding(buildings[buildingId])) return false;
    mOpenBuildings.push_back(buildingId);
    mMinimapDirty = true;   // the walk grid changed: the minimap is drawn again from it
    // a business is one interior: its other part (the restaurant in front of a speak-easy) opens with it -
    // the back part's only door leads through the front part
    if (const int partner = ctx.level.BuildingPartner(buildingId); partner >= 0) OpenBuildingNow(ctx, partner);
    return true;
}

void TacticalMode::AppendViewers(std::vector<Vec3>& out) const {
    for (const Agent& a : mWorld.Agents())
        if (a.team == Team::Player && a.alive && !a.InVehicle()) out.push_back(a.position);
}

void TacticalMode::SpawnPlayerUnits(const IniFile& ini) {
    Vec3 start(100, 0, 100);
    ParseXZ(ini.Get("units", "playerstart"), start);
    const float facing = ini.GetFloat("units", "playerfacing", 180.f) * kDegrees;
    const std::vector<std::string> weapons = SplitList(ini.Get("units", "playerweapons"));
    int placed = 0;
    for (const std::string& id : SplitList(ini.Get("units", "player", "HERO,HENCHMAN,HENCHMAN"))) {
        if (ToUpper(id) == "NONE") break;   // Player = NONE: no gang at the start (conquest: the map setup places it)
        const Vec3 offset((float)(placed % 3) * 1.2f, 0, (float)(placed / 3) * 1.2f);   // three abreast
        Agent* a = mWorld.Spawn(id, Team::Player, start + offset, facing);
        if (!a) continue;
        if (placed < (int)weapons.size()) mWorld.GiveWeapon(*a, weapons[placed]);
        a->selected = true;
        mPlayerIds.push_back(a->id);
        ++placed;
    }
}

void TacticalMode::SpawnEnemies(const IniFile& ini) {
    for (int n = 1;; ++n) {
        const std::vector<std::string> parts = SplitList(ini.Get("units", "enemy" + std::to_string(n)));
        if (parts.size() < 3) break;
        const Vec3 position((float)std::atof(parts[1].c_str()), 0, (float)std::atof(parts[2].c_str()));
        const float facing = parts.size() > 3 ? (float)std::atof(parts[3].c_str()) * kDegrees : 0.f;
        Agent* a = mWorld.Spawn(parts[0], Team::Enemy, position, facing);
        if (!a) continue;
        if (parts.size() > 4 && !parts[4].empty()) mWorld.GiveWeapon(*a, parts[4]);
        if (parts.size() > 5) a->family = std::max(1, std::atoi(parts[5].c_str()));   // a rival family (1, 2 ...)
        mEnemyIds.push_back(a->id);
    }
}

void TacticalMode::SpawnPlayerCar(GameContext& ctx, const IniFile& ini) {
    const std::vector<std::string> parts = SplitList(ini.Get("units", "playercar"));
    if (parts.size() < 3) return;
    const float x = (float)std::atof(parts[1].c_str()), z = (float)std::atof(parts[2].c_str());
    const float yawDegrees = parts.size() > 3 ? (float)std::atof(parts[3].c_str()) : 0.f;
    if (Car* car = mWorld.SpawnCar(parts[0], Vec3(x, 0, z), yawDegrees * kDegrees, false, ctx.renderer.Models()))
        car->parked = true;
}

// ================================================================================================ frame

void TacticalMode::Update(GameContext& ctx, float dt) {
    mTime += dt;
    mWorldTime += dt * TimeScale();
    mWorld.SetListener(ctx.camera.target);   // voices and ricochets fade with the distance to the view
    mWorld.Update(dt * TimeScale());
    UpdateLeaders(ctx);
    if (ActiveEconomy()) UpdateEconomy(ctx, dt * TimeScale());
    if (mDynastyStarted && mFeatures.dynasty) UpdateDynasty(ctx);
    // ammunition arrived (shop, mission reward): units that ran dry can reload again
    for (Agent& a : mWorld.Agents())
        if (a.outOfAmmo && a.weapon && a.weapon->NeedsAmmo() &&
            mFamily.ammo[std::clamp(a.weapon->ammoPool, 0, Family::kAmmoTypes - 1)] >= a.weapon->ammoUsage)
            a.outOfAmmo = false;
    if (mTest.active) UpdateTestSequence(ctx);
    // [Test] HurtLeader = seconds, damage: the gang's first man gets hurt (automated runs: dying, healing)
    if (mTestHurtAt >= 0 && mWorldTime > mTestHurtAt && !mPlayerIds.empty()) {
        mTestHurtAt = -1;
        if (Agent* leader = mWorld.FindAgent(mPlayerIds.front())) mWorld.Hurt(*leader, mTestHurtDamage);
    }
    // [Test] AttackCivilian = seconds: the gang attacks the nearest civilian (automated runs: the police)
    if (mTestAttackCivilianAt >= 0 && mWorldTime > mTestAttackCivilianAt && !mPlayerIds.empty()) {
        mTestAttackCivilianAt = -1;
        Agent* leader = mWorld.FindAgent(mPlayerIds.front());
        Agent* victim = nullptr;
        for (Agent& a : mWorld.Agents())
            if (leader && Attackable(a, true) && a.team == Team::Civilian && !a.police && !a.Muscle() &&
                (!victim || DistanceXZ(a.position, leader->position) < DistanceXZ(victim->position, leader->position)))
                victim = &a;
        if (victim) {
            LogInfo("test: the gang attacks %s", victim->name.c_str());
            for (int id : mPlayerIds)
                if (Agent* a = mWorld.FindAgent(id)) mWorld.Attack(*a, *victim, true);
        }
    }
    // [Test] Crouch = seconds: the whole gang crouches (F3)
    if (mTestCrouchAt >= 0 && mWorldTime > mTestCrouchAt) {
        mTestCrouchAt = -1;
        for (int id : mPlayerIds)
            if (Agent* a = mWorld.FindAgent(id)) a->selected = true;
        CrouchSelected();
        LogInfo("test: the gang crouches");
    }
    // [Test] Extort = seconds[, seconds ...]: the gang's first man asks the nearest store manager to pay (the muscle's
    // answer, Economy::Agrees); refused, the gang fights the muscle
    if (!mTestExtortAt.empty() && mWorldTime > mTestExtortAt.front() && !mPlayerIds.empty() && mEconomy.Ready()) {
        mTestExtortAt.erase(mTestExtortAt.begin());
        Agent* leader = mWorld.FindAgent(mPlayerIds.front());
        Business* best = nullptr;
        for (Business& b : mEconomy.Businesses())
            if (leader && b.hasCounter && mEconomy.CanExtort(b, kPlayerFamily) == DealState::Possible &&
                (!best || DistanceXZ(b.entrance, leader->position) < DistanceXZ(best->entrance, leader->position)))
                best = &b;
        if (leader && best) {
            LogInfo("test: asking %s to pay (%d muscle)", best->Name().c_str(), mEconomy.MuscleReady(*best));
            if (mEconomy.Agrees(*best, *leader, false)) {
                mEconomy.StartExtortion(*best, kPlayerFamily, 25);
                LogInfo("test: %s is extorted", best->Name().c_str());
            } else {
                for (int id : best->muscle)
                    if (Agent* m = mWorld.FindAgent(id); m && m->alive)
                        for (int pid : mPlayerIds)
                            if (Agent* a = mWorld.FindAgent(pid)) mWorld.Attack(*a, *m, true);
            }
        }
    }
    // [Test] HurtType = seconds, type, damage: the first living character of that type (e.g. the boss)
    // [Test] ReportFamilies = seconds: how many men of each family are still alive (family wars)
    if (mTestBuyAt >= 0 && mWorldTime > mTestBuyAt) {   // the shop's rules without the window
        mTestBuyAt = -1;
        for (const std::string& id : mTestBuy) {
            const WeaponDef* w = GetWeapons().Get(id);
            if (!w) continue;
            for (int unit : mPlayerIds)
                if (Agent* a = mWorld.FindAgent(unit); a && a->alive) {
                    const int price = upgrades::Price(*a, *w);
                    const bool ok = upgrades::CanUpgrade(*a, *w) && mFamily.money >= price;
                    LogInfo("autotest: buy %s for %s (%s, carries %s): %s, $%d", w->id.c_str(), a->name.c_str(),
                            a->type->Id().c_str(), a->weapon ? a->weapon->id.c_str() : "nothing", ok ? "bought" : "refused", price);
                    if (!ok) continue;
                    mFamily.money -= price;
                    mWorld.GiveWeapon(*a, w->id);
                }
        }
    }
    if (mTestShopAt >= 0 && mWorldTime > mTestShopAt) {
        mTestShopAt = -1;
        for (const Business& b : mEconomy.Businesses())
            if (b.kind == BusinessKind::ArmsDealer && b.owner == 0) {
                mShopBusiness = b.index;
                mShopUnits = mPlayerIds;
                mShopType.clear();
                break;
            }
    }
    if (mTestAddXpAt >= 0 && mWorldTime > mTestAddXpAt) {
        mTestAddXpAt = -1;
        for (int id : mPlayerIds)
            if (Agent* a = mWorld.FindAgent(id); a && a->alive)
                for (int i = 0; i < 3; ++i) mWorld.AddXp(*a, mTestAddXp);
    }
    if (mTestReportXpAt >= 0 && mWorldTime > mTestReportXpAt) {
        mTestReportXpAt = -1;
        for (const Agent& a : mWorld.Agents())
            if (a.xp > 0)
                LogInfo("autotest: xp %s (%s, %s) %d XP, level %d", a.name.c_str(), a.type->Id().c_str(), TeamName(a.team),
                        a.xp, a.level + 1);
    }
    if (mTestReportFamiliesAt >= 0 && mWorldTime > mTestReportFamiliesAt) {
        mTestReportFamiliesAt = -1;
        std::map<int, std::pair<int, int>> count;   // family -> alive, dead
        for (const Agent& a : mWorld.Agents()) {
            const int family = FamilyRelations::CombatFamily(a);
            if (family < 0) continue;
            (a.alive ? count[family].first : count[family].second)++;
        }
        for (const auto& [family, n] : count)
            LogInfo("autotest: family %d: %d alive, %d dead", family, n.first, n.second);
    }
    if (mTestHurtTypeAt >= 0 && mWorldTime > mTestHurtTypeAt) {
        mTestHurtTypeAt = -1;
        for (Agent& a : mWorld.Agents())
            if (a.alive && ToUpper(a.type->Id()) == mTestHurtType && (mTestHurtFamily < 0 || a.family == mTestHurtFamily)) {
                mWorld.Hurt(a, mTestHurtTypeDamage);
                break;
            }
    }
    Renderer& renderer = ctx.renderer;
    mWorld.AppendDraws(renderer, IsNight(ctx.clock.hour), mTime);
    // the HUD's live portraits: the capo (top left) and the first selected man (bottom left)
    if (const Agent* capo = HudCapo()) mWorld.AppendPortrait(renderer, *capo);
    for (int i = 0; i < leaders::kShownCaposottos; ++i)   // the leader bar's caposottos
        if (const Agent* a = mWorld.FindAgent(mFamily.caposottos[(size_t)i]); a && a->alive && !a->removed)
            mWorld.AppendPortrait(renderer, *a);
    if (const Agent* first = FirstSelected(); first && first != HudCapo()) mWorld.AppendPortrait(renderer, *first);
    UpdateMinimap(ctx);
    UpdateInteriorFocus(ctx, dt);
    if (ActiveEconomy()) QueueRecruitMarkers(ctx);

    // the order marker grows and fades
    if (mTime - mMarkerTime < kMarkerSeconds) {
        if (const GpuModel* marker = renderer.Models().Get(kMoveMarkerModel)) {
            DynamicDraw d;
            d.model = marker;
            for (const GpuLayer& layer : marker->layers) d.layers.push_back(&layer);
            d.world = Mat4::Translate(mMarker + Vec3(0, 0.08f, 0)) * Mat4::Scale(1.f + (mTime - mMarkerTime) * 0.4f);
            d.blend = BlendMode::Additive;
            d.emissive = 1;
            d.tint = mMarkerTint;
            renderer.dynamics.push_back(d);
        }
    }
}

bool TacticalMode::HandleEvent(GameContext& ctx, const SDL_Event& e) {
    if (!PlayerInputEnabled()) return false;
    switch (e.type) {
    case SDL_MOUSEBUTTONDOWN:
        if (OverEconomyPanel(ctx, e.button.x, e.button.y)) return false;   // the panel's buttons get it
        if (mHud.Contains(e.button.x, e.button.y)) return false;           // the HUD's buttons get it
        if (e.button.button == SDL_BUTTON_LEFT) {
            mDragging = true;
            mDragStartX = mDragEndX = e.button.x;
            mDragStartY = mDragEndY = e.button.y;
        } else if (e.button.button == SDL_BUTTON_RIGHT) {
            mRightDownX = e.button.x;
            mRightDownY = e.button.y;
        }
        return false;   // the App still tracks the mouse
    case SDL_MOUSEMOTION:
        if (mDragging) {
            mDragEndX = e.motion.x;
            mDragEndY = e.motion.y;
        }
        return false;
    case SDL_MOUSEBUTTONUP:
        if (e.button.button == SDL_BUTTON_LEFT && mDragging) {
            mDragging = false;
            if (IsDragBox()) BoxSelect(ctx);
            else if (mTargetMode) {   // the HUD's target button was pressed: this click names the target
                mTargetMode = false;
                GiveOrder(ctx, e.button.x, e.button.y, false, true);
            } else ClickSelect(ctx, e.button.x, e.button.y, (SDL_GetModState() & KMOD_SHIFT) != 0);
        } else if (e.button.button == SDL_BUTTON_RIGHT) {
            mTargetMode = false;
            // a right drag rotates the camera; only a right click gives an order (not on the HUD)
            if (std::abs(e.button.x - mRightDownX) + std::abs(e.button.y - mRightDownY) < 6 &&
                !mHud.Contains(e.button.x, e.button.y)) {
                const Uint32 now = SDL_GetTicks();
                const bool run = now - mLastRightClick < kDoubleClickMs || (SDL_GetModState() & KMOD_CTRL);
                mLastRightClick = now;
                GiveOrder(ctx, e.button.x, e.button.y, run, (SDL_GetModState() & KMOD_ALT) != 0);
            }
        }
        return false;
    case SDL_KEYDOWN:
        if (e.key.keysym.sym == SDLK_SPACE) {
            Vec3 centre;
            if (SelectionCentre(centre)) ctx.camera.target = centre;
            return true;
        }
        if (e.key.keysym.sym == SDLK_f || e.key.keysym.sym == SDLK_x) {   // get out of the selected car
            UnloadSelectedCars();
            return true;
        }
        if (e.key.keysym.sym == SDLK_F1) {   // the original's medikit key
            HealSelected();
            return true;
        }
        if (e.key.keysym.sym == SDLK_F2) {   // the original's function keys: F2 reload, F3 / C crouch or stand
            ReloadSelected();
            return true;
        }
        if (e.key.keysym.sym == SDLK_F3 || e.key.keysym.sym == SDLK_c) {
            CrouchSelected();
            return true;
        }
        return false;
    default:
        return false;
    }
}

std::string TacticalMode::HelpLine() const {
    return "Left click / drag: select  -  right click: move, attack, get in  -  double right click: run  -  "
           "F: get out of the car  -  F1: medikit  -  F2: reload  -  F3 / C: crouch  -  Space: centre";
}

void TacticalMode::HealSelected() {
    int started = 0, wounded = 0;
    for (int id : mPlayerIds)
        if (Agent* a = mWorld.FindAgent(id); a && a->alive && a->selected && a->health < a->maxHealth) {
            ++wounded;
            if (mWorld.StartHealing(*a)) ++started;
        }
    if (started > 0) Say(started == 1 ? Tr("Using a medikit") : TrF("%1 men use medikits", {std::to_string(started)}));
    else if (wounded == 0) Say("Nobody selected is hurt");
    else Say("No medikits left");
}

// ================================================================================================ selection

void TacticalMode::Say(const std::string& message) {
    mMessage = message;
    mMessageTime = mTime;
}

bool TacticalMode::IsDragBox() const {
    return std::abs(mDragEndX - mDragStartX) + std::abs(mDragEndY - mDragStartY) > kDragThresholdPixels;
}

void TacticalMode::ClearSelection() {
    for (Agent& a : mWorld.Agents()) a.selected = false;
    for (Car& c : mWorld.Cars()) c.selected = false;
}

Agent* TacticalMode::AgentUnderCursor(GameContext& ctx, int windowX, int windowY) {
    Vec3 ground;
    if (!PickGround(ctx, windowX, windowY, ground)) return nullptr;
    // people are clicked on their bodies, above the ground point: also test a bit lower on screen
    Agent* agent = mWorld.AgentAt(ground, 1.2f);
    Vec3 below;
    if (!agent && PickGround(ctx, windowX, windowY + 25, below)) agent = mWorld.AgentAt(below, 1.0f);
    return agent && agent->alive && Seen(agent->position) ? agent : nullptr;   // nobody hides in the dark
}

void TacticalMode::ClickSelect(GameContext& ctx, int windowX, int windowY, bool addToSelection) {
    Vec3 ground;
    if (!PickGround(ctx, windowX, windowY, ground)) return;
    if (!addToSelection) ClearSelection();
    Economy* economy = ActiveEconomy();
    if (Agent* agent = AgentUnderCursor(ctx, windowX, windowY)) {
        if (agent->busy) {   // the capo with his wife: the original's "do not disturb" sign
            Say("Do not disturb!");
            return;
        }
        agent->selected = true;
        Say(agent->team == Team::Player ? Tr(agent->name) : TrF("%1  (not your unit)", {Tr(agent->name)}));
        if (economy)
            if (const Business* b = economy->ManagedBy(agent->id)) mInfoBusiness = b->index;
        return;
    }
    if (Car* car = mWorld.CarAt(ground)) {
        car->selected = true;
        Say(TrF("Vehicle: %1 - right click a street to drive there", {car->vehicle.type->id}));
        return;
    }
    // a click on a business shows what it is worth
    if (economy) {
        const Business* b = economy->At(ground);
        mInfoBusiness = b ? b->index : -1;
    }
}

void TacticalMode::BoxSelect(GameContext& ctx) {
    const int x0 = std::min(mDragStartX, mDragEndX), x1 = std::max(mDragStartX, mDragEndX);
    const int y0 = std::min(mDragStartY, mDragEndY), y1 = std::max(mDragStartY, mDragEndY);
    ClearSelection();
    int count = 0;
    for (Agent& a : mWorld.Agents()) {
        if (a.team != Team::Player || !a.alive || a.InVehicle() || a.busy) continue;
        float cx, cy, wx, wy;
        if (!ProjectToCanvas(ctx, a.position + Vec3(0, 0.9f, 0), cx, cy)) continue;   // body centre
        CanvasToWindow(ctx, cx, cy, wx, wy);
        if (wx >= x0 && wx <= x1 && wy >= y0 && wy <= y1) {
            a.selected = true;
            ++count;
        }
    }
    Say(TrF("%1 units selected", {std::to_string(count)}));
}

bool TacticalMode::Attackable(const Agent& target, bool attack) {
    if (!target.alive || target.InVehicle()) return false;
    if (target.team == Team::Enemy || target.Muscle()) return true;   // a store manager's muscle is hostile
    return attack && target.team == Team::Civilian;   // never your own men or your allies (the boss's household)
}

void TacticalMode::GiveOrder(GameContext& ctx, int windowX, int windowY, bool run, bool attack) {
    Vec3 target;
    if (!PickGround(ctx, windowX, windowY, target)) return;
    if (OverEconomyPanel(ctx, windowX, windowY)) return;
    std::vector<Agent*> units;
    for (Agent& a : mWorld.Agents())
        if (a.selected && a.team == Team::Player && a.alive && !a.busy) units.push_back(&a);
    GetAudio().PlaySound(kOrderSound, 0.5f);
    mPendingDeal = -1;   // any new order ends a walk to a store manager
    if (mDynastyStarted && std::any_of(units.begin(), units.end(), [&](const Agent* a) { return a->id == CapoId(); })) {
        mDynasty.CapoOrdered();   // ... and the capo's walk to a beauty, the priest or home
        mPendingBeauty = 0;
    }

    // right click on an enemy: attack
    Agent* clicked = AgentUnderCursor(ctx, windowX, windowY);
    if (!attack && mDynastyStarted && mFeatures.dynasty && clicked && DynastyOrder(clicked, units, run)) return;
    if (!attack && clicked && !units.empty() && TalkOrder(*clicked, units, run)) return;
    // right click on a man for hire: the "hire" dialog
    if (Economy* economy = ActiveEconomy();
        !attack && economy && mFeatures.recruiting && clicked && economy->HiringAt(clicked->id)) {
        mHireAgent = clicked->id;
        return;
    }
    if (clicked && Attackable(*clicked, attack) && !units.empty()) {
        for (Agent* a : units) mWorld.Attack(*a, *clicked, true);
        mMarker = clicked->position;
        mMarkerTime = mTime;
        mMarkerTint = Vec3(1.f, 0.3f, 0.2f);
        Say(TrF("Attack %1!", {Tr(clicked->name)}));
        return;
    }

    // right click on a store manager: go and talk to him (the EXTORT / TAKE OVER dialog)
    if (Economy* economy = ActiveEconomy(); economy && clicked && !units.empty())
        if (const Business* b = economy->ManagedBy(clicked->id)) {
            mDealUnits.clear();
            for (size_t i = 0; i < units.size(); ++i) {
                units[i]->targetId = 0;
                // in front of his counter, on the customers' side
                const float angle = i * 2.39996f, radius = i == 0 ? 0.f : 0.9f * std::sqrt((float)i);
                mWorld.MoveTo(*units[i], b->customerSpot + Vec3(std::cos(angle) * radius, 0, std::sin(angle) * radius), run);
                mDealUnits.push_back(units[i]->id);
            }
            mPendingDeal = b->index;
            mInfoBusiness = b->index;
            mMarker = clicked->position;
            mMarkerTime = mTime;
            mMarkerTint = Vec3(1.f, 0.85f, 0.3f);
            Say("Go and talk to the store manager");
            return;
        }

    // right click on a car: get in - a car of the traffic is taken, its driver runs away
    Car* clickedCar = mWorld.CarAt(target);
    if (clickedCar && !units.empty()) {
        const bool steal = clickedCar->traffic || clickedCar->npcDriver;
        for (Agent* a : units) mWorld.Board(*a, *clickedCar);
        Say(steal ? "Take that car!" : "Get in the car!");
        return;
    }

    int accepted = 0;
    for (size_t i = 0; i < units.size(); ++i) {
        units[i]->targetId = 0;   // a move order ends an attack
        units[i]->orderedAttack = false;
        // spread the group on a sunflower spiral around the target so they do not bunch up
        const float angle = i * 2.39996f, radius = i == 0 ? 0.f : 1.1f * std::sqrt((float)i);
        mWorld.MoveTo(*units[i], target + Vec3(std::cos(angle) * radius, 0, std::sin(angle) * radius), run);
        if (!units[i]->path.empty()) ++accepted;
    }
    for (Car& c : mWorld.Cars())
        if (c.selected) {
            if (!c.HasDriver()) {
                Say("Nobody is in the car - select your men and right click the car");
                continue;
            }
            mWorld.DriveTo(c, target);
            if (!c.route.empty()) ++accepted;
        }
    mMarker = target;
    mMarkerTime = mTime;
    mMarkerTint = Vec3(0.4f, 1.f, 0.4f);
    if (accepted == 0 && !units.empty()) Say("Can't go there");
}

void TacticalMode::UnloadSelectedCars() {
    for (Car& car : mWorld.Cars()) {
        if (!car.selected || car.passengers.empty()) continue;
        const std::vector<int> passengers = car.passengers;
        mWorld.Unload(car);
        car.selected = false;
        car.vehicle.speed = 0;   // they stop to get out
        for (int id : passengers)
            if (Agent* a = mWorld.FindAgent(id)) a->selected = true;
        Say("Everybody out");
    }
}

// ================================================================================================ features

bool TacticalMode::HasFeature(const std::string& nameIn) const {
    const std::string name = ToLower(Trim(nameIn));
    return name == "family" ? mFeatures.family : name == "economy" ? mFeatures.economy
           : name == "recruiting" ? mFeatures.recruiting : name == "phone" ? mFeatures.phone
           : name == "dynasty" ? mFeatures.dynasty : false;
}

bool TacticalMode::SetFeature(GameContext& ctx, const std::string& nameIn, bool on) {
    const std::string name = ToLower(Trim(nameIn));
    bool* flag = name == "family" ? &mFeatures.family : name == "economy" ? &mFeatures.economy
                 : name == "recruiting" ? &mFeatures.recruiting : name == "phone" ? &mFeatures.phone
                 : name == "dynasty" ? &mFeatures.dynasty : nullptr;
    if (!flag) {
        LogWarn("setfeature: unknown feature '%s'", nameIn.c_str());
        return false;
    }
    *flag = on;
    if (on && !mFeatures.family) {   // every system builds on the family
        mFeatures.family = true;
        mFamily.InitFromScenario(ctx.scenario.ini);
    }
    if (mFeatures.economy && !mEconomy.Ready()) StartEconomy(ctx, nullptr);
    if (mFeatures.dynasty && !mDynastyStarted) StartDynasty(ctx, nullptr);
    LogInfo("feature %s %s", name.c_str(), on ? "on" : "off");
    return true;
}

// ================================================================================================ helpers

Car* TacticalMode::PlayerCar() {
    for (Car& c : mWorld.Cars())
        if (!c.traffic) return &c;
    return nullptr;
}

bool TacticalMode::SelectionCentre(Vec3& centre, bool allPlayerUnits) {
    Vec3 sum;
    int count = 0;
    for (const Agent& a : mWorld.Agents())
        if (a.alive && !a.InVehicle() && (allPlayerUnits ? a.team == Team::Player : a.selected)) {
            sum += a.position;
            ++count;
        }
    if (count) {
        centre = sum * (1.f / count);
        return true;
    }
    for (const Car& c : mWorld.Cars())
        if (c.selected) {
            centre = c.vehicle.position;
            return true;
        }
    return false;
}

Agent* TacticalMode::UnitByName(const std::string& nameIn) {
    const std::string name = ToLower(Trim(nameIn));
    auto pick = [&](const std::vector<int>& ids, const char* prefix) -> Agent* {
        if (!StartsWith(name, prefix)) return nullptr;
        const int index = std::atoi(name.c_str() + std::string(prefix).size()) - 1;
        return index >= 0 && index < (int)ids.size() ? mWorld.FindAgent(ids[index]) : nullptr;
    };
    if (Agent* a = pick(mPlayerIds, "player")) return a;
    return pick(mEnemyIds, "enemy");
}

}  // namespace reborn
