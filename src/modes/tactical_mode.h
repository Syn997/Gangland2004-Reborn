// =====================================================================================================
//  modes/tactical_mode.h - Type = movement: your gang in the living city (select, move, drive, fight)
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
//      Enemy1        = HOODLUM,80,46,90[,WEAPON]  type,x,z,facing[,weapon]; Enemy2, Enemy3 ...
//      Civilians     = 70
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
//      [Features] / [Family]                      the original's family layer (see game/family.h)
//      [Features] Economy = 1                     businesses, customers and income (game/economy.h):
//                                                 left click a building: its business panel; right click a
//                                                 store manager with your men: EXTORT / TAKE OVER dialog
//      [Features] Recruiting = 1                  men for hire in your businesses (right click one), the
//                                                 weapon shop of an arms dealer you own (its store manager),
//                                                 the family's ammunition stocks are used up by shooting
//      [Features] Dynasty = 1                     beauties in the streets, wedding at the church, wife and
//                                                 children (game/dynasty.h): with your capo selected, right
//                                                 click a beauty / a priest / your wife
//
//  Saved games store the gang, enemies, allies, the player's cars and the opened buildings (WriteSave);
//  Start() rebuilds them from ctx.restore instead of the [Units] section.
//
//  Derived modes (modes/shootout_mode.cpp, modes/mission_mode.cpp) reuse all of this and add their own script.
// =====================================================================================================
#pragma once

#include "app/game_mode.h"
#include "game/dynasty.h"
#include "game/economy.h"
#include "game/family.h"
#include "game/leaders.h"
#include "game/world.h"
#include "ui/hud/hud.h"
#include "ui/hud/minimap.h"

#include <string>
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

    // saved games: player units, enemies, allies and the player's cars (civilians and traffic are
    // spawned fresh), opened buildings; see game/save_game.h
    bool CanSave(std::string& reason) const override;
    void WriteSave(SaveWriter& out) override;
    float PlayTime() const override { return mTime; }
    int HeroExperience() const override;
    void AppendViewers(std::vector<Vec3>& out) const override;

protected:
    /// The HUD's layout (valid while drawing the HUD): dialogs of derived modes draw with it.
    HudLayout& HudBoxes() { return mHud.Layout(); }
    /// Derived modes can lock the player out (cinematics).
    virtual bool PlayerInputEnabled() const { return true; }
    /// Simulation speed (1 = normal); derived modes use it for slow motion.
    virtual float TimeScale() const { return 1.f; }

    void Say(const std::string& message);
    Car* PlayerCar();
    /// Average position of the selected units (or of all player units), or the selected car.
    bool SelectionCentre(Vec3& centre, bool allPlayerUnits = false);
    /// "Player2" / "Enemy1" -> the agent spawned for that entry (null if unknown or not spawned).
    Agent* UnitByName(const std::string& name);
    void DrawHealthBars(GameContext& ctx);

    /// Makes one more building walkable inside during play (it is drawn open while your units are in it).
    bool OpenBuildingNow(GameContext& ctx, int buildingId);

    /// The original's HUD (ui/hud/hud.h): fills what it shows. Derived modes add the boss's portrait, the
    /// info line, the phone ... and call this first.
    virtual void FillHud(GameContext& ctx, HudState& state);
    /// ui.showminimap: the original's scripts can hide the minimap.
    void ShowMinimap(bool on) { mMinimapVisible = on; }
    /// What the minimap marks besides people (the boss, alerts, the job's targets): conquest adds its own.
    virtual void AppendMinimapMarkers(GameContext& ctx, std::vector<Minimap::Marker>& markers) {
        (void)ctx;
        (void)markers;
    }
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
    Economy* ActiveEconomy() { return mFeatures.economy && mEconomy.Ready() ? &mEconomy : nullptr; }
    /// Shows a business's panel; with `dealUnits` also the store manager's dialog for these units.
    void OpenBusinessPanel(int business, const std::vector<int>* dealUnits);
    void OpenHireDialog(int unitId) { mHireAgent = unitId; }

    /// The family's capo (the leader in the field): the first unit of the gang. Conquest: the scripts' capo.
    virtual int CapoId() const { return mPlayerIds.empty() ? 0 : mPlayerIds.front(); }
    /// Your family's leaders (game/leaders.h): the capo and the caposottos against the men of your gang.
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
    FamilySystem mFamilySystem;   // every family of the game (game/family.h); family 0 is the player's
    Family& mFamily = mFamilySystem.Player();   // the player's family (valid when mFeatures.family)
    Economy mEconomy;             // valid when mFeatures.economy
    Dynasty mDynasty;             // valid when mFeatures.dynasty
    bool mDynastyStarted = false;
    float mTime = 0;
    float mTestHurtAt = -1, mTestHurtDamage = 0;   // [Test] HurtLeader
    float mTestAttackCivilianAt = -1;              // [Test] AttackCivilian
    std::vector<float> mTestExtortAt;              // [Test] Extort = seconds, ...
    float mTestCrouchAt = -1;                      // [Test] Crouch = seconds
    float mTestHurtTypeAt = -1, mTestHurtTypeDamage = 0;   // [Test] HurtType
    std::string mTestHurtType;
    int mTestHurtFamily = -1;
    std::vector<int> mPlayerIds, mEnemyIds;   // in the order of the scenario file
    int mCapoXpCap = -1;          // the capo's experience may not pass this (his first + [Logic] MaxCapoXP)
    bool mCapoXpCapSaid = false;
    /// The capo hired this man: he gains experience (0x4978f0).
    void HiredBy(const Agent& recruit);
    /// Your leaders can command one more man like this one (a specialist: fewer than 8).
    bool CanLeadAnother(const Agent& recruit) const;
    std::vector<int> mOpenBuildings;

private:
    // setup
    void SpawnPlayerUnits(const IniFile& ini);
    void SpawnEnemies(const IniFile& ini);
    void SpawnPlayerCar(GameContext& ctx, const IniFile& ini);
    void OpenBuildings(GameContext& ctx, const IniFile& ini);
    void SpawnPolice(GameContext& ctx);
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
    /// Can the selected men be ordered to attack this man? Enemies always; neutral people with `attack`.
    static bool Attackable(const Agent& target, bool attack);
    Agent* AgentUnderCursor(GameContext& ctx, int windowX, int windowY);
    void UnloadSelectedCars();
    void DrawSelectionBox(GameContext& ctx);
    /// Reborn's information about a selected car (who is inside); the original HUD has no car panel.
    void DrawCarPanel(GameContext& ctx);
    /// Acts on what was clicked on the HUD.
    void HandleHudActions(GameContext& ctx, const HudActions& actions);

    // economy (game/economy.h): business panel, store manager dialog, money popping up
    void StartEconomy(GameContext& ctx, const IniFile* save);
    void UpdateEconomy(GameContext& ctx, float dt);
    void UpdateThieves();
    void DrawBusinessPanel(GameContext& ctx);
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

    // dynasty (game/dynasty.h): the capo talks to a beauty, the proposal dialog, the wedding, children
    /// Right click on a beauty, a priest or your wife with the capo selected; true if it was one of those.
    bool DynastyOrder(Agent* clicked, const std::vector<Agent*>& units, bool run);
    /// A right click on somebody to talk to (the conquest's boss): the men go to him. False: not such a man.
    virtual bool TalkOrder(Agent& clicked, const std::vector<Agent*>& units, bool run) {
        (void)clicked, (void)units, (void)run;
        return false;
    }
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
    int mHireAgent = 0;                      // recruit whose "hire" dialog is open
    int mShopBusiness = -1;                  // weapon shop open at this business ...
    std::vector<int> mShopUnits;             // ... for these men (game/weapon_upgrades.h)
    std::string mShopType;                   // the character type whose weapons are shown
    int mShopPage = 0, mShopSelected = 0;

    enum class TestStep { Walk, Board, Drive, Done };
    struct TestSequence {
        bool active = false, hasMove = false, run = false, board = false, hasDrive = false, unload = false;
        bool follow = false;
        bool steal = false;    // [Test] StealCar = 1: board the nearest car of the traffic instead of your own
        int carId = 0;         // the car the gang boards
        Vec3 moveTo, driveTo;
        TestStep step = TestStep::Walk;
    };
    TestSequence mTest;

    Hud mHud;
    bool mTargetMode = false;    // the HUD's target button: the next left click attacks
    Minimap mMinimap;
    bool mMinimapVisible = true;  // ui.showminimap
    bool mMinimapDirty = true;    // the walk grid changed (a building opened): new map picture
    bool mFogOfWar = true;        // [Scenario] FogOfWar = 0 turns the original's black unexplored city off
    std::string mRestoredFog;     // a saved game's explored parts, applied once the minimap has its map
    /// False where your men have never been (with the fog of war on): nothing there is shown.
    bool Seen(const Vec3& position) const;
    void UpdateMinimap(GameContext& ctx);
    /// Like the original: while the selected man is inside an opened building, the world outside it darkens.
    void UpdateInteriorFocus(GameContext& ctx, float dt);
    float mInteriorDarkness = 0;
    std::vector<int> mFocusBuildings;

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
