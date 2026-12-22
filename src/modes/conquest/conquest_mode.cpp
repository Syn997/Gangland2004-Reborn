// SPDX-License-Identifier: GPL-3.0-or-later
// modes/conquest/conquest_mode.cpp - ConquestMode: setup, saving, the frame, the scripts' host (see conquest_mode.h)
#include "core/frame_probe.h"
#include "modes/conquest/conquest_mode.h"
#include "modes/conquest/conquest_internal.h"

#include "audio/audio.h"
#include "core/ini_file.h"
#include "core/localization.h"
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

bool ConquestMode::Start(GameContext& ctx) {
    mContext = &ctx;
    if (!TacticalMode::Start(ctx)) return false;
    if (!ActiveEconomy()) SetFeature(ctx, "economy", true);   // the scripts deal with businesses
    mTestRun = ctx.automatedTest && ctx.autopilot;
    if (mTestRun) mTestKillBossesAt = ctx.scenario.ini.GetFloat("test", "killbosses", -1);
    if (mTestRun) mTestAiRecruitAt = ctx.scenario.ini.GetFloat("test", "airecruit", -1);
    const IniFile& ini = ctx.scenario.ini;

    const IniFile* restore = ctx.restore;   // a saved game: no map setup, everything comes from the save

    // the families (game/families/family.h): yours - the HUD's money and ammunition - and the AI rivals; the scripts see
    // them through ScriptFamily views
    ScriptFamily you;
    you.id = 0;
    you.core = &mFamily;
    if (!restore) {
        mFamily.money = 0;   // the map setup gives the start money (family.addmoney)
        mFamily.ammo = {};
    }
    mFamilies.push_back(you);
    const int rivals = std::clamp(ini.GetInt("conquest", "aifamilies", 1), 0, 7);
    for (int i = 1; i <= rivals; ++i) {
        ScriptFamily ai;
        ai.id = i;
        ai.core = &mFamilySystem.Ensure(i);   // ai = true, "Family <i>"
        mFamilies.push_back(ai);
    }
    // milestone 10: the skirmish's player slots ([Players] TypeN / LevelN; none in the campaign)
    for (ScriptFamily& f : mFamilies) {
        const std::string n = std::to_string(f.id);
        f.F().capoType = ToUpper(ini.Get("players", "type" + n));
        f.F().aiLevel = std::clamp(ini.GetInt("players", "level" + n, 3), 0, 4);
        f.F().color = f.id;
    }
    // milestone 10.5: a skirmish (the player slots) counts for the Hall of Fame
    mSkirmish = !ini.Get("players", "type0").empty();
    {   // Reborn's skirmish option [Conquest] Victory = all | endless | none
        const std::string victory = ToLower(Trim(ini.Get("conquest", "victory", "all")));
        mVictory = victory == "endless" ? Victory::Endless : victory == "none" ? Victory::None : Victory::AllBosses;
    }
    mBossName = ini.Get("conquest", "boss");   // empty: the boss's own name, once the map setup made him
    mPortrait = ini.Get("conquest", "portrait", "data/user_interface/telephoneview/vincenzo.png");

    mApi = std::make_unique<OriginalApi>(*this);
    for (const std::string& type : SplitList(ini.Get("conquest", "superunits"))) mApi->unlockedSuperUnits.insert(ToUpper(Trim(type)));
    mRuntime = std::make_unique<OriginalRuntime>(*mApi);
    auto previous = mWorld.onDeath;
    mWorld.onDeath = [this, previous](Agent& victim, Agent* killer) {
        if (previous) previous(victim, killer);
        FamilyRulesOnDeath(victim, killer);
        for (AiFamily& ai : mAi) ai.dynasty->OnDeath(victim);
    };
    auto previousHit = mWorld.onHit;
    mWorld.onHit = [this, previousHit](Agent& victim, Agent& attacker) {
        if (previousHit) previousHit(victim, attacker);
        FamilyRulesOnHit(victim, attacker);
        for (AiFamily& ai : mAi) ai.dynasty->OnHit(victim, WorldTime());
    };
    // W.4b: hit to hire - yours (TacticalMode::HitForHire), then the computer families'
    auto previousHitForHire = mWorld.onHitForHire;
    mWorld.onHitForHire = [this, previousHitForHire](Agent& victim, Agent& attacker, float amount) {
        if (previousHitForHire && previousHitForHire(victim, attacker, amount)) return true;
        return AiHitForHire(victim, attacker, amount);
    };

    // the AI families' managers and households (modes/conquest/conquest_ai.cpp; before the map setup, which gives the capos
    // their wives)
    StartAiFamilies(ctx);

    // 1. the map setup places the families, their bosses, soldiers and businesses
    const std::string setup = ini.Get("conquest", "mapsetup");
    if (restore) RestoreConquest(*restore);
    else if (!setup.empty()) mRuntime->RunNow(setup, 0, {}, 10);
    AdoptPlayerUnits(ctx);
    if (!restore) ApplyCarriedFamily(ctx);
    StartSandbox(ctx, restore != nullptr);   // milestone U: the [Sandbox] rules on top of the map's setup
    if (!restore) {   // the original selects your capo when he joins your family (gangland.exe 0x4f5a93): the game starts
                      // with him chosen - also when the setup put him somewhere first (chapter 16: at his desk)
        const bool anySelected = std::any_of(mWorld.Agents().begin(), mWorld.Agents().end(),
                                             [](const Agent& a) { return a.selected && a.alive && a.team == Team::Player; });
        if (Agent* capo = mWorld.FindAgent(mFamilies.front().F().capo); capo && capo->alive && !anySelected) capo->selected = true;
    }
    if (mBossName.empty()) {
        const Agent* boss = mWorld.FindAgent(mFamilies.front().F().bossId);
        mBossName = boss && !boss->name.empty() ? boss->name : "The boss";
    }
    LogInfo("conquest: the boss is %s", mBossName.c_str());
    for (const ScriptFamily& f : mFamilies) {
        mEconomy.SetFamilyName(f.id, f.id == 0 ? f.F().name : FamilyDisplayName(f));
        LogInfo("conquest: family %d %s capo %d boss %d, %zu members, $%d", f.id, f.F().ai ? "(AI)" : "(you)", f.F().capo,
                f.F().bossId, f.F().members.size(), const_cast<ScriptFamily&>(f).Money());
        std::string types;
        for (int id : f.F().members)
            if (const Agent* a = mWorld.FindAgent(id)) types += " " + a->type->Id();
        LogInfo("conquest:   members:%s", types.c_str());
    }

    if (restore) {
        if (const int family = restore->GetInt("conquest", "briefing", -1); family >= 0) StartBriefing(family);
    } else if (!mSkirmish && !mApi->alliedBossScripts.empty()) {
        StartBriefing(mApi->alliedBossScripts.begin()->first);
        if (BriefingBoss()) ctx.camera.yaw += kPi;   // Igor sits behind the front wall in the usual view: seen from the other side
    }

    // 2. the chapter's own rules (the objective, the chapter's losing conditions ...) run for the whole game
    if (const std::string world = ini.Get("conquest", "world"); !world.empty())
        mWorldScript = mRuntime->Start(world, 0, {});

    // 3. the boss's chain of jobs
    const std::string graph = ini.Get("conquest", "bossgraph");
    if (!graph.empty() && ToLower(graph) != "none" && mGraph.Load(graph)) {
        mNextJob = mGraph.First();
        // StartJob = Mission3_3: begin the chain later (tests, mods)
        if (const std::string start = ini.Get("conquest", "startjob"); !start.empty()) {
            if (const BossJob* job = mGraph.Find(start)) mNextJob = job;
            else LogError("conquest: StartJob %s is not in the boss graph", start.c_str());
        }
    }
    mJobTimer = kFirstJobDelay;
    if (restore) {
        // the job that was running starts again from its offer (the scripts' world-state tags keep
        // rewards and splash screens from coming twice - the original restarts them the same way)
        mGraph.Restore(SaveValue(*restore, "conquest", "graphlocks"), SaveValue(*restore, "conquest", "graphinjections"));
        const std::string job = SaveValue(*restore, "conquest", "job"), next = SaveValue(*restore, "conquest", "nextjob");
        mNextJob = !job.empty() ? mGraph.Find(job) : !next.empty() ? mGraph.Find(next) : nullptr;
        mRestartingJob = !job.empty() && mNextJob;
        if (job.empty() && next.empty()) mNextJob = nullptr;   // the chain was over (or the next is still to choose)
        for (const std::string& id : SplitList(SaveValue(*restore, "conquest", "jobpath"), ','))
            if (!Trim(id).empty()) mJobPath.push_back(Trim(id));
        for (const std::string& id : SplitList(SaveValue(*restore, "conquest", "jobsplayed"), ','))
            if (!Trim(id).empty()) mJobsPlayed.insert(Trim(id));
        mChooseNext = !mNextJob && SaveValue(*restore, "conquest", "choosenext") == "1";
    }
    return true;
}

bool ConquestMode::CanSave(std::string& reason) const {
    if (Modal()) {
        reason = "Answer the telephone first.";
        return false;
    }
    return TacticalMode::CanSave(reason);
}

void ConquestMode::WriteSave(SaveWriter& out) {
    TacticalMode::WriteSave(out);
    auto join = [](const auto& ids) {
        std::string text;
        for (const auto& id : ids) {
            if (!text.empty()) text += ",";
            if constexpr (std::is_arithmetic_v<std::decay_t<decltype(id)>>) text += std::to_string(id);
            else text += id;
        }
        return text;
    };
    out.Section("Conquest");
    out.Set("Job", mJob && mJobHandle ? mJob->id : std::string());
    out.Set("NextJob", mNextJob ? mNextJob->id : std::string());
    out.Set("JobPath", join(mJobPath));
    out.Set("JobsPlayed", join(mJobsPlayed));
    out.Set("GraphLocks", mGraph.SavedLocks());             // mission.lockedge / unlockedge
    out.Set("GraphInjections", mGraph.SavedInjections());   // mission.injectnode
    out.Set("ChooseNext", mChooseNext && !mNextJob ? 1 : 0);
    out.Set("GameTime", mGameTime);
    out.Set("Description", mDescription);
    out.Set("Tags", join(mApi->worldStateTags));
    {   // fw.addspkey values and family.setalliedbossscript (milestone 12)
        std::string keys, allied;
        for (const auto& [key, value] : mApi->spKeys) keys += (keys.empty() ? "" : ";") + key + "=" + value;
        for (const auto& [family, script] : mApi->alliedBossScripts) allied += (allied.empty() ? "" : ";") + std::to_string(family) + "=" + script;
        out.Set("SpKeys", keys);
        out.Set("AlliedBossScripts", allied);
        if (mBriefing.family >= 0) out.Set("Briefing", mBriefing.family);
    }
    out.Set("Contracts", join(mContracts));
    out.Set("Markers", join(mBuildingMarkers));
    out.Set("CheckOtherFamilies", mApi->checkOtherFamilies);
    out.Set("CheckSafehouseLost", mApi->checkSafehouseLost);
    if (mSkirmish) {   // the Hall of Fame's statistics so far (10.5)
        out.Set("Statistics", join(mRecord.stats));
        out.Set("DeathSeconds", mRecord.deathSeconds);
        out.Set("FirstFamilyLost", mFirstFamilyLost);
        std::string units;
        for (const auto& [id, kills] : mUnitKills) units += (units.empty() ? "" : ",") + std::to_string(id) + ":" + std::to_string(kills);
        out.Set("UnitKills", units);
        out.Set("OwnedBusinesses", join(mOwnedBusinesses));
    }
    for (const AiFamily& ai : mAi)
        if (ai.hasSpouse) ai.dynasty->Write(out, "AiDynasty" + std::to_string(ai.id));
    for (ScriptFamily& f : mFamilies) {
        out.Section("ConquestFamily" + std::to_string(f.id));
        out.Set("Name", f.F().name);
        out.Set("Capo", f.F().capo);
        out.Set("Boss", f.F().bossId);
        out.Set("NpcBoss", f.F().bossIsNpc);
        out.Set("BossMode", BossModeName(f.F().bossMode));
        out.Set("Kills", f.F().kills);
        out.Set("Spouse", f.F().spouse);
        out.Set("Members", join(f.F().members));
        out.Set("Group", join(f.F().group));
        out.Set("Caposottos", join(f.F().caposottos));
        out.Set("Lost", f.lost);
        out.Set("JobPaid", f.jobPaid);
        out.Set("HadSafehouse", f.hadSafehouse);
        out.Set("SafehouseLostAt", f.safehouseLostAt);
        out.Set("JobAmmoPaid", join(f.jobAmmoPaid));
        out.Set("Won", f.won);
        if (f.F().ai) {   // your money and ammunition are saved with [Family]
            out.Set("Money", f.F().money);
            out.Set("Ammo", join(f.F().ammo));
            out.Set("Goods", join(f.F().goods));
        }
    }
}

void ConquestMode::RestoreConquest(const IniFile& save) {
    auto ids = [](const std::string& text) {
        std::vector<int> out;
        for (const std::string& part : SplitList(text)) out.push_back(std::atoi(part.c_str()));
        return out;
    };
    mGameTime = save.GetFloat("conquest", "gametime", 0);
    mDescription = SaveValue(save, "conquest", "description");
    for (const std::string& tag : SplitList(SaveValue(save, "conquest", "tags"))) mApi->worldStateTags.insert(tag);
    for (const std::string& pair : SplitList(SaveValue(save, "conquest", "spkeys"), ';'))
        if (const size_t eq = pair.find('='); eq != std::string::npos) mApi->spKeys[pair.substr(0, eq)] = pair.substr(eq + 1);
    for (const std::string& pair : SplitList(SaveValue(save, "conquest", "alliedbossscripts"), ';'))
        if (const size_t eq = pair.find('='); eq != std::string::npos)
            mApi->alliedBossScripts[std::atoi(pair.substr(0, eq).c_str())] = pair.substr(eq + 1);
    for (int id : ids(save.Get("conquest", "contracts"))) {
        mContracts.insert(id);
        mApi->contracts.insert(id);
    }
    for (int id : ids(save.Get("conquest", "markers"))) mBuildingMarkers.insert(id);
    mApi->checkOtherFamilies = save.GetInt("conquest", "checkotherfamilies", 1) != 0;
    mApi->checkSafehouseLost = save.GetInt("conquest", "checksafehouselost", 1) != 0;
    const std::vector<int> statistics = ids(save.Get("conquest", "statistics"));
    for (size_t i = 0; i < statistics.size() && i < mRecord.stats.size(); ++i) mRecord.stats[i] = statistics[i];
    mRecord.deathSeconds = save.GetInt("conquest", "deathseconds", 0);
    mFirstFamilyLost = save.GetInt("conquest", "firstfamilylost", -1);
    for (const std::string& entry : SplitList(save.Get("conquest", "unitkills"))) {
        const size_t colon = entry.find(':');
        if (colon != std::string::npos) mUnitKills[std::atoi(entry.c_str())] = std::atoi(entry.c_str() + colon + 1);
    }
    for (int id : ids(save.Get("conquest", "ownedbusinesses"))) mOwnedBusinesses.insert(id);
    for (AiFamily& ai : mAi)
        if (save.Find("aidynasty" + std::to_string(ai.id))) {
            ai.dynasty->Read(save, "AiDynasty" + std::to_string(ai.id));
            ai.hasSpouse = ai.dynasty->SpouseId() != 0;
        }
    for (ScriptFamily& f : mFamilies) {
        const std::string s = "conquestfamily" + std::to_string(f.id);
        f.F().name = SaveValue(save, s, "name", f.F().name);
        f.F().capo = save.GetInt(s, "capo", 0);
        f.F().bossId = save.GetInt(s, "boss", 0);
        f.F().bossIsNpc = save.GetInt(s, "npcboss", 0) != 0;
        f.F().bossMode = ParseBossMode(SaveValue(save, s, "bossmode", "ALL"));
        f.F().kills = save.GetInt(s, "kills", 0);
        f.F().spouse = save.GetInt(s, "spouse", 0);
        f.F().members = ids(save.Get(s, "members"));
        f.F().group = ids(save.Get(s, "group"));
        const std::vector<int> leaders = ids(save.Get(s, "caposottos"));
        f.F().caposottos = {};
        for (size_t i = 0; i < leaders.size() && i < f.F().caposottos.size(); ++i) f.F().caposottos[i] = leaders[i];
        f.lost = save.GetInt(s, "lost", 0) != 0;
        f.won = save.GetInt(s, "won", 0) != 0;
        // what the running job had paid: the restarted job's payments use it up instead of paying again
        f.hadSafehouse = save.GetInt(s, "hadsafehouse", 0) != 0;
        f.safehouseLostAt = save.GetFloat(s, "safehouselostat", -1);
        f.jobPaid = 0;
        f.replayCredit = save.GetInt(s, "jobpaid", 0);
        const std::vector<int> ammoPaid = ids(save.Get(s, "jobammopaid"));
        for (size_t i = 0; i < ammoPaid.size() && i < f.replayAmmoCredit.size(); ++i) f.replayAmmoCredit[i] = ammoPaid[i];
        if (f.F().ai) {
            f.F().money = save.GetInt(s, "money", 0);
            const std::vector<int> ammo = ids(save.Get(s, "ammo"));
            for (size_t i = 0; i < ammo.size() && i < f.F().ammo.size(); ++i) f.F().ammo[i] = ammo[i];
            const std::vector<int> stock = ids(save.Get(s, "goods"));
            for (size_t i = 0; i < stock.size() && i < f.F().goods.size(); ++i) f.F().goods[i] = stock[i];
        }
    }
}

void ConquestMode::Update(GameContext& ctx, float dt) {
    mContext = &ctx;
    mRealTime += dt;
    TacticalMode::Update(ctx, dt);
    QueueMarkers(ctx);
    UpdateWinLose();
    UpdateShake(ctx);
    if (Modal()) {
        if (mTestRun && mRealTime - mModalOpened > kTestAnswerSeconds) AnswerForTest();
        return;
    }
    if (DialogOpen() || Paused()) return;   // the store manager / shop / hire dialog: the families and scripts wait (P.4); P too
    mGameTime += dt;
    probe::Mark("conquest");
    mRuntime->Update();
    probe::Mark("lua");
    UpdateAiFamilies(dt);
    probe::Mark("ai families");
    UpdateWinningCriteria();
    UpdateSandbox();
    UpdateStatistics();
    StopJobsWithoutBoss();
    UpdateJobs(dt);
    AdoptPlayerUnits(ctx);
    UpdateAlliedTalk();
    probe::Mark("jobs");
    if (UnderBoss()) {
        UpdateBossTalk();
    } else {
        // the boss's telephone: it rings while somebody waits for you (not with the receiver off)
        if (mReceiverOff && !TelephoneView()) mReceiverOff = false;
        if (!mCalls.empty() && !mReceiverOff && mRealTime - mLastRing > kRingInterval) {
            mLastRing = mRealTime;
            GetAudio().PlaySound(kRingSound, 0.6f);
        }
        if (mDeclined.active && mRealTime - mDeclinedAt > kCallBackSeconds) {   // he calls back
            mCalls.push_back(mDeclined);
            mDeclined = Call{};
        }
        // you called him: his answer comes straight to the receiver
        if (!mCalls.empty() && mRealTime - mCalledAt < 3.f) OpenCall();
    }
    if (mTestRun) TestAutopilot();
}

bool ConquestMode::HandleEvent(GameContext& ctx, const SDL_Event& e) {
    if (Modal()) {
        // the dialog's buttons are drawn (and clicked) in DrawHud; keep the world from the clicks
        const bool mouse = e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP;
        if (e.type == SDL_KEYDOWN && (e.key.keysym.sym == SDLK_RETURN || e.key.keysym.sym == SDLK_SPACE)) {
            if (mEnd.active) ctx.returnToMenu();
            else CloseCall(mOpenCall.withOk);   // Enter accepts an offer
            return true;
        }
        return mouse ? false : false;
    }
    return TacticalMode::HandleEvent(ctx, e);
}

void ConquestMode::DrawHud(GameContext& ctx) {
    mContext = &ctx;
    TacticalMode::DrawHud(ctx);   // with the boss corner and the messages (FillHud)
    DrawTimer(ctx);
    DrawSandboxGoals(ctx);
    DrawWinLose(ctx);
    if (mSplash.active || mEnd.active) DrawSplash(ctx);
    else if (mOpenCall.active) DrawCall(ctx);
}

std::string ConquestMode::HelpLine() const {
    if (mEnd.active) return "Click to return to the menu";
    if (Modal()) return "Click a button to answer";
    return (UnderBoss() ? "Right click " + mBossName + " to talk to him" : std::string("Click the telephone to answer")) +
           "  -  " + TacticalMode::HelpLine();
}

void ConquestMode::HostMessage(int family, const std::string& text) {
    if (family > 0 || text.empty()) return;   // other families' messages are not for you
    mMessages.push_back({text, mRealTime});
    if (mMessages.size() > 4) mMessages.pop_front();
    NoteAlertText(text);   // T.8: it may name an alert
}

void ConquestMode::HostBossDialog(int family, const std::string& text, bool withOk) {
    if (family != 0) return;
    mCalls.push_back({true, text, withOk});
    LogInfo("conquest: %s calls: %.60s...", mBossName.c_str(), text.c_str());
}

void ConquestMode::HostDescription(int family, const std::string& text) {
    if (family != 0) return;
    if (mBriefing.family >= 0) {   // the first objective waits for your talk with the allied boss; the next means
                                   // that things went on without him
        if (mBriefing.objective.empty() || mBriefing.objective == Trim(text)) {
            mBriefing.objective = Trim(text);
            return;
        }
        mBriefing = Briefing{};
    }
    if (Trim(text) == mDescription) return;
    auto withoutClock = [](const std::string& t) { return t.substr(0, t.find(" [")); };
    if (withoutClock(Trim(text)) != withoutClock(mDescription)) LogInfo("conquest: objective \"%s\"", Trim(text).c_str());
    mDescription = Trim(text);
    if (mTestRun) {   // the autopilot remembers a request to report, even when the next line replaces it at once
        const std::string english = ToLower(GetLocalization().English(mDescription.substr(0, mDescription.find(" ["))));
        if (english.find("talk to") != std::string::npos) mTestTalkWanted = true;
        else if (english.find("kill") != std::string::npos) mTestTalkWanted = false;
    }
}

void ConquestMode::HostSplash(const std::string& image, const std::string& text, const std::string& music, const std::string& headline) {
    mSplash = {true, image, text, headline};
    mModalOpened = mRealTime;
    LogInfo("conquest: splash \"%s\" (%s) at %.0f s", headline.c_str(), image.c_str(), mGameTime);
    if (!music.empty()) GetAudio().PlayMusic(music);
}

void ConquestMode::HostAutosave(const std::string& title) {
    // fw.autosave: the original saves at the scripts' milestones (after important jobs)
    LogInfo("conquest: autosave '%s'", title.c_str());
    if (mContext && mContext->requestSave && !mTestRun) mContext->requestSave("autosave");
}

void ConquestMode::HostBuildingMarker(int family, int building, bool on) {
    if (family != 0) return;
    if (on) mBuildingMarkers.insert(building);
    else mBuildingMarkers.erase(building);
}

void ConquestMode::HostContract(int unit, bool on) {
    if (on) mContracts.insert(unit);
    else mContracts.erase(unit);
}

void ConquestMode::HostLevelEnd(bool won, const std::string& reason) {
    if (mEnd.active) return;
    LogInfo("conquest: chapter %s after %.0f s (%s)", won ? "won" : "lost", mGameTime, reason.c_str());
    if (mSkirmish) {
        // a skirmish ends like gangland.exe's (0x4f7370 -> 0x4827c0): the win / lose window over the game, which goes
        // on; the Hall of Fame counts the game when you leave it
        if (mWinLose.shown) return;
        ScriptFamily& you = mFamilies.front();
        if (!you.won && !you.lost) (won ? you.won : you.lost) = true;   // a script ended the game
        mWinLose = {true, true, won, reason, mRealTime, 0};
        return;
    }
    mEnd = {true, won, reason};
    mModalOpened = mRealTime;
    if (mContext && mContext->reportResult) mContext->reportResult(won);
}

void ConquestMode::HostStartScript(const std::string& path, int family, const std::vector<std::string>& args) {
    mRuntime->Start(path, family, args);
}

void ConquestMode::HostLookAt(float x, float y) {
    if (mContext) mContext->camera.target = Vec3(x, 0, y);
}

void ConquestMode::HostTimer(bool on, float milliseconds, bool countUp) {
    mTimer = {on, milliseconds / 1000.f, countUp, mGameTime};
}

void ConquestMode::HostSelect(int unit) {
    if (Agent* a = mWorld.FindAgent(unit); a && a->alive && a->team == Team::Player) a->selected = true;
}

void ConquestMode::HostJobEnded(int family) {
    if (family == 0) mJobEnded = true;
}

void ConquestMode::HostLockEdge(int family, const std::string& edge, bool locked) {
    // only your family has a boss graph in Reborn (the original: every family's MissionManager, 0x5806f0)
    if (family != 0) return;
    if (mGraph.SetLocked(edge, locked)) LogInfo("conquest: boss graph edge '%s' %s", edge.c_str(), locked ? "locked" : "unlocked");
    else LogWarn("conquest: mission.%s: no edge '%s' in the boss graph", locked ? "lockedge" : "unlockedge", edge.c_str());
}

void ConquestMode::HostInjectJob(int family, const std::string& script, const std::string& guard,
                                 const std::string& arguments, float weight) {
    // 0x5a2dc0: from the current node - the job running or the last one played; none yet: "Current node is NULL"
    if (family != 0) return;
    if (mJobPath.empty() || !mGraph.Inject(mJobPath.back(), script, guard, arguments, weight))
        LogWarn("conquest: mission.injectnode: no current job - %s not injected", script.c_str());
}

void ConquestMode::HostSetSpouse(int family, int unit) {
    Agent* a = mWorld.FindAgent(unit);
    if (!a) return;
    if (AiFamily* ai = FindAi(family)) {   // a rival capo's wife (milestone 9.5)
        ai->dynasty->SetSpouse(*a, true, family);
        ai->hasSpouse = true;
        LogInfo("AI family %d: the capo's wife is %s", family, a->type->Id().c_str());
        return;
    }
    if (family != 0) return;
    if (!mDynastyStarted) SetFeature(*mContext, "dynasty", true);   // the scripts give you a wife
    mDynasty.SetSpouse(*a, true, 0);
}

int ConquestMode::HostGetSpouse(int family, bool& married) {
    married = false;
    if (AiFamily* ai = FindAi(family)) {
        const Agent* a = mWorld.FindAgent(ai->dynasty->SpouseId());
        married = ai->dynasty->Married();
        return a && a->alive ? a->id : 0;
    }
    if (family != 0 || !mDynastyStarted) return 0;
    const Agent* a = mWorld.FindAgent(mDynasty.SpouseId());
    if (!a || !a->alive) return 0;
    married = mDynasty.Married();
    return a->id;
}

std::vector<int> ConquestMode::HostCapoChildren(int family) {
    std::vector<int> ids;
    if (family == 0 && mDynastyStarted)
        for (const Dynasty::Child& c : mDynasty.Children()) ids.push_back(c.id);
    if (AiFamily* ai = FindAi(family))
        for (const Dynasty::Child& c : ai->dynasty->Children()) ids.push_back(c.id);
    return ids;
}

std::string ConquestMode::FamilyDisplayName(const ScriptFamily& f) {
    if (const Agent* boss = mWorld.FindAgent(f.F().bossId ? f.F().bossId : f.F().capo)) return boss->name;
    return f.F().name;
}

void ConquestMode::UpdateLeaders(GameContext& ctx) {
    TacticalMode::UpdateLeaders(ctx);
    for (ScriptFamily& f : mFamilies)
        if (f.id != 0 && !f.lost) f.F().capo = leaders::Update(f.F(), mWorld, f.F().capo, f.F().members);
}

void ConquestMode::ApplyCarriedFamily(GameContext& ctx) {
    // milestone 12: the wife and grown children of the chapter before ([Carried], App::ChapterScenario)
    const IniFile& ini = ctx.scenario.ini;
    const std::string spouse = ToUpper(Trim(ini.Get("carried", "spouse")));
    const std::vector<std::string> children = SplitList(ini.Get("carried", "children"));
    if (spouse.empty() && children.empty()) return;
    Agent* capo = mWorld.FindAgent(mFamilies.front().F().capo);
    if (!capo) return;
    Vec3 home = capo->position;
    if (Economy* economy = ActiveEconomy())
        for (const Business& b : economy->Businesses())
            if (b.kind == BusinessKind::Safehouse && b.owner == 0) home = b.entrance;
    bool married = false;
    if (!spouse.empty() && HostGetSpouse(0, married) == 0)   // the chapter's own setup gives none
        if (Agent* wife = mWorld.Spawn(spouse, Team::Civilian, mWorld.Nav().RandomWalkable(mRandom, home, 2.f), 0)) {
            HostSetSpouse(0, wife->id);
            LogInfo("conquest: your wife %s came along", spouse.c_str());
        }
    for (const std::string& entry : children) {
        const size_t colon = entry.find(':');
        const std::string type = ToUpper(Trim(entry.substr(0, colon)));
        Agent* son = mWorld.Spawn(type, Team::Player, mWorld.Nav().RandomWalkable(mRandom, capo->position, 3.f), capo->yaw);
        if (!son) continue;
        son->family = 0;
        if (colon != std::string::npos) mWorld.AddXp(*son, (float)std::atoi(entry.substr(colon + 1).c_str()));
        mFamily.members.push_back(son->id);
        mFamily.group.push_back(son->id);
        mPlayerIds.push_back(son->id);
        LogInfo("conquest: your %s came along (%d XP)", type.c_str(), son->xp);
    }
}

int ConquestMode::HostActivateVehicle(const std::string& type, float yaw, float x, float z, int family) {
    if (!mContext) return 0;
    Car* car = mWorld.SpawnCar(type, Vec3(x, 0, z), yaw, false, mContext->renderer.Models());
    if (!car) {
        LogWarn("original script: no vehicle type %s", type.c_str());
        return 0;
    }
    car->parked = true;
    car->family = family;
    LogInfo("conquest: a %s for family %d at %.0f, %.0f", type.c_str(), family, x, z);
    return car->id;
}

int ConquestMode::HostCapoStartXp(int family) {
    // [Family] CapoXp: the campaign gives the hero what he learnt in the chapters before
    return family == 0 && mContext ? std::max(0, mContext->scenario.ini.GetInt("family", "capoxp", 0)) : 0;
}

leaders::Count ConquestMode::HostLeaders(int family) {
    for (ScriptFamily& f : mFamilies) {
        if (f.id != family) continue;
        if (family != 0) return leaders::Tally(f.F(), mWorld, f.F().capo, f.F().group);
        // yours: the gang and whoever the scripts added to it this frame
        std::vector<int> group = mPlayerIds;
        for (int id : f.F().group)
            if (std::find(group.begin(), group.end(), id) == group.end()) group.push_back(id);
        return leaders::Tally(f.F(), mWorld, f.F().capo, group);
    }
    return {};
}

void ConquestMode::AdoptPlayerUnits(GameContext& ctx) {
    // men you hired are members of your family for the scripts (family.getmembers ...)
    ScriptFamily& you = mFamilies.front();
    for (Agent& a : mWorld.Agents())
        if (a.alive && a.family < 0 && a.team == Team::Player) {
            a.family = 0;
            you.F().members.push_back(a.id);
            if (mGameTime > 0) ++mRecord.stats[hof::kRecruited];   // hired during the game (FamilyMembersRecruited)
        }
    bool first = mPlayerIds.empty();
    for (const Agent& a : mWorld.Agents())
        if (a.alive && a.family == 0 && a.team == Team::Player &&
            std::find(mPlayerIds.begin(), mPlayerIds.end(), a.id) == mPlayerIds.end()) {
            mPlayerIds.push_back(a.id);
            if (first) {
                ctx.camera.LookAtMan(a.position);
                first = false;
            }
        }
}

REBORN_REGISTER_GAME_MODE("conquest", ConquestMode);

}  // namespace reborn
