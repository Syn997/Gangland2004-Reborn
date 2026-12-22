// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/economy/economy.h - Businesses, customers and income (the original's rules, milestone 7.2)
// =====================================================================================================
//  Every building of the map whose buildings.ini id appears in data/text/businessproperties is a
//  business part; a "_front" model and the "_back" model behind it make one business (see
//  game/economy/business_catalog.h). What the original does (reverse engineered from gangland.exe):
//
//  Customers (FUN_0048f440, the civilian update)
//      A civilian walking past an open business goes in with CivilianEnterProbability % and stays
//      inside. Every 5 seconds he spends  base * (73 + random 0..127) / 200  dollars, base being the
//      CivilianBaseRevenue of the part he is in (the speak-easy at the back earns more than the
//      restaurant at the front). After each round he stays on with CivilianStayProbability %.
//      Money is only made in businesses that somebody owns or extorts. A small "$" rises above the
//      business when your family gets a share.
//
//  Shares (the store manager's dialog, data/user_interface/dialogs/dialog_npc_*.png)
//      EXTORT      "gives you 25%"                    - not possible in businesses owned by a family
//      TAKE OVER   makes you a partner (half the takings) - costs the business's Cost
//                  (arms dealer: you can buy weapons there, residential: you can fortify the building)
//      The shares wait in the business (its till) until somebody of the family comes by: a family
//      member inside the business or within 2 m of its door collects them (FUN_004bc1b0).
//      Collectors (milestone P.5; business update 0x5776e0, World::RecruitWorker 0x5bb4d0, Skimmer 0x48dfe0):
//      a business with money in its till whose family has a safehouse calls a passer-by in; he becomes the
//      family's COLLECTER (+0xc0 of the business). He takes the family's share of the till, carries it in a
//      briefcase to the family's nearest safehouse, walks back and starts again. Hit, stunned or killed he drops
//      it: a money bag that lies 30 s and goes to whoever picks it up (World::DropMoney). The business losing
//      its family sends him away (0x577050).
//
//  Statistics: the money made in the current 10 minutes (the original resets it every 600000 ms).
//
//  Families: index 0 is the player's family (units of Team::Player and Team::Ally), 1.. are rivals
//  (Team::Enemy) created by the mission scripts (Lua family.setname / buildingcmd.buildingbuy).
//
//  Store managers: every business with a StoreManagerType gets that character at its counter (the
//  "operate" work point). Send a unit to him (right click) to open the dialog.
//
//  Muscle (gangland.exe NPCStoreManager 0x494c40, Hoodlum 0x493100): the store manager of a business nobody
//  owns or extorts hires a man to protect it, not while a family's man is inside: a HOODLUM_LEADER (or the part's
//  HoodlumType, e.g. SECURITYGUARD). Reborn: one from the start, as the original's first jobs show, and a new one a
//  minute after he is gone (the original's limit per business is not found yet; MaxHoodlums is the most).
//  Every 10-12 s they look round the business: a family's man inside is warned, still there at the next look
//  (30 s later) he is attacked. They defend the store manager and each other.
//  Dealing with them there (0x4954f0 / 0x495620): EXTORT is refused while muscle stands by and
//      50 x 0.01 - respect x 0.0005  >=  random(0..1) x 0.4      (respect 200: always; 999: hardly ever)
//  TAKE OVER is refused with 80 % while muscle stands by. A refusal sets the muscle on the man who asked.
//  When a deal is made the muscle leaves (0x5748b0 / 0x574910 -> 0x492e50). Reborn: a stunned or dead man
//  is no muscle (the boss's tip in job 1: take Tony along to stun the muscle).
//
//  Respect (Family+0x164, 200 at the start, at most 200 + 800 x n / 50 and 999): a family gains 2 for every
//  civilian at a business it owns, about every 5 s (0x48f440 -> 0x4f6370). Reborn: n = the businesses the
//  family owns or extorts.
//
//  Goods (milestone 9b, game/economy/goods.h): every 3 s a business makes its Production for the owner (half for an
//  extortioner when nobody owns it), customer-dependent ones for every paid round; factories call civilians in as
//  workers; speak-easies and gambling dens can serve liquor for double takings; an arms dealer delivers
//  ammunition every minute. The stocks are the families' (FamilySystem): the economy hands goods and
//  ammunition over through onGoods / onUseGoods / onAmmo.
//
//  Recruits (milestone 7.3, W.4, W.2a): some people in the streets are prospects (kProspectShare; the original's
//  World::ActivateCivilian 0x5bb5e0: 80 %) - men for hire who carry a hidden type they grow into (Agent::prospectType,
//  picked by Attraction, 0x497600: PickProspectType). A prospect makes for a free table that wants his type
//  (ChooseTable), else he shops like a townsman; one who is a customer in a
//  part of a business a family owns or extorts takes a free place at its tables (up to TableRecruitSize per part)
//  if his hidden type is one of its Recruit1..3 and switched on there (RecruitOn; Reborn's reading). The original keeps them in per-part table
//  lists, business +0x90 / +0x9c, and refuses text 0x6948e0 elsewhere. They carry the original "for hire" marker;
//  hiring costs the hidden type's RecruitCost and turns him into that type on the spot (0x497a65, TakeHired). A
//  family hires only at the tables of its own businesses (CanHireIn; for the computer families Reborn's reading):
//  you through the hire dialog, a computer family through a leader who walks up to the man and pays (task
//  Recruiting, modes/conquest/conquest_ai.cpp). Only the men at your tables offer themselves to you (speech 37).
//  A prospect in a restaurant or bar (HirableHere; the original: in the street too) hit by a family's man may join it
//  for nothing (W.4b, the prospect's own take-damage; World::onHitForHire). Workers and collectors are called from the prospects of the
//  wanted hidden type first (W.2a), anywhere in the city.
// =====================================================================================================
#pragma once

#include "core/math_types.h"
#include "core/strings.h"
#include "core/random.h"
#include "game/economy/business_catalog.h"

#include <algorithm>
#include <functional>
#include <unordered_map>
#include <string>
#include <vector>

namespace reborn {

class IniFile;
class Level;
class SaveWriter;
class World;
struct Agent;

constexpr int kNoFamily = -1;
constexpr int kPlayerFamily = 0;

struct Business {
    int index = 0;
    int front = -1, back = -1;                 // building ids (back: -1 for single part businesses)
    const BusinessPart* frontPart = nullptr;   // never null
    const BusinessPart* backPart = nullptr;
    BusinessKind kind = BusinessKind::General;
    Vec3 entrance;                             // in front of the door, outside
    Vec3 counter;                              // the store manager's place
    float counterYaw = 0;                      // facing the customers
    Vec3 customerSpot;                         // where you stand to talk to him
    bool hasCounter = false;
    bool counterFromCostMap = false;           // the counter is the cost map's work spot (he faces the door)

    int owner = kNoFamily;
    int extortioner = kNoFamily;
    int extortShare = 25;                      // percent of the takings
    int ownerTill = 0, extortTill = 0;         // shares waiting to be collected
    int earnedPeriod = 0, earnedTotal = 0;     // the owner's + extortioner's takings
    float periodStart = 0;

    struct Recruit {
        int agentId = 0;
        bool back = false;
        int seat = -1;                         // his place in tables[back] (-1: none, a spot inside)
        bool seated = false;                   // he has walked in and waits there
    };
    /// Milestone P.1: the places at the tables of the front [0] and back [1] part (cost bits 7-9), where the men for
    /// hire wait, and which way each faces (towards its table).
    struct TablePlace {
        Vec3 position;
        float yaw = 0;
    };
    std::vector<TablePlace> tables[2];
    std::vector<Recruit> recruits;             // men for hire (prospects, W.2a) waiting at the tables

    int storeManagerId = 0;

    // goods (game/economy/goods.h)
    bool serveLiquor = false;                  // the owner's "use liquor" switch (speak-easies, gambling dens)
    std::string workerType;                    // DISTILLER ... (empty: no workers)
    int workerSpots = 0;                       // work places of the building
    std::vector<int> workers;                  // agent ids
    int workerCalled = 0;                      // the civilian on his way in to become one
    float workerCallAt = 0;                    // mission time of the next call
    float workerGiveUpAt = 0;
    // P.6: the recruit types switched off (the original's recruitment switch, per business 0x428b20 /
    // 0x579190): none of them comes to the tables, those waiting leave
    std::vector<std::string> recruitOff;
    bool RecruitOn(const std::string& type) const {
        const std::string t = ToUpper(type);
        return std::none_of(recruitOff.begin(), recruitOff.end(), [&](const std::string& o) { return o == t; });
    }
    void SetRecruit(const std::string& type, bool on) {
        const std::string t = ToUpper(type);
        recruitOff.erase(std::remove(recruitOff.begin(), recruitOff.end(), t), recruitOff.end());
        if (!on) recruitOff.push_back(t);
    }
    int collectorId = 0;                       // its collector (P.5), agent id
    int collectorCalled = 0;                   // the passer-by on his way in to become it
    float collectorCallAt = 0, collectorGiveUpAt = 0;
    float nextProduction = 0, nextDelivery = 0;

    float boost = 1.f;                         // income factor (building +0, 0x48f808): businessmen and lawyers raise it
    bool destroyed = false;                    // blown up by a time bomb (milestone 9D.9): a burnt-out shell
    bool locked = false;                       // Q.9: its door locked (the original's door state 2, 0x579480): only
                                               // its family and the police get in
    std::vector<int> muscle;                   // the store manager's hired men (agent ids)
    float muscleHireTimer = -1;                // mission time of the last hire (-1: not counting yet)
    float muscleScanAt = 0;                    // next look round for intruders
    bool muscleWarned = false;                 // an intruder was warned at the last look

    /// The name the player sees ("Restaurant / Speak Easy").
    std::string Name() const;
    int Cost() const { return frontPart->cost; }
    bool CanBeOwned() const { return !frontPart->npcBuilding && frontPart->cost > 0; }
    bool MakesMoney() const { return frontPart->baseRevenue > 0 || (backPart && backPart->baseRevenue > 0); }
    /// The family the goods go to (the owner, else the extortioner) and the divisor (1, or 2 for an extortioner).
    int GoodsFamily(int& divisor) const {
        divisor = owner != kNoFamily ? 1 : 2;
        return owner != kNoFamily ? owner : extortioner;
    }
    /// True if one of the parts is a speak-easy or a gambling den.
    bool CanServeLiquor() const;
};

/// Money that changed hands this frame (the game mode shows it).
struct EconomyEvent {
    enum class Kind { Spent, Collected };
    Kind kind = Kind::Spent;
    Vec3 position;
    int amount = 0;
    int family = kNoFamily;
    int business = -1;   // the business it was spent in (T.3: the empire's income a day)
};

/// What the store manager's dialog offers.
enum class DealState { Possible, NotPossible, AlreadyDone, TooExpensive };

class Economy {
public:
    /// Builds the business list for the level (store managers spawn on the first Update).
    void Init(const Level& level, World& world, uint32_t seed);
    /// [Logic] NoStoreManagers = 1: nobody runs the shops (the challenge maps).
    void SetNoStoreManagers(bool on) { mNoStoreManagers = on; }
    bool Ready() const { return mLevel != nullptr; }
    /// Building ids that must be walkable inside (everything customers or managers go into).
    std::vector<int> BuildingsToOpen() const;

    void Update(float dt, float time);
    /// Customers inside (or on their way into) a business.
    int Customers(int business) const;
    int CustomersTotal() const { return (int)mVisitors.size(); }
    /// Takes the money events of the last updates.
    std::vector<EconomyEvent> TakeEvents();

    // --- queries
    std::vector<Business>& Businesses() { return mBusinesses; }
    const std::vector<Business>& Businesses() const { return mBusinesses; }
    /// The business a building belongs to (front or back), or null.
    /// A reachable spot inside the business's front (or back) part, e.g. for a guard. False if none.
    bool SpotInside(const Business& b, bool back, Vec3& out) { return RandomSpotInside(b, back, out); }
    bool InsideBusiness(const Business& b, const Vec3& p) const { return InBusiness(b, p); }
    Business* OfBuilding(int buildingId);
    const Business* OfBuilding(int buildingId) const;
    /// True if the point lies inside the business's front or back building.
    bool Contains(const Business& b, const Vec3& point, float margin = 0.f) const { return InBusiness(b, point, margin); }
    const Level* GetLevel() const { return mLevel; }
    /// The business at a point of the ground (inside its footprint), or null.
    Business* At(const Vec3& point);
    /// The business whose store manager this agent is, or null.
    Business* ManagedBy(int agentId);
    /// The business where this agent waits to be hired, or null.
    Business* HiringAt(int agentId);
    /// The business where this agent waits to be hired, if `family` may hire there (it owns or extorts it), or null.
    Business* HiringAt(int agentId, int family);
    bool AtTable(int agentId) const;   // waits there for somebody to hire him, or is on his last steps to it
    /// He can be won for a family where he is: he waits at a table, or he is a prospect inside a restaurant or bar (a
    /// part with recruits and tables). A prospect in the street cannot.
    bool HirableHere(const Agent& agent);
    /// Takes a waiting recruit off his table (he is being hired).
    void TakeRecruit(int agentId);
    /// W.2a: a man for hire is hired - off his table and out of the shops; a prospect becomes his hidden type on the
    /// spot (World::ConvertProspect, 0x497a65). Returns the man who joins (a new agent for a prospect; null if his
    /// type is missing). Not from inside World::Update's agent loop.
    Agent* TakeHired(Agent& man);
    /// W.2a: a prospect's hidden type (0x497600): GUNMAN, HENCHMAN, BOUNCER, STREETGIRL and COLLECTER 11 each, plus
    /// for every business within 50 m of `at` (at the level's start: every business) the Attraction of each of its
    /// parts' Recruit1..3 types that are switched on there (RecruitOn).
    std::string PickProspectType(const Vec3& at, bool levelStart);
    /// How many of the people in the streets are prospects. Reborn, on the player's wish: a few, who make for the
    /// tables - the original has 80 % (0x5bb5e0), who all look like townsmen there.
    static constexpr float kProspectShare = 0.1f;
    /// True if the family may hire in this business (it owns or extorts it).
    static bool CanHireIn(const Business& b, int family) { return b.owner == family || b.extortioner == family; }
    /// W.4a: this family hires men at its tables (the player always; conquest adds its computer families). Tables of
    /// other families - a mission's - stay empty.
    void SetHires(int family) {
        if (std::find(mHiringFamilies.begin(), mHiringFamilies.end(), family) == mHiringFamilies.end()) mHiringFamilies.push_back(family);
    }
    /// Which family an agent works for (kNoFamily for civilians).
    static int FamilyOf(const Agent& agent);

    // --- families (names for the panels; index 0 is the player's)
    void SetFamilyName(int family, const std::string& name);
    std::string FamilyName(int family) const;
    /// Called when a family collects money (the game mode adds it to the player's family).
    /// A family collected `amount` from a till; returns what the family keeps (Family::Share - under an NPC
    /// boss the money goes to him). Unset: everything.
    std::function<int(int family, int amount)> onCollect;

    // --- dealing (the store manager's dialog and Lua buildingcmd.*)
    DealState CanExtort(const Business& b, int family) const;
    DealState CanTakeOver(const Business& b, int family, int money) const;
    void SetOwner(Business& b, int family);          // also ends an extortion by that family
    /// A business changed hands (T.7: the mod scripts' "buildingtaken" event).
    std::function<void(const Business& b, int previousOwner)> onOwnerChanged;
    void StartExtortion(Business& b, int family, int sharePercent);
    void StopExtortion(Business& b);
    /// A time bomb blew the building up (milestone 9D.9): nobody owns or extorts it any more, its store manager,
    /// muscle, workers, recruits and customers are gone, and it never opens again.
    void Destroy(Business& b);
    /// The store manager's answer when `dealer` asks to extort or take over (see Muscle above). False: he refuses
    /// and his muscle attacks the dealer. The deal itself is the caller's (StartExtortion / SetOwner).
    bool Agrees(Business& b, Agent& dealer, bool takeOver);
    /// Muscle standing by in the business: alive, not stunned, inside or at the door.
    int MuscleReady(const Business& b) const;
    /// A family's respect (0-999).
    int Respect(int family) const;

    // --- goods (game/economy/goods.h)
    /// The goods types of this map: what its businesses produce (0x507890), in the original's order.
    std::vector<int> AvailableGoods() const;
    /// Hands goods to a family (family, type, amount).
    std::function<void(int family, int type, int amount)> onGoods;
    /// Takes goods from a family if it has enough (family, type, amount); false: it has not (nothing taken).
    std::function<bool(int family, int type, int amount)> onUseGoods;
    /// Hands ammunition to a family (family, pool, amount): the arms dealer's deliveries.
    std::function<void(int family, int pool, int amount)> onAmmo;
    /// What the business makes every 3 s for its goods family now (production type in `type`), 0 if nothing.
    int Production(const Business& b, int& type) const;
    /// The workers who are there (alive).
    int Workers(const Business& b) const;

    // --- saved games
    void Write(SaveWriter& out) const;
    void Read(const IniFile& save);

private:
    bool mNoStoreManagers = false;
    struct Visitor {
        int agentId = 0;
        int business = 0;
        bool back = false;          // spends at the back part's rate
        bool arrived = false;
        float nextRound = 0;        // mission time of the next round
        float giveUpAt = 0;         // not arrived by then: give up
    };

    /// The Businessman's and the Lawyer's boosts (0x4a3470), anew every update.
    void UpdateBoosts();
    void UpdateStoreManagers(float time);
    void UpdateMuscle(Business& b, float time);
    void HireMuscle(Business& b);
    void DismissMuscle(Business& b);
    void MuscleAttack(Business& b, Agent& target);
    void UpdateRespect();
    void UpdateProduction(Business& b, float time);
    void UpdateWorkers(Business& b, float time);
    void DismissWorkers(Business& b);
    void ProduceForCustomer(const Business& b, bool back);
    int SpendFactor(Business& b, bool back);
    void UpdateCustomers(float time);
    void FindCustomerSpot(Business& b);
    /// The original's choice of the next business (0x48fc8f); false if none would take him (or no way in).
    bool ChooseBusiness(Agent& civilian, float time);
    /// Reborn: a prospect goes to the nearest free table that hires his hidden type (UpdateRecruits seats him).
    bool ChooseTable(Agent& prospect, float time);
    bool StartVisit(Agent& civilian, Business& b, bool back, float time);
    int VisitorsIn(const Business& b, bool back) const;
    void EndVisit(Visitor& v, bool walkOut);
    void UpdateCollection(float time);
    // collectors (P.5)
    struct Collector {
        int business = -1;
        bool delivering = false;   // on his way to the safehouse (else to his business)
        int safehouse = -1;
        int bag = 0;               // the money bag he dropped and may take up again where he stands
        Vec3 goal;
        float retryAt = 0;
    };
    void UpdateCollectors(float time);
    void CallCollector(Business& b, int family, float time);
    void DismissCollector(Business& b);
    void CollectorGoTo(Agent& a, Collector& c, float time);
    int NearestSafehouse(int family, const Vec3& from) const;
    void UpdateRecruits(float time);
    /// W.2a: the nearest free prospect whose hidden type is `type`, anywhere in the city (0x579200), or null.
    Agent* NearestProspect(const std::string& type, const Vec3& from);
    bool RandomSpotInside(const Business& b, bool back, Vec3& out);
    void Credit(Business& b, int amount, const Vec3& where);
    bool InBusiness(const Business& b, const Vec3& p, float margin = 0.f) const;

    const Level* mLevel = nullptr;
    World* mWorld = nullptr;
    std::vector<Business> mBusinesses;
    std::vector<int> mBusinessOfBuilding;   // building id -> business index (-1)
    std::vector<Visitor> mVisitors;
    std::vector<EconomyEvent> mEvents;
    std::unordered_map<int, Vec3> mHome;   // civilian id -> his home spot: he shops within 50 m of it (+0x1a8)
    std::unordered_map<int, Collector> mCollectors;   // agent id -> what he does
    float mLastCustomerTime = 0, mIdleSteps = 0;
    std::vector<std::string> mFamilyNames;
    Random mRandom;
    float mNextCustomerCheck = 0, mNextCollection = 0, mNextRespect = 0;
    std::unordered_map<int, float> mRespect;   // family -> respect
    float mTime = 0;
    std::vector<int> mHiringFamilies{kPlayerFamily};   // families whose tables fill (SetHires)
    long long mManagerTick = 0;   // the last world tick the store managers were looked at (UpdateStoreManagers)
    long long mRecruitTick = 0;   // the last world tick (64 ms) the men for hire thought in (UpdateRecruits)
};

}  // namespace reborn
