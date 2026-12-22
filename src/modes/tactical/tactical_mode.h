// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  modes/tactical/tactical_mode.h - Type = movement: your gang in the living city (select, move, drive, fight)
// =====================================================================================================
//  Controls (like the original):
//      left click / drag a box     select units (Shift adds)       left click a car: select it
//      right click                 walk there / drive there         double right click (or Ctrl): run
//      right click an enemy        attack him
//      right click your car        the selected units get in (the car then drives where you click)
//      X                           everybody out of the selected car
//      Space                       centre the camera on the selection
//
//  Scenario sections:
//      [Units]
//      Player        = HERO,HENCHMAN,HENCHMAN     your units (character type ids)
//      PlayerWeapons = TOMMYGUN,HANDGUN,...       optional, per unit (default: the character's own)
//      PlayerStart   = 222,150                    world x,z (units stand three abreast)
//      PlayerFacing  = 90                         degrees, 0 = north (-z), 90 = west ...
//      PlayerCar     = towncar,236,140,0          type,x,z,yaw in degrees (optional, parked)
//      ParkedCar1    = chrysler,152,82,0          more parked cars, the same way (ParkedCar2 ...; T.6 tests)
//      Enemy1        = HOODLUM,80,46,90[,WEAPON]  type,x,z,facing[,weapon]; Enemy2, Enemy3 ...
//      Civilians     = 70                         the people (W.2a: with economy and recruiting 80 % prospects;
//                                                 the original's maps: x the day curve of the start hour, and
//                                                 W.2b: during play the crowd follows the day, tactical_crowd.cpp)
//      CivilianTypes = CIVILIAN_FEMALE,...        optional (default: World::DefaultCivilianTypes)
//      Traffic       = 8
//      TrafficTypes  = chrysler,yellowcab,...     optional (default: World::DefaultTrafficTypes)
//      Seed          = 7                          same seed = same city
//
//      [City]
//      OpenBuildings = 37                         shown open and walkable (ids: --list-buildings)
//
//      [Combat]
//      DamageScale   = 1                          > 1 makes fights shorter
//
//      [Test]                                     only for automated test runs (--shot)
//      MoveTo = x,z     Run = 0|1                 1. the gang walks (or runs) there
//      Board  = 1                                 2. ... then gets into the player car
//      DriveTo = x,z                              3. ... which then drives there
//      Unload = 1                                 4. ... and everybody gets out on arrival
//      FollowCamera = 1                           the camera follows the gang / their car
//
//      [Features] / [Family]                      the original's family layer (see game/families/family.h)
//      [Features] Economy = 1                     businesses, customers and income (game/economy/economy.h):
//                                                 left click a building: its business panel; right click a
//                                                 store manager with your men: EXTORT / TAKE OVER dialog
//      [Features] Recruiting = 1                  men for hire in your businesses (right click one), the
//                                                 weapon shop of an arms dealer you own (its store manager),
//                                                 the family's ammunition stocks are used up by shooting
//      [Features] Dynasty = 1                     beauties in the streets, wedding at the church, wife and
//                                                 children (game/families/dynasty.h): with your capo selected, right
//                                                 click a beauty / a priest / your wife
//
//  Saved games store the gang, enemies, allies, the player's cars and the opened buildings (WriteSave);
//  Start() rebuilds them from ctx.restore instead of the [Units] section.
//
//  Derived modes (modes/shootout_mode.cpp, modes/mission_mode.cpp) reuse all of this and add their own script.
// =====================================================================================================
#pragma once

#include "app/game_mode.h"
#include "core/ini_file.h"
#include "core/random.h"
#include "game/families/dynasty.h"
#include "game/economy/economy.h"
#include "game/families/family.h"
#include "game/families/leaders.h"
#include "game/world/world.h"
#include "hud/hud.h"
#include "hud/city_map.h"
#include "hud/minimap.h"

#include <algorithm>
#include <array>
#include <deque>
#include <map>
#include <string>
#include <unordered_set>
#include <vector>

namespace reborn {

class IniFile;

class TacticalMode : public GameMode {
public:
    bool Start(GameContext& ctx) override;
    void Update(GameContext& ctx, float dt) override;
    bool HandleEvent(GameContext& ctx, const SDL_Event& event) override;
    void DrawHud(GameContext& ctx) override;
    std::string HelpLine() const override;
    bool OwnsHud() const override { return true; }
    bool InBattle() const override { return mWorld.PlayerInBattle(); }
    /// The game-over music (App::UpdateMusic): every man of the gang is dead (Reborn's own scenarios; the campaign:
    /// ConquestMode, the capo).
    bool PlayerDefeated() const override;
    /// The city map and the roster take the mouse and the keys while open (subclasses: this and their own conditions).
    bool CameraControlsEnabled() const override { return !mCityMapOpen && mRoster == RosterPage::Closed; }
    /// T.4: P holds the world but not the player: orders given meanwhile are carried out when it runs again.
    bool RunsWhilePaused() const override { return true; }
    int GameSpeed() const override;

    // saved games: player units, enemies, allies and the player's cars (civilians and traffic are
    // spawned fresh), opened buildings; see game/campaign/save_game.h
    bool CanSave(std::string& reason) const override;
    void WriteSave(SaveWriter& out) override;
    float PlayTime() const override { return mTime; }
    int HeroExperience() const override;
    bool CarriedFamily(std::string& spouseType, std::vector<std::pair<std::string, int>>& children) const override;
    void AppendViewers(std::vector<Vec3>& out) const override;
    void AppendShownRooms(std::vector<int>& out) const override;
    void AppendRuins(std::vector<int>& out) const override;
    void AppendHiddenObjects(std::vector<int>& out) const override { mWorld.Props().AppendHidden(out); }
    /// Your goods or ammunition were stolen (a rival's THIEF): the skirmish counts it for the Hall of Shame.
    virtual void ResourcesLost(int amount) { (void)amount; }
    void DoorsInUse(const std::vector<Vec3>& doors, const std::vector<uint8_t>& has, std::vector<uint8_t>& open) const override;
    void DoorOpened(int building, const Vec3& door) override;
    // milestone T.7: the mods' scripts (script/mod_scripts.h)
    int ModMoney() const override { return mFamily.money; }
    bool ModAddMoney(int amount) override;
    int ModHealAll() override;
    void ModSetGodMode(bool on) override;
    void ModSetInfiniteAmmo(bool on) override { mModInfiniteAmmo = on; }
    int ModSpawnMan(GameContext& ctx, const std::string& type) override;
    bool ModSpawnCar(GameContext& ctx, const std::string& type) override;
    void ModMessage(const std::string& text) override { Say(text); }
    void TakeModEvents(std::vector<ModEvent>& out) override {
        out.insert(out.end(), mModEvents.begin(), mModEvents.end());
        mModEvents.clear();
    }

protected:
    /// The HUD's layout (valid while drawing the HUD): dialogs of derived modes draw with it.
    HudLayout& HudBoxes() { return mHud.Layout(); }
    /// Derived modes can lock the player out (cinematics).
    virtual bool PlayerInputEnabled() const { return true; }
    /// Simulation speed (1 = normal); derived modes use it for slow motion.
    virtual float TimeScale() const { return 1.f; }
    /// T.4: P holds the game (set by every Update; derived modes stop their own clocks and scripts while it does).
    bool Paused() const { return mPaused; }
    /// The store manager's dialog, the weapon shop or the hire dialog is open: the game waits for it as in
    /// the original (P.4). The world, the economy and the derived modes' clocks stand still.
    bool DialogOpen() const {
        return mDealBusiness >= 0 || mShopBusiness >= 0 || mHireAgent != 0 || mChiefDialog >= 0 || mProposalBeauty != 0 ||
               mFavor.dialog;
    }

    void Say(const std::string& message);
    Car* PlayerCar();
    /// Average position of the selected units (or of all player units), or the selected car.
    bool SelectionCentre(Vec3& centre, bool allPlayerUnits = false);
    /// "Player2" / "Enemy1" -> the agent spawned for that entry (null if unknown or not spawned).
    Agent* UnitByName(const std::string& name);
    void DrawHealthBars(GameContext& ctx);
    void DrawSpeechTexts(GameContext& ctx);
    void DrawDamageNumbers(GameContext& ctx);   // T.5, Settings "Damage numbers"

    /// Makes one more building walkable inside during play (it is drawn open while your units are in it).
    bool OpenBuildingNow(GameContext& ctx, int buildingId);

    /// The original's HUD (hud/hud.h): fills what it shows. Derived modes add the boss's portrait, the
    /// info line, the phone ... and call this first.
    virtual void FillHud(GameContext& ctx, HudState& state);
    /// ui.showminimap: the original's scripts can hide the minimap.
    void ShowMinimap(bool on) { mMinimapVisible = on; }
    /// What the minimap marks besides people (the boss, alerts, the job's targets): conquest adds its own.
    virtual void AppendMinimapMarkers(GameContext& ctx, std::vector<Minimap::Marker>& markers);
    /// He fights you: a family at war with yours, or a business's muscle.
    bool HostileToYou(const Agent& agent) const;
    bool mSeeEverything = false;  // [Scenario] FogOfWar = 2: every man of the rivals, and what they do, on the maps
    /// What the rival families are doing right now (the SANDBOX's "See everything"; drawn on the city map).
    struct RivalAction {
        int family = 0;
        Vec3 from, to;
        std::string text;   // "Attack", "Takeover" ... (translated when drawn)
    };
    virtual void AppendRivalActions(GameContext& ctx, std::vector<RivalAction>& actions) { (void)ctx, (void)actions; }
    /// The boss's portrait / the ringing phone on the HUD was clicked.
    virtual void HudBossClicked() {}
    virtual void HudPhoneClicked() {}
    /// The leader in the HUD's top left: the capo, or the first man of the gang while there is none.
    const Agent* HudCapo();
    /// The man in the HUD's bottom left panel: the capo if he is selected, else the first selected man.
    const Agent* FirstSelected();
    /// The HUD's function bar: put back what is left in the magazine and load a full one from the stock.
    void ReloadSelected();
    void CrouchSelected();     // F3 / C
    void SecondarySelected();  // F4
    /// The HUD's "stand": the selected men stop walking and fighting.
    void StopSelected();
    /// Hires the first man waiting in one of your businesses that the family can pay (and arm: his weapon needs
    /// ammunition from the stock), as the HIRE button does. False if there is none.
    bool HireOne();
    /// Switches one of the systems on or off during play (Lua reborn.setfeature; saved with the game).
    bool SetFeature(GameContext& ctx, const std::string& name, bool on);
    bool HasFeature(const std::string& name) const;
    /// The economy, or null while it is switched off.
    float WorldTime() const { return mWorldTime; }
    int PeopleCount() const override {
        int n = 0;
        for (const Agent& a : mWorld.Agents()) n += a.alive && !a.removed;
        return n;
    }
    Economy* ActiveEconomy() { return mFeatures.economy && mEconomy.Ready() ? &mEconomy : nullptr; }
    /// Shows a business's panel; with `dealUnits` also the store manager's dialog for these units.
    void OpenBusinessPanel(int business, const std::vector<int>* dealUnits);
    void OpenHireDialog(int unitId) { mHireAgent = unitId; }

    /// The family's capo (the leader in the field): the first unit of the gang. Conquest: the scripts' capo.
    virtual int CapoId() const { return mPlayerIds.empty() ? 0 : mPlayerIds.front(); }
    /// Your family's leaders (game/families/leaders.h): the capo and the caposottos against the men of your gang.
    leaders::Count PlayerLeaders() const { return leaders::Tally(mFamily, mWorld, CapoId(), mPlayerIds); }
    /// Every update: the caposotto slots, the capo's experience limit (the map's MaxCapoXP). Conquest also
    /// keeps the rival families' leaders.
    virtual void UpdateLeaders(GameContext& ctx);
    /// A message the original shows big in the middle of the screen (default: the message line).
    virtual void Notice(const std::string& text) { Say(text); }
    /// The medikit stock of the agent's family when the game keeps one for it (the original scripts' AI families),
    /// else null.
    virtual int* FamilyMedikits(const Agent& agent) { (void)agent; return nullptr; }
    static constexpr int kOwnMedikits = 3;   // Reborn: medikits of an enemy without a family stock (30 HP each)
    /// Switches the Dynasty on (beauties among the civilians; `save`: a saved game's [Dynasty]).
    void StartDynasty(GameContext& ctx, const IniFile* save);
    Dynasty::FamilyView DynastyView();

    World mWorld;
    GameFeatures mFeatures;
    FamilySystem mFamilySystem;   // every family of the game (game/families/family.h); family 0 is the player's
    Family& mFamily = mFamilySystem.Player();   // the player's family (valid when mFeatures.family)
    Economy mEconomy;             // valid when mFeatures.economy
    Dynasty mDynasty;             // valid when mFeatures.dynasty
    bool mDynastyStarted = false;
    float mTime = 0;
    float mTestHurtAt = -1, mTestHurtDamage = 0;   // [Test] HurtLeader
    float mTestAttackCivilianAt = -1;              // [Test] AttackCivilian
    float mTestPoliceChaseAt = -1;                 // [Test] PoliceChase = seconds, x, z ...
    Vec3 mTestPoliceRunTo;                         // ... where the gang runs once a cop is after one of them
    int mTestPoliceStep = 0;                       // 1: walking to the cops, 2: running away
    float mTestHitToHireAt = -1;                   // [Test] HitToHire = seconds (W.4b)
    int mTestHitToHireTarget = 0;                  // ... the man for hire your first man hits
    // [Test] Prospects = seconds (W.2a): the street mix then, the table places taken over the next minute, then your
    // first man hits the nearest prospect in the street once: he must not join
    float mTestProspectsAt = -1;
    float mTestProspectsUntil = 0;                 // ... the end of the minute watching the tables
    int mTestProspectsStep = 0;                    // 1: watching the tables, 2: hitting
    std::vector<int> mTestTableMen;                // the men at the tables already reported
    void TestProspects();
    // [Test] Crowd = seconds (W.2b): from then on the clock runs from 20 h at 12 game hours in 3 minutes; target and
    // count every 30 s
    float mTestCrowdAt = -1;
    float mTestCrowdNext = 0, mTestCrowdEnd = 0, mTestCrowdSpeed = 0;
    void TestCrowd(GameContext& ctx);
    // [Test] Panic = seconds (W.2c): your first man's shot into the air scares the civilians round him; 15 s later how
    // many of them still panic
    float mTestPanicAt = -1;
    bool mTestPanicFired = false;                  // the shot is fired: the next time is the look 15 s later
    std::vector<int> mTestPanicked;                // the civilians the shot panicked
    void TestPanic();
    // [Test] Talk = seconds (W.2d): from then on for 90 s every civilian's look finds a partner (talkChance 1); each
    // talk's start, the men facing each other and its end, then a summary
    float mTestTalkAt = -1;
    float mTestTalkEnd = 0, mTestTalkChance = 0;
    struct TestTalk {
        int a = 0, b = 0;
        float since = 0;
    };
    std::vector<TestTalk> mTestTalks;              // the talks going on
    int mTestTalkStarted = 0, mTestTalkEnded = 0, mTestTalkFaced = 0;
    float mTestTalkLongest = 0;
    int mTestTalkWatch = 0;                        // the camera looks at him and his partner while they talk
    void TestTalks(GameContext& ctx);
    // [Test] StationAlarm = seconds (W.1b): the family wanted, your first man walks into the nearest police station,
    // then the station's nearest cop
    float mTestStationAlarmAt = -1;
    int mTestStationLooks = 0;                     // ... then every 5 s for 2 minutes: who stands in the station
    int mTestStationCop = 0;
    void TestStationAlarm();
    std::vector<float> mTestExtortAt;              // [Test] Extort = seconds, ...
    float mTestCrouchAt = -1;                      // [Test] Crouch = seconds
    float mTestCarDamageAt = -1, mTestCarDamage = 0;   // [Test] CarDamage = seconds, amount: the car nearest your gang
    float mTestSecondaryAt = -1;                   // [Test] Secondary = seconds
    float mTestMattressesAt = -1, mTestContractAt = -1;   // [Test] Mattresses / Contract = seconds (Q.9)
    float mTestBombAt = -1;                        // [Test] Bomb = seconds, x, z: the first Bomber blows up the business there
    Vec3 mTestBombTarget;
    float mTestBribeAt = -1, mTestOfficeAt = -1;   // [Test] Bribe / Office = seconds
    float mTestHurtTypeAt = -1, mTestHurtTypeDamage = 0;   // [Test] HurtType
    float mTestCharInfoAt = -1;                           // [Test] CharInfo = seconds: the leader's info window (P.6)
    bool mModGodMode = false, mModInfiniteAmmo = false;   // the mods' scripts: gang.setgodmode / gang.setinfiniteammo
    float mModDamageBefore = 1.f;                         // ... the difficulty's damage factor god mode put aside
    bool mTestFetchMoney = false;                         // [Test] FetchMoney = 1: the gang picks up money bags (P.5)
    std::string mTestHurtType;
    int mTestHurtFamily = -1;
    std::vector<int> mPlayerIds, mEnemyIds;   // in the order of the scenario file
    std::vector<ModEvent> mModEvents;          // T.7: for the mods' scripts, until the App takes them
    Random mModRandom{19310401};               // T.7: where a mod's man or car appears
    int mCapoXpCap = -1;          // the capo's experience may not pass this (his first + [Logic] MaxCapoXP)
    bool mCapoXpCapSaid = false;
    /// The capo hired this man: he gains experience (0x4978f0).
    void HiredBy(const Agent& recruit);
    /// Your leaders can command one more man like this one (a specialist: fewer than 8).
    bool CanLeadAnother(const Agent& recruit) const;
    /// W.4b, World::onHitForHire: one of your men hit a prospect (W.2a: at a table or in the street) - with the chance
    /// damage x 0.007 he joins your gang for nothing as his hidden type (true: the hit does no harm).
    bool HitForHire(Agent& victim, Agent& attacker, float amount);
    Random mHireRandom{0x4b1e};                // W.4b: its own dice (the fights' stay as they were)
    /// W.4b / W.2a: a prospect won by a hit joins after the agents' update (he becomes his hidden type - a spawn, not
    /// allowed inside World::Update's agent loop where the hit happens).
    struct HitHire {
        int victim = 0, attacker = 0;
        int family = kPlayerFamily;
        float amount = 0;
    };
    std::vector<HitHire> mHitHires;
    bool HitHirePending(int victim) const {
        return std::any_of(mHitHires.begin(), mHitHires.end(), [&](const HitHire& h) { return h.victim == victim; });
    }
    void JoinHitHires();
    /// A computer family's hit hire (ConquestMode): `man` (his hidden type already) joins `family`.
    virtual void JoinFamilyByHit(Agent& man, Agent* attacker, int family, float amount) {
        (void)man, (void)attacker, (void)family, (void)amount;
    }
    /// W.2a: the people in the streets at the start ([Logic] NumCivilians x the day curve of the start hour, 0x5be550).
    int StreetPeople(GameContext& ctx) const;
    /// The day curve (0x5bdc90): the share of [Logic] NumCivilians in the streets at this hour, in percent.
    static float DayCurvePercent(float hour);
    // W.2b (tactical_crowd.cpp): the crowd follows the day during play (World tick 0x5bc0a0)
    bool mCrowdOn = false;                    // prospects (economy + recruiting) and the day curve (original's maps)
    int mCrowdCivilians = 0;                  // [Units] Civilians (the original's [Logic] NumCivilians)
    std::vector<std::string> mCrowdTypes;     // the scenario's civilian types (the townspeople)
    float mCrowdPoor = 0;                     // the level's PoorPercentage
    float mCrowdTicks = 0;                    // world seconds not yet ticked (64 ms ticks)
    std::deque<Vec3> mCrowdDoors;             // where people went in (World +0x64): the next ones come out there
    std::unordered_set<int> mCrowdIds;        // the townspeople and prospects of the crowd (spawned at the start or here)
    struct CrowdLeaver {
        int agentId = 0;
        Vec3 door;
        float since = 0;                      // world time he set off
    };
    std::vector<CrowdLeaver> mCrowdLeavers;   // people too many on their way into a building
    std::vector<Vec3> mCrowdEntrances;        // the level's building doors (Level::BuildingEntrance)
    int mCrowdCame = 0, mCrowdWent = 0;       // since the last report ([Test] Crowd)
    Random mCrowdRandom{0x2b2b};              // its own dice: the fights' stay as they were
    void StartCrowd(GameContext& ctx, bool prospects);
    void UpdateCrowd(GameContext& ctx, float dt);
    /// A townsman or prospect of the crowd: counted against the day's target.
    bool CrowdMember(const Agent& a) const;
    /// ... and nobody needs him: he may be sent away.
    bool CrowdFree(const Agent& a) const;
    int CrowdTarget(GameContext& ctx) const;
    int CrowdCount() const;
    void CrowdArrive(GameContext& ctx);
    void CrowdLeave();
    std::vector<int> mPoliceStations;         // W.1b: the economy's police station businesses (World::policeStationAt)
    std::vector<int> mOpenBuildings;

    // T.8 (tactical_alerts.cpp): every minimap alert is kept in a list (the last 20, key L or the HUD's button
    // under the minimap; a click on one looks there). Modes with alerts call RecordAlert; a message shown within a
    // few seconds of it names it (NoteAlertText: Say and the scripts' messages).
    /// `text`: what it is about (else the message shown with it); `own`: Reborn's own alert (TacticalMode shows it on
    /// the minimap itself; the conquest's are shown by the conquest).
    void RecordAlert(const Vec3& where, const std::string& text = "", bool own = false);
    void NoteAlertText(const std::string& text);

    /// Sends the man to pick up the crate (as a right click on it); false if there is none. CrateWanted: no man
    /// is on his way to it yet (milestone 9D.12).
    bool FetchCrate(Agent& a, int crateId, bool run);
    bool CrateWanted(int crateId) const;

private:
    // setup
    void SpawnPlayerUnits(const IniFile& ini);
    void SpawnEnemies(const IniFile& ini);
    void SpawnPlayerCar(GameContext& ctx, const IniFile& ini);
    void OpenBuildings(GameContext& ctx, const IniFile& ini);
    void SpawnPolice(GameContext& ctx);
    void SpawnNewsBoys(GameContext& ctx);
    void HoldFireSelected();
    /// Keys 0-9 (Q.10, the original's Team0-9): Ctrl defines the group from the selected men, the key selects it,
    /// pressed twice quickly the camera goes to it.
    void SelectionGroupKey(GameContext& ctx, int group, RtsCamera& camera, bool define);
    /// Key X / a click on a bullet row (Q.10): the family's bullets; toggle = the next stock that is not empty.
    void SetBulletPool(int pool, bool toggle);
    /// Q.10, Settings "Car driving: W A S D keys": the one selected car of yours with a driver goes by the keys
    /// (the original's Vehicle_Up / Down / Left / Right) and the camera follows it; E turns the view with it.
    void UpdateKeyDriving(GameContext& ctx, float dt);
    bool KeysDriveCar() const override { return mKeyDrivenCar != 0; }
    int mKeyDrivenCar = 0;
    bool mCameraTurnsWithCar = false;
    /// The family stock a man's magazine came from (his bullet type for guns).
    int AmmoPoolOf(const Agent& a) const;
    std::array<std::vector<int>, 10> mGroups;
    int mLastGroup = -1;
    float mLastGroupAt = -10.f;
    /// Key M (the original's "Move Camera To Last Action"): where the latest alert was; modes with alerts override.
    virtual bool LastActionPosition(Vec3& where) const { (void)where; return false; }
    /// Key H: the camera to the player's safehouse; pressed again, to the next one (mLastHouse).
    void GoToHouse(GameContext& ctx);
    // Milestone Q.10: the original's W A S D turn the selected men (CONTROLS: "W A S D with men selected: Turn them")
    bool KeyTurnsMen(GameContext& ctx, SDL_Keycode key);
    bool KeysTurnMen() const override;
    void CentreView(GameContext& ctx) override;   // a tap of Space: the view to the selection
    bool mKeysTurnMen = false;
    int mLastHouse = -1;
    /// Q.9: the safehouse's function bar (0x428b20): lock / unlock its door, to the mattresses / stand down (all
    /// your safehouses), put out a contract, the family's auto attack.
    void DrawSafehouseRow(GameContext& ctx, Business& b, float x, float y, std::string& hint);
    void UpdateLocks();
    bool PutOutContract(Agent& target);
    void PayBounty(Agent& victim, Agent* killer);
    bool mContractMode = false;              // the next left click names the man to put a contract on
    float mContractReadyAt = 0;              // world time the next contract may be put out
    static constexpr int kContractCost = 20000;     // 0x56ef4e: 0x4e20
    static constexpr float kContractPause = 60.f;   // the button's [mm:ss]: the next contract after a minute
    void RestoreUnits(GameContext& ctx, const IniFile& save);

    // automated test sequence: walk -> board -> drive -> unload
    void StartTestSequence(const IniFile& ini);
    void UpdateTestSequence(GameContext& ctx);

    // selection and orders
    bool IsDragBox() const;
    void ClearSelection();
    void ClickSelect(GameContext& ctx, int windowX, int windowY, bool addToSelection);
    void BoxSelect(GameContext& ctx);
    /// `attack`: the target button or Alt - whoever is clicked gets attacked, neutral people too (not your own
    /// family or its allies)
    void GiveOrder(GameContext& ctx, int windowX, int windowY, bool run, bool attack = false);
    /// The move part of an order: the men walk there (spread out), the selected cars drive there.
    void MoveUnitsTo(const std::vector<Agent*>& units, const Vec3& target, bool run);
    /// Can the selected men be ordered to attack this man? Enemies always; neutral people with `attack`; your own
    /// men and those of an allied family never (your boss's household: MayTurnOn).
    bool Attackable(const Agent& target, bool attack) const;
    /// A forced attack on this man of your boss's household is allowed (the SANDBOX: you take his place).
    virtual bool MayTurnOn(const Agent& agent) const { (void)agent; return false; }
    Agent* AgentUnderCursor(GameContext& ctx, int windowX, int windowY);
    void UnloadSelectedCars();
    bool CarWithPassengersSelected();
    void DrawSelectionBox(GameContext& ctx);
    /// Acts on what was clicked on the HUD.
    void HandleHudActions(GameContext& ctx, const HudActions& actions);

    // economy (game/economy/economy.h): business panel, store manager dialog, money popping up
    void StartEconomy(GameContext& ctx, const IniFile* save);
    void UpdateEconomy(GameContext& ctx, float dt);
    void UpdateThieves();
    // the Bomber's time bomb (milestone 9D.9, tactical_bombs.cpp)
    struct BombJob {
        int agentId = 0;
        bool disarm = false;
        int business = -1;          // place: the business to blow up
        int bombId = 0;             // disarm: the bomb
        Vec3 spot;                  // where he works
        float workStart = -1;       // world time he knelt down (-1: still walking)
    };
    std::vector<BombJob> mBombJobs;
    struct Ruin {
        int business = -1;
        float since = 0;            // world time it went up (the shell shows once the fire ball covers it)
    };
    std::vector<Ruin> mRuins;
    /// "placetimebomb" / "disarmbomb" if a right click there would be that for the selected men, else "".
    std::string BombCursor(const Vec3& ground, bool force);
    /// A right click with a Bomber selected: plants a bomb at a business that is not the family's (Ctrl: also one
    /// nobody owns), or defuses a bomb; true if it was one of those.
    bool BombOrder(const Vec3& ground, std::vector<Agent*>& units, bool run, bool force);
    bool StartBombJob(Agent& bomber, const Vec3& ground, bool force, bool run);
    /// The business a Bomber of `family` may blow up at this point (not his family's; `force`: also one nobody
    /// owns), or null.
    Business* BombTarget(const Vec3& ground, int family, bool force);
    void UpdateBombs();
    void BombExploded(const World::TimeBomb& bomb);
    void WriteBombs(SaveWriter& out) const;
    // the Businessman and the Lawyer (milestone 9D.10, tactical_specials.cpp): bribing civilians, sitting in office
    struct BribeJob {
        int agentId = 0, civilianId = 0;
        float since = 0, nextPath = 0;
        bool waits = false;          // the civilian stopped for him
    };
    std::vector<BribeJob> mBribeJobs;
    struct OfficeJob {
        int agentId = 0;
        Vec3 chair;
    };
    std::vector<OfficeJob> mOfficeJobs;
    // crates the dead leave (milestone 9D.12): a man sent to pick one up
    struct CrateJob {
        int agentId = 0, crateId = 0;
        float since = 0;
    };
    std::vector<CrateJob> mCrateJobs;
    /// The crate's stock goes to the family; "YOU GOT %d ..." with reward.wav (0x4877b0).
    void PickUpCrate(const World::Crate& crate);
    Random mSpecialRandom{0x9d10};
    /// A selected man who can bribe (BribeCost > 0), or null.
    const Agent* SelectedBriber() const;
    bool CanBeBribed(const Agent& civilian) const;
    /// "bribe" / "inoffice" for the cursor, or "".
    std::string SpecialCursor(const Agent* clicked, const Vec3& ground);
    /// Milestone P.2: PickGround, and also which building the view ray hits first (a tall house in front hides the
    /// one behind it). PickedBusiness(ground) answers that building's business for this ground point, else the
    /// business on the ground there (the street in front of it, or a point not picked with PickAt).
    bool PickAt(GameContext& ctx, int windowX, int windowY, Vec3& ground);
    Business* PickedBusiness(const Vec3& ground);
    Vec3 mPickedGround{-1e9f, 0, -1e9f};
    int mPickedBuilding = -1;
    /// A right click with a businessman or lawyer selected: bribe the civilian, or sit in the family's safehouse
    /// office; true if it was one of those.
    bool SpecialOrder(Agent* clicked, const Vec3& ground, std::vector<Agent*>& units, bool run);
    void UpdateSpecials();
    // milestone P.7: a group sent somewhere together walks at the pace of its slowest man; who gets more than a few
    // metres ahead of the last one slows down until the group is together again (Reborn's formation)
    struct March {
        std::vector<int> ids;
        int targetAgent = 0;   // an attack: the man they go for (else they walk to their places)
    };
    void StartMarch(const std::vector<Agent*>& units, int targetAgent);
    void LeaveMarches(const std::vector<Agent*>& units);
    void UpdateMarches();
    std::vector<March> mMarches;
    // milestone P.8: the Chief of Police of every police station (modes/tactical/tactical_police.cpp)
    struct ChiefVisit {
        enum class State { Home, ToSafehouse, Waiting, Raiding, ToBusiness, Back };
        int chiefId = 0;
        int station = -1;                 // business index of his police station
        Vec3 home;
        State state = State::Home;
        int family = -1;                  // the family he visits
        int safehouse = -1, target = -1;  // its safehouse; the business he is at / going to
        std::vector<int> cops, visited;
        float deadline = 0, nextStroll = 0;
        bool impatientSaid = false;
        int lastDay = -1;
    };
    void StartPolice();
    void UpdatePolice(GameContext& ctx);
    /// The police's interest in your family as a message when it starts and when it jumps to the top (Reborn).
    void NoteWanted();
    float mWantedNoted = -1;   // the level the last NoteWanted saw (-1: not yet - no message for a loaded level)
    void StartChiefVisit(ChiefVisit& v);
    void ChiefGoTo(ChiefVisit& v, int business);
    /// Where the Chief of Police stands in a safehouse: before the boss's desk. False: anywhere inside.
    bool ChiefSpot(const Business& b, Vec3& spot) const;
    /// The office chair of your safehouse (the cost map's work spot behind the desk), for a man who sits down there.
    bool OfficeChair(const Business& b, Vec3& chair) const;
    /// May this man sit in the office: a businessman or lawyer (InOfficeBoost / InShopBoost), or your capo.
    bool CanSitInOffice(const Agent& a) const;
    void ChiefRaid(ChiefVisit& v);
    void ChiefGoHome(ChiefVisit& v);
    void ChiefAnswered(int visit, bool paid);
    void DrawChiefDialog(GameContext& ctx);
    /// A blue alert on the minimap (the Chief of Police waiting, every 2 s like 0x49c970); modes with a minimap
    /// alert list override it.
    virtual void MinimapAlert(const Vec3& where) { (void)where; }
    /// A magic pack was picked up (world.spawnmagicpack): its script runs (ConquestMode).
    virtual void PackScript(const std::string& script, const std::string& argument) { (void)script; (void)argument; }
    float mNextChiefAlert = 0;
    /// The visits in a saved game: [ChiefN] State, Family, Safehouse, Target, Left, LastDay (applied by StartPolice).
    void WriteChiefs(SaveWriter& out) const;
    void RestoreChief(ChiefVisit& v, const IniFile::Section& saved);
    std::vector<IniFile::Section> mSavedChiefs;
    /// The chief waiting in one of your safehouses (state Waiting) you may talk to: the visit's index, else -1.
    int TalkableChief(const Agent& agent) const;
    bool ChiefOrder(Agent& clicked, const std::vector<Agent*>& units, bool run);
    std::vector<ChiefVisit> mChiefs;
    bool mPoliceStarted = false;
    bool mChiefAllowed = true;   // [Units] Chief (the sandbox can switch the Chief of Police off)
    int mChiefDialog = -1;                // the visit whose "Pay your 'taxes'" dialog is open
    int mChiefTalker = 0, mChiefTalkVisit = -1;   // your man on his way to the chief
    float mTestChiefAt = -1;              // [Test] ChiefVisit = seconds[, pay|refuse]
    int mTestChiefAnswer = 0;             // 1 pay, 2 refuse (the dialog answered for the test)
    void ReadBomb(const IniFile::Section& section);
    void DrawBusinessPanel(GameContext& ctx);
    /// Milestone P.6: the selected man's info window (the original's "XP PROGRESS", 0x455670).
    void DrawCharacterInfo(GameContext& ctx);
    void DrawDealDialog(GameContext& ctx);
    /// The man of the deal (mDealUnits) closest to the business's store manager, or null.
    Agent* DealingMan(const Business& b);
    void DrawMoneyPops(GameContext& ctx);
    void QueueRecruitMarkers(GameContext& ctx);
    void DrawRecruitLabels(GameContext& ctx);
    void DrawHireDialog(GameContext& ctx);
    void DrawWeaponShop(GameContext& ctx);
    /// The family's stock pays for a reload (World::onReload).
    int ReloadFromStock(Agent& agent, const WeaponDef& weapon);
    /// [F1]: the selected wounded units use medikits (World::StartHealing).
    void HealSelected();
    /// True if the mouse (window pixels) is over one of the economy's panels.
    bool OverEconomyPanel(GameContext& ctx, int windowX, int windowY) const;

    // dynasty (game/families/dynasty.h): the capo talks to a beauty, the proposal dialog, the wedding, children
    /// Right click on a beauty, a priest or your wife with the capo selected; true if it was one of those.
    bool DynastyOrder(Agent* clicked, const std::vector<Agent*>& units, bool run);
    /// A right click on somebody to talk to (the conquest's boss): the men go to him. False: not such a man.
    virtual bool TalkOrder(Agent& clicked, const std::vector<Agent*>& units, bool run) {
        (void)clicked, (void)units, (void)run;
        return false;
    }
    /// Your men got another order: a walk to talk to somebody is off (a new TalkOrder may follow at once).
    virtual void TalkOrderEnded() {}
    /// The cursor shows "talk" over him.
    virtual bool TalksTo(const Agent& agent) const { (void)agent; return false; }
    void UpdateDynasty(GameContext& ctx);
    void DrawProposal(GameContext& ctx);
    void DrawBeautyHint(GameContext& ctx);
    /// The original's cursor icon (user_interface/targeticons/) for what a right click would do on the man or
    /// car under the mouse, and his corner brackets; "" = a plain walk.
    std::string CursorAction(GameContext& ctx, int windowX, int windowY);
    void DrawCursorAction(GameContext& ctx);
    void AcceptProposal();
    void ApproachBeauty(Agent& capo, Agent& beauty, bool run);
    void TestDynasty();
    void SpawnBeauties(GameContext& ctx);
    bool mBeautiesSpawned = false;
    int mPendingPriest = 0;                  // P.9: the capo walks into the church to this priest for the wedding
    float mPendingPriestSince = 0;
    /// The wedding as the original wants it (0x4bcc50): the capo in the church within 4 m of the priest; from
    /// further away he walks there first (his fiancee follows him).
    void OrderWedding(Agent& capo, Agent& priest, bool run);
    int mPendingBeauty = 0;                  // the capo walks to this beauty ...
    int mProposalBeauty = 0;                 // ... and her proposal is open
    float mProposalOpenedAt = 0;
    bool mTestDynasty = false;               // [Test] Dynasty = 1: the automated run marries and has a child
    float mTestReportFamiliesAt = -1;        // [Test] ReportFamilies = seconds: log who is left of each family
    float mTestReportXpAt = -1;              // [Test] ReportXp = seconds: log everybody's experience and level
    float mTestAddXpAt = -1, mTestAddXp = 0; // [Test] AddXp = seconds, xp: each of your men gets it three times
    float mTestBuyAt = -1;                   // [Test] BuyWeapon = seconds, weapon[, weapon ...]: buy for every man
    std::vector<std::string> mTestBuy;
    float mTestShopAt = -1;                  // [Test] OpenShop = seconds: the weapon shop of your arms dealer
    float mTestDynastyAt = 0;

    struct MoneyPop {
        Vec3 position;
        std::string text;
        float born = 0;
        bool big = false;
    };
    std::vector<MoneyPop> mMoneyPops;
    float mWorldTime = 0;                    // simulated seconds (stands still while TimeScale is 0)
    int mInfoBusiness = -1;                  // business shown in the panel
    int mDealBusiness = -1;                  // store manager dialog open for this business
    int mPendingDeal = -1;                   // the selected units walk to this business's store manager
    std::vector<int> mDealUnits;
    struct Rect { float x = 0, y = 0, w = 0, h = 0; };
    Rect mInfoRect, mDealRect, mHireRect, mShopRect, mProposalRect;   // canvas rectangles of the panels drawn last frame
    Rect mCharInfoRect;
    int mCharInfoAgent = 0;                  // whose info window is open (P.6), 0: none
    int mHireAgent = 0;                      // recruit whose "hire" dialog is open
    /// Q.7: a favour (the original's Prospect FavorCycle, gangland.exe 0x4985e0): a man for hire walks to your
    /// safehouse, asks the boss for a favour (40) - kill one or two men of a rival family within 160 s - and joins
    /// you for nothing when it is done (86). W.3c: the man is a free street prospect (0x497282) where the map has them,
    /// and he joins as his hidden type (World::ConvertProspect, 0x497a65).
    struct Favor {
        enum class State { None, Walking, Asking, Waiting } state = State::None;
        int prospectId = 0;
        Vec3 door;                           // the safehouse he walks to
        float until = 0;                     // world time the step ends
        float nextTry = 90;                  // world time of the next look for a man to ask
        std::vector<int> targets;            // the men to kill
        bool dialog = false;                 // the request is on the screen
    } mFavor;
    bool mFavorTested = false;
    Random mFavorRandom{0x6a4f};            // its own dice: the fights' stay as they were
    void UpdateFavor(GameContext& ctx);
    void EndFavor(const char* why);
    void AcceptFavor();
    void DrawFavorDialog(GameContext& ctx);
    float mDialogSince = -1;                 // real time the open dialog came up (automated tests close it)
    int mShopBusiness = -1;                  // weapon shop open at this business ...
    std::vector<int> mShopUnits;             // ... for these men (game/characters/weapon_upgrades.h)
    std::string mShopType;                   // the character type whose weapons are shown
    std::vector<int> mShopTypeMen;           // a man of each type in the shop's type row (his portrait is its picture)
    int mShopPage = 0, mShopSelected = 0;
    // milestone G.5: the display models (weapons/*_ui.mmo) of the cards on show, drawn into pictures each frame
    std::vector<std::string> mShopModels;
    int mShopCardSelected = -1;   // which of them is the selected weapon (it turns all the way round)
    static constexpr int kShopViewKey = 1000;   // Renderer::ModelViewTexture keys kShopViewKey + card

    enum class TestStep { Walk, Board, Drive, Done };
    struct TestSequence {
        bool active = false, hasMove = false, run = false, board = false, hasDrive = false, unload = false,
             selectCar = false;   // [Test] SelectCar = 1: the boarded car stays selected (for --key tests)
        bool follow = false;
        bool steal = false;    // [Test] StealCar = 1: board the nearest car of the traffic instead of your own
        // [Test] KeyDrive = throttle,steer,seconds; ... : after boarding, the keys as if held (Q.10 key driving)
        std::vector<std::array<float, 3>> keyDrive;
        float keyDriveFrom = -1;
        size_t keyDrivePhase = 0;
        float widestGap = 0;  // the gang at most this far apart on the way (P.7)
        float reorder = 0;     // [Test] Reorder = S: every S seconds a move order as by the mouse (their answers)
        float nextReorder = 0;
        int reorders = 0;
        int carId = 0;         // the car the gang boards
        Vec3 moveTo, driveTo;
        TestStep step = TestStep::Walk;
    };
    TestSequence mTest;

    Hud mHud;
    bool mTargetMode = false;    // the HUD's target button: the next left click attacks
    Minimap mMinimap;
    bool mMinimapVisible = true;  // ui.showminimap
    float mMinimapComposedAt = -1;   // real seconds: the picture is made 20 times a second (milestone 9.6)
    bool mMinimapDirty = true;    // the walk grid changed (a building opened): new map picture
    bool mFogOfWar = true;        // [Scenario] FogOfWar = 0 turns the original's black unexplored city off
    std::string mRestoredFog;     // a saved game's explored parts, applied once the minimap has its map
    /// False where your men have never been (with the fog of war on): nothing there is shown.
    bool Seen(const Vec3& position) const;
    void UpdateMinimap(GameContext& ctx);
    void UpdateMinimapBusinesses(GameContext& ctx);   // whose business is whose, as outlines

    // T.1: the map of the whole city (M), tactical_city_map.cpp; the game runs on behind it
    CityMap mCityMap;
    bool mCityMapOpen = false;
    bool mCityMapFitted = false;      // the view was fitted to the screen once (it is kept between openings)
    int mCityMapPressX = 0, mCityMapPressY = 0, mCityMapLastX = 0, mCityMapLastY = 0;   // window pixels
    bool mCityMapPressed = false, mCityMapDragged = false;
    CityMap::Rect mCityMapScreen;     // the visible canvas (canvas units) of the last drawing
    float mCityMapWindowW = 1, mCityMapWindowH = 1;
    void ToggleCityMap(GameContext& ctx);
    /// Events while the map is open (all of them except Pause end here).
    bool CityMapEvent(GameContext& ctx, const SDL_Event& e);
    void DrawCityMap(GameContext& ctx);
    void DrawRivals(GameContext& ctx);   // "See everything"
    void CityMapCanvas(int windowX, int windowY, float& x, float& y) const;

    // T.3: the roster of your men and the list of your businesses, the idle men key (tactical_roster.cpp);
    // T.4: the game speed and its HUD strip
    enum class RosterPage { Closed, Men, Empire };
    RosterPage mRoster = RosterPage::Closed;
    RosterPage mRosterLast = RosterPage::Men;   // the page Tab / the HUD opens next time
    bool mRosterIdleOnly = false;               // the men page: only those without an order
    int mRosterScroll = 0;                      // the first row shown
    int mRosterRows = 0, mRosterFits = 1;       // rows of the list and how many fit (last drawing)
    std::array<int, 2> mRosterSort{{-1, -1}};   // per page: the column sorted by (-1: the game's order) ...
    std::array<bool, 2> mRosterSortDown{};      // ... and which way
    int mRosterPicked = -1;                     // the row clicked last (agent id / business index) ...
    float mRosterPickedAt = -10;                // ... and when (mTime): a second click soon after is a double click
    int mLastIdleMan = 0;                       // the idle men key goes on after him
    int mGameSpeed = 1;                         // T.4: 1x / 2x / 3x
    bool mPaused = false;
    /// Business index -> world time it was last attacked (one of your men, its store manager, muscle or workers hit by
    /// another family's man or the police there). Saved with the game.
    std::map<int, float> mAttackedAt;
    /// Your takings of each business in the last game day: kIncomeSlots slots of kIncomeSlotSeconds world seconds in a
    /// ring (slot n % kIncomeSlots holds world time [n, n + 1) x kIncomeSlotSeconds). Saved with the game.
    static constexpr int kIncomeSlots = 24;
    static constexpr float kIncomeSlotSeconds = 30.f;   // 24 x 30 s = 12 minutes: the original's day (1/30 h a second)
    std::map<int, std::array<int, kIncomeSlots>> mIncome;
    int mIncomeSlot = 0;                        // the newest slot (absolute number)
    void OpenRoster(RosterPage page);
    /// Events while the roster is open (keys and the wheel end here; the left button goes on to the Ui).
    bool RosterEvent(GameContext& ctx, const SDL_Event& e);
    void DrawRoster(GameContext& ctx);
    void DrawRosterMen(GameContext& ctx, float x, float y, float w, float h);
    void DrawRosterEmpire(GameContext& ctx, float x, float y, float w, float h);
    /// The HUD's strip under the minimap: the game speed (- 2x +) and the buttons for the two pages.
    void DrawTimeBar(GameContext& ctx);
    /// A man without an order: on foot, not walking, fighting, healing, guarding, patrolling or on a special's job.
    bool IdleMan(const Agent& a) const;
    /// What he does, for the roster: "Idle", "Guards the Bar", "Patrol (3 stops)", "In a car" ...
    std::string OrderText(const Agent& a) const;
    /// Where he is: the business he is in or near, else "Street".
    std::string WhereText(const Agent& a);
    /// The idle men key: selects the next idle man and the camera goes to him.
    void NextIdleMan(GameContext& ctx);
    bool SpeedKey(SDL_Keycode key);
    void SetGameSpeed(int speed);
    void NoteIncome(int business, int amount);
    int IncomePerDay(int business);
    void RotateIncome();
    /// World::onHit: an attack on one of your businesses (mAttackedAt).
    void NoteAttack(const Agent& victim, const Agent& attacker);
    void WriteEmpire(SaveWriter& out) const;   // [World] Attacked, Income, IncomeSlot
    void RestoreEmpire(const IniFile& save);

    // T.2: orders over the map (tactical_orders.cpp) - go there, guard a business, a patrol over several stops
    enum MapAction { kMapGo, kMapGuard, kMapPatrolStop, kMapStartPatrol, kMapClearPatrol };
    struct MapMenu {
        bool open = false;
        float x = 0, y = 0;   // canvas units
        Vec3 at;              // the point right clicked (the building's door when it is one)
        int building = -1, business = -1;
    };
    struct MapMenuItem {
        MapAction action;
        float x, y, w, h;
    };
    MapMenu mMapMenu;
    std::vector<MapMenuItem> mMapMenuItems;    // where the last drawing put the menu's lines
    std::vector<Vec3> mPatrolStops;            // the patrol being laid out
    std::map<int, std::vector<int>> mGuards;   // business index -> the men posted there (the dead: holes)
    std::map<int, float> mReinforcedAt;        // business index -> world time reinforcements were sent
    float mGuardsCheckAt = -1;                 // world time UpdateGuards last looked
    /// Your selected men who take orders (`onFoot`: not those in cars).
    std::vector<Agent*> OrderedMen(bool onFoot);
    void OpenMapMenu(GameContext& ctx, float canvasX, float canvasY);
    void MapMenuAction(GameContext& ctx, MapAction action);
    void DrawMapMenu(GameContext& ctx);
    /// Left click on one of your men on the map: selects him (`add`: Shift, to the selection). False: nobody there.
    bool SelectOnMap(const Vec3& at, float radius, bool add);
    void GuardBusiness(GameContext& ctx, const Business& b, const std::vector<Agent*>& men);
    /// The men posted at a business: alive, and all (the dead leave holes until new guards are posted).
    void GuardCount(int business, int& alive, int& posted) const;
    /// Forgets those who left their post; Settings "Reinforcements": idle men run to a guarded business in a fight.
    void UpdateGuards(GameContext& ctx);
    std::string SaveGuards() const;
    void RestoreGuards(const std::string& text);
    /// Like the original: while the selected man is inside an opened building, the world outside it darkens.
    void UpdateInteriorFocus(GameContext& ctx, float dt);
    float mInteriorDarkness = 0;
    std::vector<int> mFocusBuildings;

    // T.8: the alert history (tactical_alerts.cpp)
    struct AlertEntry {
        Vec3 position;
        float at = 0;          // world time of the latest alert there
        std::string text;      // the message shown with it ("" until one comes)
        bool own = false;      // Reborn's own (a business of yours attacked): TacticalMode puts it on the minimap
    };
    std::vector<AlertEntry> mAlertLog;   // the newest first, at most kAlertHistory
    bool mAlertListOpen = false;
    Rect mAlertRect;                     // the list's canvas rectangle drawn last frame
    std::string mAlertNote;              // the last message, for an alert that comes just after it
    float mAlertNoteAt = -100;
    void ToggleAlertList() { mAlertListOpen = !mAlertListOpen; }
    void DrawAlertHistory(GameContext& ctx);
    /// World::onHit: a business of yours (owned or extorted) is attacked - its store manager, its muscle, your guards
    /// or your men in it hit by somebody not of your family: a red alert with "... is under attack!"
    void AlertIfBusinessAttacked(const Agent& victim, const Agent& attacker);
    /// Reborn's own alerts of the last seconds for the minimap (AppendMinimapMarkers).
    void AppendOwnAlerts(std::vector<Minimap::Marker>& markers) const;
    /// The (translated) name of the business nearest to a point (within 40 m of its door), or "".
    std::string AlertPlace(const Vec3& where);
    // T.8: stances and the medikit by himself (tactical_stances.cpp); the enemy under the mouse
    void StanceSelected();         // key K / the HUD's stance button: normal -> aggressive -> defensive
    void AutoMedikitSelected();    // the HUD's medikit-by-himself button: off -> 30 % -> 60 %
    static std::string StanceName(AgentStance stance);
    void DrawAgentTooltip(GameContext& ctx, const Agent& agent);

    Vec3 mMarker;
    float mMarkerTime = -10;
    Vec3 mMarkerTint{0.4f, 1.f, 0.4f};
    bool mDragging = false;
    int mDragStartX = 0, mDragStartY = 0, mDragEndX = 0, mDragEndY = 0;
    int mRightDownX = 0, mRightDownY = 0;
    Uint32 mLastRightClick = 0;
    std::string mMessage;
    float mMessageTime = -10;
};

}  // namespace reborn
