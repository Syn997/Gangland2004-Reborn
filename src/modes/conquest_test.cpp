// modes/conquest_test.cpp - ConquestMode: the autopilot of automated test runs (see conquest_mode.h)
#include "modes/conquest_mode.h"
#include "modes/conquest_internal.h"

#include "audio/audio.h"
#include "core/ini_file.h"
#include "core/log.h"
#include "core/localization.h"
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

void ConquestMode::AnswerForTest() {
    if (mEnd.active) return;
    if (mSplash.active) mSplash = Splash{};
    else CloseCall(true);
}

void ConquestMode::TestAutopilot() {
    // the automated test answers calls and reports to the boss when a job says "Talk to ..."
    const bool underBoss = UnderBoss();
    if (BossWaiting() && mRealTime - mLastTestAction > 1.f) {
        mLastTestAction = mRealTime;
        if (underBoss) TestGoToBoss();   // he wants to talk: the capo walks up to him
        else if (!mCalls.empty()) OpenCall();
    } else if (mJobHandle && ToLower(GetLocalization().English(mDescription.substr(0, mDescription.find(" [")))).find("talk to") != std::string::npos &&
               mRealTime - mLastTestAction > 6.f) {
        // the job asks for the report: it is done - pull back and report to him
        mLastTestAction = mRealTime;
        TestRetreat();
        if (underBoss) TestGoToBoss();
        else PhoneClicked();
    } else if (mJobHandle && !TestTargets().empty() && mRealTime - mLastTestAction > 2.f) {
        mLastTestAction = mRealTime;
        const bool assaulting = mAssaultTarget && mWorld.FindAgent(mAssaultTarget) && mWorld.FindAgent(mAssaultTarget)->alive;
        if (assaulting || !TestHire()) TestFight();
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
    if (BossWaiting()) {   // as a right click on him: the capo goes to talk
        mTalkRequested = true;
        mTalkUnits = {capo->id};
    }
    if (DistanceXZ(capo->position, boss->position) <= kTalkDistance && mAtBoss && mCalls.empty() && mJobHandle) {
        // he is already there: as if he had just come in
        mFamilies.front().events.push_back("GetMissionStatus");
        LogInfo("autopilot: reporting to %s", mBossName.c_str());
    } else if (DistanceXZ(capo->position, boss->position) > kTalkDistance - 1.f && !capo->IsMoving()) {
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
    if (LiveContracts() > 0) return std::vector<int>(mContracts.begin(), mContracts.end());
    std::vector<int> ids;
    if (ToLower(GetLocalization().English(mDescription.substr(0, mDescription.find(" [")))).find("kill") == std::string::npos) return ids;
    for (const ScriptFamily& f : mFamilies)
        if (f.F().ai) {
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
    LogInfo("autopilot: attacking %s (%.0f m)", target->name.c_str(), best);
}

void ConquestMode::TestDeal(int building) {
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
    const bool extort = StartsWith(ToLower(GetLocalization().English(mDescription.substr(0, mDescription.find(" [")))), "extort");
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

}  // namespace reborn
