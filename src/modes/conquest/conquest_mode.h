// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  modes/conquest/conquest_mode.h - Type = conquest: an ORIGINAL chapter, run by the original Lua scripts
// =====================================================================================================
//  Everything of the movement mode (tactical_mode.h) plus the original game's own scripts
//  (script/original_runtime.h):
//
//      [Conquest]
//      MapSetup   = data/maps/conquest/little_italy/con1/_mapsetup.lua   places the families (run once)
//      BossGraph  = data/maps/conquest/little_italy/con1/_bossgraph.ini  the boss's jobs (game/families/boss_graph.h)
//      World      = data/maps/conquest/little_italy/con1/world.lua      the chapter's rules (runs all game)
//      AIFamilies = 1                                                  rival families besides yours
//      Boss       = Vincenzo                                           name on the phone
//      Portrait   = data/user_interface/telephoneview/vincenzo.png
//      StartJob   = Mission3_3                                         optional: begin the chain at this job
//
//  Talking to the boss (gangland.exe: the phone FUN_00480570, the missions' LuaMission 0x673d58):
//    * Under a boss (boss mode ALL / PARTIAL) there are no phone calls - text 0x68931c.
//      When he has something to say (text 0x694db0), he is marked; walk your capo up to him and
//      his dialog opens: a job offer has an accept button (the job starts) and a later one. Coming back to him while a
//      job runs is the report (the scripts' "report to the boss" objective is answered this way).
//    * Once you are the boss (NOBOSS) the telephone works - with a leader in office (in your safehouse),
//      otherwise text 0x689340. The boss's job chain ends then
//      (the MissionManager stops the missions in boss modes NOBOSS and WAR, FUN_00580360).
//  The job's short description is the HUD's info line (bottom right, next to the boss); its targets get markers.
// =====================================================================================================
//
//  The class is spread over several files (all include modes/conquest/conquest_internal.h):
//      conquest_mode.cpp     setup, saving, the frame, the OriginalHost interface for the scripts
//      conquest_rules.cpp    family rules: deaths, boss death, war, winning and losing
//      conquest_boss.cpp     the boss's jobs, talking to him, the telephone
//      conquest_hud.cpp      markers, objective, clock, messages, phone, dialogs, splash screens
//      conquest_test.cpp     the autopilot of automated test runs
//      conquest_ai.cpp       the AI families' managers (milestone 9.4)
//      conquest_sandbox.cpp  the SANDBOX's start resources, rival rules and goals (milestone U)
// =====================================================================================================
#pragma once

#include "audio/audio.h"
#include "core/random.h"
#include "game/characters/ai_settings.h"
#include "game/families/boss_graph.h"
#include "game/families/dynasty.h"
#include "game/campaign/hall_of_fame.h"
#include "game/campaign/sandbox.h"
#include "modes/tactical/tactical_mode.h"
#include "script/original_api.h"
#include "script/original_runtime.h"

#include <deque>
#include <memory>
#include <set>
#include <unordered_map>
#include <string>
#include <vector>

namespace reborn {

class ConquestMode : public TacticalMode, public OriginalHost {
public:
    bool Start(GameContext& ctx) override;

    // ======================================================================================== saving

    bool CanSave(std::string& reason) const override;

    std::string SaveTitle() const override { return mDescription.empty() ? mBossName + "'s family" : mDescription; }
    /// The job's description (the HUD's info line; the original's InGameLobby::SetGoal) for the pause menu.
    std::string ObjectiveText() const override { return mDescription; }
    /// gangland.exe 0x5af8a0: the game-over music plays while your family's capo (Family+0x168, 0x4f2ce0) is missing
    /// or has no hit points left (0x4aa530 <= 0). Reborn: no capo before the setup script has named one is no defeat.
    bool PlayerDefeated() const override;
    float PlayTime() const override { return mGameTime; }

    void WriteSave(SaveWriter& out) override;

    void RestoreConquest(const IniFile& save);

    void Update(GameContext& ctx, float dt) override;

    bool HandleEvent(GameContext& ctx, const SDL_Event& e) override;

    void DrawHud(GameContext& ctx) override;

    std::string HelpLine() const override;
    bool CameraControlsEnabled() const override { return TacticalMode::CameraControlsEnabled() && !Modal(); }

    /// Milestone 10.5: a skirmish's statistics for the Hall of Fame (conquest_rules.cpp).
    bool GameStatistics(hof::GameRecord& out) const override;
    std::vector<std::string> UnlockedSuperUnits() const override {
        return mApi ? std::vector<std::string>(mApi->unlockedSuperUnits.begin(), mApi->unlockedSuperUnits.end()) : std::vector<std::string>{};
    }

    // ======================================================================================== OriginalHost

    World& HostWorld() override { return mWorld; }
    const Level& HostLevel() override { return mContext->level; }
    Economy* HostEconomy() override { return ActiveEconomy(); }
    float HostTime() const override { return mGameTime; }
    std::vector<ScriptFamily>& HostFamilies() override { return mFamilies; }

    void HostMessage(int family, const std::string& text) override;
    void HostBossDialog(int family, const std::string& text, bool withOk) override;
    void HostDescription(int family, const std::string& text) override;
    void HostSplash(const std::string& image, const std::string& text, const std::string& music, const std::string& headline) override;
    void HostSound(const std::string& path) override { GetAudio().PlaySound(path, 0.8f); }
    void HostAutosave(const std::string& title) override;
    void HostBuildingMarker(int family, int building, bool on) override;
    void HostContract(int unit, bool on) override;
    void HostLevelEnd(bool won, const std::string& reason) override;
    void HostStartScript(const std::string& path, int family, const std::vector<std::string>& args) override;
    void HostAlert(float x, float y) override {
        if (mBriefing.family >= 0) {
            mBriefing.alerts.push_back(Vec3(x, 0, y));
            return;
        }
        mAlerts.push_back({Vec3(x, 0, y), mRealTime});
        RecordAlert(Vec3(x, 0, y));   // T.8: the alert history
    }
    void MinimapAlert(const Vec3& where) override {
        mAlerts.push_back({where, mRealTime});
        RecordAlert(where);
    }
    bool LastActionPosition(Vec3& where) const override {
        if (mAlerts.empty()) return false;
        where = mAlerts.back().position;
        return true;
    }
    void PackScript(const std::string& script, const std::string& argument) override { HostStartScript(script, 0, {argument}); }
    void HostLookAt(float x, float y) override;
    void HostShowMinimap(bool on) override { ShowMinimap(on); }
    void HostTimer(bool on, float milliseconds, bool countUp) override;
    void HostSelect(int unit) override;
    void HostJobEnded(int family) override;
    void HostLockEdge(int family, const std::string& edge, bool locked) override;
    void HostInjectJob(int family, const std::string& script, const std::string& guard, const std::string& arguments,
                       float weight) override;
    void HostSetSpouse(int family, int unit) override;
    int HostGetSpouse(int family, bool& married) override;
    std::vector<int> HostCapoChildren(int family) override;
    leaders::Count HostLeaders(int family) override;
    int HostCapoStartXp(int family) override;
    int HostActivateVehicle(const std::string& type, float yaw, float x, float z, int family) override;
    /// Milestone 12: the wife and grown children of the chapter before come along ([Carried]).
    void ApplyCarriedFamily(GameContext& ctx);

protected:
    bool PlayerInputEnabled() const override { return !Modal(); }
    int CapoId() const override { return mFamilies.empty() ? TacticalMode::CapoId() : mFamilies.front().F().capo; }
    /// Your leaders (TacticalMode), then the rival families' caposottos and capos.
    void UpdateLeaders(GameContext& ctx) override;
    void Notice(const std::string& text) override { HostMessage(0, text); }
    /// The AI families heal from their own medikit stock (ammo pool 3, given by the map setup).
    int* FamilyMedikits(const Agent& agent) override {
        for (ScriptFamily& f : mFamilies)
            if (f.id == agent.family && f.id != 0 && f.F().ai) return &f.F().ammo[Family::kMedikitPool];
        return nullptr;
    }
    /// The boss's portrait and the info line (his objective / text 0x694db0), the phone while it
    /// rings, the scripts' messages.
    void FillHud(GameContext& ctx, HudState& state) override;
    /// Right click the boss: your men go to him, and the job he has for you opens when one of them is there.
    bool TalkOrder(Agent& clicked, const std::vector<Agent*>& units, bool run) override;
    /// Without this a right click on the boss that you called off (the men sent elsewhere) stayed asked for, and the
    /// job was reported as soon as one of them came near him again.
    void TalkOrderEnded() override {
        mTalkRequested = false;
        mAlliedTalkWith = 0;
    }
    bool TalksTo(const Agent& agent) const override;
    /// The family whose allied boss script (family.setalliedbossscript) this capo runs when you talk to him, else -1.
    int AlliedBossFamily(const Agent& agent) const;
    void UpdateAlliedTalk();
    int mAlliedTalkWith = 0;
    /// Reborn: an allied boss who has something to tell you (chapter 5's Igor) tells it before the chapter's first
    /// objective is given - the original puts the objective up at the start, before you met him. The world script runs
    /// from the start as ever; its first objective and alerts wait here until you talked to him (or he is dead).
    struct Briefing {
        int family = -1;            // the family whose boss you should talk to (-1: none)
        std::string objective;      // held back
        std::vector<Vec3> alerts;   // held back
    };
    Briefing mBriefing;
    void StartBriefing(int family);
    void EndBriefing();
    const Agent* BriefingBoss() const;

    /// Your boss's household fights you (or no longer does): FamilyRelations::kBossSide.
    void SetHouseholdHostile(bool on);
    bool MayTurnOn(const Agent& agent) const override;
    void AppendRivalActions(GameContext& ctx, std::vector<RivalAction>& actions) override;
    void HudBossClicked() override {
        if (!Modal()) PhoneClicked();
    }
    /// The minimap: the boss (red square), his text 0x694db0 (blue), alerts, the job's targets.
    void AppendMinimapMarkers(GameContext& ctx, std::vector<Minimap::Marker>& markers) override;
    void HudPhoneClicked() override;
    float TimeScale() const override { return Modal() ? 0.f : 1.f; }

private:
    struct Call {
        bool active = false;
        std::string text;
        bool withOk = false;
        int speaker = 0;   // an allied boss who talks to you instead of your own (agent id)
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
    bool HasSafehouse();   // your family owns a safehouse (the HUD's telephone needs one)

    std::string FamilyDisplayName(const ScriptFamily& f);

    /// Units of your family that the scripts put in the capo's group become selectable gang members.
    void AdoptPlayerUnits(GameContext& ctx);

    // ---------------------------------------------------------------------------------- family rules

    /// What the original engine keeps track of when someone dies (the scripts ask with getbossmode ...):
    ///  * kills count for the killer's family (family.getkillcount)
    ///  * a family whose boss died is in boss mode "noboss" (con1's world.lua: Vincenzo must survive)
    ///  * killing one of your own family's men who is not in your group is "war" against your boss
    ///  * Reborn rule (not yet verified in the original): your capo dead = the chapter is lost
    void FamilyRulesOnDeath(Agent& victim, Agent* killer);

    /// gangland.exe 0x4a7e00 / 0x4bfae3: hurting a man of your own family who is not in your group (the boss's
    /// household, his guards) is force against your boss: boss mode WAR (con1's world.lua loses 15 s later).
    void FamilyRulesOnHit(Agent& victim, Agent& attacker);

    /// gangland.exe 0x4a7480 + Family::SetBossMode(NOBOSS) (0x4f70a0): the boss is dead. The family has no boss
    /// any more; for you that means text 0x68e01c (if your capo lives), and the
    /// boss's men join your group - each with a chance of 70% while your capo can lead more.
    void BossDied(ScriptFamily& f);

    /// The original's World::UpdateWinningCriteria (gangland.exe 0x5bdf00), for every family still in the game:
    ///  * its capo is dead: text 0x699ca4 - the family has lost
    ///  * (winlose_checksafehouselost) it has had no safehouse for 5 minutes: text 0x699c84
    ///    (the countdown starts with text 0x68dddc, taking one back stops it)
    ///  * (winlose_checkotherfamilies) it is the only family left: text 0x699c58 - it has won
    /// Alliances (text 0x699c74) come with the family system (milestone 9).
    void UpdateWinningCriteria();

    void FamilyLost(ScriptFamily& f, const std::string& reason);

    // ---------------------------------------------------------------------------------- the Hall of Fame (10.5)

    /// What gangland.exe counts for a family during a game (0x5ab0b0 kills, 0x5aad90 a man's kills): your family's
    /// kills of bosses, underbosses, police and civilians, the best man of each unit type, your losses.
    void StatisticsOnDeath(Agent& victim, Agent* killer);
    /// Once a second: the peaks of cash and businesses, and the businesses you lost.
    void UpdateStatistics();
    void ResourcesLost(int amount) override {
        if (mSkirmish) mRecord.stats[hof::kResourcesLost] += amount;
    }
    bool mSkirmish = false;
    enum class Victory { AllBosses, Endless, None };   // [Conquest] Victory (Reborn's skirmish option)
    Victory mVictory = Victory::AllBosses;                  // a skirmish ([Players] in the scenario): the Hall of Fame counts it
    hof::GameRecord mRecord;                 // this game's statistics of your family
    std::unordered_map<int, int> mUnitKills; // a man's kills this game
    std::set<int> mOwnedBusinesses;          // your businesses at the last check
    int mFirstFamilyLost = -1;               // the first family out of the game (FirstToDie)
    float mNextStatistics = 0;

    // the original's win / lose window of a skirmish (gangland.exe 0x4823f0 / 0x4827c0 / 0x482910): the text and
    // the banner, logo_slam1.wav after 3 s, logo_slam2.wav after 4 s, gone 10 s later - the game goes on
    struct WinLose {
        bool active = false, shown = false, won = false;
        std::string reason;
        float shownAt = 0;
        int slams = 0;
    };
    WinLose mWinLose;
    void UpdateWinLose();
    void UpdateShake(GameContext& ctx);
    float mShakeUntil = -1;
    void DrawWinLose(GameContext& ctx);

    // ---------------------------------------------------------------------------------- jobs

    void UpdateJobs(float dt);

    // ---------------------------------------------------------------------------------- talking to the boss

    Agent* BossAgent();

    /// You work for a boss (boss mode ALL / PARTIAL with him alive): he talks to you face to face.
    bool UnderBoss() const;

    /// He has something to say: a dialog waiting, or the job offer you put off.
    bool BossWaiting() const { return !mCalls.empty() || mDeclined.active; }

    /// You talked to the boss (a right click on him, and one of the men you sent has reached him): his waiting dialog
    /// opens; while a job runs, that is the report (GetMissionStatus - the job scripts ask for the report with it).
    void UpdateBossTalk();

    /// The original's MissionManager (FUN_00580360) stops the boss's missions in boss modes NOBOSS and WAR.
    void StopJobsWithoutBoss();

    /// The phone answers only with a leader in office: your capo (or a leader of your family) in your safehouse.
    bool LeaderInOffice();

    // ---------------------------------------------------------------------------------- the phone

    void OpenCall();

    /// accept: text 0x694e28 on a job offer; otherwise the dialog was closed.
    void CloseCall(bool accept);

    /// Clicking the phone: answer a ringing call, or call the boss about the current job.
    void PhoneClicked();
    /// Boss modes NOBOSS and WAR with a safehouse: the TelephoneView instead of the boss's view (0x5bc2ef).
    bool TelephoneView();
    bool mReceiverOff = false;   // 0x6a9844: you took the receiver off the resting phone - calls wait

    // ---------------------------------------------------------------------------------- tests

    void AnswerForTest();

    void TestAutopilot();

    int LiveContracts();

    /// The capo walks up to the boss (a fresh arrival: he steps away first if he already stands there).
    void TestGoToBoss();

    /// After a fight: everybody stops shooting and walks back to the boss (the safehouse).
    void TestRetreat();

    /// Before a fight: hire the men waiting in your businesses while the money lasts (as the HIRE button).
    bool TestHire();

    /// Contracts (the job's targets): the gang attacks the nearest one that is still alive.
    /// The targets of a "kill" job: its contracts, or (no contract: a job to kill a named boss) the rival bosses.
    std::vector<int> TestTargets();

    void TestFight();

    /// The marked business: walk the gang there; at the counter, extort it (or take it over).
    /// mode 0: by the objective (extort / take over), 1 extort, 2 take over.
    void TestDeal(int building, int mode = 0);
    /// Out of bullets: the gang gets an arms dealer (its deliveries are the family's ammunition); true while busy.
    bool TestGetAmmunition();

    /// Milestone 10.6: a skirmish without a boss to work for (the "Own Safehouse" maps): the autopilot hires men and
    /// storms the rival capos one after the other, so a test game can be played to its end.
    bool TestFreePlay() const;

    /// Milestone 10.6: once a game minute in automated skirmish runs, each family's men, businesses, money and kills
    /// ("skirmish report" lines in the log; the test of every map reads them).
    void TestReportFamilies();
    float mNextTestReport = 60;
    bool mTestNavChecked = false;
    int mTestAmmoBusiness = -1;      // the arms dealer the autopilot is walking to for bullets ...
    double mTestAmmoSince = 0;       // ... since when
    std::set<int> mTestAmmoSkip;     // dealers it gave up on (not reached in kTestAmmoGiveUp)
    bool mTestTalkWanted = false;   // a job asked "Talk to ..." (another objective may have replaced the text at once)
    float mTestKillBossesAt = -1;   // [Test] KillBosses
    float mTestAiRecruitAt = -1;    // [Test] AiRecruit (W.4a)

    // ---------------------------------------------------------------------------------- drawing

    void QueueMarkers(GameContext& ctx);

    /// The original's mission clock (ui.startvisualtimer), top centre.
    void DrawTimer(GameContext& ctx);

    void DrawCall(GameContext& ctx);

    void DrawSplash(GameContext& ctx);

    // ===================================================================================== AI families
    // (modes/conquest/conquest_ai.cpp, milestone 9.4)

    struct AiTask {
        enum class Kind { Attack, Defend, Explore, TakeBusiness, Recruit };
        int id = 0;
        Kind kind = Kind::Attack;
        Vec3 where;                 // the target's place (a person's: updated)
        int targetAgent = 0;        // a man to fight; Recruit: the man for hire
        int business = -1;          // the business to take / defend
        bool takeOver = false;
        int leader = 0;             // TakeBusiness: the leader who deals; Recruit: the leader who hires
        float priority = 0;
        float started = 0;
        int waypoints = 0;          // Explore: points visited
        int refusals = 0;           // TakeBusiness: the store manager said no (his muscle fights)
        std::vector<int> men;
    };
    struct AiIcmOffer {
        float chance = 0;           // cumulative, 0..1
        std::string type;           // the specialist (empty: money)
        int resourceCost = 0, resourceType = -1, money = 0;
    };
    struct AiFamily {
        int id = 0;
        AiSettings settings;
        bool capoPassive = false;
        int recruitLimit = 0;
        Vec3 explorationCentre;
        float explorationRadius = 0;
        std::vector<AiIcmOffer> icm;
        float nextIcm = 0, nextMoney = 0, nextAmmo = 0, nextUnits = 0, nextBusiness = 0, nextLeaders = 0,
              nextCombat = 0, nextExplore = 0;
        float capoXp = 0;
        std::vector<std::pair<int, float>> businessWanted;   // business index, priority (the BusinessManager's list)
        std::vector<bool> businessTakeOver;
        std::vector<std::pair<std::string, float>> recruitNeeds;   // type, priority (the UnitManager's needs, W.4a)
        std::vector<AiTask> tasks;
        std::unordered_map<int, float> retryAt;   // business index -> game seconds: refused there, try again then
        // what its men have seen (the IntelligenceManager's knowledge): men (id -> game seconds), safehouses
        std::unordered_map<int, float> seen;
        std::set<int> knownBuildings;
        // the household (milestone 9.5): wife and children like yours (game/families/dynasty.h)
        std::unique_ptr<Dynasty> dynasty;
        bool hasSpouse = false;
        bool officeSaved = false;   // the boss left his office chair for it: he goes back (task InOffice)
        Vec3 officeSpot;
        float officeYaw = 0;
        std::string officeIdle;
    };
    AiFamily* FindAi(int family);
    Dynasty::FamilyView AiDynastyView(ScriptFamily& f);
    void AiHousehold(AiFamily& ai, ScriptFamily& f);

    void StartAiFamilies(GameContext& ctx);
    void UpdateAiFamilies(float dt);
    void UpdateSafehouseCapture();
    void AiEconomy(AiFamily& ai, ScriptFamily& f);
    void AiUnits(AiFamily& ai, ScriptFamily& f);
    void AiBusinesses(AiFamily& ai, ScriptFamily& f);
    void AiLeaders(AiFamily& ai, ScriptFamily& f);
    /// W.4a: the leader task Recruiting - a free leader walks to a man for hire the family wants and can pay.
    bool AiStartRecruit(AiFamily& ai, ScriptFamily& f, std::vector<Agent*>& leaders, const std::string& type, float priority);
    /// W.4a: the leader stands at the man for hire: he pays his RecruitCost and the man joins (false: he cannot).
    /// W.2a: a prospect joins as his hidden type (a new agent).
    bool AiHire(ScriptFamily& f, Agent& leader, Agent& prospect);
    /// W.4b, World::onHitForHire for the computer families: a prospect (W.2a: anywhere) hit by one of their men may
    /// join them - after the agents' update, JoinFamilyByHit.
    bool AiHitForHire(Agent& victim, Agent& attacker, float amount);
    void JoinFamilyByHit(Agent& man, Agent* attacker, int family, float amount) override;
    /// The family's leaders can command one more man like this one (a specialist: the specialist test).
    bool AiCanLead(int family, const Agent& man);
    void AiCombat(AiFamily& ai, ScriptFamily& f);
    void AiLookRound(AiFamily& ai, ScriptFamily& f);
    void AiExplore(AiFamily& ai, ScriptFamily& f);
    void AiRunTasks(AiFamily& ai, ScriptFamily& f);
    void AiIdle(AiFamily& ai, ScriptFamily& f);
    /// Free men fetch the money bags lying near them (the open item of P.5).
    void AiMoneyBags(ScriptFamily& f);
    /// The family's home: its first safehouse's door (false: it has none).
    bool AiHome(const ScriptFamily& f, Vec3& home) const;
    /// Its men the managers may send now.
    std::vector<Agent*> AiFreeMen(const ScriptFamily& f);
    /// A man's fighting strength (Reborn's measure for the original's "superiority").
    static float AiStrength(const Agent& a);
    /// The strength of the men hostile to `family` within `radius` of a point.
    float AiEnemyStrength(int family, const Vec3& where, float radius) const;
    /// Gives a task men, nearest first, until their strength reaches `wanted` x the enemy's (at most `most` x);
    /// false (and no men) if even all of them cannot reach `least` x.
    bool AiStaff(AiFamily& ai, AiTask& task, std::vector<Agent*>& free, float enemy, float least, float wanted, float most);
    void AiEndTask(AiFamily& ai, AiTask& task);
    int mNextAiTask = 1;
    std::vector<AiFamily> mAi;
    float mNextCapture = 0;

    // ===================================================================================== the sandbox
    // (modes/conquest/conquest_sandbox.cpp, milestone U: the scenario's [Sandbox] rules, game/campaign/sandbox.h)

    struct SandboxGoal {
        std::string text, state;   // "Own businesses", "4 / 20"
        bool done = false;
    };
    /// After the map's setup: your start resources, the rivals' money, limits and alliance.
    void StartSandbox(GameContext& ctx, bool restored);
    /// Twice a second: how far every goal is; all reached = won, the time limit over = lost.
    void UpdateSandbox();
    void DrawSandboxGoals(GameContext& ctx);
    bool mSandbox = false;
    SandboxRules mSandboxRules;
    std::vector<SandboxGoal> mSandboxGoals;
    float mNextSandboxCheck = 0;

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
    // gangland.exe's EventEngine (0x5a1a20 advance / 0x5a1da0 retreat): every job is played once per game; when the
    // current job has no playable next job the boss goes back along the path and offers another branch
    std::vector<std::string> mJobPath;    // the first job ... the current one
    std::set<std::string> mJobsPlayed;
    bool mChooseNext = false;             // a job ended: the next one is chosen when the timer runs out
    const BossJob* ChooseNextJob(bool& retry);
    void StartNextJob();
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
    float mRealTime = 0, mGameTime = 0, mModalOpened = 0, mLastRing = -10, mCalledAt = -10, mLastTestAction = 0, mLastTestReport = 0;
    bool mTestRun = false;
    float mTalkedAt = -10;         // game time of your last word with the boss (his answer opens by itself)
    bool mTalkRequested = false;   // you right-clicked the boss: his job opens when one of mTalkUnits is there
    std::vector<int> mTalkUnits;
};

}  // namespace reborn
