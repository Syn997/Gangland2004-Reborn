// SPDX-License-Identifier: GPL-3.0-or-later
// modes/tactical/tactical_mode.cpp - TacticalMode: setup, saving, the frame, selection and orders, features (see tactical_mode.h, tactical_internal.h)
#include "core/frame_probe.h"
#include "game/economy/price_rules.h"
#include "modes/tactical/tactical_mode.h"
#include "modes/tactical/tactical_internal.h"

#include "audio/audio.h"
#include "core/localization.h"
#include "core/original_text.h"
#include "core/ini_file.h"
#include "core/keys.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/characters/weapon_upgrades.h"
#include "game/characters/character_library.h"
#include "game/city/level.h"
#include "game/campaign/profiles.h"
#include "game/campaign/save_game.h"
#include "game/campaign/scenario.h"
#include "game/characters/weapons.h"
#include "modes/view_helpers.h"
#include "render/scene/camera.h"
#include "render/scene/lighting.h"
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
    // W.2d: how often civilians stop to talk (Reborn's 0.10; the original's 0.02)
    tuning.talkChance = std::clamp(ini.GetFloat("units", "talkchance", WorldTuning{}.talkChance), 0.f, 1.f);
    const Difficulty difficulty = (Difficulty)std::clamp(ctx.difficulty, 0, 2);
    tuning.playerDamageTaken = PlayerDamageTaken(difficulty);
    tuning.enemyDamageTaken = EnemyDamageTaken(difficulty);
    tuning.crateChance = mFeatures.family ? CrateChance(difficulty) : 0.f;   // crates hold family stock
    if (ctx.level.Info().GetInt("logic", "nocratesondeath", 0) != 0) tuning.crateChance = 0.f;   // the challenges
    if (ctx.trainer) {   // the campaign review rushes through the chapters: only the scripts are tested, not the fights
        tuning.playerDamageTaken = 0.f;
        tuning.enemyDamageTaken *= 3.f;
        LogInfo("trainer: your men take no damage, the others three times as much");
    }
    // automated runs only: [Test] PlayerDamageTaken scales what your men take, so a test can check a
    // mission's script flow (its end) without depending on how the autopilot fights
    if (ctx.automatedTest) {
        tuning.playerDamageTaken *= ini.GetFloat("test", "playerdamagetaken", 1.f);
        tuning.crateChance = ini.GetFloat("test", "cratechance", tuning.crateChance);
        const std::vector<std::string> hurt = SplitList(ini.Get("test", "hurtleader"));
        if (hurt.size() == 2) {
            mTestHurtAt = (float)std::atof(hurt[0].c_str());
            mTestHurtDamage = (float)std::atof(hurt[1].c_str());
        }
        mTestAttackCivilianAt = ini.GetFloat("test", "attackcivilian", -1);
        for (const std::string& t : SplitList(ini.Get("test", "extort"))) mTestExtortAt.push_back((float)std::atof(t.c_str()));
        mTestCrouchAt = ini.GetFloat("test", "crouch", -1);
        if (const std::vector<std::string> v = SplitList(ini.Get("test", "policechase")); v.size() == 3) {
            mTestPoliceChaseAt = (float)std::atof(v[0].c_str());
            mTestPoliceRunTo = Vec3((float)std::atof(v[1].c_str()), 0, (float)std::atof(v[2].c_str()));
        }
        mTestHitToHireAt = ini.GetFloat("test", "hittohire", -1);
        mTestProspectsAt = ini.GetFloat("test", "prospects", -1);
        mTestCrowdAt = ini.GetFloat("test", "crowd", -1);
        mTestPanicAt = ini.GetFloat("test", "panic", -1);
        mTestTalkAt = ini.GetFloat("test", "talk", -1);
        mTestStationAlarmAt = ini.GetFloat("test", "stationalarm", -1);
        if (const std::vector<std::string> v = SplitList(ini.Get("test", "cardamage")); v.size() == 2) {
            mTestCarDamageAt = (float)std::atof(v[0].c_str());
            mTestCarDamage = (float)std::atof(v[1].c_str());
        }
        mTestSecondaryAt = ini.GetFloat("test", "secondary", -1);
        mTestMattressesAt = ini.GetFloat("test", "mattresses", -1);
        mTestContractAt = ini.GetFloat("test", "contract", -1);
        mTestBribeAt = ini.GetFloat("test", "bribe", -1);
        mTestOfficeAt = ini.GetFloat("test", "office", -1);
        // [Test] Bomb = seconds, x, z (or seconds alone: the nearest business that makes money and is not yours)
        if (const std::vector<std::string> bomb = SplitList(ini.Get("test", "bomb")); !bomb.empty()) {
            mTestBombAt = (float)std::atof(bomb[0].c_str());
            mTestBombTarget = bomb.size() == 3 ? Vec3((float)std::atof(bomb[1].c_str()), 0, (float)std::atof(bomb[2].c_str()))
                                               : Vec3(-1, 0, -1);
        }
        mTestFetchMoney = ini.GetInt("test", "fetchmoney", 0) != 0;
        mTestCharInfoAt = ini.GetFloat("test", "charinfo", -1);
        if (const std::vector<std::string> chief = SplitList(ini.Get("test", "chiefvisit")); !chief.empty()) {
            mTestChiefAt = (float)std::atof(chief[0].c_str());
            if (chief.size() > 1) mTestChiefAnswer = ToLower(chief[1]) == "pay" ? 1 : ToLower(chief[1]) == "refuse" ? 2 : 3;
        }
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
        mWorld.RestoreProps(ctx.restore->Get("world", "knockeddown"));   // T.6
        mCapoXpCap = ctx.restore->GetInt("world", "capoxpcap", -1);
        RestoreGuards(SaveValue(*ctx.restore, "world", "guards"));
        RestoreEmpire(*ctx.restore);   // T.3
    }
    const int fog = ini.GetInt("scenario", "fogofwar", 1);   // 0 off, 1 on, 2 off and the rivals on the maps
    mFogOfWar = fog == 1 && ctx.fogOfWar;
    mSeeEverything = fog == 2;
    mMinimap.ShowAll(fog != 1);
    if (mFeatures.economy) StartEconomy(ctx, ctx.restore);

    const uint32_t seed = (uint32_t)ini.GetInt("units", "seed", 7);
    const float poorPercentage = ctx.level.Info().GetFloat("environment", "poorpercentage", 20.f);
    {
        // W.2a (World::ActivateCivilian 0x5bb5e0): of the people a few are prospects (Economy::kProspectShare; the
        // original 80 %), 7.4 % Civilian Beauties (SpawnBeauties), the others the scenario's civilian types. Prospects
        // only where men are hired (economy and recruiting).
        const int people = StreetPeople(ctx);
        const bool prospects = mFeatures.economy && mFeatures.recruiting && mEconomy.Ready();
        const int street = prospects ? people - (int)std::lround(people * Dynasty::kBeautyShare) : people;
        mWorld.SpawnCivilians(street, seed, poorPercentage,
                              ListOrDefault(ini.Get("units", "civiliantypes"), World::DefaultCivilianTypes()),
                              prospects ? Economy::kProspectShare / (1.f - Dynasty::kBeautyShare) : 0.f,
                              [this](const Vec3& at) { return mEconomy.PickProspectType(at, true); });
        StartCrowd(ctx, prospects);   // W.2b
    }
    if (mFeatures.dynasty) SpawnBeauties(ctx);   // before the traffic: it reseeds the world's dice again
    if (ini.GetInt("units", "newsboys", 1) != 0) SpawnNewsBoys(ctx);   // the same
    mWorld.SpawnTraffic(ini.GetInt("units", "traffic", 6), seed + 1, ctx.renderer.Models(),
                        ListOrDefault(ini.Get("units", "traffictypes"), World::DefaultTrafficTypes()));
    if (ini.GetInt("units", "police", 1) != 0) SpawnPolice(ctx);
    mChiefAllowed = ini.GetInt("units", "chief", 1) != 0;
    {   // the sandbox's price levels (game/economy/price_rules.h); 100 % in every other game
        auto percent = [&](const char* key) { return std::clamp(ini.GetInt("sandbox", key, 100), 1, 1000) / 100.f; };
        GamePrices() = {percent("income"), percent("menprice"), percent("weaponprice")};
    }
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
    mWorld.onDeath = [this](Agent& victim, Agent* killer) {
        {   // milestone T.7: for the mods' scripts
            ModEvent e;
            e.name = "mankilled";
            e.text = victim.type ? victim.type->Id() : "";
            e.a = victim.team == Team::Player ? 0 : victim.team == Team::Enemy ? 1 : victim.team == Team::Ally ? 2 : 3;
            e.b = killer && killer->team == Team::Player ? 1 : 0;
            if (mModEvents.size() < 256) mModEvents.push_back(e);
        }
        if (victim.team == Team::Player) Say(TrF("%1 is down!", {Tr(victim.name)}));
        if (victim.contractBy >= 0) PayBounty(victim, killer);
        if (mDynastyStarted) mDynasty.OnDeath(victim);
    };
    mWorld.onBombExplodes = [this](const World::TimeBomb& bomb) { BombExploded(bomb); };
    mEconomy.onOwnerChanged = [this](const Business& b, int previous) {   // T.7
        if (mModEvents.size() < 256) mModEvents.push_back({"buildingtaken", b.Name(), b.owner, previous});
    };
    mWorld.onHit = [this](Agent& victim, Agent& attacker) {
        if (mDynastyStarted) mDynasty.OnHit(victim, mWorldTime);
        NoteAttack(victim, attacker);   // T.3: the empire's "last attack"
        AlertIfBusinessAttacked(victim, attacker);   // T.8
    };
    // W.4b: your men win men for hire by hitting them (ConquestMode adds the computer families')
    mWorld.onHitForHire = [this](Agent& victim, Agent& attacker, float amount) { return HitForHire(victim, attacker, amount); };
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
    // W.2d: a civilian does not stop to talk while a dialog or window is about him, he is about to join, or he is
    // on his way into a building (the crowd)
    mWorld.talkAllowed = [this](const Agent& a) {
        for (int id : {mFavor.prospectId, mHireAgent, mCharInfoAgent, mTestHitToHireTarget})
            if (id == a.id) return false;
        if (HitHirePending(a.id)) return false;
        return std::none_of(mCrowdLeavers.begin(), mCrowdLeavers.end(), [&](const CrowdLeaver& l) { return l.agentId == a.id; });
    };
    if (ctx.automatedTest && !ctx.restore) StartTestSequence(ini);
    return true;
}

bool TacticalMode::PlayerDefeated() const {
    if (mPlayerIds.empty()) return false;   // a scenario without men of yours (a view of the city)
    for (int id : mPlayerIds)
        if (const Agent* a = mWorld.FindAgent(id); a && a->alive) return false;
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
    WriteBombs(out);
    WriteChiefs(out);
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
    out.Set("Guards", SaveGuards());   // T.2
    WriteEmpire(out);                  // T.3
    if (const std::string knocked = mWorld.Props().Save(); !knocked.empty()) out.Set("KnockedDown", knocked);   // T.6

    // the gang first (in order: the first one leads), then everybody else who matters
    std::vector<const Agent*> units;
    for (int id : mPlayerIds)
        if (const Agent* a = mWorld.FindAgent(id)) units.push_back(a);
    for (const Agent& a : mWorld.Agents())
        if ((a.team != Team::Civilian || a.bribedBy >= 0) && std::find(units.begin(), units.end(), &a) == units.end())
            units.push_back(&a);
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
        if (a->bulletPool) out.Set("BulletPool", a->bulletPool);
        out.Set("Vehicle", a->vehicleId);
        out.Set("Skin", a->skin);
        out.Set("Selected", a->selected);
        out.Set("Idle", a->idleState);
        out.Set("Family", a->family);
        if (a->combatFamily >= 0) out.Set("CombatFamily", a->combatFamily);
        if (!a->visualType.empty()) out.Set("VisualType", a->visualType);
        out.Set("Stationary", a->stationary);
        out.Set("Xp", a->xp);
        if (a->level) out.Set("Level", a->level);
        if (a->kills) out.Set("Kills", a->kills);
        if (a->contractBy >= 0) {
            out.Set("ContractBy", a->contractBy);
            out.Set("ContractReward", a->contractReward);
        }
        if (a->stamina < 1.f) out.Set("Stamina", a->stamina);
        if (a->sitting) out.Set("Sitting", 1);
        if (a->holdFire) out.Set("HoldFire", 1);
        if (a->stance != AgentStance::Normal) out.Set("Stance", (int)a->stance);   // T.8
        if (a->autoMedikit > 0) out.Set("AutoMedikit", a->autoMedikit);
        if (a->secondary) {
            out.Set("Secondary", 1);
            out.Set("PrimaryWeapon", a->primaryWeapon);
            out.Set("PrimaryAmmo", a->primaryAmmo);
        }
        if (a->hidden) out.Set("Hidden", 1);
        if (a->patrolling) {   // a standing patrol or guard post (T.2: and your guards over the map)
            const auto num = [](float v) {
                char text[48];
                std::snprintf(text, sizeof text, "%.2f", v);
                return std::string(text);
            };
            out.Set("Patrol", num(a->patrolA.x) + "," + num(a->patrolA.z) + "," + num(a->patrolB.x) + "," + num(a->patrolB.z) + "," +
                                  (a->patrolToB ? "1" : "0") + "," + (a->patrolRun ? "1" : "0") + "," + (a->guarding ? "1" : "0"));
            if (a->hasPostYaw) out.Set("PostYaw", a->postYaw);
            if (a->guardOf >= 0) out.Set("GuardOf", a->guardOf);
            if (!a->route.empty()) {
                std::string route;
                for (const Vec3& stop : a->route) route += (route.empty() ? "" : ",") + num(stop.x) + "," + num(stop.z);
                out.Set("Route", route);
                out.Set("RouteIndex", (int)a->routeIndex);
            }
        }
        if (a->bribedBy >= 0) out.Set("Bribed", a->bribedBy);
        if (!a->prospectType.empty()) out.Set("Prospect", a->prospectType);   // W.2a (a bribed prospect)
        const bool gang = std::find(mPlayerIds.begin(), mPlayerIds.end(), a->id) != mPlayerIds.end();
        const bool enemy = std::find(mEnemyIds.begin(), mEnemyIds.end(), a->id) != mEnemyIds.end();
        out.Set("List", gang ? "player" : enemy ? "enemy" : "");
    }
    n = 0;
    for (const Car& car : mWorld.Cars()) {
        if (car.traffic && car.health >= 1000.f && !car.wrecked) continue;   // the traffic comes back by itself
        out.Section("Car" + std::to_string(++n));
        out.Set("Id", car.id);
        out.Set("Type", car.vehicle.type->id);
        out.Set("X", car.vehicle.position.x);
        out.Set("Z", car.vehicle.position.z);
        out.Set("Yaw", car.vehicle.yaw);
        out.Set("Parked", car.parked);
        out.Set("Selected", car.selected);
        out.Set("Family", car.family);
        out.Set("Health", car.health);
        out.Set("Wrecked", car.wrecked || car.burnLeft > 0);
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
            a->combatFamily = section.GetInt("combatfamily", -1);
            a->visualType = SaveValue(section, "visualtype");
            a->stationary = section.GetInt("stationary", 0) != 0;
            a->stamina = std::clamp(section.GetFloat("stamina", 1.f), 0.f, 1.f);
            a->sitting = section.GetInt("sitting", 0) != 0;
            a->holdFire = section.GetInt("holdfire", 0) != 0;
            a->stance = (AgentStance)std::clamp(section.GetInt("stance", 0), 0, (int)AgentStance::Defensive);   // T.8
            a->autoMedikit = std::clamp(section.GetFloat("automedikit", 0.f), 0.f, 1.f);
            a->bulletPool = std::clamp(section.GetInt("bulletpool", 0), 0, 2);
            if (section.GetInt("secondary", 0)) {   // the weapon saved is the secondary one
                a->secondary = true;
                a->primaryWeapon = SaveValue(section, "primaryweapon");
                a->primaryAmmo = section.GetInt("primaryammo", 0);
            }
            a->hidden = section.GetInt("hidden", 0) != 0;
            a->bribedBy = section.GetInt("bribed", -1);
            a->prospectType = ToUpper(SaveValue(section, "prospect"));   // W.2a
            World::SetLook(*a, a->visualType.empty() ? a->prospectType : a->visualType);
            if (const std::vector<std::string> p = SplitList(SaveValue(section, "patrol")); p.size() >= 7) {
                const auto value = [&](size_t i) { return (float)std::atof(p[i].c_str()); };
                a->patrolling = true;   // UpdatePatrol takes him back to it
                a->patrolA = Vec3(value(0), 0, value(1));
                a->patrolB = Vec3(value(2), 0, value(3));
                a->patrolToB = p[4] == "1";
                a->patrolRun = p[5] == "1";
                a->guarding = p[6] == "1";
                a->hasPostYaw = section.Has("postyaw");
                a->postYaw = section.GetFloat("postyaw", 0);
                a->guardOf = section.GetInt("guardof", -1);
                const std::vector<std::string> r = SplitList(SaveValue(section, "route"));
                for (size_t i = 0; i + 1 < r.size(); i += 2)
                    a->route.push_back(Vec3((float)std::atof(r[i].c_str()), 0, (float)std::atof(r[i + 1].c_str())));
                a->routeIndex = (size_t)std::max(0, section.GetInt("routeindex", 0));
            }
            if (a->idleState == "in_office") mWorld.SitDown(*a);   // back on his chair
            a->xp = section.GetInt("xp", 0);
            a->level = section.GetInt("level", 0);
            a->kills = section.GetInt("kills", 0);
            a->contractBy = section.GetInt("contractby", -1);
            a->contractReward = section.GetInt("contractreward", 0);
            const std::string list = SaveValue(section, "list");
            if (list == "player") mPlayerIds.push_back(a->id);
            if (list == "enemy") mEnemyIds.push_back(a->id);
        } else if (StartsWith(section.name, "bomb")) {
            ReadBomb(section);
        } else if (StartsWith(section.name, "chief")) {
            mSavedChiefs.push_back(section);
        } else if (StartsWith(section.name, "car")) {
            const Vec3 position(section.GetFloat("x"), 0, section.GetFloat("z"));
            Car* car = mWorld.SpawnCar(SaveValue(section, "type"), position, section.GetFloat("yaw"), false,
                                       ctx.renderer.Models());
            if (!car) continue;
            mWorld.ChangeId(*car, section.GetInt("id", car->id));
            car->parked = section.GetInt("parked", 1) != 0;
            car->selected = section.GetInt("selected", 0) != 0;
            car->family = section.GetInt("family", -1);
            car->health = section.GetFloat("health", 1000.f);
            if (section.GetInt("wrecked", 0) != 0) {
                car->wrecked = true;
                car->health = 0;
                car->vehicle.tint = Vec3(0.12f, 0.11f, 0.1f);
            }
            for (const std::string& id : SplitList(SaveValue(section, "passengers")))
                car->passengers.push_back(std::atoi(id.c_str()));
        }
    }
    LogInfo("restored %zu gang members, %zu enemies", mPlayerIds.size(), mEnemyIds.size());
}

void TacticalMode::NoteWanted() {
    // Reborn: the HUD's police light (hud.cpp) and a message - from nothing to wanted, and the jump to the top (a civilian
    // hurt: 1000 at once, 0x49c250)
    const float level = mWorld.Wanted(kPlayerFamily);
    if (mWantedNoted >= 0) {
        if (level >= 999.f && mWantedNoted < 900.f)
            Notice(Tr("Your family is most wanted - cops near your men will come after them!"));
        else if (level >= 1.f && mWantedNoted < 1.f)
            Notice(Tr("The police have an eye on your family."));
    }
    mWantedNoted = level;
}

float TacticalMode::DayCurvePercent(float hour) {
    static const float kDayCurve[6] = {50.f, 75.f, 95.f, 100.f, 75.f, 65.f};
    hour = std::clamp(hour, 0.f, 23.999f);
    const int slot = std::clamp((int)(hour / 4.f), 0, 5);
    const float t = (hour - 4.f * (float)slot) / 4.f;
    return kDayCurve[slot] + (kDayCurve[(slot + 1) % 6] - kDayCurve[slot]) * t;
}

int TacticalMode::StreetPeople(GameContext& ctx) const {
    const int civilians = ctx.scenario.ini.GetInt("units", "civilians", 40);
    // 0x5be550: at the start of a level [Logic] NumCivilians x the day curve of the hour x 0.01 - the six 4-hour slots
    // of the day 50, 75, 95, 100, 75, 65 %; Reborn: blended linearly towards the next slot (the original's blending is
    // not known). Reborn: only for the original's maps (their Civilians is NumCivilians); its own scenarios keep their
    // count.
    if (ctx.scenario.chapter.empty()) return civilians;
    const float percent = DayCurvePercent(ctx.clock.hour);
    const int people = (int)std::lround(civilians * percent * 0.01f);
    LogInfo("World: %d people in the streets at %.1f h (%d civilians x %.1f %%)", people, ctx.clock.hour, civilians, percent);
    return people;
}

void TacticalMode::SpawnPolice(GameContext& ctx) {
    // a pair of street cops at the door of every police station (game/world/world_police.cpp)
    const Economy* economy = ActiveEconomy();
    int cops = 0;
    for (const LevelBuilding& b : ctx.level.Buildings()) {
        if (!StartsWith(ToLower(b.name), "policestation") || ToLower(b.name).find("front") == std::string::npos) continue;
        Vec3 door;
        // W.1b: their station (mPoliceStationID) is the economy's police station business
        const Business* station = economy ? economy->OfBuilding(b.id) : nullptr;
        if (!ctx.level.BuildingEntrance(b.id, door)) continue;
        // [Units] Police = 2: a second patrol at every station (the sandbox's "Strong", milestone U.4)
        for (int patrol = 0; patrol < std::clamp(ctx.scenario.ini.GetInt("units", "police", 1), 1, 3); ++patrol)
            cops += mWorld.SpawnPolicePatrol(door + Vec3(0, 0, patrol * 1.2f), station ? station->index : -1);
    }
    if (cops) LogInfo("police: %d street cops", cops);
    // W.1b: where the police stations are (the original's area kind 9): the economy's businesses of that kind
    mPoliceStations.clear();
    if (economy)
        for (const Business& b : economy->Businesses())
            if (b.kind == BusinessKind::PoliceStation) mPoliceStations.push_back(b.index);
    if (mPoliceStations.empty()) return;
    mWorld.policeStationAt = [this](const Vec3& at) {
        const Economy* e = ActiveEconomy();
        if (!e) return -1;
        for (int i : mPoliceStations)
            if (!e->Businesses()[(size_t)i].destroyed && e->InsideBusiness(e->Businesses()[(size_t)i], at)) return i;
        return -1;
    };
}

// Q.7: World::UpdateNewspaperBoys (gangland.exe 0x5bdd90) puts a NEWSPAPERBOY on every point of the map's helper
// layer "NewspaperboyPositions" when the map starts between 8 and 20 o'clock; he stands there and shouts the news
// (World::AddNews). The wanted level he fills in with is that of the family owning the business nearest to him.
void TacticalMode::SpawnNewsBoys(GameContext& ctx) {
    if (ctx.clock.hour < 8.f || ctx.clock.hour > 20.f) return;
    int boys = 0;
    for (const FmpMapPoint& p : ctx.level.Map().MapPoints("NewspaperboyPositions")) {
        const Vec3 at = mWorld.Nav().NearestWalkable(Vec3(p.x, p.y, p.z), 3.f);
        Agent* boy = mWorld.Spawn("newspaper_boy", Team::Civilian, at, p.angle);
        if (!boy) break;   // no such character in this install
        boy->stationary = true;
        mWorld.AddNewsBoy(boy->id);
        ++boys;
    }
    if (!boys) return;
    LogInfo("news: %d newspaper boys", boys);
    mWorld.newsFamily = [this](const Vec3& at) {
        const Economy* economy = ActiveEconomy();
        if (!economy) return -1;
        int family = -1;
        float best = 1e9f;
        for (const Business& b : economy->Businesses()) {
            const int f = b.owner != kNoFamily ? b.owner : b.extortioner;
            if (b.destroyed || f == kNoFamily) continue;
            if (const float d = DistanceXZ(at, b.entrance); d < best) {
                best = d;
                family = f;
            }
        }
        return family;
    };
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

// Milestone Q.2: the original's building pass (gangland.exe 0x533af0) shows a building's room when the building is
// opened for walking (+0x96) and its business passes 0x573ac0 / its vtable's +0x38 - read as "the player's own
// business": chapter 1 opens with the safehouse shown open (Vincenzo and his men inside) though the hero stands outside.
void TacticalMode::AppendShownRooms(std::vector<int>& out) const {
    for (int id : mOpenBuildings)
        if (const Business* b = mEconomy.OfBuilding(id); b && b->owner == kPlayerFamily) out.push_back(id);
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
    // GangN = family, men, x, z, radius, TYPE|TYPE|..., to x, to z: a whole family's men around a point (milestone 9.6);
    // with a target they march there (and fight whoever they meet)
    Random random((uint32_t)ini.GetInt("units", "seed", 7) + 57);
    for (int n = 1;; ++n) {
        const std::vector<std::string> parts = SplitList(ini.Get("units", "gang" + std::to_string(n)));
        if (parts.size() < 6) break;
        const int family = std::max(1, std::atoi(parts[0].c_str()));
        const int men = std::max(0, std::atoi(parts[1].c_str()));
        const Vec3 centre((float)std::atof(parts[2].c_str()), 0, (float)std::atof(parts[3].c_str()));
        const float radius = (float)std::atof(parts[4].c_str());
        const std::vector<std::string> types = SplitList(parts[5], '|');
        const bool march = parts.size() > 7;
        const Vec3 to = march ? Vec3((float)std::atof(parts[6].c_str()), 0, (float)std::atof(parts[7].c_str())) : centre;
        for (int i = 0; i < men && !types.empty(); ++i) {
            const Vec3 at = mWorld.Nav().RandomWalkable(random, centre, radius);
            Agent* a = mWorld.Spawn(types[(size_t)i % types.size()], Team::Enemy, at, random.Range(0, 2 * kPi));
            if (!a) continue;
            a->family = family;
            mEnemyIds.push_back(a->id);
            if (march) mWorld.MoveTo(*a, mWorld.Nav().RandomWalkable(random, to, radius), false);
        }
    }
}

void TacticalMode::SpawnPlayerCar(GameContext& ctx, const IniFile& ini) {
    // PlayerCar = type, x, z, yaw; T.6: ParkedCarN = the same for cars standing in the street (driving tests)
    auto spawn = [&](const std::string& text) {
        const std::vector<std::string> parts = SplitList(text);
        if (parts.size() < 3) return false;
        const float x = (float)std::atof(parts[1].c_str()), z = (float)std::atof(parts[2].c_str());
        const float yawDegrees = parts.size() > 3 ? (float)std::atof(parts[3].c_str()) : 0.f;
        if (Car* car = mWorld.SpawnCar(parts[0], Vec3(x, 0, z), yawDegrees * kDegrees, false, ctx.renderer.Models()))
            car->parked = true;
        return true;
    };
    spawn(ini.Get("units", "playercar"));
    for (int n = 1; spawn(ini.Get("units", "parkedcar" + std::to_string(n))); ++n) {}
}

// ================================================================================================ frame

void TacticalMode::Update(GameContext& ctx, float dt) {
    // T.4: at 2x / 3x the App calls this two or three times a frame (ctx.drawStep on the last): mTime stays real time
    // (messages, markers, double clicks), the world's time runs faster
    if (ctx.drawStep) mTime += dt;
    mPaused = ctx.paused;   // P: the world stands still like behind a dialog, orders can still be given
    mKeysTurnMen = ctx.keysTurnMen;
    if (DialogOpen()) {
        if (mDialogSince < 0) mDialogSince = mTime;
        if (ctx.automatedTest && mTime - mDialogSince > kTestDialogSeconds) {   // nobody clicks in a test
            LogInfo("test: closes the store manager / shop / hire dialog (world %.1f s, real %.1f s)", mWorldTime, mTime);
            mDealBusiness = mShopBusiness = mChiefDialog = -1;
            mHireAgent = mProposalBeauty = 0;
            if (mFavor.dialog) {
                if (ctx.scenario.ini.GetInt("test", "acceptfavor", 0) != 0) AcceptFavor();
                else EndFavor("turned down");
            }
        }
    }
    if (!DialogOpen()) mDialogSince = -1;
    const float scale = DialogOpen() || mPaused ? 0.f : TimeScale();   // a dialog stops the game (P.4), so does P
    mWorldTime += dt * scale;
    mWorld.SetListener(ctx.camera.target, ctx.camera.yaw);   // the sounds are heard from where the camera looks
    // the joined city lives in full around the camera only (the zoom's whole view and a good way beyond)
    mWorld.SetFullDetail(ctx.level.Districts().size() > 1 ? std::max(80.f, ctx.camera.distance * 2.5f) : 0.f);
    probe::Mark("start");
    UpdateMarches();
    mWorld.Tuning().runOver = ctx.runOver;   // T.6 (Settings, Keys and mouse)
    mWorld.Tuning().driveBy = ctx.driveBy;
    UpdateKeyDriving(ctx, dt * scale);
    mWorld.Update(dt * scale);
    JoinHitHires();   // W.4b / W.2a: the prospects won by a hit during it
    // T.6: a crash near the camera shakes the view (ConquestMode adds its slams' shake after this)
    const float shake = scale > 0 ? mWorld.CameraShake() : 0.f;
    ctx.camera.shake = Vec3(std::sin(mTime * 53.f), 0.5f * std::sin(mTime * 71.f), std::sin(mTime * 61.f)) * shake;
    UpdateGuards(ctx);
    UpdateLeaders(ctx);
    probe::Mark("leaders");
    if (ActiveEconomy()) UpdateEconomy(ctx, dt * scale);
    if (ActiveEconomy()) UpdatePolice(ctx);
    if (mFeatures.family) NoteWanted();
    if (ActiveEconomy() && mFeatures.recruiting) UpdateFavor(ctx);
    if (mCrowdOn && ActiveEconomy()) UpdateCrowd(ctx, dt * scale);   // W.2b
    if (ActiveEconomy()) UpdateLocks();
    probe::Mark("economy");
    UpdateBombs();
    UpdateSpecials();
    // [Test] Bribe = seconds: the gang's first businessman or lawyer bribes the nearest civilian;
    // [Test] Office = seconds: they go to the office of your safehouse
    for (float* at : {&mTestBribeAt, &mTestOfficeAt}) {
        if (*at < 0 || mWorldTime <= *at) continue;
        *at = -1;
        std::vector<Agent*> units;
        for (Agent& a : mWorld.Agents())
            if (a.team == Team::Player && a.alive && (a.type->Stats().bribeCost > 0 || a.type->Stats().inOfficeBoost > 0))
                units.push_back(&a);
        if (units.empty()) continue;
        bool ok = false;
        if (at == &mTestBribeAt) {
            Agent* nearest = nullptr;
            for (Agent& c : mWorld.Agents())
                if (CanBeBribed(c) && (!nearest || DistanceXZ(c.position, units[0]->position) < DistanceXZ(nearest->position, units[0]->position)))
                    nearest = &c;
            ok = nearest && SpecialOrder(nearest, nearest->position, units, false);
        } else if (ActiveEconomy() && mEconomy.GetLevel()) {
            // no safehouse of yours: the nearest one becomes yours (test only)
            if (std::none_of(mEconomy.Businesses().begin(), mEconomy.Businesses().end(), [](const Business& b) {
                    return b.owner == kPlayerFamily && b.kind == BusinessKind::Safehouse;
                })) {
                Business* nearest = nullptr;
                for (Business& b : mEconomy.Businesses())
                    if (b.kind == BusinessKind::Safehouse && b.owner == kNoFamily &&
                        (!nearest || DistanceXZ(b.entrance, units[0]->position) < DistanceXZ(nearest->entrance, units[0]->position)))
                        nearest = &b;
                if (nearest) mEconomy.SetOwner(*nearest, kPlayerFamily);
            }
            for (const Business& b : mEconomy.Businesses())
                if (b.owner == kPlayerFamily && b.kind == BusinessKind::Safehouse && !b.destroyed) {
                    ok = SpecialOrder(nullptr, mEconomy.GetLevel()->Buildings()[(size_t)b.front].centre, units, false);
                    break;
                }
        }
        LogInfo("test: %s %s", at == &mTestBribeAt ? "bribe" : "office", ok ? "ordered" : "not possible");
    }
    // [Test] Bomb = seconds, x, z: the first Bomber of the gang blows up the business there
    if (mTestBombAt >= 0 && mWorldTime > mTestBombAt) {
        mTestBombAt = -1;
        for (Agent& a : mWorld.Agents())
            if (a.team == Team::Player && a.alive && a.type->Stats().placeBombMs > 0) {
                if (mTestBombTarget.x < 0 && mEconomy.GetLevel()) {
                    float best = 1e9f;
                    for (const Business& b : mEconomy.Businesses())
                        if (b.MakesMoney() && !b.destroyed && b.owner != kPlayerFamily && b.extortioner != kPlayerFamily)
                            if (const Vec3 c = mEconomy.GetLevel()->Buildings()[(size_t)b.front].centre; DistanceXZ(c, a.position) < best) {
                                best = DistanceXZ(c, a.position);
                                mTestBombTarget = c;
                            }
                }
                LogInfo("test: %s is sent to plant a bomb: %s", a.name.c_str(),
                        StartBombJob(a, mTestBombTarget, true, true) ? "on his way" : "refused");
                break;
            }
    }
    probe::Mark("tests");
    if (mDynastyStarted && mFeatures.dynasty) UpdateDynasty(ctx);
    probe::Mark("dynasty");
    // ammunition arrived (shop, mission reward): units that ran dry can reload again
    for (Agent& a : mWorld.Agents())
        if (a.outOfAmmo && a.weapon && a.weapon->NeedsAmmo() &&
            ((mModInfiniteAmmo && a.team == Team::Player) ||
             mFamily.ammo[(size_t)(a.weapon->UsesBulletType() ? mFamily.bulletPool : std::clamp(a.weapon->ammoPool, 0, Family::kAmmoTypes - 1))] >= a.weapon->ammoUsage))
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
    // [Test] PoliceChase = seconds, x, z: the family is wanted (999), the gang walks to the nearest cop, holds its
    // fire and runs to x, z as soon as a cop goes after one of them (automated runs: the cops give up the chase)
    if (mTestPoliceChaseAt >= 0 && mWorldTime > mTestPoliceChaseAt && !mPlayerIds.empty()) {
        Agent* lead = mWorld.FindAgent(mPlayerIds.front());
        if (mTestPoliceStep == 0 && lead) {
            const Agent* cop = nullptr;
            for (const Agent& a : mWorld.Agents())
                if (a.police && a.alive && (!cop || DistanceXZ(a.position, lead->position) < DistanceXZ(cop->position, lead->position)))
                    cop = &a;
            mWorld.SetWanted(kPlayerFamily, 999.f);
            mTestPoliceStep = 1;
            if (cop) {
                LogInfo("test: wanted 999, the gang walks to %s", cop->name.c_str());
                for (int id : mPlayerIds)
                    if (Agent* a = mWorld.FindAgent(id)) {
                        a->holdFire = true;
                        mWorld.MoveTo(*a, cop->position, false);
                    }
            }
        } else if (mTestPoliceStep == 1) {
            for (const Agent& cop : mWorld.Agents())
                if (cop.police && cop.alive && cop.targetId &&
                    std::find(mPlayerIds.begin(), mPlayerIds.end(), cop.targetId) != mPlayerIds.end()) {
                    LogInfo("test: %s is after the gang, it runs to %.0f,%.0f", cop.name.c_str(), mTestPoliceRunTo.x,
                            mTestPoliceRunTo.z);
                    for (int id : mPlayerIds)
                        if (Agent* a = mWorld.FindAgent(id)) mWorld.MoveTo(*a, mTestPoliceRunTo, true);
                    mTestPoliceStep = 2;
                    break;
                }
        }
    }
    // [Test] HitToHire = seconds: your first man hits the nearest man for hire (200 damage a hit, twice a second)
    // until he joins (W.4b)
    if (mTestHitToHireAt >= 0 && mWorldTime > mTestHitToHireAt && !mPlayerIds.empty()) {
        Agent* lead = mWorld.FindAgent(mPlayerIds.front());
        Agent* man = mWorld.FindAgent(mTestHitToHireTarget);
        if (!lead || !lead->alive) {
            mTestHitToHireAt = -1;
        } else if (!man || !mEconomy.HiringAt(man->id)) {
            if (man && man->removed && !man->prospectType.empty()) {   // W.2a: he joined as his hidden type
                LogInfo("test: hit to hire - the prospect %d joined as his hidden type %s", man->id, man->prospectType.c_str());
                mTestHitToHireAt = -1;
            } else if (man && man->team != Team::Civilian) {
                LogInfo("test: hit to hire - %s is a man of family %d now (team %d)", man->name.c_str(), Economy::FamilyOf(*man),
                        (int)man->team);
                mTestHitToHireAt = -1;
            } else {   // the nearest man for hire
                mTestHitToHireTarget = 0;
                float best = 1e9f;
                for (const Business& b : mEconomy.Businesses())
                    for (const Business::Recruit& r : b.recruits)
                        if (const Agent* a = mWorld.FindAgent(r.agentId); a && a->alive && DistanceXZ(a->position, lead->position) < best) {
                            best = DistanceXZ(a->position, lead->position);
                            mTestHitToHireTarget = a->id;
                        }
                if (mTestHitToHireTarget) LogInfo("test: hit to hire - %s hits the man for hire %d", lead->name.c_str(), mTestHitToHireTarget);
                mTestHitToHireAt = mWorldTime + 0.5f;
            }
        } else {
            LogInfo("test: hit to hire - %s hits %s for 200 (recruiting %d, your leaders can lead him %d)", lead->name.c_str(),
                    man->name.c_str(), (int)mFeatures.recruiting, (int)CanLeadAnother(*man));
            mWorld.Hurt(*man, 200.f, lead);
            mTestHitToHireAt = mWorldTime + 0.5f;
        }
    }
    if (mTestProspectsAt >= 0 && mWorldTime > mTestProspectsAt) TestProspects();
    if (mTestCrowdAt >= 0 && mWorldTime > mTestCrowdAt) TestCrowd(ctx);
    if (mTestPanicAt >= 0 && mWorldTime > mTestPanicAt) TestPanic();
    if (mTestTalkAt >= 0 && mWorldTime > mTestTalkAt) TestTalks(ctx);
    if (mTestStationAlarmAt >= 0 && mWorldTime > mTestStationAlarmAt) TestStationAlarm();
    // [Test] Crouch = seconds: the whole gang crouches (F3)
    if (mTestCarDamageAt >= 0 && mWorldTime > mTestCarDamageAt && !mPlayerIds.empty()) {
        mTestCarDamageAt = -1;
        Car* nearest = nullptr;
        if (const Agent* lead = mWorld.FindAgent(mPlayerIds.front()))
            for (Car& c : mWorld.Cars())
                if (!nearest || DistanceXZ(c.vehicle.position, lead->position) < DistanceXZ(nearest->vehicle.position, lead->position)) nearest = &c;
        if (nearest) {
            LogInfo("test: car %d takes %.0f damage", nearest->id, mTestCarDamage);
            mWorld.DamageCar(*nearest, mTestCarDamage);
        }
    }
    if (mTestCrouchAt >= 0 && mWorldTime > mTestCrouchAt) {
        mTestCrouchAt = -1;
        for (int id : mPlayerIds)
            if (Agent* a = mWorld.FindAgent(id)) a->selected = true;
        CrouchSelected();
        LogInfo("test: the gang crouches");
    }
    // [Test] Mattresses = seconds: every safehouse of yours locked; Contract = seconds: a contract on the nearest man
    // of another family (the money for it is given)
    if (mTestMattressesAt >= 0 && mWorldTime > mTestMattressesAt && ActiveEconomy()) {
        mTestMattressesAt = -1;
        for (Business& s : mEconomy.Businesses())
            if (s.kind == BusinessKind::Safehouse && s.owner == kPlayerFamily) {
                s.locked = true;
                LogInfo("test: %s locked", s.Name().c_str());
            }
    }
    if (mTestContractAt >= 0 && mWorldTime > mTestContractAt) {
        mTestContractAt = -1;
        const Agent* capo = mWorld.FindAgent(CapoId());
        Agent* best = nullptr;
        for (Agent& a : mWorld.Agents())
            if (capo && a.alive && !a.removed && !a.police && Economy::FamilyOf(a) > kPlayerFamily &&
                (!best || DistanceXZ(a.position, capo->position) < DistanceXZ(best->position, capo->position)))
                best = &a;
        mFamily.money += kContractCost;
        if (best) PutOutContract(*best);
    }
    // [Test] Secondary = seconds: the whole gang takes its secondary attack (F4)
    if (mTestSecondaryAt >= 0 && mWorldTime > mTestSecondaryAt) {
        mTestSecondaryAt = -1;
        for (int id : mPlayerIds)
            if (Agent* a = mWorld.FindAgent(id)) a->selected = true;
        SecondarySelected();
        for (int id : mPlayerIds)
            if (const Agent* a = mWorld.FindAgent(id); a && a->secondary)
                LogInfo("test: %s takes %s", a->name.c_str(), a->weapon ? a->weapon->id.c_str() : "nothing");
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
        std::map<int, Vec3> where;
        std::map<int, int> moving, fighting;
        for (const Agent& a : mWorld.Agents()) {
            const int family = FamilyRelations::CombatFamily(a);
            if (family < 0 || !a.alive) continue;
            where[family] = where[family] + a.position;
            moving[family] += a.IsMoving();
            fighting[family] += a.targetId != 0;
        }
        for (const auto& [family, n] : count) {
            const Vec3 centre = n.first > 0 ? where[family] * (1.f / (float)n.first) : Vec3();
            LogInfo("autotest: family %d: %d alive, %d dead (around %.0f, %.0f; %d walking, %d fighting)", family, n.first,
                    n.second, centre.x, centre.z, moving[family], fighting[family]);
        }
    }
    if (mTestCharInfoAt >= 0 && mWorldTime > mTestCharInfoAt && !mPlayerIds.empty()) {
        mTestCharInfoAt = -1;
        if (Agent* leader = mWorld.FindAgent(mPlayerIds.front())) {
            ClearSelection();
            leader->selected = true;
            leader->xp += 700;   // something to show on the bars
            mCharInfoAgent = leader->id;
        }
    }
    if (mTestFetchMoney && !mPlayerIds.empty())
        for (const World::Crate& bag : mWorld.Crates())
            if (bag.money > 0 && CrateWanted(bag.id))
                if (Agent* leader = mWorld.FindAgent(mPlayerIds.front()); leader && leader->alive && FetchCrate(*leader, bag.id, true))
                    LogInfo("test: %s fetches money bag %d", leader->name.c_str(), bag.id);
    if (mTestHurtTypeAt >= 0 && mWorldTime > mTestHurtTypeAt) {
        mTestHurtTypeAt = -1;
        for (Agent& a : mWorld.Agents())
            if (a.alive && ToUpper(a.type->Id()) == mTestHurtType && (mTestHurtFamily < 0 || a.family == mTestHurtFamily)) {
                mWorld.Hurt(a, mTestHurtTypeDamage);
                break;
            }
    }
    probe::Mark("tests");
    if (!ctx.drawStep) return;   // T.4: a faster game's extra steps draw nothing (the App clears the lists before each)
    Renderer& renderer = ctx.renderer;
    mWorld.AppendDraws(renderer, IsNight(ctx.clock.hour), mTime);
    probe::Mark("draw lists");
    // the weapon shop's cards (milestone G.5): each weapon's display model, swinging gently; the selected one turns
    if (mShopBusiness >= 0)
        for (size_t i = 0; i < mShopModels.size(); ++i) {
            if (mShopModels[i].empty()) continue;
            ModelViewDraw view;
            view.key = kShopViewKey + (int)i;
            view.model = renderer.Models().Get(mShopModels[i]);
            const float t = mTime + (float)i * 1.3f;
            view.yaw = (int)i == mShopCardSelected ? t * 0.9f : 0.55f * std::sin(t * 0.8f);
            view.pitch = 0.35f;
            renderer.modelViews.push_back(view);
        }
    // the weapon shop's store manager (campaign review 2.5: his portrait in the window's top left box)
    if (mShopBusiness >= 0 && mShopBusiness < (int)mEconomy.Businesses().size())
        if (const Agent* manager = mWorld.FindAgent(mEconomy.Businesses()[(size_t)mShopBusiness].storeManagerId))
            mWorld.AppendPortrait(renderer, *manager);
    if (mShopBusiness >= 0)   // (the men's types without a 32 x 32 icon show a man's portrait)
        for (int id : mShopTypeMen)
            if (const Agent* a = mWorld.FindAgent(id); a && a->alive && !a->removed) mWorld.AppendPortrait(renderer, *a);
    // the HUD's live portraits: the capo (top left) and the first selected man (bottom left)
    if (const Agent* capo = HudCapo()) mWorld.AppendPortrait(renderer, *capo);
    for (int i = 0; i < leaders::kShownCaposottos; ++i)   // the leader bar's caposottos
        if (const Agent* a = mWorld.FindAgent(mFamily.caposottos[(size_t)i]); a && a->alive && !a->removed)
            mWorld.AppendPortrait(renderer, *a);
    if (const Agent* first = FirstSelected(); first && first != HudCapo()) mWorld.AppendPortrait(renderer, *first);
    // the people in your selected car and in the capo's car (the car bar and the crew boxes; campaign review 2.9)
    for (const Car& car : mWorld.Cars()) {
        const Agent* capo = HudCapo();
        const bool capoInside = capo && std::find(car.passengers.begin(), car.passengers.end(), capo->id) != car.passengers.end();
        if (car.traffic || !(car.selected || capoInside)) continue;
        for (int id : car.passengers)
            if (const Agent* a = mWorld.FindAgent(id); a && a != capo && Hud::CharacterIcon(a->type).empty())
                mWorld.AppendPortrait(renderer, *a);
    }
    probe::Mark("portraits");
    UpdateMinimap(ctx);
    probe::Mark("minimap");
    UpdateInteriorFocus(ctx, dt);
    if (ActiveEconomy()) QueueRecruitMarkers(ctx);
    probe::Mark("markers");
    // civilians your businessmen bribed: the original's bribe_civilian marker 2.5 m up (0x4b6830)
    if (const GpuModel* bribed = ctx.renderer.Models().Get("data/models/general/effects/bribe_civilian/bribe_civilian.mmo"))
        for (const Agent& a : mWorld.Agents()) {
            if (!a.alive || a.removed || a.bribedBy != kPlayerFamily || a.InVehicle()) continue;
            DynamicDraw d;
            d.model = bribed;
            for (const GpuLayer& layer : bribed->layers) d.layers.push_back(&layer);
            d.world = Mat4::Translate(a.position + Vec3(0, 2.5f, 0)) * Mat4::RotateY(a.yaw);
            d.blend = BlendMode::Alpha;
            d.emissive = 1;
            ctx.renderer.dynamics.push_back(d);
        }

    // the order marker grows and fades
    if (mTime - mMarkerTime < kMarkerSeconds) {
        if (const GpuModel* marker = renderer.Models().Get(kMoveMarkerModel)) {
            DynamicDraw d;
            d.model = marker;
            for (const GpuLayer& layer : marker->layers) d.layers.push_back(&layer);
            d.world = Mat4::Translate(mMarker + Vec3(0, 0.08f, 0)) * Mat4::Scale(1.f + (mTime - mMarkerTime) * 0.4f);
            d.blend = BlendMode::Additive;
            d.emissive = 1;
            d.marker = true;
            d.tint = mMarkerTint;
            renderer.dynamics.push_back(d);
        }
    }
}

bool TacticalMode::HandleEvent(GameContext& ctx, const SDL_Event& e) {
    if (!PlayerInputEnabled()) return false;
    // T.4: the game speed's keys work everywhere (behind the map and the roster too)
    if (e.type == SDL_KEYDOWN && !(e.key.keysym.mod & KMOD_CTRL) && SpeedKey(e.key.keysym.sym)) return true;
    if (mCityMapOpen) return CityMapEvent(ctx, e);
    if (mRoster != RosterPage::Closed) return RosterEvent(ctx, e);
    switch (e.type) {
    case SDL_MOUSEBUTTONDOWN:
        if (OverEconomyPanel(ctx, e.button.x, e.button.y)) return false;   // the panel's buttons get it
        if (mHud.Contains(e.button.x, e.button.y)) return false;           // the HUD's buttons get it
        if (DialogOpen()) return true;   // the game waits for the dialog: no orders meanwhile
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
            else if (mContractMode) {   // the safehouse's contract button: this click names the man
                mContractMode = false;
                if (Agent* a = AgentUnderCursor(ctx, e.button.x, e.button.y)) PutOutContract(*a);
                else Say("No contract put out");
            } else if (mTargetMode) {   // the HUD's target button was pressed: this click names the target
                mTargetMode = false;
                GiveOrder(ctx, e.button.x, e.button.y, false, true);
            } else ClickSelect(ctx, e.button.x, e.button.y, KeyHeld(KeyAction::ToggleSelect) || (SDL_GetModState() & KMOD_SHIFT));
        } else if (e.button.button == SDL_BUTTON_RIGHT) {
            mTargetMode = mContractMode = false;
            // a right drag rotates the camera; only a right click gives an order (not on the HUD)
            if (std::abs(e.button.x - mRightDownX) + std::abs(e.button.y - mRightDownY) < 6 &&
                !mHud.Contains(e.button.x, e.button.y)) {
                const Uint32 now = SDL_GetTicks();
                // double right click: run; the original's Ctrl (Fixed_ForceAttack, CONTROLS screen) + right click
                // attacks whatever is under the cursor (Alt + right click still does too)
                const bool run = now - mLastRightClick < kDoubleClickMs;
                mLastRightClick = now;
                GiveOrder(ctx, e.button.x, e.button.y, run,
                          KeyHeld(KeyAction::ForceAttack) || (SDL_GetModState() & KMOD_ALT) != 0);
            }
        }
        return false;
    case SDL_KEYDOWN: {
        // Milestone Q.10: the original's keys (its key table, 0x44e000), rebindable on the CONTROLS screen
        // (core/keys.h); F1 - F4 and 0 - 9 are fixed. Ctrl + T / N / B stay Reborn's clock test keys (App).
        // (Space - drag the world, a tap centres the view - is the App's: CentreView.)
        const SDL_Keycode key = e.key.keysym.sym;
        const bool ctrl = (e.key.keysym.mod & KMOD_CTRL) != 0;
        if (ctrl && (key == SDLK_t || key == SDLK_n || key == SDLK_b)) return false;
        if (KeyTurnsMen(ctx, key)) return true;   // the original's W A S D (CONTROLS: "W A S D with men selected")
        if (KeyIs(KeyAction::Details, key)) {   // General_MarioDetailView: the boss's health and skill window
            const Agent* boss = mWorld.FindAgent(CapoId());
            mCharInfoAgent = boss && boss->alive && mCharInfoAgent != boss->id ? boss->id : 0;
            return true;
        }
        if (KeyIs(KeyAction::BulletType, key)) {   // General_BulletType: normal / dum-dum / explosive bullets
            SetBulletPool(0, true);
            return true;
        }
        if (KeyIs(KeyAction::VehicleView, key) && mKeyDrivenCar) {   // Vehicle_ToggleFree: the view turns with the car you drive, or stays
            mCameraTurnsWithCar = !mCameraTurnsWithCar;
            Say(mCameraTurnsWithCar ? Tr("The view turns with the car") : Tr("The view stays"));
            return true;
        }
        if (key == SDLK_F1 || KeyIs(KeyAction::MedKit, key)) {   // Character_MedKit; F1 with a car selected: everybody out of the car
            if (key == SDLK_F1 && CarWithPassengersSelected())
                UnloadSelectedCars();
            else
                HealSelected();
            return true;
        }
        if (key == SDLK_F2 || KeyIs(KeyAction::Reload, key)) {   // Character_Reload
            ReloadSelected();
            return true;
        }
        if (key == SDLK_F3 || KeyIs(KeyAction::SitStand, key)) {   // Character_SitStand
            CrouchSelected();
            return true;
        }
        if ((key == SDLK_F4 && !(e.key.keysym.mod & KMOD_SHIFT)) || KeyIs(KeyAction::Secondary, key)) {   // Shift+F4: the helper layers
            // F: Character_ToggleSecondaryAttack; with a car selected that has people in it, they get out (the car
            // bar's get-out button says that key)
            if (KeyIs(KeyAction::Secondary, key) && CarWithPassengersSelected())
                UnloadSelectedCars();
            else
                SecondarySelected();
            return true;
        }
        if (KeyIs(KeyAction::Telephone, key)) {   // General_Telephone
            HudPhoneClicked();
            return true;
        }
        if (KeyIs(KeyAction::CityMap, key)) {   // T.1
            ToggleCityMap(ctx);
            return true;
        }
        if (KeyIs(KeyAction::Roster, key) && !(e.key.keysym.mod & KMOD_ALT)) {   // T.3: your men, again: your businesses (not Alt + Tab)
            OpenRoster(mRosterLast);
            return true;
        }
        if (KeyIs(KeyAction::IdleMan, key)) {   // T.3: the next man without an order
            NextIdleMan(ctx);
            return true;
        }
        if (KeyIs(KeyAction::LastAction, key)) {   // General_MoveToLastAction
            Vec3 where;
            if (LastActionPosition(where)) ctx.camera.LookAtMan(where);
            return true;
        }
        if (KeyIs(KeyAction::RotateClockwise, key) || KeyIs(KeyAction::RotateCounterClockwise, key)) {
            ctx.camera.TurnQuarter(KeyIs(KeyAction::RotateClockwise, key) ? -1 : 1);   // General_RotateClockwise / ...
            return true;
        }
        if (key >= SDLK_0 && key <= SDLK_9) {   // General_Team0-9: select the group, Ctrl defines it, twice: look at it
            SelectionGroupKey(ctx, (int)(key - SDLK_0), ctx.camera, ctrl);
            return true;
        }
        if (KeyIs(KeyAction::HoldFire, key)) {   // the original's F5: hold fire / auto attack (quick save is F6)
            HoldFireSelected();
            return true;
        }
        if (KeyIs(KeyAction::Stance, key)) {   // T.8: normal / aggressive / defensive
            StanceSelected();
            return true;
        }
        if (KeyIs(KeyAction::AlertHistory, key)) {   // T.8: the last alerts
            ToggleAlertList();
            return true;
        }
        if (KeyIs(KeyAction::House, key)) {   // the original's H: the camera to the family's house (again: the next one)
            GoToHouse(ctx);
            return true;
        }
        return false;
    }
    default:
        return false;
    }
}

std::string TacticalMode::HelpLine() const {
    return "Left click / drag: select  -  right click: move, attack, get in  -  double right click: run  -  "
           "X: bullet type  -  F1 / E: medikit (F1 with a car: get out)  -  F2 / R: reload  -  F3 / C: crouch  -  F4 / F: secondary attack (F with a car: get out)  -  "
           "Space: centre (held: drag the world)  -  Ctrl + right click: attack";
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
    NoteAlertText(message);   // T.8: it may name an alert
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

bool TacticalMode::PickAt(GameContext& ctx, int windowX, int windowY, Vec3& ground) {
    if (!PickGround(ctx, windowX, windowY, ground)) return false;
    mPickedGround = ground;
    mPickedBuilding = PickBuilding(ctx, windowX, windowY);
    return true;
}

Business* TacticalMode::PickedBusiness(const Vec3& ground) {
    if (!ActiveEconomy()) return nullptr;
    const bool picked = ground.x == mPickedGround.x && ground.z == mPickedGround.z;
    if (picked && mPickedBuilding >= 0) return mEconomy.OfBuilding(mPickedBuilding);   // null: a house, no business
    return mEconomy.At(ground);
}

void TacticalMode::ClickSelect(GameContext& ctx, int windowX, int windowY, bool addToSelection) {
    Vec3 ground;
    if (!PickAt(ctx, windowX, windowY, ground)) return;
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
        const Business* b = PickedBusiness(ground);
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

bool TacticalMode::HostileToYou(const Agent& agent) const {
    return agent.Muscle() ||   // a store manager's muscle
           mWorld.Relations().Hostile(kPlayerFamily, FamilyRelations::CombatFamily(agent));
}

bool TacticalMode::Attackable(const Agent& target, bool attack) const {
    if (!target.alive || target.InVehicle()) return false;
    if (HostileToYou(target)) return true;
    if (!attack) return false;
    // never your own men, an allied family's (chapter 5's Igor) or the boss's household
    return target.team == Team::Civilian || MayTurnOn(target);
}

void TacticalMode::GiveOrder(GameContext& ctx, int windowX, int windowY, bool run, bool attack) {
    Vec3 target;
    if (!PickAt(ctx, windowX, windowY, target)) return;
    if (OverEconomyPanel(ctx, windowX, windowY)) return;
    std::vector<Agent*> units;
    for (Agent& a : mWorld.Agents())
        if (a.selected && a.team == Team::Player && a.alive && !a.busy) units.push_back(&a);
    GetAudio().PlaySound(kOrderSound, 0.5f);
    LeaveMarches(units);   // a new order ends the walk with the group (P.7)
    mPendingDeal = -1;   // any new order ends a walk to a store manager
    TalkOrderEnded();    // ... and one to the boss
    if (mDynastyStarted && std::any_of(units.begin(), units.end(), [&](const Agent* a) { return a->id == CapoId(); })) {
        mDynasty.CapoOrdered();   // ... and the capo's walk to a beauty, the priest or home
        mPendingBeauty = 0;
    }

    // right click on an enemy: attack
    Agent* clicked = AgentUnderCursor(ctx, windowX, windowY);
    if (!attack && mDynastyStarted && mFeatures.dynasty && clicked && DynastyOrder(clicked, units, run)) return;
    if (!attack && clicked && !units.empty() && TalkOrder(*clicked, units, run)) return;
    if (!attack && clicked && !units.empty() && ChiefOrder(*clicked, units, run)) return;
    // right click on a man for hire: the "hire" dialog
    if (Economy* economy = ActiveEconomy();
        !attack && economy && mFeatures.recruiting && clicked && economy->HiringAt(clicked->id, kPlayerFamily)) {
        mHireAgent = clicked->id;   // (his offer, 37, is his own: Economy::UpdateRecruits)
        return;
    }
    if (clicked && Attackable(*clicked, attack) && !units.empty()) {
        // every man answers (command 1, 0x4ca8b1: event 33); up to 3 battle lines are heard at once (Speech)
        for (Agent* a : units) {
            mWorld.Attack(*a, *clicked, true);
            mWorld.Say(*a, speech::kAttackOrder);
        }
        StartMarch(units, clicked->id);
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
                if (!units[i]->path.empty()) mWorld.Say(*units[i], speech::kOrderTaken);   // a walk like any (32)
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

    // a businessman or lawyer: bribe the civilian, or to the office of your safehouse
    if (!attack && SpecialOrder(clicked, target, units, run)) return;
    // right click on a business with a Bomber: the time bomb; on a bomb: defuse it
    if (!clicked && BombOrder(target, units, run, KeyHeld(KeyAction::ForceAttack))) return;

    // right click on a car: get in - a car of the traffic is taken, its driver runs away
    Car* clickedCar = mWorld.CarAt(target);
    if (clickedCar && !units.empty()) {
        const bool steal = clickedCar->traffic || clickedCar->npcDriver;
        for (Agent* a : units) mWorld.Board(*a, *clickedCar);
        Say(steal ? "Take that car!" : "Get in the car!");
        return;
    }

    MoveUnitsTo(units, target, run);
}

void TacticalMode::MoveUnitsTo(const std::vector<Agent*>& units, const Vec3& target, bool run) {
    int accepted = 0;
    for (size_t i = 0; i < units.size(); ++i) {
        units[i]->targetId = 0;   // a move order ends an attack
        units[i]->orderedAttack = false;
        // spread the group on a sunflower spiral around the target so they do not bunch up
        const float angle = i * 2.39996f, radius = i == 0 ? 0.f : 1.1f * std::sqrt((float)i);
        mWorld.MoveTo(*units[i], target + Vec3(std::cos(angle) * radius, 0, std::sin(angle) * radius), run);
        // the order taken: every man rolls (message 0 of 0x4a9250, 0x4a9304: event 32, a 20 % chance); one ambience
        // line is heard at a time in the whole game (Speech), so the group answers with one voice, not a choir
        if (!units[i]->path.empty()) {
            ++accepted;
            mWorld.Say(*units[i], speech::kOrderTaken);
        }
    }
    StartMarch(units, 0);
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

void TacticalMode::LeaveMarches(const std::vector<Agent*>& units) {
    for (Agent* a : units) {
        a->paceCap = 0;
        for (March& m : mMarches) m.ids.erase(std::remove(m.ids.begin(), m.ids.end(), a->id), m.ids.end());
    }
    mMarches.erase(std::remove_if(mMarches.begin(), mMarches.end(), [](const March& m) { return m.ids.size() < 2; }),
                   mMarches.end());
}

void TacticalMode::StartMarch(const std::vector<Agent*>& units, int targetAgent) {
    if (units.size() < 2) return;
    March m;
    m.targetAgent = targetAgent;
    for (const Agent* a : units)
        if (a->alive && !a->InVehicle()) m.ids.push_back(a->id);
    if (m.ids.size() >= 2) mMarches.push_back(std::move(m));
}

void TacticalMode::UpdateMarches() {
    constexpr float kAhead = 3.f;        // more than this ahead of the last man: he waits for the group
    constexpr float kWaitPace = 0.35f;   // ... walking at this part of the pace
    constexpr float kFightRange = 12.f;  // an attack: from here on everybody goes at his own speed
    for (size_t g = 0; g < mMarches.size();) {
        March& m = mMarches[g];
        const Agent* target = m.targetAgent ? mWorld.FindAgent(m.targetAgent) : nullptr;
        struct Member {
            Agent* agent;
            float left;   // metres still to go
        };
        std::vector<Member> going;
        for (int id : m.ids) {
            Agent* a = mWorld.FindAgent(id);
            if (!a) continue;
            a->paceCap = 0;
            if (!a->alive || a->InVehicle() || !a->IsMoving() || a->Paralyzed()) continue;
            if (m.targetAgent && (!target || !target->alive || a->targetId != m.targetAgent)) continue;
            float left = 0;
            Vec3 from = a->position;
            for (size_t i = a->pathIndex; i < a->path.size(); ++i) {
                left += DistanceXZ(from, a->path[i]);
                from = a->path[i];
            }
            if (target) {
                left = DistanceXZ(a->position, target->position);
                if (left < kFightRange) continue;   // close enough: the fight is his own
            }
            going.push_back({a, left});
        }
        if (going.size() < 2) {   // all there (or one left): the march is over
            mMarches.erase(mMarches.begin() + (long)g);
            continue;
        }
        float pace = 1e9f, last = 0;
        for (const Member& member : going) {
            pace = std::min(pace, mWorld.BaseMoveSpeed(*member.agent));
            last = std::max(last, member.left);
        }
        for (const Member& member : going) member.agent->paceCap = member.left < last - kAhead ? pace * kWaitPace : pace;
        ++g;
    }
}

bool TacticalMode::CarWithPassengersSelected() {
    return std::any_of(mWorld.Cars().begin(), mWorld.Cars().end(),
                       [](const Car& c) { return c.selected && !c.passengers.empty(); });
}

void TacticalMode::UnloadSelectedCars() {
    for (Car& car : mWorld.Cars()) {
        if (!car.selected || car.passengers.empty()) continue;
        const std::vector<int> passengers = car.passengers;
        mWorld.Unload(car);
        LogInfo("%zu out of the %s", passengers.size(), car.vehicle.type->id.c_str());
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


// ------------------------------------------------------------------------------------------ mod scripts (T.7)

bool TacticalMode::ModAddMoney(int amount) {
    mFamily.money = std::max(0, mFamily.money + amount);
    return true;
}

int TacticalMode::ModHealAll() {
    int healed = 0;
    for (int id : mPlayerIds)
        if (Agent* a = mWorld.FindAgent(id); a && a->alive && !a->removed && a->health < a->maxHealth) {
            a->health = a->maxHealth;
            ++healed;
        }
    return healed;
}

void TacticalMode::ModSetGodMode(bool on) {
    if (on == mModGodMode) return;
    mModGodMode = on;
    float& taken = mWorld.Tuning().playerDamageTaken;   // the difficulty's factor for what your men take
    if (on) mModDamageBefore = taken;
    taken = on ? 0.f : mModDamageBefore;
    LogInfo("mod: god mode %s", on ? "on" : "off");
}

int TacticalMode::ModSpawnMan(GameContext& ctx, const std::string& type) {
    (void)ctx;
    const Agent* leader = HudCapo();
    if (!leader) return 0;
    const Vec3 at = mWorld.Nav().RandomWalkable(mModRandom, leader->position, 3.f);
    Agent* a = mWorld.Spawn(ToUpper(type), Team::Player, at, leader->yaw);
    if (!a) return 0;
    if (mFeatures.family) {
        a->family = kPlayerFamily;
        mFamily.members.push_back(a->id);
        mFamily.group.push_back(a->id);
    }
    mPlayerIds.push_back(a->id);
    LogInfo("mod: a %s joined your gang", a->type ? a->type->Id().c_str() : type.c_str());
    return a->id;
}

bool TacticalMode::ModSpawnCar(GameContext& ctx, const std::string& type) {
    const Agent* leader = HudCapo();
    if (!leader) return false;
    const Vec3 at = mWorld.Nav().RandomWalkable(mModRandom, leader->position, 6.f);
    Car* car = mWorld.SpawnCar(type, at, leader->yaw, false, ctx.renderer.Models());
    if (!car) return false;
    car->parked = true;
    car->family = kPlayerFamily;
    return true;
}

}  // namespace reborn
