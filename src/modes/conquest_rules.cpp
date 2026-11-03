// modes/conquest_rules.cpp - ConquestMode: family rules, winning and losing (see conquest_mode.h)
#include "modes/conquest_mode.h"
#include "modes/conquest_internal.h"

#include "audio/audio.h"
#include "core/localization.h"
#include "core/original_text.h"
#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/boss_graph.h"
#include "game/character_library.h"
#include "game/economy.h"
#include "game/level.h"
#include "game/weapons.h"
#include "game/save_game.h"
#include "game/scenario.h"
#include "modes/view_helpers.h"
#include "render/camera.h"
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
    const BossMode mode = you.F().bossMode;
    if (mode == BossMode::NoBoss || mode == BossMode::War) return;
    you.F().bossMode = BossMode::War;
    LogInfo("conquest: you used force against your own family: war with your boss");
}

void ConquestMode::BossDied(ScriptFamily& f) {
    if (f.F().bossMode == BossMode::NoBoss) return;
    f.F().bossMode = BossMode::NoBoss;
    LogInfo("conquest: the boss of family %d is dead", f.id);
    if (f.id != 0) return;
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
    if (mApi->checkOtherFamilies && mFamilies.size() > 1 && inGame == 1)
        for (ScriptFamily& f : mFamilies)
            if (!f.lost && !f.won) {
                f.won = true;
                LogInfo("conquest: family %d wins - all the other bosses died", f.id);
                if (f.id == 0) HostLevelEnd(true, OriginalTextRaw(text::kOtherBossesDied));
            }
}

void ConquestMode::FamilyLost(ScriptFamily& f, const std::string& reason) {
    f.lost = true;
    LogInfo("conquest: family %d has lost (%s)", f.id, reason.c_str());
    if (f.id == 0) HostLevelEnd(false, reason);
    else Say(TrF("%1's family is gone!", {FamilyDisplayName(f)}));
}

}  // namespace reborn
