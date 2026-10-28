// modes/conquest_boss.cpp - ConquestMode: the boss's jobs, talking to him, the telephone (see conquest_mode.h)
#include "modes/conquest_mode.h"
#include "modes/conquest_internal.h"

#include "audio/audio.h"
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

void ConquestMode::UpdateJobs(float dt) {
    if (mJobHandle && (mJobEnded || !mRuntime->Running(mJobHandle))) {
        LogInfo("conquest: job '%s' ended", mJob ? mJob->description.c_str() : "?");
        mRuntime->Stop(mJobHandle);
        mJobHandle = 0;
        mJobEnded = false;
        mNextJob = mJob ? mGraph.Next(*mJob, mRandom) : nullptr;
        if (!mNextJob) LogInfo("conquest: the boss has no more jobs");
        mJobTimer = kNextJobDelay;
    }
    if (mJobHandle || !mNextJob) return;
    mJobTimer -= dt;
    if (mJobTimer > 0) return;
    // the guard script decides whether the job can be played now
    if (!mNextJob->guard.empty() && !mRuntime->RunNow(mNextJob->guard, 0, {mNextJob->arguments}, 3)) {
        LogInfo("conquest: job '%s' cannot be played yet", mNextJob->description.c_str());
        mJobTimer = kGuardRetry;
        return;
    }
    mJob = mNextJob;
    mNextJob = nullptr;
    if (!mRestartingJob)   // a fresh job: nothing paid yet (a job restarted after loading keeps its credit)
        for (ScriptFamily& f : mFamilies) {
            f.jobPaid = 0;
            f.jobAmmoPaid = {};
        }
    mRestartingJob = false;
    mDescription.clear();
    mJobHandle = mRuntime->Start(mJob->script, 0, {mJob->arguments});
    LogInfo("conquest: job '%s' (%s)", mJob->description.c_str(), mJob->id.c_str());
    if (!mJobHandle) {
        mNextJob = mGraph.Next(*mJob, mRandom);
        mJobTimer = kNextJobDelay;
    }
}

Agent* ConquestMode::BossAgent() {
    Agent* boss = mWorld.FindAgent(mFamilies.front().boss);
    return boss && boss->alive ? boss : nullptr;
}

bool ConquestMode::UnderBoss() const {
    const BossMode mode = ParseBossMode(mFamilies.front().bossMode);
    const Agent* boss = const_cast<ConquestMode*>(this)->BossAgent();
    return boss && (mode == BossMode::All || mode == BossMode::Partial);
}

void ConquestMode::UpdateBossTalk() {
    const Agent* boss = BossAgent();
    const Agent* capo = mWorld.FindAgent(mFamilies.front().capo);
    if (!boss || !capo || !capo->alive || capo->InVehicle()) return;
    const float d = DistanceXZ(capo->position, boss->position);
    if (d > kLeaveDistance) {
        mAtBoss = false;
        return;
    }
    if (d > kTalkDistance) return;
    if (mDeclined.active) {   // the offer you put off with LATER
        mCalls.push_back(mDeclined);
        mDeclined = Call{};
    }
    if (!mCalls.empty()) {
        OpenCall();
        mAtBoss = true;
        return;
    }
    // a new arrival: report on the running job
    if (mJobHandle && !mAtBoss) {
        mFamilies.front().events.push_back("GetMissionStatus");
        LogInfo("conquest: you talk to %s about the job", mBossName.c_str());
    }
    mAtBoss = true;
}

void ConquestMode::StopJobsWithoutBoss() {
    const BossMode mode = ParseBossMode(mFamilies.front().bossMode);
    if (mode != BossMode::NoBoss && mode != BossMode::War) return;
    if (!mJobHandle && !mNextJob && mCalls.empty()) return;
    LogInfo("conquest: no boss above you any more - his jobs end");
    if (mJobHandle) mRuntime->Stop(mJobHandle);
    mJobHandle = 0;
    mNextJob = nullptr;
    mCalls.clear();
    mDeclined = Call{};
}

bool ConquestMode::LeaderInOffice() {
    Economy* economy = ActiveEconomy();
    if (!economy) return false;
    std::vector<int> leaders{mFamilies.front().capo};
    if (mDynastyStarted) leaders.insert(leaders.end(), mDynasty.Grown().begin(), mDynasty.Grown().end());
    for (int id : leaders)
        if (const Agent* a = mWorld.FindAgent(id); a && a->alive && !a->InVehicle())
            if (const Business* b = economy->At(a->position); b && b->kind == BusinessKind::Safehouse && b->owner == 0)
                return true;
    return false;
}

void ConquestMode::OpenCall() {
    if (mCalls.empty()) return;
    mOpenCall = mCalls.front();
    mCalls.pop_front();
    mModalOpened = mRealTime;
    GetAudio().PlaySound(kAnswerSound, 0.7f);
}

void ConquestMode::CloseCall(bool accept) {
    if (!mOpenCall.active) return;
    ScriptFamily& you = mFamilies.front();
    LogInfo("conquest: you answer %s", !mOpenCall.withOk ? "OK" : accept ? "I'M ON IT!" : "LATER");
    if (mOpenCall.withOk && !accept) {
        // LATER: the job stays on offer - the telephone gives it again, and he calls back in a minute
        mDeclined = mOpenCall;
        mDeclinedAt = mRealTime;
    } else {
        you.events.push_back(accept && mOpenCall.withOk ? "StartMission" : "MissionResponse");
    }
    mOpenCall = Call{};
}

void ConquestMode::PhoneClicked() {
    // FUN_00480570: with a boss above you only he uses the phone; as the boss you need a leader in office
    if (UnderBoss()) {
        Notice("Only " + mBossName + " can use the phone!!");
        return;
    }
    if (!LeaderInOffice()) {
        Notice("You need a leader in office to answer the phone!");
        return;
    }
    if (!mCalls.empty()) {
        OpenCall();
    } else if (mDeclined.active) {   // the job offer you put off
        mCalls.push_back(mDeclined);
        mDeclined = Call{};
        OpenCall();
    } else if (mJobHandle) {
        mFamilies.front().events.push_back("GetMissionStatus");
        LogInfo("conquest: you call %s (%zu events queued)", mBossName.c_str(), mFamilies.front().events.size());
        mCalledAt = mRealTime;
        Say("You call " + mBossName);
    } else {
        Say(mBossName + " has nothing for you right now");
    }
}

}  // namespace reborn
