// SPDX-License-Identifier: GPL-3.0-or-later
// modes/conquest/conquest_rules.cpp - ConquestMode: family rules, winning and losing (see conquest_mode.h)
#include "modes/conquest/conquest_mode.h"
#include "modes/conquest/conquest_internal.h"

#include "audio/audio.h"
#include "core/localization.h"
#include "core/original_text.h"
#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/families/boss_graph.h"
#include "game/characters/character_library.h"
#include "game/economy/economy.h"
#include "game/city/level.h"
#include "game/characters/weapons.h"
#include "game/campaign/save_game.h"
#include "game/campaign/scenario.h"
#include "modes/view_helpers.h"
#include "render/scene/camera.h"
#include "render/renderer.h"
#include "script/original_api.h"
#include "script/original_runtime.h"
#include "ui/ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <memory>
#include <set>
#include <type_traits>

namespace reborn {

using namespace conquest;

void ConquestMode::FamilyRulesOnDeath(Agent& victim, Agent* killer) {
    StatisticsOnDeath(victim, killer);
    const int victimFamily = Economy::FamilyOf(victim);
    if (victimFamily >= 0)
        LogInfo("conquest: %s (family %d) killed by %s (family %d)", victim.type->Id().c_str(), victimFamily,
                killer ? killer->type->Id().c_str() : "-", killer ? Economy::FamilyOf(*killer) : -1);
    if (killer) {
        const int killerFamily = Economy::FamilyOf(*killer);
        for (ScriptFamily& f : mFamilies)
            if (f.id == killerFamily) ++f.F().kills;

    }
    for (ScriptFamily& f : mFamilies) {
        if (f.id != victimFamily) continue;
        if (f.F().bossId == victim.id) BossDied(f);
        if (f.id == 0 && f.F().capo == victim.id) Say(TrF("%1 is dead!", {Tr(victim.name)}));
    }
}

void ConquestMode::FamilyRulesOnHit(Agent& victim, Agent& attacker) {
    ScriptFamily& you = mFamilies.front();
    if (Economy::FamilyOf(attacker) != 0 || Economy::FamilyOf(victim) != 0 || victim.team == Team::Player) return;
    // Reborn: only a deliberate attack counts - a stray bullet or a blast in a fight is no rebellion
    if (attacker.targetId != victim.id) return;
    const BossMode mode = you.F().bossMode;
    if (mode == BossMode::NoBoss || mode == BossMode::War) return;
    you.F().bossMode = BossMode::War;
    LogInfo("conquest: you used force against your own family: war with your boss");
    if (mSandbox) SetHouseholdHostile(true);
}

void ConquestMode::SetHouseholdHostile(bool on) {
    const ScriptFamily& you = mFamilies.front();
    for (int id : you.F().members) {
        Agent* a = mWorld.FindAgent(id);
        if (!a || !a->alive || a->team != Team::Ally || a->id == you.F().spouse) continue;
        a->combatFamily = on ? FamilyRelations::kBossSide : -1;
        if (!on) a->targetId = 0;
    }
    if (!on)   // your men stop shooting at them too
        for (int id : mPlayerIds)
            if (Agent* a = mWorld.FindAgent(id))
                if (const Agent* target = a->targetId ? mWorld.FindAgent(a->targetId) : nullptr; target && target->team == Team::Ally) a->targetId = 0;
}

bool ConquestMode::MayTurnOn(const Agent& agent) const {
    const ScriptFamily& you = mFamilies.front();
    return mSandbox && UnderBoss() && agent.team == Team::Ally && agent.id != you.F().spouse &&
           std::find(you.F().members.begin(), you.F().members.end(), agent.id) != you.F().members.end();
}

void ConquestMode::BossDied(ScriptFamily& f) {
    if (f.F().bossMode == BossMode::NoBoss) return;
    f.F().bossMode = BossMode::NoBoss;
    LogInfo("conquest: the boss of family %d is dead", f.id);
    if (f.id != 0) return;
    SetHouseholdHostile(false);
    const Agent* capo = mWorld.FindAgent(f.F().capo);
    if (!capo || !capo->alive) return;
    Say(OriginalText(text::kBossDead));
    // his men join you as far as your leaders can command them (without a boss an heir capo leads 12)
    for (int id : f.F().members) {
        Agent* a = mWorld.FindAgent(id);
        if (!a || !a->alive || a->team == Team::Player || ToUpper(a->type->Id()) == "NPCBOSS") continue;
        if (!CanLeadAnother(*a) || !mRandom.Chance(0.7f)) continue;
        a->team = Team::Player;
        a->stationary = false;
        mPlayerIds.push_back(a->id);
        LogInfo("conquest: %s joins your group", a->name.c_str());
    }
}

void ConquestMode::UpdateWinningCriteria() {
    if (mVictory == Victory::None) return;   // nobody wins or loses
    Economy* economy = ActiveEconomy();
    int inGame = 0;
    for (ScriptFamily& f : mFamilies) {
        if (f.lost || f.won) continue;
        const Agent* capo = mWorld.FindAgent(f.F().capo);
        if (f.F().capo && (!capo || !capo->alive)) {
            FamilyLost(f, OriginalTextRaw(text::kYouDied));
            continue;
        }
        if (economy && mApi->checkSafehouseLost) {
            bool hasSafehouse = false;
            for (const Business& b : economy->Businesses())
                if (b.kind == BusinessKind::Safehouse && b.owner == f.id) hasSafehouse = true;
            if (hasSafehouse) {
                if (f.safehouseLostAt >= 0 && f.id == 0) Say(OriginalText(text::kSafehouseTaken));
                f.hadSafehouse = true;
                f.safehouseLostAt = -1;
            } else if (f.hadSafehouse && f.safehouseLostAt < 0) {
                f.safehouseLostAt = mGameTime;
                if (f.id == 0) Say(OriginalText(text::kSafehouseLost));
            } else if (f.safehouseLostAt >= 0 && mGameTime - f.safehouseLostAt > kSafehouseGraceSeconds) {
                FamilyLost(f, OriginalTextRaw(text::kSafehouseLostFinal));
                continue;
            }
        }
        ++inGame;
    }
    if (mApi->checkOtherFamilies && mVictory != Victory::Endless && mFamilies.size() > 1 && inGame == 1)
        for (ScriptFamily& f : mFamilies)
            if (!f.lost && !f.won) {
                f.won = true;
                LogInfo("conquest: family %d wins - all the other bosses died", f.id);
                if (f.id == 0) HostLevelEnd(true, OriginalTextRaw(text::kOtherBossesDied));
            }
}

bool ConquestMode::PlayerDefeated() const {
    const int capo = CapoId();
    if (!capo) return false;
    const Agent* a = mWorld.FindAgent(capo);
    return !a || !a->alive;
}

void ConquestMode::FamilyLost(ScriptFamily& f, const std::string& reason) {
    f.lost = true;
    if (mFirstFamilyLost < 0) mFirstFamilyLost = f.id;
    LogInfo("conquest: family %d has lost (%s)", f.id, reason.c_str());
    // gangland.exe 0x4f7370 -> 0x4f6cf0: the family is out of the game - its men die (damage 1000000), its
    // businesses are free again and its extortions end (Reborn leaves the NPC boss, who is not the family's own)
    std::vector<int> men = f.F().members;
    if (f.F().capo) men.push_back(f.F().capo);
    for (int id : men)
        if (Agent* a = mWorld.FindAgent(id); a && a->alive && ToUpper(a->type->Id()) != "NPCBOSS") mWorld.Hurt(*a, 1e6f);
    if (Economy* economy = ActiveEconomy()) {
        for (Business& b : economy->Businesses()) {
            if (b.owner == f.id) economy->SetOwner(b, kNoFamily);
            else if (b.extortioner == f.id) economy->StopExtortion(b);   // its extortions end too (0x574860)
        }
    }
    if (f.id == 0) HostLevelEnd(false, reason);
    else Say(TrF("%1's family is gone!", {FamilyDisplayName(f)}));
}

// ------------------------------------------------------------------------------------------ the Hall of Fame

namespace {

bool IsPolice(const Agent& a) {
    const std::string t = ToUpper(a.type->Id());
    return t == "STREETCOP" || t == "FBIAGENT" || t == "CHIEFOFPOLICE";
}

}  // namespace

void ConquestMode::StatisticsOnDeath(Agent& victim, Agent* killer) {
    if (!mSkirmish || mFamilies.empty()) return;
    const int victimFamily = Economy::FamilyOf(victim);
    const int killerFamily = killer ? Economy::FamilyOf(*killer) : -1;
    std::array<int, hof::kStatCount>& s = mRecord.stats;
    if (killer && killerFamily == 0 && victimFamily != 0) {
        // gangland.exe 0x5ab0b0: the kills of your family
        const bool contract = mContracts.count(victim.id) != 0;   // a job's target is no civilian
        if (IsPolice(victim)) ++s[hof::kPoliceKills];
        else if (victimFamily < 0 && victim.team == Team::Civilian && !contract) ++s[hof::kCiviliansKilled];
        for (const ScriptFamily& f : mFamilies) {
            if (f.id != victimFamily || f.id == 0) continue;
            if (f.F().capo == victim.id) ++s[hof::kBossKills];
            else if (std::find(f.F().caposottos.begin(), f.F().caposottos.end(), victim.id) != f.F().caposottos.end())
                ++s[hof::kUnderbossKills];
        }
        if (contract) ++s[hof::kContracts];
        // 0x5aad90: the man's kills - the best of his unit type is the game's
        const int stat = hof::UnitStat(killer->type->Id());
        const int kills = ++mUnitKills[killer->id];
        if (stat >= 0) s[stat] = std::max(s[stat], kills);
    }
    if (victimFamily == 0 && victim.id != 0) {
        ++s[hof::kMenLost];
        if (victim.id == mFamilies.front().F().capo) {
            mRecord.deathSeconds = std::max(1, (int)mGameTime);
            if (killer && IsPolice(*killer)) s[hof::kKilledByPolice] = 1;
            if (killer && (ToUpper(killer->type->Id()) == "NPCBOSS" || killer->id == mFamilies.front().F().bossId))
                s[hof::kKilledByVincenzo] = 1;
        }
    }
}

void ConquestMode::UpdateStatistics() {
    if (!mSkirmish || mFamilies.empty() || mGameTime < mNextStatistics) return;
    mNextStatistics = mGameTime + 1;
    std::array<int, hof::kStatCount>& s = mRecord.stats;
    s[hof::kCashPeak] = std::max(s[hof::kCashPeak], mFamilies.front().Money());
    Economy* economy = ActiveEconomy();
    if (!economy) return;
    std::set<int> owned;
    const auto& businesses = economy->Businesses();
    for (size_t i = 0; i < businesses.size(); ++i)
        if (businesses[i].owner == 0) owned.insert((int)i);
    s[hof::kTakeOversPeak] = std::max(s[hof::kTakeOversPeak], (int)owned.size());
    // a business of yours that another family owns now is lost
    for (int i : mOwnedBusinesses)
        if (!owned.count(i) && i < (int)businesses.size() && businesses[i].owner > 0) ++s[hof::kBusinessesLost];
    mOwnedBusinesses = std::move(owned);
}

bool ConquestMode::GameStatistics(hof::GameRecord& out) const {
    if (!mSkirmish || mFamilies.empty()) return false;
    out = mRecord;
    const ScriptFamily& you = mFamilies.front();
    out.totalKills = you.F().kills;
    out.won = you.won;
    out.families = (int)mFamilies.size();
    out.seconds = (int)mGameTime;
    out.stats[hof::kFirstToDie] = mFirstFamilyLost == 0 ? 1 : 0;
    // leaving a game that is not decided yet gives it up (the original's ResignedGames)
    out.stats[hof::kResigned] = !you.won && !you.lost ? 1 : 0;
    return true;
}

}  // namespace reborn
