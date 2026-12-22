// SPDX-License-Identifier: GPL-3.0-or-later
// modes/conquest/conquest_test.cpp - ConquestMode: the autopilot of automated test runs (see conquest_mode.h)
#include "modes/conquest/conquest_mode.h"
#include "modes/conquest/conquest_internal.h"

#include "audio/audio.h"
#include "core/ini_file.h"
#include "core/log.h"
#include "core/localization.h"
#include "core/strings.h"
#include "game/families/boss_graph.h"
#include "game/characters/character_library.h"
#include "game/economy/economy.h"
#include "game/families/leaders.h"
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

void ConquestMode::AnswerForTest() {
    if (mEnd.active) return;
    if (mSplash.active) mSplash = Splash{};
    else CloseCall(true);
}

void ConquestMode::TestAutopilot() {
    TestReportFamilies();
    // [Test] AiRecruit = seconds: the first computer family gets $50000 and the business with tables for men for hire
    // nearest its home (nobody's or its own); its tables fill with the prospects who shop there (W.2a) - a leader of the
    // family should hire there (W.4a)
    if (mTestAiRecruitAt >= 0 && mGameTime >= mTestAiRecruitAt) {
        mTestAiRecruitAt = -1;
        Economy* economy = ActiveEconomy();
        ScriptFamily* family = nullptr;
        for (ScriptFamily& f : mFamilies)
            if (!family && f.F().ai && !f.lost) family = &f;
        Vec3 home;
        Business* best = nullptr;
        if (economy && family && AiHome(*family, home))
            for (Business& b : economy->Businesses()) {
                const bool tables = (b.frontPart && b.frontPart->tableRecruitSize > 0 && !b.frontPart->recruits.empty()) ||
                                    (b.backPart && b.backPart->tableRecruitSize > 0 && !b.backPart->recruits.empty());
                if (!tables || b.destroyed || (b.owner != kNoFamily && b.owner != family->id)) continue;
                if (!best || DistanceXZ(b.entrance, home) < DistanceXZ(best->entrance, home)) best = &b;
            }
        if (best) {
            if (best->owner != family->id) economy->SetOwner(*best, family->id);
            family->Money() = 50000;
            // the test wants a hire: no recruit limit, the capo may go (a passive capo without caposottos never would)
            const leaders::Count lead = HostLeaders(family->id);
            AiFamily* ai = FindAi(family->id);
            LogInfo("test: AI family %d owns %s now and has $50000 (%zu members, recruit limit %d, leaders command %d of %d, "
                    "%zu caposottos, capo %s) - recruit limit off, capo active",
                    family->id, best->Name().c_str(), family->F().members.size(), ai ? ai->recruitLimit : -1, lead.men, lead.capacity,
                    family->F().caposottos.size(), ai && ai->capoPassive ? "passive" : "active");
            if (ai) {
                ai->recruitLimit = 1000;
                ai->capoPassive = false;
            }
        } else {
            LogInfo("test: AiRecruit - no computer family with a home or no business with tables");
        }
    }
    // [Test] KillBosses = seconds: from then on, once a minute, every hostile family's capo and boss die by your capo's
    // hand - the chapter's own scripts must then see the objective done (the campaign test of milestone 12)
    if (mTestKillBossesAt >= 0 && mGameTime >= mTestKillBossesAt) {
        mTestKillBossesAt = mGameTime + 60.f;
        Agent* capo = mWorld.FindAgent(mFamilies.front().F().capo);
        for (ScriptFamily& f : mFamilies) {
            if (f.id == 0 || f.lost || !mWorld.Relations().Hostile(0, f.id)) continue;
            for (int id : {f.F().capo, f.F().bossId})
                if (Agent* a = mWorld.FindAgent(id); a && a->alive) {
                    LogInfo("test: %s (family %d) killed", a->name.c_str(), f.id);
                    mWorld.Hurt(*a, 1e6f, capo && capo->alive ? capo : nullptr);
                }
        }
        for (int id : mContracts)   // the job's contracts too
            if (Agent* a = mWorld.FindAgent(id); a && a->alive) {
                LogInfo("test: contract %s killed", a->name.c_str());
                mWorld.Hurt(*a, 1e6f, capo && capo->alive ? capo : nullptr);
            }
    }
    // the automated test answers calls and reports to the boss when a job says "Talk to ..."
    const bool underBoss = UnderBoss();
    if (const Agent* ally = BriefingBoss()) {   // the allied boss who briefs you: the capo goes and talks to him
        if (!mAlliedTalkWith && mRealTime - mLastTestAction > 3.f) {
            mLastTestAction = mRealTime;
            Agent* capo = mWorld.FindAgent(mFamilies.front().F().capo);
            Agent* who = mWorld.FindAgent(ally->id);
            if (capo && capo->alive && who) TalkOrder(*who, {capo}, true);
        }
    } else if (BossWaiting() && mRealTime - mLastTestAction > 1.f) {
        mLastTestAction = mRealTime;
        if (underBoss) TestGoToBoss();   // he wants to talk: the capo walks up to him
        else if (!mCalls.empty()) OpenCall();
    } else if (mJobHandle && (mTestTalkWanted || ToLower(GetLocalization().English(mDescription.substr(0, mDescription.find(" [")))).find("talk to") != std::string::npos) &&
               mRealTime - mLastTestReport > 6.f) {
        mTestTalkWanted = false;
        // the job asks for the report: it is done (or its time ran out) - pull back and report to him
        mLastTestReport = mRealTime;
        mLastTestAction = mRealTime;
        TestRetreat();
        if (underBoss) TestGoToBoss();
        else PhoneClicked();
    } else if (!TestTargets().empty() && mRealTime - mLastTestAction > 2.f) {   // a job's targets, or the chapter's ("Kill ...")
        mLastTestAction = mRealTime;
        const bool assaulting = mAssaultTarget && mWorld.FindAgent(mAssaultTarget) && mWorld.FindAgent(mAssaultTarget)->alive;
        if (!TestGetAmmunition() && (assaulting || !TestHire())) TestFight();
    } else if (!mJobHandle && TestFreePlay() && mRealTime - mLastTestAction > 2.f) {
        mLastTestAction = mRealTime;
        const bool assaulting = mAssaultTarget && mWorld.FindAgent(mAssaultTarget) && mWorld.FindAgent(mAssaultTarget)->alive;
        if (!TestTargets().empty() && !TestGetAmmunition() && (assaulting || !TestHire())) TestFight();
    } else if (mJobHandle && !mBuildingMarkers.empty() && mRealTime - mLastTestAction > 3.f) {
        mLastTestAction = mRealTime;
        TestDeal(*mBuildingMarkers.begin());
    }
    // a wounded man in a fight runs for cover and heals there, as the enemy does (once)
    for (int id : mPlayerIds)
        if (Agent* a = mWorld.FindAgent(id); a && a->alive && a->targetId && !a->tookCover && !a->healing &&
                                              !a->seekingCover && a->Wounded()) {
            a->tookCover = true;
            if (mWorld.TakeCover(*a, mFamily.ammo[Family::kMedikitPool] > 0))
                LogInfo("autopilot: %s takes cover (%.0f hp)", a->type->Id().c_str(), a->health);
        }
    // the wounded use medikits when nobody is shooting at them right now
    for (int id : mPlayerIds)
        if (Agent* a = mWorld.FindAgent(id); a && a->alive && !a->healing && !a->targetId && !a->IsMoving() &&
                                              a->health < a->maxHealth * 0.4f && mWorld.StartHealing(*a))
            LogInfo("autopilot: %s uses a medikit (%.0f hp, %d left)", a->type->Id().c_str(), a->health,
                    mFamily.ammo[Family::kMedikitPool]);
    // crates of the dead: the nearest man who is not fighting fetches one within 25 m
    for (const World::Crate& crate : mWorld.Crates()) {
        if (!CrateWanted(crate.id)) continue;
        Agent* nearest = nullptr;
        for (int id : mPlayerIds)
            if (Agent* a = mWorld.FindAgent(id); a && a->alive && !a->InVehicle() && !a->targetId && !a->healing &&
                                                 !a->seekingCover && DistanceXZ(a->position, crate.position) < 25.f &&
                                                 (!nearest || DistanceXZ(a->position, crate.position) < DistanceXZ(nearest->position, crate.position)))
                nearest = a;
        if (!nearest) continue;
        if (FetchCrate(*nearest, crate.id, true)) LogInfo("autopilot: %s fetches crate %d", nearest->type->Id().c_str(), crate.id);
        break;   // one order a frame: SpecialOrder changes the job list
    }
    // the camera follows the capo
    if (const Agent* capo = mWorld.FindAgent(mFamilies.front().F().capo); capo && capo->alive)
        mContext->camera.target = capo->position;
}

int ConquestMode::LiveContracts() {
    int n = 0;
    for (int id : mContracts)
        if (const Agent* t = mWorld.FindAgent(id); t && t->alive) ++n;
    return n;
}

void ConquestMode::TestGoToBoss() {
    const Agent* boss = BossAgent();
    Agent* capo = mWorld.FindAgent(mFamilies.front().F().capo);
    if (!boss || !capo || !capo->alive) return;
    // as a right click on him: the capo goes to talk (UpdateBossTalk opens his dialog, or reports on the job)
    mTalkRequested = true;
    mTalkUnits = {capo->id};
    if (DistanceXZ(capo->position, boss->position) > kTalkDistance - 1.f && !capo->IsMoving()) {
        capo->targetId = 0;
        mWorld.MoveTo(*capo, boss->position, true);
        LogInfo("autopilot: going to talk to %s", mBossName.c_str());
    }
}

void ConquestMode::TestRetreat() {
    const Agent* boss = mWorld.FindAgent(mFamilies.front().F().bossId);
    if (!boss) return;
    for (int id : mPlayerIds)
        if (Agent* a = mWorld.FindAgent(id); a && a->alive && a->team == Team::Player && !a->InVehicle()) {
            a->targetId = 0;
            a->orderedAttack = false;
            if (DistanceXZ(a->position, boss->position) > 8.f) mWorld.MoveTo(*a, boss->position, true);
        }
}

bool ConquestMode::TestHire() {
    int gang = 0;
    for (int id : mPlayerIds)
        if (const Agent* a = mWorld.FindAgent(id); a && a->alive) ++gang;
    return gang < 6 && HireOne();
}

std::vector<int> ConquestMode::TestTargets() {
    const std::string goal = ToLower(GetLocalization().English(mDescription.substr(0, mDescription.find(" ["))));
    // a job's contracts - unless the objective now names a boss (contracts left over from an ended job stay marked)
    if (LiveContracts() > 0 && goal.find("boss") == std::string::npos) return std::vector<int>(mContracts.begin(), mContracts.end());
    std::vector<int> ids;
    if (!mJobHandle && TestFreePlay()) {   // no boss: the rival capos still in the game
        if (Agent* boss = BossAgent(); boss && HostileToYou(*boss)) return {boss->id};   // "Take him down"
        for (const ScriptFamily& f : mFamilies)
            if (f.id != 0 && !f.lost && f.F().capo) ids.push_back(f.F().capo);
        return ids;
    }
    if (goal.find("kill") == std::string::npos && goal.find("boss") == std::string::npos) return ids;
    for (const ScriptFamily& f : mFamilies)
        if (f.F().ai && !f.lost && mWorld.Relations().Hostile(0, f.id)) {   // not an ally (chapter 5's Igor)
            ids.push_back(f.F().capo);
            if (f.F().bossId) ids.push_back(f.F().bossId);
        }
    return ids;
}

void ConquestMode::TestFight() {
    std::vector<Agent*> gang;
    for (int id : mPlayerIds)
        if (Agent* a = mWorld.FindAgent(id); a && a->alive && a->team == Team::Player && !a->InVehicle()) gang.push_back(a);
    if (gang.empty()) return;
    Agent* target = nullptr;
    float best = 1e9f;
    for (int id : TestTargets())
        if (Agent* t = mWorld.FindAgent(id); t && t->alive) {
            const float d = DistanceXZ(t->position, gang.front()->position);
            if (d < best) best = d, target = t;
        }
    if (!target) return;
    // the men go first, together; the capo (worth the whole chapter) stays behind them
    const int capoId = mFamilies.front().F().capo;
    std::vector<Agent*> men;
    Agent* capo = nullptr;
    for (Agent* a : gang) {
        if (a->id == capoId) capo = a;
        else men.push_back(a);
    }
    if (men.empty()) {   // nobody left: the capo falls back to the boss, hires new men and tries again
        mAssaultTarget = 0;
        TestRetreat();
        return;
    }
    // before the assault on a new target: everybody gathers at the capo (at most 40 s) and the gang waits
    // for at least 3 men (at most 90 s; hiring goes on meanwhile), then they go together
    const Vec3 rally = capo ? capo->position : men.front()->position;
    float spread = 0, nearest = 1e9f;
    for (Agent* m : men) {
        spread = std::max(spread, DistanceXZ(m->position, rally));
        nearest = std::min(nearest, DistanceXZ(m->position, target->position));
    }
    if (mAssaultTarget != target->id) {
        if (mRegroupSince < 0) mRegroupSince = mRealTime;
        const float waited = mRealTime - mRegroupSince;
        if ((spread > 12.f && waited < 40.f) || (men.size() < 3 && waited < 90.f)) {   // together, and enough of them
            for (Agent* m : men)
                if (DistanceXZ(m->position, rally) > 6.f && !m->IsMoving()) mWorld.MoveTo(*m, rally, true);
            LogInfo("autopilot: gathering (%.0f m apart)", spread);
            return;
        }
        mAssaultTarget = target->id;
        mRegroupSince = -1;
        LogInfo("autopilot: assault on %s with %zu men", target->name.c_str(), men.size());
    }
    for (Agent* m : men)   // (not those in or on the way to cover)
        if (m->targetId != target->id && !m->healing && !m->seekingCover) mWorld.Attack(*m, *target, true);
    // storming a rival boss's safehouse (no contract target): the capo holds the gathering point, his men go in
    if (capo && LiveContracts() == 0) return;
    if (capo) {
        const bool menThere = nearest < 12.f;
        const float range = capo->weapon ? capo->weapon->range : 0.f;
        if (capo->healing || capo->seekingCover) {
            // he is looking after himself
        } else if (menThere && DistanceXZ(capo->position, target->position) <= range) {
            if (capo->targetId != target->id) mWorld.Attack(*capo, *target, true);
        } else if (!capo->IsMoving()) {
            // follow the men, keeping out of the thick of it
            const Agent* back = men.front();
            for (Agent* m : men)
                if (DistanceXZ(m->position, target->position) > DistanceXZ(back->position, target->position)) back = m;
            if (DistanceXZ(capo->position, back->position) > 5.f) mWorld.MoveTo(*capo, back->position, true);
        }
    }
    LogInfo("autopilot: attacking %s (%.0f m; target at %.0f, %.0f, %.1f m up; first man at %.0f, %.0f, %s)", target->name.c_str(),
            best, target->position.x, target->position.z, target->position.y, men.front()->position.x, men.front()->position.z,
            men.front()->targetId == target->id ? (men.front()->path.empty() ? "aiming" : "on his way") : "no order");
}

void ConquestMode::TestDeal(int building, int mode) {
    Economy* economy = ActiveEconomy();
    Business* b = economy ? economy->OfBuilding(building) : nullptr;
    if (!b) return;
    std::vector<Agent*> gang;
    for (int id : mPlayerIds)
        if (Agent* a = mWorld.FindAgent(id); a && a->alive && a->team == Team::Player && !a->InVehicle()) gang.push_back(a);
    if (gang.empty()) return;
    const float distance = DistanceXZ(gang.front()->position, b->customerSpot);
    if (distance > 2.5f) {
        for (size_t i = 0; i < gang.size(); ++i)
            if (!gang[i]->IsMoving() || i == 0)
                mWorld.MoveTo(*gang[i], b->customerSpot + Vec3(0.9f * (float)(i % 3), 0, 0.9f * (float)(i / 3)), false);
        LogInfo("autopilot: walking to %s (%.0f m)", b->Name().c_str(), distance);
        return;
    }
    const bool extort = mode == 1 || (mode == 0 && StartsWith(ToLower(GetLocalization().English(mDescription.substr(0, mDescription.find(" [")))), "extort"));
    // the store manager's muscle: fight it first (the boss's tip: stun it), then ask
    auto fightMuscle = [&] {
        for (int id : b->muscle)
            if (Agent* m = mWorld.FindAgent(id); m && m->alive)
                for (Agent* a : gang) mWorld.Attack(*a, *m, true);
        LogInfo("autopilot: the store manager of %s refuses - fighting his muscle", b->Name().c_str());
    };
    if (extort && economy->CanExtort(*b, 0) == DealState::Possible) {
        if (!economy->Agrees(*b, *gang.front(), false)) return fightMuscle();
        economy->StartExtortion(*b, 0, 25);
        LogInfo("autopilot: extorted %s", b->Name().c_str());
    } else if (!extort && economy->CanTakeOver(*b, 0, mFamily.money) == DealState::Possible) {
        if (!economy->Agrees(*b, *gang.front(), true)) return fightMuscle();
        mFamily.money -= b->Cost();
        economy->SetOwner(*b, 0);
        LogInfo("autopilot: took over %s", b->Name().c_str());
    } else {
        LogInfo("autopilot: cannot deal with %s", b->Name().c_str());
    }
}

bool ConquestMode::TestGetAmmunition() {
    if (mFamily.ammo[0] >= 20) return false;
    Economy* economy = ActiveEconomy();
    if (!economy || mPlayerIds.empty()) return false;
    const Agent* lead = mWorld.FindAgent(mPlayerIds.front());
    if (!lead) return false;
    const Business* best = nullptr;
    for (const Business& b : economy->Businesses()) {
        if (b.kind != BusinessKind::ArmsDealer || b.destroyed) continue;
        if (b.owner == 0 || b.extortioner == 0) return false;   // its deliveries come (every 60 s)
        if (b.owner != kNoFamily || b.extortioner != kNoFamily || mTestAmmoSkip.count(b.index)) continue;
        // one it can deal with (chapter 8 has a second arms dealer that makes no money: it walked there for ever)
        if (economy->CanExtort(b, 0) != DealState::Possible && economy->CanTakeOver(b, 0, mFamily.money) != DealState::Possible)
            continue;
        if (!best || DistanceXZ(b.customerSpot, lead->position) < DistanceXZ(best->customerSpot, lead->position)) best = &b;
    }
    if (!best) return false;
    constexpr double kTestAmmoGiveUp = 120;   // s: not there by then (no way in, stuck), another one
    if (best->index != mTestAmmoBusiness) {
        mTestAmmoBusiness = best->index;
        mTestAmmoSince = mGameTime;
    } else if (mGameTime - mTestAmmoSince > kTestAmmoGiveUp) {
        LogInfo("autopilot: gives up on the %s (not reached in %.0f s)", best->Name().c_str(), kTestAmmoGiveUp);
        mTestAmmoSkip.insert(best->index);
        mTestAmmoBusiness = -1;
        return false;
    }
    LogInfo("autopilot: out of bullets - getting the %s", best->Name().c_str());
    TestDeal(best->front, mFamily.money >= best->Cost() + 2000 ? 2 : 1);
    return true;
}

bool ConquestMode::TestFreePlay() const {
    return mSkirmish && !mFamilies.empty() && !mFamilies.front().lost && !UnderBoss();
}

void ConquestMode::TestReportFamilies() {
    // once: can your men walk from your safehouse to the door of every business? (a door that leads nowhere makes
    // its jobs impossible)
    if (!mTestNavChecked && mGameTime > 1) {
        mTestNavChecked = true;
        Economy* economy = ActiveEconomy();
        Vec3 home;
        bool hasHome = false;
        if (economy)
            for (const Business& b : economy->Businesses())
                if (b.kind == BusinessKind::Safehouse && b.owner == 0) home = b.entrance, hasHome = true;
        if (hasHome) {
            int unreachable = 0;
            std::string list;
            for (const Business& b : economy->Businesses()) {
                if (b.destroyed || b.owner == 0) continue;
                if (!mWorld.Nav().FindPath(home, b.entrance).empty() || !mWorld.Nav().FindPath(home, b.customerSpot).empty() ||
                    DistanceXZ(home, b.entrance) < 1.f)
                    continue;
                ++unreachable;
                char item[96];
                std::snprintf(item, sizeof item, "%s%s (building %d) at %.0f, %.0f", list.empty() ? "" : "; ", b.Name().c_str(),
                              b.front, b.entrance.x, b.entrance.z);
                list += item;
            }
            LogInfo("skirmish nav check: %d of %zu businesses cannot be reached from your safehouse%s%s", unreachable,
                    economy->Businesses().size(), unreachable ? ": " : "", list.c_str());
        }
    }
    if (mGameTime < mNextTestReport) return;
    mNextTestReport += 60;
    const Economy* economy = ActiveEconomy();
    std::string line;
    for (const ScriptFamily& f : mFamilies) {
        int men = 0, owned = 0, extorted = 0, safehouses = 0;
        std::vector<int> ids = f.F().members;
        if (f.F().capo && std::find(ids.begin(), ids.end(), f.F().capo) == ids.end()) ids.push_back(f.F().capo);
        for (int id : ids)
            if (const Agent* a = mWorld.FindAgent(id); a && a->alive && ToUpper(a->type->Id()) != "NPCBOSS") ++men;
        if (economy)
            for (const Business& b : economy->Businesses()) {
                owned += b.owner == f.id;
                safehouses += b.owner == f.id && b.kind == BusinessKind::Safehouse;
                extorted += b.extortioner == f.id;
            }
        char part[160];
        std::snprintf(part, sizeof part, "%sf%d %s men=%d owned=%d (safehouses %d) extorted=%d money=%d kills=%d", line.empty() ? "" : " | ",
                      f.id, f.won ? "WON" : f.lost ? "OUT" : "in", men, owned, safehouses, extorted, f.F().money, f.F().kills);
        line += part;
    }
    LogInfo("skirmish report %.0f s: %s", mGameTime, line.c_str());
}

}  // namespace reborn
