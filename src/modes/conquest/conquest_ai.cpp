// SPDX-License-Identifier: GPL-3.0-or-later
// modes/conquest/conquest_ai.cpp - ConquestMode: the AI families (milestone 9.4, see conquest_mode.h)
// =====================================================================================================
//  gangland.exe gives every AI family an AIPlayer (constructor 0x56cf90, update 0x56d200) with these managers,
//  each run on its own clock. What they do here (the original's rules where they are known, Reborn's where not -
//  see docs/milestone9_family_plan.md, 9.4):
//
//  Settings (0x56d310, game/characters/ai_settings.h): [AIPlayers] DefaultSettings x PlayerN_Modifiers.
//  MoneyManager (0x59b4f0): every 2009 ms, below MinMoney the family gets MinMoney (family command 0x30).
//  Ammunition (0x58d650): every 1678 ms, below 200 bullets it gets 300, below 30 medikits 30.
//  ICM simulator (0x596470 / 0x5969d0): [AIPlayers] ICMSimulatorSettings (data/text/icmsimulator): every 50 s
//      (the first one (family + 500) x 100 ms after the start) one entry by its Chance: a specialist or money for
//      ResourceCost goods of ResourceType (ANY: the first type it has enough of); not more than one thief or bomber.
//      The 0x30 command needs a safehouse; the specialist joins there (at most 8, game/families/leaders.h).
//  BusinessManager (0x591280, every 1678 ms): of the businesses nobody owns - restaurants, factories, arms
//      dealers - the nearest to the safehouse (restaurants count 0.7 of their distance) is wanted with
//          (DistToSafehouseCoeff + 1) x BizScale x BaseBizNeed / (distance + DistToSafehouseCoeff)
//      (arms dealers: AmmoScale x BaseArmsNeed); one the family extorts already is a take-over when it is rich.
//  FamilyManager (0x5937e0, every 1234 ms): the leaders - the capo and the caposottos - take the wanted businesses
//      (TakingBiz, priority x TakeBizScale) with their men. [AIPlayers] CapoPassive = 1 keeps the capo at home;
//      he only goes when fewer than two other leaders are out. The AI never names caposottos itself: they come
//      from its heroes and children (milestone 9.5). The capo learns CapoXPPerSecond.
//  UnitManager (0x59c080): the needs GunmanNeed, HenchmanNeed, BouncerNeed, StreetGirlNeed; nothing while the
//      family has [AIPlayers] RecruitLimit (x the modifier) men or more, nor while its leaders cannot command another
//      (0x4f6960). It does not test money. Each need becomes the leader task Recruiting (priority need x
//      [FamilyManager] RecruitScale, Reborn: / (1 + the men it has of the type)): a free leader walks to a man for
//      hire of that type waiting at a table - Reborn: only of a business the family owns or extorts - whom he can
//      reach, whom its leaders can command and whose RecruitCost the family can pay from what its other plans of
//      the same or higher priority leave (Reborn: a take-over under way holds back its price), pays and hires him
//      (0x594115 / 0x59b5c0); he learns the man's hit points (0x4978f0). Its money is MinMoney and what its
//      businesses bring in - it grows slower than with free men (the original's pace). A prospect (W.2a: at a
//      table, not in the street) hit by one of its men may join it for nothing (W.4b, AiHitForHire).
//  AttackManager (task COMBAT_PERSON / COMBAT_BUILDING): men of hostile families within MaxPersonDist of the
//      safehouse, a hostile safehouse; DefenceManager (DefenceBusiness / DefenceCharacter): a man of the family
//      hurt, its business with an enemy inside; IntelligenceManager: exploration teams of MinTeamSize ..
//      MaxTeamSize men around ExplorationCenterX / Y, priority (descriptor of normal.ini)
//          ExplorationScale x (max(0, soldiers - MinSoldiers) x Aggressiveness + GeneralPriority / (teams + 1)).
//      A task takes free men, nearest first, until they are RequiredUpperMinSuperiority times as strong as the
//      enemy there (at most RequiredMaxSuperiority); below RequiredLowerMinSuperiority it is not started.
//      Only what its men have seen is attacked (SeeCharacterChance at each look; a safehouse once they came near).
//      Men without a task go home (IdleInSafehousePriority above IdlePriority) or stay where they are.
//  Households (milestone 9.5, task Mating 0x5946a0): see AiHousehold and game/families/dynasty.h.
//  Safehouses change hands (0x4bc450 / 0x4cd420): a man of another family inside while none of the owner's men are.
// =====================================================================================================
#include "modes/conquest/conquest_mode.h"
#include "game/economy/price_rules.h"
#include "modes/conquest/conquest_internal.h"

#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/characters/character_library.h"
#include "game/economy/economy.h"
#include "game/economy/goods.h"
#include "game/families/leaders.h"
#include "game/city/level.h"
#include "game/campaign/scenario.h"
#include "game/characters/weapons.h"
#include "game/world/speech.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace reborn {

namespace {
// --- the original's clocks (gangland.exe)
constexpr float kMoneySeconds = 2.009f;        // 0x7d9 ms
constexpr float kAmmoSeconds = 1.678f;         // 0x68e ms
constexpr float kIcmSeconds = 50.f;            // 50000 ms
constexpr float kUnitsSeconds = 4.567f;        // 0x11d7 ms
constexpr float kBusinessSeconds = 1.678f;     // 0x68e ms
constexpr float kLeadersSeconds = 1.234f;      // 0x4d2 ms
constexpr int kAmmoLow = 200, kAmmoTopUp = 300, kMedikitLow = 30, kMedikitTopUp = 30;
constexpr float kRestaurantDistance = 0.7f;    // 0x671d1c
constexpr float kRichMoney = 40000.f;          // above: 1.4 instead of 2.5 (0x591280)
// --- Reborn's pacing and measures (not found in the original)
constexpr float kCombatSeconds = 2.f;
constexpr float kExploreSeconds = 5.f;
constexpr float kFightRadius = 20.f;           // the enemy's strength around a target
constexpr float kDealDistance = 3.f;
constexpr float kTaskTimeout = 180.f;
constexpr int kExploreWaypoints = 3;
constexpr int kTakeBizMen = 2;                 // men who go with a leader
constexpr int kDealAttempts = 3;               // asks the store manager at most this often
constexpr float kRefusedRetrySeconds = 90.f;   // a business that refused is asked again after this
constexpr float kHomeRadius = 25.f;
constexpr float kRememberSeconds = 30.f;       // a man seen is a target this long
constexpr float kSeeBuildingDistance = 30.f;
constexpr int kRecruitPathTries = 3;           // Recruiting: path searches per look (the nearest men first)
constexpr int kRecruitPathNodes = 40000;       // ... each at most this many cells
constexpr float kHitToHireChance = 0.007f;     // W.4b: per point of damage

bool IsType(const Agent& a, const char* type) { return ToUpper(a.type->Id()) == type; }
/// W.2a: the type a man for hire is hired as (a prospect's hidden type).
bool HiresAs(const Agent& a, const char* type) { return ToUpper(World::HireType(a)->Id()) == type; }
}  // namespace

// ================================================================================================ setup

void ConquestMode::StartAiFamilies(GameContext& ctx) {
    const IniFile& map = ctx.level.Info();
    if (map.GetInt("aiplayers", "disabled", 0) != 0) return;
    std::string settings = Trim(map.Get("aiplayers", "defaultsettings"));
    if (settings.empty()) settings = "data/text/aisettings/normal.ini";
    for (ScriptFamily& f : mFamilies) {
        if (!f.F().ai) continue;
        AiFamily ai;
        ai.id = f.id;
        const std::string player = "player" + std::to_string(f.id);
        std::string modifier = Trim(map.Get("aiplayers", player + "_modifiers"));
        if (modifier.empty()) modifier = Trim(map.Get("aiplayers", "modifiers"));
        // gangland.exe 0x56d310: on the multiplayer maps the slot's computer level picks the settings
        if (ToLower(modifier) == "data/text/aisettings/multiplayer.ini") {
            static const char* const kLevelModifiers[5] = {"mp_weak", "mp_weak", "mp_nonexpansive", "mp_normal", "mp_hard"};
            modifier = std::string("data/text/aisettings/") + kLevelModifiers[std::clamp(f.F().aiLevel, 0, 4)] + ".ini";
        }
        std::string own = Trim(map.Get("aiplayers", player + "_settings"));
        ai.settings.Load(own.empty() ? settings : own, modifier);
        ai.capoPassive = map.GetInt("aiplayers", "capopassive", 0) > 0;
        ai.recruitLimit = (int)(map.GetFloat("aiplayers", "recruitlimit", 10000) * ai.settings.Get("UnitManager", "RecruitLimit"));
        // the exploration area (default: the whole map around its centre)
        Vec3 centre;
        const std::vector<LevelBuilding>& buildings = ctx.level.Buildings();
        for (const LevelBuilding& b : buildings) centre = centre + b.centre * (1.f / std::max<size_t>(1, buildings.size()));
        ai.explorationCentre = Vec3(map.GetFloat("aiplayers", "explorationcenterx", centre.x), 0,
                                    map.GetFloat("aiplayers", "explorationcentery", centre.z));
        ai.explorationRadius = map.GetFloat("aiplayers", "explorationradius", 100.f);
        // the International Connections the AI buys from (data/text/icmsimulator)
        std::string icm = Trim(map.Get("aiplayers", player + "_icmsimulatorsettings"));
        if (icm.empty()) icm = Trim(map.Get("aiplayers", "icmsimulatorsettings"));
        IniFile offers;
        if (!icm.empty() && icm != "<none>" && offers.Load(icm)) {
            float total = 0;
            for (const IniFile::Section& s : offers.Sections()) {
                const float chance = s.GetFloat("chance", 0);
                if (chance <= 0) continue;
                AiIcmOffer o;
                o.chance = chance;
                o.type = Trim(s.Get("type"));
                o.resourceCost = s.GetInt("resourcecost", 10);
                const std::string resource = ToUpper(Trim(s.Get("resourcetype")));
                o.resourceType = resource == "ANY" || resource.empty() ? -1 : goods::Parse(resource);
                o.money = s.GetInt("moneygained", 0);
                total += chance;
                ai.icm.push_back(o);
            }
            float sum = 0;
            for (AiIcmOffer& o : ai.icm) o.chance = (sum += o.chance / total);
        }
        ai.nextIcm = (f.id + 500) * 0.1f;
        // the household (game/families/dynasty.h): no beauties of its own, the map setup gives the wife
        ai.dynasty = std::make_unique<Dynasty>();
        const uint32_t seed = (uint32_t)ctx.scenario.ini.GetInt("units", "seed", 7);
        ai.dynasty->Init(mWorld, seed + 101 * (uint32_t)f.id, false, map.GetInt("logic", "childrengrowup", 1) == 1);
        ai.dynasty->SetTeams(Team::Enemy, Team::Enemy);
        const int familyId = f.id;
        ai.dynasty->onGrownUp = [this, familyId](Agent& grown) {
            for (ScriptFamily& sf : mFamilies)
                if (sf.id == familyId) {
                    sf.F().members.push_back(grown.id);   // a man of the family: he leads (game/families/leaders.h)
                    sf.F().group.push_back(grown.id);
                }
            LogInfo("AI family %d: a child grew up into a %s", familyId, grown.type->Id().c_str());
        };
        LogInfo("AI family %d: %s (capo %s, recruit limit %d, %zu ICM offers)", f.id,
                modifier.empty() ? "normal" : modifier.c_str(), ai.capoPassive ? "passive" : "active", ai.recruitLimit,
                ai.icm.size());
        mAi.push_back(std::move(ai));
    }
}

// ================================================================================================ frame

void ConquestMode::UpdateAiFamilies(float dt) {
    if (mGameTime >= mNextCapture) {
        mNextCapture = mGameTime + 1.f;
        UpdateSafehouseCapture();
    }
    for (AiFamily& ai : mAi) {
        ScriptFamily* family = nullptr;
        for (ScriptFamily& f : mFamilies)
            if (f.id == ai.id) family = &f;
        if (!family || family->lost) continue;
        ScriptFamily& f = *family;
        // the capo learns (FamilyManager CapoXPPerSecond)
        if (Agent* capo = mWorld.FindAgent(f.F().capo); capo && capo->alive) {
            ai.capoXp += ai.settings.Get("FamilyManager", "CapoXPPerSecond") * dt;
            if (ai.capoXp >= 1.f) {
                mWorld.AddXp(*capo, std::floor(ai.capoXp));
                ai.capoXp -= (int)ai.capoXp;
            }
        }
        AiHousehold(ai, f);
        AiEconomy(ai, f);
        AiUnits(ai, f);
        AiBusinesses(ai, f);
        AiLeaders(ai, f);
        AiCombat(ai, f);
        AiExplore(ai, f);
        AiRunTasks(ai, f);
    }
}

bool ConquestMode::AiHome(const ScriptFamily& f, Vec3& home) const {
    const Economy* economy = const_cast<ConquestMode*>(this)->ActiveEconomy();
    if (!economy) return false;
    for (const Business& b : economy->Businesses())
        if (b.kind == BusinessKind::Safehouse && b.owner == f.id) {
            home = b.entrance;
            return true;
        }
    return false;
}

std::vector<Agent*> ConquestMode::AiFreeMen(const ScriptFamily& f) {
    std::vector<Agent*> men;
    for (int id : f.F().members) {
        Agent* a = mWorld.FindAgent(id);
        if (!a || !a->alive || a->removed || a->InVehicle() || !a->aiAvailable || a->aiTask || a->busy) continue;
        if (id == f.F().bossId || id == f.F().capo || id == f.F().spouse || a->invulnerable || a->guarding || a->patrolling || a->stationary || a->Paralyzed()) continue;
        if (std::find(f.F().caposottos.begin(), f.F().caposottos.end(), id) != f.F().caposottos.end()) continue;
        if (!a->weapon) continue;
        men.push_back(a);
    }
    return men;
}

float ConquestMode::AiStrength(const Agent& a) {
    if (!a.alive) return 0;
    const float health = a.maxHealth > 0 ? a.health / a.maxHealth : 1.f;
    const float weapon = a.weapon ? std::clamp(a.weapon->damage / 20.f, 0.3f, 3.f) : 0.3f;
    return health * weapon * (1.f + 0.25f * a.level);
}

float ConquestMode::AiEnemyStrength(int family, const Vec3& where, float radius) const {
    float strength = 0;
    for (const Agent& a : mWorld.Agents()) {
        if (!a.alive || a.removed || !a.Fights() || a.police) continue;
        const int other = Economy::FamilyOf(a);
        if (!mWorld.Relations().Hostile(family, other) || DistanceXZ(a.position, where) > radius) continue;
        strength += AiStrength(a);
    }
    return strength;
}

bool ConquestMode::AiStaff(AiFamily& ai, AiTask& task, std::vector<Agent*>& free, float enemy, float least, float wanted,
                           float most) {
    (void)ai;
    std::sort(free.begin(), free.end(), [&](const Agent* x, const Agent* y) {
        return DistanceXZ(x->position, task.where) < DistanceXZ(y->position, task.where);
    });
    float all = 0;
    for (const Agent* a : free) all += AiStrength(*a);
    const float need = std::max(0.1f, enemy);
    if (all < need * least) return false;
    float strength = 0;
    std::vector<Agent*> left;
    for (Agent* a : free) {
        if (strength >= need * wanted || strength + AiStrength(*a) > need * std::max(most, wanted) + 1.f) {
            left.push_back(a);
            continue;
        }
        strength += AiStrength(*a);
        a->aiTask = task.id;
        task.men.push_back(a->id);
    }
    free.swap(left);
    return !task.men.empty();
}

void ConquestMode::AiEndTask(AiFamily& ai, AiTask& task) {
    (void)ai;
    for (int id : task.men)
        if (Agent* a = mWorld.FindAgent(id); a && a->aiTask == task.id) {
            a->aiTask = 0;
            if (a->alive && !a->orderedAttack) a->targetId = 0;
        }
    task.men.clear();
}

// ================================================================================================ money, goods, men

void ConquestMode::AiEconomy(AiFamily& ai, ScriptFamily& f) {
    Vec3 home;
    const bool hasSafehouse = AiHome(f, home);   // family command 0x30 needs one
    // MoneyManager
    if (mGameTime >= ai.nextMoney) {
        ai.nextMoney = mGameTime + kMoneySeconds;
        const int minMoney = (int)ai.settings.Get("MoneyManager", "MinMoney");
        if (hasSafehouse && f.Money() < minMoney) f.Money() += minMoney;
    }
    // ammunition (0x58d650)
    if (mGameTime >= ai.nextAmmo) {
        ai.nextAmmo = mGameTime + kAmmoSeconds;
        if (hasSafehouse && f.Ammo()[0] < kAmmoLow) f.Ammo()[0] += kAmmoTopUp;
        if (hasSafehouse && f.Ammo()[Family::kMedikitPool] < kMedikitLow) f.Ammo()[Family::kMedikitPool] += kMedikitTopUp;
    }
    // International Connections (0x5969d0)
    if (ai.icm.empty() || mGameTime < ai.nextIcm) return;
    ai.nextIcm = mGameTime + kIcmSeconds;
    const float roll = mRandom.Next01();
    const AiIcmOffer* offer = &ai.icm.back();
    for (const AiIcmOffer& o : ai.icm)
        if (roll <= o.chance) {
            offer = &o;
            break;
        }
    int type = offer->resourceType;
    if (type < 0) {   // ANY: the first type with enough
        type = goods::kLiquor;
        for (int t = 1; t < goods::kTypes; ++t)
            if (goods::Valid(t) && f.F().goods[(size_t)t] >= offer->resourceCost) {
                type = t;
                break;
            }
    }
    if (!hasSafehouse || f.F().goods[(size_t)type] < offer->resourceCost) return;
    if (!offer->type.empty()) {
        if (!HostLeaders(f.id).CanAddSuperUnit()) return;
        const std::string wanted = ToUpper(offer->type);
        if (wanted == "THIEF" || wanted == "BOMBER") {
            int have = 0;
            for (int id : f.F().members)
                if (const Agent* a = mWorld.FindAgent(id); a && a->alive && IsType(*a, wanted.c_str())) ++have;
            if (have > 1) return;
        }
    }
    f.F().goods[(size_t)type] -= offer->resourceCost;
    if (!offer->type.empty())
        if (Agent* a = mWorld.Spawn(offer->type, Team::Enemy, mWorld.Nav().RandomWalkable(mRandom, home, 3.f), 0)) {
            a->family = f.id;
            f.F().members.push_back(a->id);
            LogInfo("AI family %d buys a %s for %d %s", f.id, offer->type.c_str(), offer->resourceCost, goods::Name(type));
        }
    f.Money() += offer->money;
}

void ConquestMode::AiUnits(AiFamily& ai, ScriptFamily& f) {
    // UnitManager (0x59c080): the men it needs, while it has fewer than RecruitLimit and its leaders can command
    // another; each need becomes the leader task Recruiting (AiLeaders)
    if (Economy* economy = ActiveEconomy()) economy->SetHires(f.id);   // its tables fill with men for hire
    if (mGameTime < ai.nextUnits) return;
    ai.nextUnits = mGameTime + kUnitsSeconds;
    ai.recruitNeeds.clear();
    int members = 0;
    for (int id : f.F().members)
        if (const Agent* a = mWorld.FindAgent(id); a && a->alive && !a->removed) ++members;
    if (members >= ai.recruitLimit || !HostLeaders(f.id).CanAddMan()) return;
    struct Need {
        const char* type;
        float need;
    };
    const Need needs[] = {{"GUNMAN", ai.settings.Get("UnitManager", "GunmanNeed")},
                          {"HENCHMAN", ai.settings.Get("UnitManager", "HenchmanNeed")},
                          {"BOUNCER", ai.settings.Get("UnitManager", "BouncerNeed")},
                          {"STREETGIRL", ai.settings.Get("UnitManager", "StreetGirlNeed")}};
    for (const Need& n : needs) {
        if (n.need <= 0) continue;
        // Reborn: the need weighs less for every man it has of the type (the original's weighing is not known)
        int have = 0;
        for (int id : f.F().members)
            if (const Agent* a = mWorld.FindAgent(id); a && a->alive && IsType(*a, n.type)) ++have;
        ai.recruitNeeds.push_back({n.type, n.need * ai.settings.Get("FamilyManager", "RecruitScale") / (1.f + have)});
    }
}

bool ConquestMode::AiCanLead(int family, const Agent& man) {
    const leaders::Count lead = HostLeaders(family);
    return leaders::IsSuperUnit(World::HireType(man)) ? lead.CanAddSuperUnit() : lead.CanAddMan();   // W.2a: as whom he joins
}

bool ConquestMode::AiStartRecruit(AiFamily& ai, ScriptFamily& f, std::vector<Agent*>& leaders, const std::string& type,
                                  float priority) {
    // the leader task Recruiting (0x594115): one at a time per type (Reborn)
    Economy* economy = ActiveEconomy();
    const CharacterType* wanted = GetCharacters().Get(type);
    if (!economy || !wanted || leaders.empty()) return false;
    for (const AiTask& t : ai.tasks)
        if (t.kind == AiTask::Kind::Recruit)
            if (const Agent* man = mWorld.FindAgent(t.targetAgent); man && HiresAs(*man, type.c_str())) return false;
    // the money test (0x59b5c0): his RecruitCost from the family's money less what its other plans of the same or
    // higher priority hold back. Reborn has no list of money plans: a take-over under way holds back its price.
    const float takeBizScale = ai.settings.Get("FamilyManager", "TakeBizScale");
    int held = 0;
    for (const AiTask& t : ai.tasks)
        if (t.kind == AiTask::Kind::TakeBusiness && t.takeOver && t.business >= 0 && t.priority * takeBizScale >= priority)
            held += economy->Businesses()[(size_t)t.business].Cost();
    if (GamePrices().Hire(wanted->Stats().recruitCost) > f.Money() - held) return false;
    // the men for hire of the type: Reborn - only at the tables of the family's own businesses (it owns or extorts
    // them), as you hire only in yours
    struct Candidate {
        Agent* man;
        Agent* leader;
        float distance;
    };
    std::vector<Candidate> candidates;
    for (const Business& b : economy->Businesses()) {
        if (!Economy::CanHireIn(b, f.id) || b.destroyed) continue;
        for (const Business::Recruit& r : b.recruits) {
            Agent* man = mWorld.FindAgent(r.agentId);
            if (!man || !man->alive || man->removed || man->team != Team::Civilian || !HiresAs(*man, type.c_str())) continue;
            if (!AiCanLead(f.id, *man)) continue;
            for (Agent* leader : leaders) candidates.push_back({man, leader, DistanceXZ(man->position, leader->position)});
        }
    }
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& x, const Candidate& y) { return x.distance < y.distance; });
    for (size_t i = 0; i < candidates.size() && i < (size_t)kRecruitPathTries; ++i) {
        Agent* leader = candidates[i].leader;
        Agent* man = candidates[i].man;
        if (candidates[i].distance > kDealDistance &&
            mWorld.Nav().FindPath(leader->position, man->position, kRecruitPathNodes).empty())
            continue;   // he cannot get there
        AiTask task;
        task.id = mNextAiTask++;
        task.kind = AiTask::Kind::Recruit;
        task.targetAgent = man->id;
        task.leader = leader->id;
        task.where = man->position;
        task.priority = priority;
        task.started = mGameTime;
        leader->aiTask = task.id;
        task.men.push_back(leader->id);
        mWorld.MoveTo(*leader, man->position, false);
        leaders.erase(std::find(leaders.begin(), leaders.end(), leader));
        LogInfo("AI family %d: %s goes to hire a %s (priority %.2f)", f.id, leader->name.c_str(), World::HireType(*man)->Id().c_str(),
                priority);
        ai.tasks.push_back(std::move(task));
        return true;
    }
    return false;
}

bool ConquestMode::AiHire(ScriptFamily& f, Agent& leader, Agent& prospect) {
    // the hire (0x4bbfea -> 0x4bc0ee): the family pays his RecruitCost and he joins it; the leader learns his hit points
    // (0x4978f0). W.2a: a prospect pays and joins as his hidden type (0x497a65)
    Economy* economy = ActiveEconomy();
    const int cost = GamePrices().Hire(World::HireType(prospect)->Stats().recruitCost);
    if (!economy || f.Money() < cost || !AiCanLead(f.id, prospect)) return false;
    Agent* man = economy->TakeHired(prospect);
    if (!man) return false;
    f.Money() -= cost;
    man->team = Team::Enemy;
    man->family = f.id;
    man->stationary = false;
    f.F().members.push_back(man->id);
    f.F().group.push_back(man->id);   // his leaders command him (HostLeaders counts him)
    mWorld.Say(*man, speech::kHired, true);
    mWorld.AddXp(leader, man->health);
    LogInfo("AI family %d: %s hires a %s for $%d", f.id, leader.name.c_str(), man->type->Id().c_str(), cost);
    return true;
}

bool ConquestMode::AiHitForHire(Agent& victim, Agent& attacker, float amount) {
    // W.4b: a man of a computer family hit a prospect in a restaurant or bar (Economy::HirableHere - the prospect's own
    // take-damage): with the chance damage x 0.007 he joins it for nothing if its leaders can command another; the
    // hitter learns his hit points. Men without a family (mission enemies, cops, civilians) never win anyone. He
    // joins after the agents' update (TacticalMode::JoinHitHires -> JoinFamilyByHit).
    if (HitHirePending(victim.id)) return true;
    Economy* economy = ActiveEconomy();
    if (!economy || attacker.family <= 0 || !attacker.alive || victim.team != Team::Civilian || !victim.alive ||
        victim.prospectType.empty() || !economy->HirableHere(victim))
        return false;
    ScriptFamily* family = nullptr;
    for (ScriptFamily& f : mFamilies)
        if (f.id == attacker.family && f.F().ai && !f.lost) family = &f;
    if (!family || !AiCanLead(family->id, victim)) return false;
    if (mRandom.Next01() >= std::min(1.f, amount * kHitToHireChance)) return false;
    victim.targetId = 0;
    mHitHires.push_back({victim.id, attacker.id, family->id, amount});
    return true;
}

void ConquestMode::JoinFamilyByHit(Agent& man, Agent* attacker, int familyId, float amount) {
    ScriptFamily* family = nullptr;
    for (ScriptFamily& f : mFamilies)
        if (f.id == familyId && !f.lost) family = &f;
    if (!family) return;   // gone in the meantime: he stays a man of his hidden type in the street
    man.team = Team::Enemy;
    man.family = family->id;
    man.stationary = false;
    man.targetId = 0;
    family->F().members.push_back(man.id);
    family->F().group.push_back(man.id);
    mWorld.Say(man, speech::kHired, true);
    if (attacker && attacker->alive) mWorld.AddXp(*attacker, man.health);
    LogInfo("AI family %d: %s wins a %s by hitting him (recruited, %.0f damage)", family->id,
            attacker ? attacker->name.c_str() : "?", man.type->Id().c_str(), amount);
}

// ================================================================================================ businesses

void ConquestMode::AiBusinesses(AiFamily& ai, ScriptFamily& f) {
    // BusinessManager (0x591280): the nearest business nobody owns
    Economy* economy = ActiveEconomy();
    if (!economy || mGameTime < ai.nextBusiness) return;
    ai.nextBusiness = mGameTime + kBusinessSeconds;
    ai.businessWanted.clear();
    ai.businessTakeOver.clear();
    Vec3 home;
    if (!AiHome(f, home)) return;
    const float coeff = ai.settings.Get("BusinessManager", "DistToSafehouseCoeff");
    const float rich = f.Money() > kRichMoney ? 1.4f : 2.5f;
    int extorted = 0;
    for (const Business& b : economy->Businesses()) extorted += b.extortioner == f.id;
    const bool wealthy = f.Money() >= rich * 1000.f * std::max(1, extorted);   // Reborn's reading of the money test
    int best = -1, bestArms = -1;
    bool bestTakeOver = false;
    float bestDistance = 1e6f, bestArmsDistance = 1e6f;
    for (const Business& b : economy->Businesses()) {
        if (b.owner != kNoFamily || !b.hasCounter) continue;
        // nobody to deal with: its store manager is dead until he is replaced (the task would end at once)
        if (const Agent* manager = mWorld.FindAgent(b.storeManagerId); !manager || !manager->alive) continue;
        if (const auto retry = ai.retryAt.find(b.index); retry != ai.retryAt.end() && mGameTime < retry->second) continue;
        const bool restaurant = b.kind == BusinessKind::Restaurant, arms = b.kind == BusinessKind::ArmsDealer;
        if (!restaurant && !arms && b.kind != BusinessKind::Factory) continue;
        float distance = DistanceXZ(b.entrance, home);
        if (restaurant) distance *= kRestaurantDistance;
        bool takeOver = false;
        if (b.extortioner == f.id) {
            if (!wealthy || !b.CanBeOwned() || f.Money() < b.Cost() + 1000) continue;
            takeOver = true;
        } else if (b.extortioner != kNoFamily) {
            continue;
        } else if (economy->CanExtort(b, f.id) != DealState::Possible) {
            // nothing to take from it (no money made, a city building): asking would "agree" and change
            // nothing, and the next round would send the leader again (chapter 8: 1147 times)
            continue;
        }
        if (distance < bestDistance) {
            bestDistance = distance;
            best = b.index;
            bestTakeOver = takeOver;
        }
        if (arms && distance < bestArmsDistance) {
            bestArmsDistance = distance;
            bestArms = b.index;
        }
    }
    if (best >= 0) {
        ai.businessWanted.push_back({best, (coeff + 1) * ai.settings.Get("BusinessManager", "BizScale") *
                                               ai.settings.Get("BusinessManager", "BaseBizNeed") / (bestDistance + coeff)});
        ai.businessTakeOver.push_back(bestTakeOver);
    }
    if (bestArms >= 0 && bestArms != best) {
        ai.businessWanted.push_back({bestArms, (coeff + 1) * ai.settings.Get("BusinessManager", "AmmoScale") *
                                                   ai.settings.Get("BusinessManager", "BaseArmsNeed") / (bestDistance + coeff)});
        ai.businessTakeOver.push_back(false);
    }
}

void ConquestMode::AiLeaders(AiFamily& ai, ScriptFamily& f) {
    // FamilyManager (0x5937e0): the leaders take the wanted businesses
    if (mGameTime < ai.nextLeaders) return;
    ai.nextLeaders = mGameTime + kLeadersSeconds;
    std::vector<Agent*> leaders;
    for (int id : f.F().caposottos)
        if (Agent* a = mWorld.FindAgent(id); a && a->alive && !a->aiTask && a->aiAvailable) leaders.push_back(a);
    if (Agent* capo = mWorld.FindAgent(f.F().capo); capo && capo->alive && !capo->aiTask && !ai.capoPassive &&
                                                     leaders.size() < 2 && capo->id != f.F().bossId)
        leaders.push_back(capo);
    const float minNeed = ai.settings.Get("FamilyManager", "TakeBizMinNeed");
    const float takeBizScale = ai.settings.Get("FamilyManager", "TakeBizScale");
    // the leader tasks TakingBiz and Recruiting (W.4a); Reborn: the free leaders go to the most urgent first
    struct Plan {
        bool recruit;
        size_t index;
        float priority;
    };
    std::vector<Plan> plans;
    for (size_t i = 0; i < ai.businessWanted.size(); ++i) plans.push_back({false, i, ai.businessWanted[i].second * takeBizScale});
    for (size_t i = 0; i < ai.recruitNeeds.size(); ++i) plans.push_back({true, i, ai.recruitNeeds[i].second});
    std::stable_sort(plans.begin(), plans.end(), [](const Plan& x, const Plan& y) { return x.priority > y.priority; });
    for (const Plan& plan : plans) {
        if (leaders.empty()) break;
        if (plan.recruit) {
            AiStartRecruit(ai, f, leaders, ai.recruitNeeds[plan.index].first, plan.priority);
            continue;
        }
        const size_t i = plan.index;
        const int business = ai.businessWanted[i].first;
        const float priority = ai.businessWanted[i].second;
        if (plan.priority < minNeed) continue;
        if (std::any_of(ai.tasks.begin(), ai.tasks.end(), [&](const AiTask& t) { return t.business == business; })) continue;
        if (const auto retry = ai.retryAt.find(business); retry != ai.retryAt.end() && mGameTime < retry->second) continue;
        Economy* economy = ActiveEconomy();
        const Business& b = economy->Businesses()[(size_t)business];
        // the nearest leader
        auto nearest = std::min_element(leaders.begin(), leaders.end(), [&](const Agent* x, const Agent* y) {
            return DistanceXZ(x->position, b.entrance) < DistanceXZ(y->position, b.entrance);
        });
        Agent* leader = *nearest;
        leaders.erase(nearest);
        AiTask task;
        task.id = mNextAiTask++;
        task.kind = AiTask::Kind::TakeBusiness;
        task.business = business;
        task.takeOver = ai.businessTakeOver[i];
        task.leader = leader->id;
        task.where = b.customerSpot;
        task.priority = priority;
        task.started = mGameTime;
        leader->aiTask = task.id;
        task.men.push_back(leader->id);
        std::vector<Agent*> free = AiFreeMen(f);
        std::sort(free.begin(), free.end(), [&](const Agent* x, const Agent* y) {
            return DistanceXZ(x->position, leader->position) < DistanceXZ(y->position, leader->position);
        });
        for (size_t m = 0; m < free.size() && m < (size_t)kTakeBizMen; ++m) {
            free[m]->aiTask = task.id;
            task.men.push_back(free[m]->id);
        }
        for (int id : task.men)
            if (Agent* a = mWorld.FindAgent(id)) mWorld.MoveTo(*a, task.where, false);
        LogInfo("AI family %d: %s goes to %s the %s", f.id, leader->name.c_str(), task.takeOver ? "take over" : "extort",
                b.Name().c_str());
        ai.tasks.push_back(std::move(task));
    }
}

// ================================================================================================ fights and scouts

void ConquestMode::AiLookRound(AiFamily& ai, ScriptFamily& f) {
    // IntelligenceManager: what the family's men see - hostile men (SeeCharacterChance at each look), the safehouses
    // of hostile families they come near; only what it knows is attacked
    Economy* economy = ActiveEconomy();
    const float chance = ai.settings.Get("IntelligenceManager", "SeeCharacterChance");
    const float stealthChance = ai.settings.Get("IntelligenceManager", "SeeStealthCharacterChance");   // the hidden
    for (int id : f.F().members) {
        const Agent* m = mWorld.FindAgent(id);
        if (!m || !m->alive || m->removed) continue;
        const float range = std::max(10.f, m->type->Stats().visualRange);
        for (const Agent& a : mWorld.Agents()) {
            if (!a.alive || a.removed || !a.Fights() || a.police || DistanceXZ(a.position, m->position) > range) continue;
            if (!mWorld.Relations().Hostile(f.id, Economy::FamilyOf(a))) continue;
            if (ai.seen.count(a.id) && mGameTime - ai.seen[a.id] < kCombatSeconds) continue;
            if (mRandom.Next01() < (a.hidden ? stealthChance : chance)) ai.seen[a.id] = mGameTime;
        }
        if (economy)
            for (const Business& b : economy->Businesses())
                if (b.kind == BusinessKind::Safehouse && b.owner != f.id && DistanceXZ(b.entrance, m->position) < kSeeBuildingDistance)
                    ai.knownBuildings.insert(b.index);
    }
    for (auto it = ai.seen.begin(); it != ai.seen.end();)
        it = mGameTime - it->second > kRememberSeconds ? ai.seen.erase(it) : std::next(it);
}

void ConquestMode::AiCombat(AiFamily& ai, ScriptFamily& f) {
    if (mGameTime < ai.nextCombat) return;
    ai.nextCombat = mGameTime + kCombatSeconds;
    AiLookRound(ai, f);
    Vec3 home;
    if (!AiHome(f, home)) return;
    std::vector<Agent*> free = AiFreeMen(f);
    if (free.empty()) return;
    const AiSettings& s = ai.settings;
    auto have = [&](AiTask::Kind kind, int agent, int business) {
        return std::any_of(ai.tasks.begin(), ai.tasks.end(), [&](const AiTask& t) {
            return t.kind == kind && (agent == 0 || t.targetAgent == agent) && (business < 0 || t.business == business);
        });
    };
    struct Candidate {
        AiTask task;
        const char* section;
        const char* prefix;
    };
    std::vector<Candidate> candidates;

    // DefenceManager: a man of the family hurt by somebody hostile, an enemy in one of its businesses
    for (int id : f.F().members) {
        const Agent* m = mWorld.FindAgent(id);
        if (!m || !m->alive || !m->lastAttackerId) continue;
        const Agent* attacker = mWorld.FindAgent(m->lastAttackerId);
        if (!attacker || !attacker->alive || !mWorld.Relations().Hostile(f.id, Economy::FamilyOf(*attacker))) continue;
        if (have(AiTask::Kind::Defend, attacker->id, -1)) continue;
        AiTask t;
        t.kind = AiTask::Kind::Defend;
        t.targetAgent = attacker->id;
        t.where = attacker->position;
        t.priority = s.Get("DefenceManager", "CharacterScale") * s.Get("DefenceManager", "AttackScale");
        candidates.push_back({t, "DefenceManager", "Business"});
    }
    if (Economy* economy = ActiveEconomy())
        for (const Business& b : economy->Businesses()) {
            if (b.owner != f.id || have(AiTask::Kind::Defend, 0, b.index)) continue;
            for (const Agent& a : mWorld.Agents())
                if (a.alive && !a.removed && a.Fights() && !a.police && mWorld.Relations().Hostile(f.id, Economy::FamilyOf(a)) &&
                    economy->At(a.position) == &b) {
                    AiTask t;
                    t.kind = AiTask::Kind::Defend;
                    t.business = b.index;
                    t.targetAgent = a.id;
                    t.where = a.position;
                    t.priority = s.Get("DefenceManager", "BusinessScale") * s.Get("DefenceManager", "AttackScale");
                    candidates.push_back({t, "DefenceManager", "Business"});
                    break;
                }
        }
    // AttackManager: hostile men near the safehouse ...
    const float maxDistance = s.Get("AttackManager", "MaxPersonDist");
    const float personCoeff = s.Get("AttackManager", "PersonDistToSafehouseCoeff");
    const Agent* closest = nullptr;
    float closestDistance = maxDistance;
    for (const Agent& a : mWorld.Agents()) {
        if (!a.alive || a.removed || a.InVehicle() || !a.Fights() || a.police) continue;
        if (!mWorld.Relations().Hostile(f.id, Economy::FamilyOf(a)) || have(AiTask::Kind::Attack, a.id, -1)) continue;
        if (!ai.seen.count(a.id)) continue;   // not seen
        const float d = DistanceXZ(a.position, home);
        if (d < closestDistance) {
            closestDistance = d;
            closest = &a;
        }
    }
    if (closest) {
        AiTask t;
        t.kind = AiTask::Kind::Attack;
        t.targetAgent = closest->id;
        t.where = closest->position;
        t.priority = std::clamp(s.Get("AttackManager", "PersonScale") * personCoeff / (closestDistance + personCoeff),
                                s.Get("AttackManager", "MinPersonPriority"), s.Get("AttackManager", "MaxPersonPriority"));
        candidates.push_back({t, "AttackManager", "Person"});
    }
    // Q.9: a man with a contract on him (0x4f6a50 pays the family that kills him)
    for (const Agent& a : mWorld.Agents()) {
        if (a.contractBy < 0 || !a.alive || a.removed || a.InVehicle() || Economy::FamilyOf(a) == f.id) continue;
        if (!mWorld.Relations().Hostile(f.id, Economy::FamilyOf(a)) || have(AiTask::Kind::Attack, a.id, -1)) continue;
        AiTask t;
        t.kind = AiTask::Kind::Attack;
        t.targetAgent = a.id;
        t.where = a.position;
        t.priority = s.Get("AttackManager", "MaxPersonPriority");
        candidates.push_back({t, "AttackManager", "Person"});
    }
    // ... and the safehouses of hostile families (not a locked one: nobody gets in)
    if (Economy* economy = ActiveEconomy())
        for (const Business& b : economy->Businesses()) {
            if (b.kind != BusinessKind::Safehouse || b.owner == kNoFamily || b.locked || !mWorld.Relations().Hostile(f.id, b.owner) ||
                have(AiTask::Kind::Attack, 0, b.index) || !ai.knownBuildings.count(b.index))
                continue;
            const float bonus = s.Get("AttackManager", "DistToSafeHouseBonus");
            AiTask t;
            t.kind = AiTask::Kind::Attack;
            t.business = b.index;
            t.where = b.entrance;
            t.priority = std::clamp(s.Get("AttackManager", "BuildingScale") * bonus / (DistanceXZ(b.entrance, home) + bonus) +
                                        s.Get("AttackManager", "SafeHouseExtraPrio") +
                                        s.Get("AttackManager", "BuildingBoostPerSoldier") * free.size(),
                                    s.Get("AttackManager", "MinBuildingPrio"), s.Get("AttackManager", "MaxBuildingPrio"));
            candidates.push_back({t, "AttackManager", "Building"});
        }

    // the most urgent first; a task is worth it above what idle men do
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) { return a.task.priority > b.task.priority; });
    const float idle = std::max(s.Get("FamilyManager", "IdlePriority"), s.Get("FamilyManager", "IdleInSafehousePriority"));
    for (Candidate& c : candidates) {
        if (free.empty() || c.task.priority <= idle) break;
        const std::string p = c.prefix;
        const float least = s.Get(c.section, (p + "RequiredLowerMinSuperiority").c_str());
        const float wanted = s.Get(c.section, (p + "RequiredUpperMinSuperiority").c_str());
        const float most = s.Get(c.section, (p + "RequiredMaxSuperiority").c_str());
        c.task.id = mNextAiTask++;
        c.task.started = mGameTime;
        if (!AiStaff(ai, c.task, free, AiEnemyStrength(f.id, c.task.where, kFightRadius), least, wanted, most)) continue;
        for (int id : c.task.men)
            if (Agent* a = mWorld.FindAgent(id)) {
                if (Agent* target = mWorld.FindAgent(c.task.targetAgent); target && target->alive) mWorld.Attack(*a, *target, true);
                else mWorld.MoveTo(*a, mWorld.Nav().RandomWalkable(mRandom, c.task.where, 3.f), true);
            }
        LogInfo("AI family %d: %s %s with %zu men (priority %.2f)", f.id, c.task.kind == AiTask::Kind::Defend ? "defends" : "attacks",
                c.task.targetAgent ? "a man" : "a safehouse", c.task.men.size(), c.task.priority);
        ai.tasks.push_back(std::move(c.task));
    }
}

void ConquestMode::AiExplore(AiFamily& ai, ScriptFamily& f) {
    // IntelligenceManager: exploration teams
    if (mGameTime < ai.nextExplore) return;
    ai.nextExplore = mGameTime + kExploreSeconds;
    const AiSettings& s = ai.settings;
    std::vector<Agent*> free = AiFreeMen(f);
    int soldiers = (int)free.size(), teams = 0;
    for (const AiTask& t : ai.tasks) {
        soldiers += (int)t.men.size();
        teams += t.kind == AiTask::Kind::Explore;
    }
    const float priority = s.Get("IntelligenceManager", "ExplorationScale") *
                           (std::max(0.f, soldiers - s.Get("IntelligenceManager", "MinSoldiers")) * s.Get("IntelligenceManager", "Aggressiveness") +
                            s.Get("IntelligenceManager", "GeneralPriority") / (teams + 1));
    const int minTeam = std::max(1, (int)s.Get("IntelligenceManager", "MinTeamSize"));
    const int maxTeam = std::max(minTeam, (int)s.Get("IntelligenceManager", "MaxTeamSize"));
    const float idle = std::max(s.Get("FamilyManager", "IdlePriority"), s.Get("FamilyManager", "IdleInSafehousePriority"));
    if (priority <= idle || (int)free.size() < minTeam) {
        // too few men: the last team comes back ("exploration team retracted")
        if (priority <= idle)
            for (AiTask& t : ai.tasks)
                if (t.kind == AiTask::Kind::Explore) {
                    AiEndTask(ai, t);
                    break;
                }
        return;
    }
    AiTask t;
    t.id = mNextAiTask++;
    t.kind = AiTask::Kind::Explore;
    t.priority = priority;
    t.started = mGameTime;
    const float angle = mRandom.Range(0, 2 * kPi), radius = mRandom.Range(0, ai.explorationRadius);
    t.where = mWorld.Nav().RandomWalkable(mRandom, ai.explorationCentre + Vec3(std::cos(angle) * radius, 0, std::sin(angle) * radius), 10.f);
    for (int i = 0; i < maxTeam && i < (int)free.size(); ++i) {
        free[(size_t)i]->aiTask = t.id;
        t.men.push_back(free[(size_t)i]->id);
        mWorld.MoveTo(*free[(size_t)i], t.where + Vec3((float)i, 0, 0), false);
    }
    LogInfo("AI family %d: new exploration team created (%zu men, priority %.2f)", f.id, t.men.size(), priority);
    ai.tasks.push_back(std::move(t));
}

// ================================================================================================ the tasks

void ConquestMode::AiRunTasks(AiFamily& ai, ScriptFamily& f) {
    Economy* economy = ActiveEconomy();
    for (AiTask& t : ai.tasks) {
        t.men.erase(std::remove_if(t.men.begin(), t.men.end(), [&](int id) {
                        const Agent* a = mWorld.FindAgent(id);
                        return !a || !a->alive || a->removed || a->aiTask != t.id;
                    }),
                    t.men.end());
        bool done = t.men.empty() || mGameTime - t.started > kTaskTimeout;
        switch (t.kind) {
        case AiTask::Kind::Attack:
        case AiTask::Kind::Defend: {
            Agent* target = mWorld.FindAgent(t.targetAgent);
            if (t.targetAgent && (!target || !target->alive)) {
                done = true;
                break;
            }
            if (target) t.where = target->position;
            if (!target && t.business >= 0 && economy) {   // a safehouse: done once it is ours or nobody's
                const Business& b = economy->Businesses()[(size_t)t.business];
                if (b.owner == f.id || b.owner == kNoFamily) done = true;
            }
            for (int id : t.men)
                if (Agent* a = mWorld.FindAgent(id); a && !a->targetId && !a->IsMoving()) {
                    if (target) mWorld.Attack(*a, *target, true);
                    else if (t.business >= 0 && economy) {   // into the safehouse
                        Vec3 spot;
                        if (economy->SpotInside(economy->Businesses()[(size_t)t.business], false, spot)) mWorld.MoveTo(*a, spot, true);
                    }
                }
            break;
        }
        case AiTask::Kind::Explore: {
            const bool arrived = std::all_of(t.men.begin(), t.men.end(), [&](int id) {
                const Agent* a = mWorld.FindAgent(id);
                return !a || (!a->IsMoving() && !a->targetId);
            });
            if (!arrived) break;
            if (++t.waypoints >= kExploreWaypoints) {
                done = true;
                LogInfo("AI family %d: exploration team retracted", f.id);
                break;
            }
            const float angle = mRandom.Range(0, 2 * kPi), radius = mRandom.Range(0, ai.explorationRadius);
            t.where = mWorld.Nav().RandomWalkable(mRandom, ai.explorationCentre + Vec3(std::cos(angle) * radius, 0, std::sin(angle) * radius), 10.f);
            for (size_t i = 0; i < t.men.size(); ++i)
                if (Agent* a = mWorld.FindAgent(t.men[i])) mWorld.MoveTo(*a, t.where + Vec3((float)i, 0, 0), false);
            break;
        }
        case AiTask::Kind::TakeBusiness: {
            Agent* leader = mWorld.FindAgent(t.leader);
            if (!economy || !leader || !leader->alive || leader->aiTask != t.id) {
                done = true;
                break;
            }
            Business& b = economy->Businesses()[(size_t)t.business];
            const Agent* manager = mWorld.FindAgent(b.storeManagerId);
            if (b.owner != kNoFamily || !manager || !manager->alive) {
                ai.retryAt[t.business] = mGameTime + kRefusedRetrySeconds;   // Reborn: not again at once
                done = true;
                break;
            }
            // refused: the men fight the store manager's muscle first, then ask again
            if (t.refusals > 0 && economy->MuscleReady(b) > 0) {
                // Reborn: the capo leaves the fight to his men (he steps back; without men he goes home)
                if (leader->id == f.F().capo) {
                    const bool alone = t.men.size() <= 1;
                    Vec3 home;
                    if (alone && AiHome(f, home)) {
                        done = true;
                        mWorld.MoveTo(*leader, home, true);
                        break;
                    }
                    if (leader->targetId) leader->targetId = 0, leader->orderedAttack = false;
                    if (!leader->IsMoving() && DistanceXZ(leader->position, b.entrance) < 10.f)
                        mWorld.MoveTo(*leader, mWorld.Nav().RandomWalkable(mRandom, b.entrance, 14.f), true);
                }
                for (int id : t.men)
                    if (Agent* a = mWorld.FindAgent(id); a && a->id != f.F().capo && !a->targetId)
                        for (int m : b.muscle)
                            if (Agent* muscle = mWorld.FindAgent(m); muscle && muscle->alive && !muscle->Paralyzed()) {
                                mWorld.Attack(*a, *muscle, true);
                                break;
                            }
                break;
            }
            // Reborn: a capo with men sends one of them to the counter (the muscle attacks the man who asks) and
            // waits a little apart; the capo only asks himself when he came alone
            Agent* asker = leader;
            if (leader->id == f.F().capo)
                for (int id : t.men)
                    if (Agent* a = mWorld.FindAgent(id); a && a->alive && a->id != leader->id && a->aiTask == t.id) {
                        asker = a;
                        break;
                    }
            if (asker != leader && !leader->IsMoving() && !leader->targetId && DistanceXZ(leader->position, t.where) < 6.f)
                mWorld.MoveTo(*leader, mWorld.Nav().RandomWalkable(mRandom, t.where, 12.f), false);
            if (DistanceXZ(asker->position, t.where) > kDealDistance) {
                if (!asker->IsMoving() && !asker->targetId) mWorld.MoveTo(*asker, t.where, false);
                break;
            }
            // at the counter: the store manager's answer (his muscle may refuse and fight)
            if (!economy->Agrees(b, *asker, t.takeOver)) {
                // Reborn: not again at once if the task ends (it asked again every second)
                ai.retryAt[t.business] = mGameTime + kRefusedRetrySeconds;
                if (++t.refusals < kDealAttempts) break;   // fight the muscle, then try again
            } else {
                if (t.takeOver && f.Money() >= b.Cost()) {
                    f.Money() -= b.Cost();
                    economy->SetOwner(b, f.id);
                    LogInfo("AI family %d takes over the %s", f.id, b.Name().c_str());
                } else if (economy->CanExtort(b, f.id) == DealState::Possible) {
                    economy->StartExtortion(b, f.id, 25);
                    LogInfo("AI family %d extorts the %s", f.id, b.Name().c_str());
                } else {
                    ai.retryAt[t.business] = mGameTime + kRefusedRetrySeconds;   // nothing came of it: not at once again
                }
            }
            done = true;
            break;
        }
        case AiTask::Kind::Recruit: {
            // W.4a: the leader walks up to the man for hire and hires him; the task ends when the man is gone or
            // hired by somebody else (or after kTaskTimeout)
            Agent* leader = mWorld.FindAgent(t.leader);
            Agent* man = mWorld.FindAgent(t.targetAgent);
            const Business* at = economy && man ? economy->HiringAt(man->id) : nullptr;
            if (!leader || !leader->alive || leader->aiTask != t.id || !man || !man->alive || man->team != Team::Civilian || !at ||
                !Economy::CanHireIn(*at, f.id)) {
                done = true;
                break;
            }
            t.where = man->position;
            if (DistanceXZ(leader->position, man->position) > kDealDistance) {
                if (!leader->IsMoving() && !leader->targetId) {
                    mWorld.MoveTo(*leader, man->position, false);
                    if (leader->path.empty()) done = true;   // he cannot get there
                }
                break;
            }
            if (!AiHire(f, *leader, *man))
                LogInfo("AI family %d: %s cannot hire the %s", f.id, leader->name.c_str(), man->type->Id().c_str());
            done = true;
            break;
        }
        }
        if (done) AiEndTask(ai, t);
    }
    ai.tasks.erase(std::remove_if(ai.tasks.begin(), ai.tasks.end(), [](const AiTask& t) { return t.men.empty(); }), ai.tasks.end());
    AiIdle(ai, f);
}

void ConquestMode::AiMoneyBags(ScriptFamily& f) {
    // a money bag lying near one of the family's free men (a robbed collector's, 0x488b90): he fetches it and the
    // family keeps it all - as your men do (Reborn: within 25 m, the nearest man, one bag at a time)
    constexpr float kReach = 25.f, kTake = 1.2f;
    std::vector<Agent*> free = AiFreeMen(f);
    for (const World::Crate& bag : std::vector<World::Crate>(mWorld.Crates())) {
        if (bag.money <= 0) continue;
        Agent* nearest = nullptr;
        for (Agent* a : free)
            if (DistanceXZ(a->position, bag.position) < kReach &&
                (!nearest || DistanceXZ(a->position, bag.position) < DistanceXZ(nearest->position, bag.position)))
                nearest = a;
        if (!nearest) continue;
        if (DistanceXZ(nearest->position, bag.position) <= kTake) {
            f.Money() += bag.money;
            LogInfo("AI family %d picks up a money bag ($%d)", f.id, bag.money);
            mWorld.RemoveCrate(bag.id);
        } else if (!nearest->IsMoving()) {
            mWorld.MoveTo(*nearest, bag.position, true);
        }
        free.erase(std::find(free.begin(), free.end(), nearest));
    }
}

void ConquestMode::AiIdle(AiFamily& ai, ScriptFamily& f) {
    AiMoneyBags(f);
    // men without a task: home to the safehouse (IdleInSafehousePriority above IdlePriority), else where they are
    const AiSettings& s = ai.settings;
    if (s.Get("FamilyManager", "IdleInSafehousePriority") <= s.Get("FamilyManager", "IdlePriority")) return;
    Vec3 home;
    if (!AiHome(f, home)) return;
    for (Agent* a : AiFreeMen(f))
        if (!a->IsMoving() && !a->targetId && DistanceXZ(a->position, home) > kHomeRadius)
            mWorld.MoveTo(*a, mWorld.Nav().RandomWalkable(mRandom, home, 8.f), false);
}

// ================================================================================================ households

ConquestMode::AiFamily* ConquestMode::FindAi(int family) {
    for (AiFamily& ai : mAi)
        if (ai.id == family) return &ai;
    return nullptr;
}

Dynasty::FamilyView ConquestMode::AiDynastyView(ScriptFamily& f) {
    Dynasty::FamilyView view;
    view.capoId = f.F().capo;
    view.money = &f.Money();
    view.isBoss = f.F().bossMode == BossMode::NoBoss;
    view.economy = ActiveEconomy();
    view.family = f.id;
    return view;
}

void ConquestMode::AiHousehold(AiFamily& ai, ScriptFamily& f) {
    // FamilyManager task Mating (0x5946a0): the capo with a wife, MateMinSeconds into the game, goes home to make
    // a child when it is allowed (FUN_004f66b0) and MatePriority is above what he does (idling in the safehouse)
    if (!ai.hasSpouse) return;
    const Dynasty::FamilyView view = AiDynastyView(f);
    ai.dynasty->Update(WorldTime(), view);
    for (const Dynasty::Note& n : ai.dynasty->TakeNotes()) LogInfo("AI family %d: %s", f.id, n.text.c_str());
    if (ai.dynasty->InChildSequence()) return;
    // back to the office chair afterwards (FamilyManager InOffice)
    if (Agent* boss = mWorld.FindAgent(f.F().capo); boss && boss->alive && ai.officeSaved && !boss->targetId && !boss->IsMoving()) {
        boss->busy = false;
        if (DistanceXZ(boss->position, ai.officeSpot) > 1.5f) {
            mWorld.MoveTo(*boss, ai.officeSpot, false);
            if (boss->path.empty()) ai.officeSaved = false;   // cannot get there
        } else {
            boss->position = Vec3(ai.officeSpot.x, boss->position.y, ai.officeSpot.z);
            boss->yaw = ai.officeYaw;
            boss->idleState = ai.officeIdle;
            mWorld.SitDown(*boss);
            ai.officeSaved = false;
        }
        return;
    }
    if (mGameTime < ai.nextLeaders) return;
    const AiSettings& s = ai.settings;
    if (mGameTime < s.Get("FamilyManager", "MateMinSeconds") ||
        s.Get("FamilyManager", "MatePriority") <= s.Get("FamilyManager", "IdleInSafehousePriority"))
        return;
    const Agent* capo = mWorld.FindAgent(f.F().capo);
    if (!capo || !capo->alive || capo->targetId || capo->aiTask) return;
    const bool seated = capo->seated;
    const Vec3 spot = capo->position;
    const float yaw = capo->yaw;
    const std::string idle = capo->idleState;
    if (ai.dynasty->StartChild(view).empty()) {
        LogInfo("AI family %d: the capo goes home to his wife (Mating)", f.id);
        if (seated) {
            ai.officeSaved = true;
            ai.officeSpot = spot;
            ai.officeYaw = yaw;
            ai.officeIdle = idle;
        }
    }
}

// ================================================================================================ safehouses

void ConquestMode::UpdateSafehouseCapture() {
    // a man of another family in a safehouse while none of the owner's men are there takes it (0x4bc450 / 0x4cd420)
    Economy* economy = ActiveEconomy();
    if (!economy) return;
    for (Business& b : economy->Businesses()) {
        if (b.kind != BusinessKind::Safehouse || b.owner == kNoFamily || b.locked) continue;
        bool ownerInside = false;
        int intruder = kNoFamily;
        for (const Agent& a : mWorld.Agents()) {
            if (!a.alive || a.removed || a.InVehicle()) continue;
            const int family = Economy::FamilyOf(a);
            if (family == kNoFamily || economy->At(a.position) != &b) continue;
            if (family == b.owner) ownerInside = true;
            else if (mWorld.Relations().Hostile(family, b.owner) && a.Fights()) intruder = family;
        }
        if (ownerInside || intruder == kNoFamily) continue;
        LogInfo("conquest: family %d takes the safehouse of family %d", intruder, b.owner);
        economy->SetOwner(b, intruder);
    }
}

}  // namespace reborn
