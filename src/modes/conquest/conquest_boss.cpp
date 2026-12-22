// SPDX-License-Identifier: GPL-3.0-or-later
// modes/conquest/conquest_boss.cpp - ConquestMode: the boss's jobs, talking to him, the telephone (see conquest_mode.h)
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

void ConquestMode::UpdateJobs(float dt) {
    if (mJobHandle && (mJobEnded || !mRuntime->Running(mJobHandle))) {
        LogInfo("conquest: job '%s' ended", mJob ? mJob->description.c_str() : "?");
        mRuntime->Stop(mJobHandle);
        mJobHandle = 0;
        mFamilies.front().description.clear();   // its line leaves the telephone's task list
        mJobEnded = false;
        mNextJob = nullptr;
        mChooseNext = mJob != nullptr;
        mJobTimer = kNextJobDelay;
    }
    if (mJobHandle || (!mNextJob && !mChooseNext)) return;
    mJobTimer -= dt;
    if (mJobTimer > 0) return;
    if (mChooseNext) {
        bool retry = false;
        mNextJob = ChooseNextJob(retry);
        if (!mNextJob) {
            if (retry) {
                LogInfo("conquest: no job can be played yet");
                mJobTimer = kGuardRetry;
            } else {
                LogInfo("conquest: the boss has no more jobs");
                mChooseNext = false;
            }
            return;
        }
        mChooseNext = false;   // its guard has just said yes: it starts now
    } else
    // the guard script decides whether the job can be played now
    if (!mNextJob->guard.empty() && !mRuntime->RunNow(mNextJob->guard, 0, {mNextJob->arguments}, 3)) {
        LogInfo("conquest: job '%s' cannot be played yet", mNextJob->description.c_str());
        mJobTimer = kGuardRetry;
        return;
    }
    if (mJobPath.empty() || mJobPath.back() != mNextJob->id) mJobPath.push_back(mNextJob->id);
    mJobsPlayed.insert(mNextJob->id);
    StartNextJob();
}

const BossJob* ConquestMode::ChooseNextJob(bool& retry) {
    // gangland.exe EventEngine::advance (0x5a1a20): the current job's open edges to jobs not played yet whose guard
    // says yes, the one with the highest random x weight; none - retreat (0x5a1da0) to the job before and try again
    retry = false;
    for (size_t depth = mJobPath.size(); depth > 0; --depth) {
        const BossJob* at = mGraph.Find(mJobPath[depth - 1]);
        if (!at) continue;
        std::vector<const BossJob::Edge*> open;
        for (const BossJob::Edge& e : at->edges) {
            const BossJob* target = e.locked ? nullptr : mGraph.Find(e.target);
            if (!target || mJobsPlayed.count(target->id)) continue;
            if (!target->guard.empty() && !mRuntime->RunNow(target->guard, 0, {target->arguments}, 3)) {
                retry = true;   // not now - maybe later
                continue;
            }
            open.push_back(&e);
        }
        if (open.empty()) continue;
        const BossJob::Edge* edge = BossGraph::Pick(open, mRandom);
        if (depth < mJobPath.size())
            LogInfo("conquest: back to job '%s' for its other branches", at->description.c_str());
        mJobPath.resize(depth);
        return mGraph.Find(edge->target);
    }
    return nullptr;
}

void ConquestMode::StartNextJob() {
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
    if (!mJobHandle) {   // the script did not start: on to the next
        mChooseNext = true;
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
    if (clicked.team == Team::Player && clicked.alive && UnderBoss() && !units.empty() &&
        std::find(units.begin(), units.end(), &clicked) == units.end()) {
        // Q.7 (0x4a5ff0 / 0x4a5f70): one of your men sent to another - the boss has a job you have not taken: the
        // man says he should see the boss (9) / the other says so (35); a job taken: the same about doing the job (10 /
        // 36). The order itself goes on as ever.
        const int capoId = mFamilies.front().F().capo;
        Agent* speaker = units.front();
        for (Agent* a : units) speaker = a->id == capoId ? a : speaker;
        const bool taken = mJobHandle != 0 && !BossWaiting();
        if (BossWaiting() || taken) {
            mWorld.Say(*speaker, taken ? speech::kDoAsHeSays : speech::kSeeTheOldMan, true);
            mWorld.SayAfter(clicked, taken ? speech::kDoYourThing : speech::kBossWantsYou, *speaker, true);
        }
        return false;
    }
    if (!TalksTo(clicked)) return false;
    mTalkUnits.clear();
    for (size_t i = 0; i < units.size(); ++i) {
        units[i]->targetId = 0;
        units[i]->orderedAttack = false;
        const float angle = i * 2.39996f, radius = 1.6f + 0.9f * std::sqrt((float)i);
        mWorld.MoveTo(*units[i], clicked.position + Vec3(std::cos(angle) * radius, 0, std::sin(angle) * radius), run);
        mTalkUnits.push_back(units[i]->id);
    }
    if (AlliedBossFamily(clicked) >= 0) {
        mAlliedTalkWith = clicked.id;
        Say(TrF("Go and talk to %1", {Tr(clicked.name)}));
        return true;
    }
    mTalkRequested = true;
    Say(TrF("Go and talk to %1", {mBossName}));
    return true;
}

bool ConquestMode::TalksTo(const Agent& agent) const {
    const Agent* boss = const_cast<ConquestMode*>(this)->BossAgent();
    return (boss && boss->id == agent.id && UnderBoss()) || AlliedBossFamily(agent) >= 0;
}

int ConquestMode::AlliedBossFamily(const Agent& agent) const {
    // family.setalliedbossscript: the capo of that family talks to you (chapter 5's Igor)
    if (!mApi) return -1;
    for (const auto& [family, script] : mApi->alliedBossScripts)
        for (const ScriptFamily& f : mFamilies)
            if (f.id == family && !f.lost && f.F().capo == agent.id && agent.alive && !script.empty()) return family;
    return -1;
}

void ConquestMode::UpdateAlliedTalk() {
    // your men walked up to an allied boss: his script runs (once per visit)
    if (mBriefing.family >= 0 && !BriefingBoss()) EndBriefing();   // he is dead: nobody left to ask
    if (!mAlliedTalkWith) return;
    const Agent* capo = mWorld.FindAgent(mAlliedTalkWith);
    const int family = capo ? AlliedBossFamily(*capo) : -1;
    if (family < 0) {
        mAlliedTalkWith = 0;
        return;
    }
    for (int id : mTalkUnits)
        if (const Agent* a = mWorld.FindAgent(id); a && a->alive && DistanceXZ(a->position, capo->position) <= kTalkDistance) {
            LogInfo("conquest: talking to the allied boss of family %d", family);
            mRuntime->RunNow(mApi->alliedBossScripts[family], 0, {}, 10);   // at once: his window stops the scripts
            mAlliedTalkWith = 0;
            // the original has only his one spoken line (event 100); Reborn: his window with what he wants from you
            // (CloseCall then gives the objective)
            const std::string& wish = family == mBriefing.family ? mBriefing.objective : mDescription;
            mOpenCall = Call{true, wish.empty() ? Tr("Good to see you, my friend.") : TrF("Good to see you, my friend. %1", {Tr(wish)}),
                             false, capo->id};
            mModalOpened = mRealTime;
            return;
        }
}

const Agent* ConquestMode::BriefingBoss() const {
    if (mBriefing.family < 0) return nullptr;
    for (const ScriptFamily& f : mFamilies)
        if (f.id == mBriefing.family)
            if (const Agent* capo = mWorld.FindAgent(f.F().capo); capo && AlliedBossFamily(*capo) == f.id) return capo;
    return nullptr;
}

void ConquestMode::StartBriefing(int family) {
    mBriefing = Briefing{};
    mBriefing.family = family;
    const Agent* boss = BriefingBoss();
    if (!boss) {
        mBriefing.family = -1;
        return;
    }
    mDescription = TrF("Talk to %1", {Tr(boss->name)});
    Say(mDescription);
    LogInfo("conquest: the first objective waits until you talked to %s", boss->name.c_str());
}

void ConquestMode::EndBriefing() {
    if (mBriefing.family < 0) return;
    const Briefing briefing = std::move(mBriefing);
    mBriefing = Briefing{};
    if (!briefing.objective.empty()) {
        HostDescription(0, briefing.objective);
        HostMessage(0, mDescription);
    }
    for (const Vec3& at : briefing.alerts) HostAlert(at.x, at.z);
}

void ConquestMode::UpdateBossTalk() {
    const Agent* boss = BossAgent();
    if (!boss) return;
    // close by, or in the room where he sits (his office in the safehouse; Reborn: the business part he is in)
    Economy* economy = ActiveEconomy();
    const Business* office = economy ? economy->At(boss->position) : nullptr;
    auto closeBy = [&](const Agent* a) {
        if (!a || !a->alive || a->InVehicle()) return false;
        const float d = DistanceXZ(a->position, boss->position);
        return d <= kTalkDistance || (office && d <= kRoomTalkDistance && economy->At(a->position) == office);
    };
    // As the original: a job begins and ends only when you talk to him - you right-clicked him and one of the men
    // you sent is there. (Before, the capo walking past him was the report already, and the job was over.) What he
    // says in the same talk - his answer to your report, the next line of a briefing - opens by itself
    bool talked = false;
    if (mTalkRequested)
        for (int id : mTalkUnits) talked = talked || closeBy(mWorld.FindAgent(id));
    const bool talking = mGameTime - mTalkedAt < kTalkAnswerSeconds;
    if (mDeclined.active && talked) {   // the offer you put off with LATER
        mCalls.push_back(mDeclined);
        mDeclined = Call{};
    }
    // (a job he offers is not part of the talk before it: it waits for your click on him)
    if (!mCalls.empty() && (talked || (talking && !mCalls.front().withOk))) {
        OpenCall();
        mTalkRequested = false;
        mTalkedAt = mGameTime;
        return;
    }
    if (talked) {   // nothing new: about the running job, or nothing at all
        if (mJobHandle) {
            mFamilies.front().events.push_back("GetMissionStatus");
            mTalkedAt = mGameTime;
            LogInfo("conquest: you talk to %s about the job", mBossName.c_str());
        } else if ((mNextJob || mChooseNext) && mJobTimer <= kNextJobDelay) {
            return;   // his next job is a moment away: your men wait with him for it
        } else {
            Say(TrF("%1 has nothing for you right now", {mBossName}));
        }
        mTalkRequested = false;
    }
}

void ConquestMode::StopJobsWithoutBoss() {
    const BossMode mode = mFamilies.front().F().bossMode;
    if (mode != BossMode::NoBoss && mode != BossMode::War) return;
    if (!mJobHandle && !mNextJob && !mChooseNext && mCalls.empty()) return;
    LogInfo("conquest: no boss above you any more - his jobs end");
    if (mJobHandle) mRuntime->Stop(mJobHandle);
    mJobHandle = 0;
    mNextJob = nullptr;
    mChooseNext = false;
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
    if (mOpenCall.speaker) {   // an allied boss: no job of yours answers to that
        mOpenCall = Call{};
        if (mBriefing.family >= 0) EndBriefing();
        else if (!mDescription.empty()) HostMessage(0, mDescription);
        return;
    }
    ScriptFamily& you = mFamilies.front();
    LogInfo("conquest: you answer %s", !mOpenCall.withOk ? "OK" : accept ? "I'M ON IT!" : "LATER");
    if (mOpenCall.withOk)   // Q.7: your capo answers the boss: yes (65) / no (66)
        if (const Agent* capo = mWorld.FindAgent(you.F().capo); capo && capo->alive)
            mWorld.Say(*capo, accept ? speech::kOnIt : speech::kForgetIt, true);
    if (mOpenCall.withOk && !accept) {
        // LATER: the job stays on offer - the telephone gives it again, and he calls back in a minute
        mDeclined = mOpenCall;
        mDeclinedAt = mRealTime;
    } else {
        you.events.push_back(accept && mOpenCall.withOk ? "StartMission" : "MissionResponse");
        mTalkedAt = mGameTime;   // what he says to that belongs to the same talk
    }
    mOpenCall = Call{};
}

bool ConquestMode::TelephoneView() {
    const BossMode mode = mFamilies.front().F().bossMode;
    return (mode == BossMode::NoBoss || mode == BossMode::War) && HasSafehouse();
}

void ConquestMode::HudPhoneClicked() {
    if (Modal()) return;
    // FUN_00480570 on the TelephoneView: a click hangs up a receiver you took off; on the resting phone it takes the
    // receiver off (phoneoff.dds) - no call rings then (0x4fc953 / 0x4fd40f put it back by 22 s); a ringing one answers
    if (TelephoneView()) {
        if (mReceiverOff || mCalls.empty()) {
            mReceiverOff = !mReceiverOff;
            LogInfo("conquest: receiver %s", mReceiverOff ? "off" : "back on");
            return;
        }
    }
    PhoneClicked();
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
