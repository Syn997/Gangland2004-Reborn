// =====================================================================================================
//  modes/conquest_mode.cpp - Type = conquest: an ORIGINAL chapter, run by the original Lua scripts
// =====================================================================================================
//  Everything of the movement mode (tactical_mode.h) plus the original game's own scripts
//  (script/original_runtime.h):
//
//      [Conquest]
//      MapSetup   = data/maps/conquest/little_italy/con1/_mapsetup.lua   places the families (run once)
//      BossGraph  = data/maps/conquest/little_italy/con1/_bossgraph.ini  the boss's jobs (game/boss_graph.h)
//      World      = data/maps/conquest/little_italy/con1/world.lua      the chapter's rules (runs all game)
//      AIFamilies = 1                                                  rival families besides yours
//      Boss       = Vincenzo                                           name on the phone
//      Portrait   = data/user_interface/telephoneview/vincenzo.png
//      StartJob   = Mission3_3                                         optional: begin the chain at this job
//
//  Talking to the boss (gangland.exe: the phone FUN_00480570, the missions' LuaMission 0x673d58):
//    * Under a boss (boss mode ALL / PARTIAL) there are no phone calls - "Only Vincenzo can use the phone!!".
//      When he has something to say ("I need to talk to you."), he is marked; walk your capo up to him and
//      his dialog opens: a job offer has "I'M ON IT!" (the job starts) and "LATER". Coming back to him while a
//      job runs is the report (the scripts answer "Talk to Vincenzo" this way).
//    * Once you are the boss (NOBOSS) the telephone works - with a leader in office (in your safehouse),
//      otherwise "You need a leader in office to answer the phone!". The boss's job chain ends then
//      (the MissionManager stops the missions in boss modes NOBOSS and WAR, FUN_00580360).
//  The job's short description is shown at the top left; its targets get markers.
// =====================================================================================================
#include "modes/tactical_mode.h"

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

namespace {
const char* const kPhoneIcons[] = {"data/user_interface/telephoneview/phone_00.dds",
                                   "data/user_interface/telephoneview/phone_01.dds",
                                   "data/user_interface/telephoneview/phone_02.dds"};
const char* const kPhoneOff = "data/user_interface/telephoneview/phoneoff.dds";
const char* const kPhoneDialog = "data/user_interface/telephoneview/dialogbackgroundnew.png";
const char* const kPhoneButton = "data/user_interface/telephoneview/buttonnew.png";
const char* const kRingSound = "data/sound/fx/telephone_ring.wav";
const char* const kAnswerSound = "data/sound/fx/phone_answer.wav";
const char* const kMarkerModel = "data/models/general/cursor/cursor_move.mmo";
const char* const kWinBanner = "data/user_interface/winlose/winlarge.png";
const char* const kLoseBanner = "data/user_interface/winlose/loselarge.png";
constexpr float kFirstJobDelay = 4.f;      // seconds after the start until the boss calls
constexpr float kNextJobDelay = 8.f;       // ... and between jobs
constexpr float kGuardRetry = 20.f;        // a job that cannot be played now is tried again later
constexpr float kRingInterval = 2.5f;
constexpr float kTestAnswerSeconds = 2.f;  // automated runs answer the phone by themselves
constexpr float kCallBackSeconds = 60.f;   // a job offer put off with LATER rings again
constexpr int kCrewPerCapo = 8;              // men a capo can lead (FUN_004f4a80: list size > 7 refused)
constexpr float kSafehouseGraceSeconds = 300.f;   // without a safehouse for 5 minutes: lost (FUN_004f6560)
constexpr float kTalkDistance = 4.f;       // the capo this close to the boss talks to him (Reborn; the original's
                                           // interactions use squared distance 16)
constexpr float kLeaveDistance = 7.f;      // ... and has to walk this far away before the next report
}  // namespace

class ConquestMode : public TacticalMode, public OriginalHost {
public:
    bool Start(GameContext& ctx) override {
        mContext = &ctx;
        if (!TacticalMode::Start(ctx)) return false;
        if (!ActiveEconomy()) SetFeature(ctx, "economy", true);   // the scripts deal with businesses
        mTestRun = ctx.automatedTest;
        const IniFile& ini = ctx.scenario.ini;

        const IniFile* restore = ctx.restore;   // a saved game: no map setup, everything comes from the save

        // the families: yours (its money and ammunition are the HUD's) and the AI rivals
        ScriptFamily you;
        you.id = 0;
        you.name = mFamily.name;
        you.money = &mFamily.money;
        you.ammo = &mFamily.ammo;
        if (!restore) {
            mFamily.money = 0;   // the map setup gives the start money (family.addmoney)
            mFamily.ammo = {};
        }
        mFamilies.push_back(you);
        const int rivals = std::clamp(ini.GetInt("conquest", "aifamilies", 1), 0, 7);
        for (int i = 1; i <= rivals; ++i) {
            ScriptFamily ai;
            ai.id = i;
            ai.ai = true;
            ai.name = "Family " + std::to_string(i);
            mFamilies.push_back(ai);
        }
        mBossName = ini.Get("conquest", "boss", "The boss");
        mPortrait = ini.Get("conquest", "portrait", "data/user_interface/telephoneview/vincenzo.png");

        mApi = std::make_unique<OriginalApi>(*this);
        mRuntime = std::make_unique<OriginalRuntime>(*mApi);
        auto previous = mWorld.onDeath;
        mWorld.onDeath = [this, previous](Agent& victim, Agent* killer) {
            if (previous) previous(victim, killer);
            FamilyRulesOnDeath(victim, killer);
        };
        auto previousHit = mWorld.onHit;
        mWorld.onHit = [this, previousHit](Agent& victim, Agent& attacker) {
            if (previousHit) previousHit(victim, attacker);
            FamilyRulesOnHit(victim, attacker);
        };

        // 1. the map setup places the families, their bosses, soldiers and businesses
        const std::string setup = ini.Get("conquest", "mapsetup");
        if (restore) RestoreConquest(*restore);
        else if (!setup.empty()) mRuntime->RunNow(setup, 0, {}, 10);
        AdoptPlayerUnits(ctx);
        for (const ScriptFamily& f : mFamilies) {
            mEconomy.SetFamilyName(f.id, f.id == 0 ? f.name : FamilyDisplayName(f));
            LogInfo("conquest: family %d %s capo %d boss %d, %zu members, $%d", f.id, f.ai ? "(AI)" : "(you)", f.capo,
                    f.boss, f.members.size(), const_cast<ScriptFamily&>(f).Money());
            std::string types;
            for (int id : f.members)
                if (const Agent* a = mWorld.FindAgent(id)) types += " " + a->type->Id();
            LogInfo("conquest:   members:%s", types.c_str());
        }

        // 2. the chapter's own rules (objective, "Vincenzo must survive!" ...) run for the whole game
        if (const std::string world = ini.Get("conquest", "world"); !world.empty())
            mWorldScript = mRuntime->Start(world, 0, {});

        // 3. the boss's chain of jobs
        const std::string graph = ini.Get("conquest", "bossgraph");
        if (!graph.empty() && mGraph.Load(graph)) {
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
            const std::string job = SaveValue(*restore, "conquest", "job"), next = SaveValue(*restore, "conquest", "nextjob");
            mNextJob = !job.empty() ? mGraph.Find(job) : !next.empty() ? mGraph.Find(next) : nullptr;
            mRestartingJob = !job.empty() && mNextJob;
            if (job.empty() && next.empty()) mNextJob = nullptr;   // the chain was over
        }
        return true;
    }

    // ======================================================================================== saving

    bool CanSave(std::string& reason) const override {
        if (Modal()) {
            reason = "Answer the telephone first.";
            return false;
        }
        return TacticalMode::CanSave(reason);
    }

    std::string SaveTitle() const override { return mDescription.empty() ? mBossName + "'s family" : mDescription; }
    float PlayTime() const override { return mGameTime; }

    void WriteSave(SaveWriter& out) override {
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
        out.Set("GameTime", mGameTime);
        out.Set("Description", mDescription);
        out.Set("Tags", join(mApi->worldStateTags));
        out.Set("Contracts", join(mContracts));
        out.Set("Markers", join(mBuildingMarkers));
        out.Set("CheckOtherFamilies", mApi->checkOtherFamilies);
        out.Set("CheckSafehouseLost", mApi->checkSafehouseLost);
        for (ScriptFamily& f : mFamilies) {
            out.Section("ConquestFamily" + std::to_string(f.id));
            out.Set("Name", f.name);
            out.Set("Capo", f.capo);
            out.Set("Boss", f.boss);
            out.Set("NpcBoss", f.npcBossControlled);
            out.Set("BossMode", f.bossMode);
            out.Set("Kills", f.kills);
            out.Set("Spouse", f.spouse);
            out.Set("Members", join(f.members));
            out.Set("Lost", f.lost);
            out.Set("JobPaid", f.jobPaid);
            out.Set("HadSafehouse", f.hadSafehouse);
            out.Set("SafehouseLostAt", f.safehouseLostAt);
            out.Set("JobAmmoPaid", join(f.jobAmmoPaid));
            out.Set("Won", f.won);
            if (f.ai) {   // your money and ammunition are saved with [Family]
                out.Set("Money", f.ownMoney);
                out.Set("Ammo", join(f.ownAmmo));
            }
        }
    }

    void RestoreConquest(const IniFile& save) {
        auto ids = [](const std::string& text) {
            std::vector<int> out;
            for (const std::string& part : SplitList(text)) out.push_back(std::atoi(part.c_str()));
            return out;
        };
        mGameTime = save.GetFloat("conquest", "gametime", 0);
        mDescription = SaveValue(save, "conquest", "description");
        for (const std::string& tag : SplitList(SaveValue(save, "conquest", "tags"))) mApi->worldStateTags.insert(tag);
        for (int id : ids(save.Get("conquest", "contracts"))) {
            mContracts.insert(id);
            mApi->contracts.insert(id);
        }
        for (int id : ids(save.Get("conquest", "markers"))) mBuildingMarkers.insert(id);
        mApi->checkOtherFamilies = save.GetInt("conquest", "checkotherfamilies", 1) != 0;
        mApi->checkSafehouseLost = save.GetInt("conquest", "checksafehouselost", 1) != 0;
        for (ScriptFamily& f : mFamilies) {
            const std::string s = "conquestfamily" + std::to_string(f.id);
            f.name = SaveValue(save, s, "name", f.name);
            f.capo = save.GetInt(s, "capo", 0);
            f.boss = save.GetInt(s, "boss", 0);
            f.npcBossControlled = save.GetInt(s, "npcboss", 0) != 0;
            f.bossMode = SaveValue(save, s, "bossmode", "ALL");
            f.kills = save.GetInt(s, "kills", 0);
            f.spouse = save.GetInt(s, "spouse", 0);
            f.members = ids(save.Get(s, "members"));
            f.lost = save.GetInt(s, "lost", 0) != 0;
            f.won = save.GetInt(s, "won", 0) != 0;
            // what the running job had paid: the restarted job's payments use it up instead of paying again
            f.hadSafehouse = save.GetInt(s, "hadsafehouse", 0) != 0;
            f.safehouseLostAt = save.GetFloat(s, "safehouselostat", -1);
            f.jobPaid = 0;
            f.replayCredit = save.GetInt(s, "jobpaid", 0);
            const std::vector<int> ammoPaid = ids(save.Get(s, "jobammopaid"));
            for (size_t i = 0; i < ammoPaid.size() && i < f.replayAmmoCredit.size(); ++i) f.replayAmmoCredit[i] = ammoPaid[i];
            if (f.ai) {
                f.ownMoney = save.GetInt(s, "money", 0);
                const std::vector<int> ammo = ids(save.Get(s, "ammo"));
                for (size_t i = 0; i < ammo.size() && i < f.ownAmmo.size(); ++i) f.ownAmmo[i] = ammo[i];
            }
        }
    }

    void Update(GameContext& ctx, float dt) override {
        mContext = &ctx;
        mRealTime += dt;
        TacticalMode::Update(ctx, dt);
        QueueMarkers(ctx);
        if (Modal()) {
            if (mTestRun && mRealTime - mModalOpened > kTestAnswerSeconds) AnswerForTest();
            return;
        }
        mGameTime += dt;
        mRuntime->Update();
        mFamily.bossMode = ParseBossMode(mFamilies.front().bossMode);   // the scripts' setbossmode decides the income
        UpdateWinningCriteria();
        StopJobsWithoutBoss();
        UpdateJobs(dt);
        AdoptPlayerUnits(ctx);
        if (UnderBoss()) {
            UpdateBossTalk();
        } else {
            // the boss's telephone: it rings while somebody waits for you
            if (!mCalls.empty() && mRealTime - mLastRing > kRingInterval) {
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

    bool HandleEvent(GameContext& ctx, const SDL_Event& e) override {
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

    void DrawHud(GameContext& ctx) override {
        mContext = &ctx;
        TacticalMode::DrawHud(ctx);
        DrawDescription(ctx);
        DrawTimer(ctx);
        DrawMessages(ctx);
        DrawPhone(ctx);
        if (mSplash.active || mEnd.active) DrawSplash(ctx);
        else if (mOpenCall.active) DrawCall(ctx);
    }

    std::string HelpLine() const override {
        if (mEnd.active) return "Click to return to the menu";
        if (Modal()) return "Click a button to answer";
        return (UnderBoss() ? "Walk your capo up to " + mBossName + " to talk to him" : std::string("Click the telephone to answer")) +
               "  -  " + TacticalMode::HelpLine();
    }
    bool CameraControlsEnabled() const override { return !Modal(); }

    // ======================================================================================== OriginalHost

    World& HostWorld() override { return mWorld; }
    const Level& HostLevel() override { return mContext->level; }
    Economy* HostEconomy() override { return ActiveEconomy(); }
    float HostTime() const override { return mGameTime; }
    std::vector<ScriptFamily>& HostFamilies() override { return mFamilies; }

    void HostMessage(int family, const std::string& text) override {
        if (family > 0 || text.empty()) return;   // other families' messages are not for you
        mMessages.push_back({text, mRealTime});
        if (mMessages.size() > 4) mMessages.pop_front();
    }
    void HostBossDialog(int family, const std::string& text, bool withOk) override {
        if (family != 0) return;
        mCalls.push_back({true, text, withOk});
        LogInfo("conquest: %s calls: %.60s...", mBossName.c_str(), text.c_str());
    }
    void HostDescription(int family, const std::string& text) override {
        if (family != 0 || Trim(text) == mDescription) return;
        auto withoutClock = [](const std::string& t) { return t.substr(0, t.find(" [")); };
        if (withoutClock(Trim(text)) != withoutClock(mDescription)) LogInfo("conquest: objective \"%s\"", Trim(text).c_str());
        mDescription = Trim(text);
    }
    void HostSplash(const std::string& image, const std::string& text, const std::string& music,
                    const std::string& headline) override {
        mSplash = {true, image, text, headline};
        mModalOpened = mRealTime;
        if (!music.empty()) GetAudio().PlayMusic(music);
    }
    void HostSound(const std::string& path) override { GetAudio().PlaySound(path, 0.8f); }
    void HostAutosave(const std::string& title) override {
        // fw.autosave: the original saves at the scripts' milestones ("T-gun's got to die!")
        LogInfo("conquest: autosave '%s'", title.c_str());
        if (mContext && mContext->requestSave && !mTestRun) mContext->requestSave("autosave");
    }
    void HostBuildingMarker(int family, int building, bool on) override {
        if (family != 0) return;
        if (on) mBuildingMarkers.insert(building);
        else mBuildingMarkers.erase(building);
    }
    void HostContract(int unit, bool on) override {
        if (on) mContracts.insert(unit);
        else mContracts.erase(unit);
    }
    void HostLevelEnd(bool won, const std::string& reason) override {
        if (mEnd.active) return;
        LogInfo("conquest: chapter %s after %.0f s (%s)", won ? "won" : "lost", mGameTime, reason.c_str());
        mEnd = {true, won, reason};
        mModalOpened = mRealTime;
        if (mContext && mContext->reportResult) mContext->reportResult(won);
    }
    void HostStartScript(const std::string& path, int family, const std::vector<std::string>& args) override {
        mRuntime->Start(path, family, args);
    }
    void HostAlert(float x, float y) override { mAlerts.push_back({Vec3(x, 0, y), mRealTime}); }
    void HostLookAt(float x, float y) override {
        if (mContext) mContext->camera.target = Vec3(x, 0, y);
    }
    void HostShowMinimap(bool) override {}   // Reborn has no minimap yet (milestone 8)
    void HostTimer(bool on, float milliseconds, bool countUp) override {
        mTimer = {on, milliseconds / 1000.f, countUp, mGameTime};
    }
    void HostSelect(int unit) override {
        if (Agent* a = mWorld.FindAgent(unit); a && a->alive && a->team == Team::Player) a->selected = true;
    }
    void HostJobEnded(int family) override {
        if (family == 0) mJobEnded = true;
    }
    void HostSetSpouse(int family, int unit) override {
        Agent* a = mWorld.FindAgent(unit);
        if (family != 0 || !a) return;
        if (!mDynastyStarted) SetFeature(*mContext, "dynasty", true);   // the scripts give you a wife
        mDynasty.SetSpouse(*a, true, 0);
    }
    int HostGetSpouse(int family, bool& married) override {
        married = false;
        if (family != 0 || !mDynastyStarted) return 0;
        const Agent* a = mWorld.FindAgent(mDynasty.SpouseId());
        if (!a || !a->alive) return 0;
        married = mDynasty.Married();
        return a->id;
    }
    std::vector<int> HostCapoChildren(int family) override {
        std::vector<int> ids;
        if (family == 0 && mDynastyStarted)
            for (const Dynasty::Child& c : mDynasty.Children()) ids.push_back(c.id);
        return ids;
    }

protected:
    bool PlayerInputEnabled() const override { return !Modal(); }
    int CapoId() const override { return mFamilies.empty() ? TacticalMode::CapoId() : mFamilies.front().capo; }
    void Notice(const std::string& text) override { HostMessage(0, text); }
    float TimeScale() const override { return Modal() ? 0.f : 1.f; }

private:
    struct Call {
        bool active = false;
        std::string text;
        bool withOk = false;
    };
    struct Splash {
        bool active = false;
        std::string image, text, headline;
    };
    struct End {
        bool active = false;
        bool won = false;
        std::string reason;
    };
    struct Message {
        std::string text;
        float shownAt;
    };
    struct Alert {
        Vec3 position;
        float shownAt;
    };
    struct Timer {
        bool on = false;
        float seconds = 0;
        bool countUp = false;
        float startedAt = 0;
    };

    bool Modal() const { return mOpenCall.active || mSplash.active || mEnd.active; }

    std::string FamilyDisplayName(const ScriptFamily& f) {
        if (const Agent* boss = mWorld.FindAgent(f.boss ? f.boss : f.capo)) return boss->name;
        return f.name;
    }

    /// Units of your family that the scripts put in the capo's group become selectable gang members.
    void AdoptPlayerUnits(GameContext& ctx) {
        // men you hired are members of your family for the scripts (family.getmembers ...)
        ScriptFamily& you = mFamilies.front();
        for (Agent& a : mWorld.Agents())
            if (a.alive && a.family < 0 && a.team == Team::Player) {
                a.family = 0;
                you.members.push_back(a.id);
            }
        bool first = mPlayerIds.empty();
        for (const Agent& a : mWorld.Agents())
            if (a.alive && a.family == 0 && a.team == Team::Player &&
                std::find(mPlayerIds.begin(), mPlayerIds.end(), a.id) == mPlayerIds.end()) {
                mPlayerIds.push_back(a.id);
                if (first) {
                    ctx.camera.target = a.position;
                    first = false;
                }
            }
    }

    // ---------------------------------------------------------------------------------- family rules

    /// What the original engine keeps track of when someone dies (the scripts ask with getbossmode ...):
    ///  * kills count for the killer's family (family.getkillcount)
    ///  * a family whose boss died is in boss mode "noboss" (con1's world.lua: "Vincenzo must survive!")
    ///  * killing one of your own family's men who is not in your group is "war" against your boss
    ///  * Reborn rule (not yet verified in the original): your capo dead = the chapter is lost
    void FamilyRulesOnDeath(Agent& victim, Agent* killer) {
        const int victimFamily = Economy::FamilyOf(victim);
        if (victimFamily >= 0)
            LogInfo("conquest: %s (family %d) killed by %s (family %d)", victim.type->Id().c_str(), victimFamily,
                    killer ? killer->type->Id().c_str() : "-", killer ? Economy::FamilyOf(*killer) : -1);
        if (killer) {
            const int killerFamily = Economy::FamilyOf(*killer);
            for (ScriptFamily& f : mFamilies)
                if (f.id == killerFamily) ++f.kills;

        }
        for (ScriptFamily& f : mFamilies) {
            if (f.id != victimFamily) continue;
            if (f.boss == victim.id) BossDied(f);
            if (f.id == 0 && f.capo == victim.id) Say(victim.name + " is dead!");
        }
    }

    /// gangland.exe 0x4a7e00 / 0x4bfae3: hurting a man of your own family who is not in your group (the boss's
    /// household, his guards) is force against your boss: boss mode WAR (con1's world.lua loses 15 s later).
    void FamilyRulesOnHit(Agent& victim, Agent& attacker) {
        ScriptFamily& you = mFamilies.front();
        if (Economy::FamilyOf(attacker) != 0 || Economy::FamilyOf(victim) != 0 || victim.team == Team::Player) return;
        const BossMode mode = ParseBossMode(you.bossMode);
        if (mode == BossMode::NoBoss || mode == BossMode::War) return;
        you.bossMode = "WAR";
        LogInfo("conquest: you used force against your own family: war with your boss");
    }

    /// gangland.exe 0x4a7480 + Family::SetBossMode(NOBOSS) (0x4f70a0): the boss is dead. The family has no boss
    /// any more; for you that means "Vincenzo is dead! You are the Boss now!" (if your capo lives), and the
    /// boss's men join your group - each with a chance of 70% while your capo can lead more.
    void BossDied(ScriptFamily& f) {
        if (ParseBossMode(f.bossMode) == BossMode::NoBoss) return;
        f.bossMode = "NOBOSS";
        LogInfo("conquest: the boss of family %d is dead", f.id);
        if (f.id != 0) return;
        const Agent* capo = mWorld.FindAgent(f.capo);
        if (!capo || !capo->alive) return;
        Say(mBossName + " is dead! You are the Boss now!");
        int group = 0;
        for (int id : mPlayerIds)
            if (const Agent* a = mWorld.FindAgent(id); a && a->alive) ++group;
        for (int id : f.members) {
            Agent* a = mWorld.FindAgent(id);
            if (!a || !a->alive || a->team == Team::Player || ToUpper(a->type->Id()) == "NPCBOSS") continue;
            if (group >= kCrewPerCapo + 1 || !mRandom.Chance(0.7f)) continue;   // + 1: the capo himself
            a->team = Team::Player;
            a->stationary = false;
            mPlayerIds.push_back(a->id);
            ++group;
            LogInfo("conquest: %s joins your group", a->name.c_str());
        }
    }

    /// The original's World::UpdateWinningCriteria (gangland.exe 0x5bdf00), for every family still in the game:
    ///  * its capo is dead: "YOU DIED!" - the family has lost
    ///  * (winlose_checksafehouselost) it has had no safehouse for 5 minutes: "YOU LOST YOUR MAIN SAFEHOUSE!"
    ///    (the countdown starts with "You've lost your main safehouse!", taking one back stops it)
    ///  * (winlose_checkotherfamilies) it is the only family left: "ALL THE OTHER BOSSES DIED!" - it has won
    /// Alliances ("ALLIED VICTORY!") come with the family system (milestone 9).
    void UpdateWinningCriteria() {
        Economy* economy = ActiveEconomy();
        int inGame = 0;
        for (ScriptFamily& f : mFamilies) {
            if (f.lost || f.won) continue;
            const Agent* capo = mWorld.FindAgent(f.capo);
            if (f.capo && (!capo || !capo->alive)) {
                FamilyLost(f, "YOU DIED!");
                continue;
            }
            if (economy && mApi->checkSafehouseLost) {
                bool hasSafehouse = false;
                for (const Business& b : economy->Businesses())
                    if (b.kind == BusinessKind::Safehouse && b.owner == f.id) hasSafehouse = true;
                if (hasSafehouse) {
                    if (f.safehouseLostAt >= 0 && f.id == 0) Say("You've taken a safehouse!");
                    f.hadSafehouse = true;
                    f.safehouseLostAt = -1;
                } else if (f.hadSafehouse && f.safehouseLostAt < 0) {
                    f.safehouseLostAt = mGameTime;
                    if (f.id == 0) Say("You've lost your main safehouse!");
                } else if (f.safehouseLostAt >= 0 && mGameTime - f.safehouseLostAt > kSafehouseGraceSeconds) {
                    FamilyLost(f, "YOU LOST YOUR MAIN SAFEHOUSE!");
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
                    if (f.id == 0) HostLevelEnd(true, "ALL THE OTHER BOSSES DIED!");
                }
    }

    void FamilyLost(ScriptFamily& f, const std::string& reason) {
        f.lost = true;
        LogInfo("conquest: family %d has lost (%s)", f.id, reason.c_str());
        if (f.id == 0) HostLevelEnd(false, reason);
        else Say(FamilyDisplayName(f) + "'s family is gone!");
    }

    // ---------------------------------------------------------------------------------- jobs

    void UpdateJobs(float dt) {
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

    // ---------------------------------------------------------------------------------- talking to the boss

    Agent* BossAgent() {
        Agent* boss = mWorld.FindAgent(mFamilies.front().boss);
        return boss && boss->alive ? boss : nullptr;
    }

    /// You work for a boss (boss mode ALL / PARTIAL with him alive): he talks to you face to face.
    bool UnderBoss() const {
        const BossMode mode = ParseBossMode(mFamilies.front().bossMode);
        const Agent* boss = const_cast<ConquestMode*>(this)->BossAgent();
        return boss && (mode == BossMode::All || mode == BossMode::Partial);
    }

    /// He has something to say: a dialog waiting, or the job offer you put off.
    bool BossWaiting() const { return !mCalls.empty() || mDeclined.active; }

    /// The capo walked up to the boss: his waiting dialog opens; while a job runs, coming to him is the report
    /// (GetMissionStatus - the job scripts answer "Talk to Vincenzo" with it).
    void UpdateBossTalk() {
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

    /// The original's MissionManager (FUN_00580360) stops the boss's missions in boss modes NOBOSS and WAR.
    void StopJobsWithoutBoss() {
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

    /// The phone answers only with a leader in office: your capo (or a leader of your family) in your safehouse.
    bool LeaderInOffice() {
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

    // ---------------------------------------------------------------------------------- the phone

    void OpenCall() {
        if (mCalls.empty()) return;
        mOpenCall = mCalls.front();
        mCalls.pop_front();
        mModalOpened = mRealTime;
        GetAudio().PlaySound(kAnswerSound, 0.7f);
    }

    /// accept: "I'm on it!" on a job offer; otherwise the dialog was closed.
    void CloseCall(bool accept) {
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

    /// Clicking the phone: answer a ringing call, or call the boss about the current job.
    void PhoneClicked() {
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

    // ---------------------------------------------------------------------------------- tests

    void AnswerForTest() {
        if (mEnd.active) return;
        if (mSplash.active) mSplash = Splash{};
        else CloseCall(true);
    }

    void TestAutopilot() {
        // the automated test answers calls and reports to the boss when a job says "Talk to ..."
        const bool underBoss = UnderBoss();
        if (BossWaiting() && mRealTime - mLastTestAction > 1.f) {
            mLastTestAction = mRealTime;
            if (underBoss) TestGoToBoss();   // he wants to talk: the capo walks up to him
            else if (!mCalls.empty()) OpenCall();
        } else if (mJobHandle && ToLower(mDescription).find("talk to") != std::string::npos &&
                   mRealTime - mLastTestAction > 6.f) {
            // "Talk to Vincenzo" / "I wanna talk to you!": the job is done - pull back and report to him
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
        // the wounded use medikits when nobody is shooting at them right now
        for (int id : mPlayerIds)
            if (Agent* a = mWorld.FindAgent(id); a && a->alive && !a->healing && !a->targetId && !a->IsMoving() &&
                                                  a->health < a->maxHealth * 0.4f && mWorld.StartHealing(*a))
                LogInfo("autopilot: %s uses a medikit (%.0f hp, %d left)", a->type->Id().c_str(), a->health,
                        mFamily.ammo[Family::kMedikitPool]);
        // the camera follows the capo
        if (const Agent* capo = mWorld.FindAgent(mFamilies.front().capo); capo && capo->alive)
            mContext->camera.target = capo->position;
    }

    int LiveContracts() {
        int n = 0;
        for (int id : mContracts)
            if (const Agent* t = mWorld.FindAgent(id); t && t->alive) ++n;
        return n;
    }

    /// The capo walks up to the boss (a fresh arrival: he steps away first if he already stands there).
    void TestGoToBoss() {
        const Agent* boss = BossAgent();
        Agent* capo = mWorld.FindAgent(mFamilies.front().capo);
        if (!boss || !capo || !capo->alive) return;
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

    /// After a fight: everybody stops shooting and walks back to the boss (the safehouse).
    void TestRetreat() {
        const Agent* boss = mWorld.FindAgent(mFamilies.front().boss);
        if (!boss) return;
        for (int id : mPlayerIds)
            if (Agent* a = mWorld.FindAgent(id); a && a->alive && a->team == Team::Player && !a->InVehicle()) {
                a->targetId = 0;
                a->orderedAttack = false;
                if (DistanceXZ(a->position, boss->position) > 8.f) mWorld.MoveTo(*a, boss->position, true);
            }
    }

    /// Before a fight: hire the men waiting in your businesses while the money lasts (as the HIRE button).
    bool TestHire() {
        Economy* economy = ActiveEconomy();
        if (!economy || !mFeatures.recruiting) return false;
        int gang = 0;
        for (int id : mPlayerIds)
            if (const Agent* a = mWorld.FindAgent(id); a && a->alive) ++gang;
        if (gang >= 6) return false;
        for (Business& b : economy->Businesses()) {
            if (!Economy::CanHireIn(b, 0)) continue;
            for (const Business::Recruit& r : b.recruits) {
                Agent* recruit = mWorld.FindAgent(r.agentId);
                if (!recruit || !recruit->alive) continue;
                const int cost = recruit->type->Stats().recruitCost;
                if (mFamily.money < cost) return false;
                // a man whose weapon has no ammunition in the family's stock is no help (Streetgirl: chemicals)
                const WeaponDef* weapon = recruit->weapon;
                if (weapon && weapon->NeedsAmmo() && mFamily.ammo[std::clamp(weapon->ammoPool, 0, 5)] < weapon->ammoUsage) continue;
                mFamily.money -= cost;
                economy->TakeRecruit(recruit->id);
                recruit->team = Team::Player;
                recruit->stationary = false;
                mPlayerIds.push_back(recruit->id);
                LogInfo("autopilot: hired %s for $%d in %s", recruit->type->Id().c_str(), cost, b.Name().c_str());
                return true;
            }
        }
        return false;
    }

    /// Contracts (the job's targets): the gang attacks the nearest one that is still alive.
    /// The targets of a "kill" job: its contracts, or (no contract: "Kill Jimmy 'T-Gun'!") the rival bosses.
    std::vector<int> TestTargets() {
        if (LiveContracts() > 0) return std::vector<int>(mContracts.begin(), mContracts.end());
        std::vector<int> ids;
        if (ToLower(mDescription).find("kill") == std::string::npos) return ids;
        for (const ScriptFamily& f : mFamilies)
            if (f.ai) {
                ids.push_back(f.capo);
                if (f.boss) ids.push_back(f.boss);
            }
        return ids;
    }

    void TestFight() {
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
        const int capoId = mFamilies.front().capo;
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
        for (Agent* m : men)
            if (m->targetId != target->id) mWorld.Attack(*m, *target, true);
        // storming a rival boss's safehouse (no contract target): the capo holds the gathering point, his men go in
        if (capo && LiveContracts() == 0) return;
        if (capo) {
            const bool menThere = nearest < 12.f;
            const float range = capo->weapon ? capo->weapon->range : 0.f;
            if (menThere && DistanceXZ(capo->position, target->position) <= range) {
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

    /// The marked business: walk the gang there; at the counter, extort it (or take it over).
    void TestDeal(int building) {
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
        const bool extort = StartsWith(ToLower(mDescription), "extort");
        if (extort && economy->CanExtort(*b, 0) == DealState::Possible) {
            economy->StartExtortion(*b, 0, 25);
            LogInfo("autopilot: extorted %s", b->Name().c_str());
        } else if (!extort && economy->CanTakeOver(*b, 0, mFamily.money) == DealState::Possible) {
            mFamily.money -= b->Cost();
            economy->SetOwner(*b, 0);
            LogInfo("autopilot: took over %s", b->Name().c_str());
        } else {
            LogInfo("autopilot: cannot deal with %s", b->Name().c_str());
        }
    }

    // ---------------------------------------------------------------------------------- drawing

    void QueueMarkers(GameContext& ctx) {
        const GpuModel* marker = ctx.renderer.Models().Get(kMarkerModel);
        if (!marker) return;
        auto add = [&](const Vec3& p, const Vec3& tint) {
            DynamicDraw d;
            d.model = marker;
            for (const GpuLayer& layer : marker->layers) d.layers.push_back(&layer);
            d.world = Mat4::Translate(p + Vec3(0, 0.1f, 0)) * Mat4::Scale(1.4f + 0.4f * std::sin(mRealTime * 4.f));
            d.blend = BlendMode::Additive;
            d.emissive = 1;
            d.tint = tint;
            ctx.renderer.dynamics.push_back(d);
        };
        for (int id : mContracts)
            if (const Agent* a = mWorld.FindAgent(id); a && a->alive) add(a->position, Vec3(1.f, 0.25f, 0.2f));
        if (UnderBoss() && BossWaiting())   // "I need to talk to you."
            if (const Agent* boss = BossAgent()) add(boss->position, Vec3(1.f, 0.85f, 0.3f));
        while (!mAlerts.empty() && mRealTime - mAlerts.front().shownAt > 2.5f) mAlerts.pop_front();
        for (const Alert& alert : mAlerts) add(alert.position, Vec3(0.3f, 0.55f, 1.f));
        for (int building : mBuildingMarkers) {
            Vec3 door;
            if (ctx.level.BuildingEntrance(building, door)) add(door, Vec3(1.f, 0.8f, 0.2f));
        }
    }

    void DrawDescription(GameContext& ctx) {
        if (mDescription.empty()) return;
        Ui& ui = ctx.ui;
        const UiFont* font = ui.Font("impact", 21);
        const float w = std::max(260.f, ui.TextWidth(font, mDescription) + 30);
        ui.Rect(8, 58, w, 30, {0, 0, 0, 0.6f});
        ui.Text(font, mDescription, 22, 61, {1, 0.82f, 0.35f, 1});
    }

    /// The original's mission clock (ui.startvisualtimer), top centre.
    void DrawTimer(GameContext& ctx) {
        // the safehouse countdown: 5 minutes to take one back
        if (const ScriptFamily& you = mFamilies.front(); you.safehouseLostAt >= 0 && !you.lost) {
            const int left = (int)std::max(0.f, kSafehouseGraceSeconds - (mGameTime - you.safehouseLostAt));
            char text[64];
            std::snprintf(text, sizeof text, "SAFEHOUSE LOST  %d:%02d", left / 60, left % 60);
            ctx.ui.Rect(512 - 150, 120, 300, 34, {0, 0, 0, 0.6f});
            ctx.ui.TextCentered(ctx.ui.Font("impact", 25), text, 512, 123, {1, 0.3f, 0.25f, 1});
        }
        if (!mTimer.on) return;
        const float elapsed = mGameTime - mTimer.startedAt;
        const int seconds = (int)std::max(0.f, mTimer.countUp ? elapsed : mTimer.seconds - elapsed);
        char text[16];
        std::snprintf(text, sizeof text, "%d:%02d", seconds / 60, seconds % 60);
        const bool hurry = !mTimer.countUp && seconds < 30;
        ctx.ui.Rect(512 - 60, 80, 120, 36, {0, 0, 0, 0.6f});
        ctx.ui.TextCentered(ctx.ui.Font("impact", 29), text, 512, 82,
                            hurry ? UiColor{1, 0.3f, 0.25f, 1} : UiColor{1, 0.85f, 0.35f, 1});
    }

    void DrawMessages(GameContext& ctx) {
        float y = 130;
        for (const Message& m : mMessages) {
            const float age = mRealTime - m.shownAt;
            if (age > 5) continue;
            const float alpha = std::min(1.f, (5 - age) / 0.6f);
            ctx.ui.TextCentered(ctx.ui.Font("impact", 28), m.text, 512, y, {1, 0.85f, 0.35f, alpha});
            y += 34;
        }
    }

    void DrawPhone(GameContext& ctx) {
        Ui& ui = ctx.ui;
        const float size = 64, x = 400, y = 8;
        const UiFont* font = ui.Font("impact", 17);
        if (UnderBoss()) {   // no phone for you: he talks to you in person
            ui.Draw(ui.Image(kPhoneOff), x, y, size, size);
            const bool hover = ui.Hover(x, y, size, size);
            if (BossWaiting())
                ui.Text(font, mBossName + ": \"I need to talk to you.\"", x + size + 6, y + 22, {1, 0.85f, 0.35f, 1});
            else if (hover)
                ui.Text(font, "Only " + mBossName + " can use the phone", x + size + 6, y + 22, {0.9f, 0.9f, 0.9f, 1});
            if (hover && ui.Clicked() && !Modal()) PhoneClicked();
            return;
        }
        const bool ringing = !mCalls.empty();
        const int frame = ringing ? 1 + (int)(mRealTime * 6) % 2 : 0;
        ui.Draw(ui.Image(kPhoneIcons[frame]), x, y, size, size);
        const bool hover = ui.Hover(x, y, size, size);
        if (ringing) ui.Text(font, "The phone is ringing!", x + size + 6, y + 22, {1, 0.85f, 0.35f, 1});
        else if (hover) ui.Text(font, "Telephone", x + size + 6, y + 22, {0.9f, 0.9f, 0.9f, 1});
        if (hover && ui.Clicked() && !Modal()) PhoneClicked();
    }

    void DrawCall(GameContext& ctx) {
        Ui& ui = ctx.ui;
        // the original telephone dialog (512 x 256): picture window left, text window right
        const float scale = 1.5f, w = 512 * scale, h = 256 * scale;
        const float x = (Ui::kCanvasWidth - w) * 0.5f, y = Ui::kCanvasHeight - h - 70;
        ui.Rect(ui.VisibleLeft(), ui.VisibleTop(), ui.VisibleWidth(), ui.VisibleHeight(), {0, 0, 0, 0.35f});
        ui.Draw(ui.Image(kPhoneDialog), x, y, w, h);
        if (const UiImage* portrait = ui.Image(mPortrait)) ui.Draw(portrait, x + 22 * scale, y + 100 * scale, 160 * scale, 128 * scale * 1.25f / 1.25f);
        ui.Text(ui.Font("impact", 26), mBossName, x + 214 * scale, y + 30 * scale, {1, 0.82f, 0.38f, 1});
        ui.TextBox(ui.Font("palatinolinotype", 20), mOpenCall.text, x + 214 * scale, y + 58 * scale, 276 * scale,
                   {0.92f, 0.95f, 0.98f, 1}, 0.8f);
        // buttons below the dialog (the original button art)
        auto button = [&](const std::string& label, float bx) {
            const float bw = 256, bh = 40, by = y + h + 10;
            const bool hover = ui.Hover(bx, by, bw, bh);
            ui.Draw(ui.Image(kPhoneButton), bx, by, bw, bh, hover ? UiColor{1, 1, 1, 1} : UiColor{0.8f, 0.8f, 0.8f, 1});
            ui.TextCentered(ui.Font("impact", 22), label, bx + bw * 0.5f, by + 8, hover ? UiColor{1, 0.9f, 0.5f, 1} : UiColor{1, 1, 1, 1});
            return hover && ui.Clicked();
        };
        if (mOpenCall.withOk) {
            if (button("I'M ON IT!", 512 - 266)) CloseCall(true);
            else if (button("LATER", 512 + 10)) CloseCall(false);
        } else if (button("OK", 512 - 128)) {
            CloseCall(false);
        }
    }

    void DrawSplash(GameContext& ctx) {
        Ui& ui = ctx.ui;
        ui.Rect(ui.VisibleLeft(), ui.VisibleTop(), ui.VisibleWidth(), ui.VisibleHeight(), {0, 0, 0, 0.85f});
        const UiFont* headline = ui.Font("impact", 29);
        const UiFont* body = ui.Font("palatinolinotype", 20);
        if (mEnd.active) {
            if (const UiImage* banner = ui.Image(mEnd.won ? kWinBanner : kLoseBanner)) ui.Draw(banner, 512 - 384, 190, 768, 192);
            ui.TextCentered(headline, mEnd.won ? "CHAPTER COMPLETE" : "CHAPTER LOST", 512, 400, {1, 0.82f, 0.35f, 1});
            if (!mEnd.reason.empty()) ui.TextCentered(ui.Font("impact", 23), mEnd.reason, 512, 444, {0.95f, 0.93f, 0.88f, 1});
            ui.TextCentered(ui.Font("impact", 19), "CLICK TO RETURN TO THE MENU", 512, 500, {1, 0.85f, 0.4f, 0.8f});
            if (ui.Clicked() && mRealTime - mModalOpened > 0.5f) mContext->returnToMenu();
            return;
        }
        if (const UiImage* image = mSplash.image.empty() ? nullptr : ui.Image(mSplash.image))
            ui.Draw(image, 0, 0, Ui::kCanvasWidth, Ui::kCanvasHeight, {}, 0, 0, 1, 768.f / 1024.f);
        ui.Rect(40, 480, 944, 236, {0, 0, 0, 0.62f});
        float ty = 494;
        if (!mSplash.headline.empty()) {
            ui.Text(headline, mSplash.headline, 64, ty, {1, 0.78f, 0.32f, 1});
            ty += 40;
        }
        ui.TextBox(body, mSplash.text, 64, ty, 896, {0.95f, 0.93f, 0.88f, 1}, 0.95f);
        ui.TextCentered(ui.Font("impact", 21), "CLICK TO CONTINUE", 512, 730, {1, 0.85f, 0.4f, 1});
        if (ui.Clicked() && mRealTime - mModalOpened > 0.4f) mSplash = Splash{};
    }

    GameContext* mContext = nullptr;
    std::unique_ptr<OriginalApi> mApi;
    std::unique_ptr<OriginalRuntime> mRuntime;
    std::vector<ScriptFamily> mFamilies;
    BossGraph mGraph;
    const BossJob* mJob = nullptr;
    const BossJob* mNextJob = nullptr;
    int mJobHandle = 0;
    int mWorldScript = 0;
    bool mRestartingJob = false;   // the next job start is the saved job starting again
    float mRegroupSince = -1;   // test autopilot: gathering for an assault since
    int mAssaultTarget = 0;     // test autopilot: the target the gang is attacking (no more hiring meanwhile)
    bool mJobEnded = false;
    float mJobTimer = 0;
    Random mRandom{20041104};

    std::string mBossName, mPortrait, mDescription;
    std::deque<Call> mCalls;
    Call mOpenCall;
    Call mDeclined;            // a job offer answered with LATER
    float mDeclinedAt = 0;
    Splash mSplash;
    End mEnd;
    std::deque<Message> mMessages;
    std::deque<Alert> mAlerts;
    Timer mTimer;
    std::set<int> mContracts, mBuildingMarkers;
    float mRealTime = 0, mGameTime = 0, mModalOpened = 0, mLastRing = -10, mCalledAt = -10, mLastTestAction = 0;
    bool mTestRun = false;
    bool mAtBoss = false;          // the capo stands with the boss (a report needs a new arrival)
};

REBORN_REGISTER_GAME_MODE("conquest", ConquestMode);

}  // namespace reborn
