// modes/conquest_boss.cpp - ConquestMode: the boss's jobs, talking to him, the telephone (see conquest_mode.h)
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
    Agent* boss = mWorld.FindAgent(mFamilies.front().F().bossId);
    return boss && boss->alive ? boss : nullptr;
}

bool ConquestMode::UnderBoss() const {
    const BossMode mode = mFamilies.front().F().bossMode;
    const Agent* boss = const_cast<ConquestMode*>(this)->BossAgent();
    return boss && (mode == BossMode::All || mode == BossMode::Partial);
}

bool ConquestMode::TalkOrder(Agent& clicked, const std::vector<Agent*>& units, bool run) {
    if (!TalksTo(clicked)) return false;
    mTalkUnits.clear();
    for (size_t i = 0; i < units.size(); ++i) {
        units[i]->targetId = 0;
        units[i]->orderedAttack = false;
        const float angle = i * 2.39996f, radius = 1.6f + 0.9f * std::sqrt((float)i);
        mWorld.MoveTo(*units[i], clicked.position + Vec3(std::cos(angle) * radius, 0, std::sin(angle) * radius), run);
        mTalkUnits.push_back(units[i]->id);
    }
    mTalkRequested = true;
    Say(TrF("Go and talk to %1", {mBossName}));
    return true;
}

bool ConquestMode::TalksTo(const Agent& agent) const {
    const Agent* boss = const_cast<ConquestMode*>(this)->BossAgent();
    return boss && boss->id == agent.id && UnderBoss();
}

void ConquestMode::UpdateBossTalk() {
    const Agent* boss = BossAgent();
    const Agent* capo = mWorld.FindAgent(mFamilies.front().F().capo);
    if (!boss) return;
    // close by, or in the room where he sits (his office in the safehouse; Reborn: the business part he is in)
    Economy* economy = ActiveEconomy();
    const Business* office = economy ? economy->At(boss->position) : nullptr;
    auto closeBy = [&](const Agent* a) {
        if (!a || !a->alive || a->InVehicle()) return false;
        const float d = DistanceXZ(a->position, boss->position);
        return d <= kTalkDistance || (office && d <= kRoomTalkDistance && economy->At(a->position) == office);
    };
    const bool capoNear = closeBy(capo);
    // a job he offers opens when you talk to him: you right-clicked him and one of the men you sent is there
    // (the original); his answers to your report open by themselves
    bool talked = false;
    if (mTalkRequested)
        for (int id : mTalkUnits) talked = talked || closeBy(mWorld.FindAgent(id));
    if (mDeclined.active && (talked || capoNear)) {   // the offer you put off with LATER (the telephone)
        mCalls.push_back(mDeclined);
        mDeclined = Call{};
    }
    if (!mCalls.empty() && (talked || (capoNear && !mCalls.front().withOk))) {
        OpenCall();
        mTalkRequested = false;
        mAtBoss = mAtBoss || capoNear;
        return;
    }
    if (talked && mCalls.empty()) {   // nothing new: about the running job, or nothing at all
        if (mJobHandle) mFamilies.front().events.push_back("GetMissionStatus");
        else Say(TrF("%1 has nothing for you right now", {mBossName}));
        mTalkRequested = false;
        if (capoNear) mAtBoss = true;
        return;
    }
    if (!capo || !capo->alive || capo->InVehicle()) return;
    if (!capoNear) {
        if (DistanceXZ(capo->position, boss->position) > kLeaveDistance) mAtBoss = false;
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
    const BossMode mode = mFamilies.front().F().bossMode;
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
    std::vector<int> leaders{mFamilies.front().F().capo};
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
    // the boss greets you (gangland.exe 0x57fd00: speech event 1 when he has something new, else 3)
    if (const Agent* boss = UnderBoss() ? BossAgent() : nullptr)
        mWorld.Say(*boss, mOpenCall.withOk ? speech::kBossGreetsNews : speech::kBossGreets, true);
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
        Notice(OriginalText(text::kOnlyBossPhones));
        return;
    }
    if (!LeaderInOffice()) {
        Notice(OriginalText(text::kLeaderInOffice));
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
        Say(TrF("You call %1", {mBossName}));
    } else {
        Say(TrF("%1 has nothing for you right now", {mBossName}));
    }
}

}  // namespace reborn
