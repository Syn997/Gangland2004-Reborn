// =====================================================================================================
//  game/economy.h - Businesses, customers and income (the original's rules, milestone 7.2)
// =====================================================================================================
//  Every building of the map whose buildings.ini id appears in data/text/businessproperties is a
//  business part; a "_front" model and the "_back" model behind it make one business (see
//  game/business_catalog.h). What the original does (reverse engineered from gangland.exe):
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
//      TAKE OVER   "makes you partner, gives you 50%" - costs the business's Cost
//                  (arms dealer: "lets you buy weapons", residential: "lets you fortify the building")
//      The shares wait in the business (its till) until somebody of the family comes by: a family
//      member inside the business or within 2 m of its door collects them (FUN_004bc1b0).
//
//  Statistics: the money made in the current 10 minutes (the original resets it every 600000 ms).
//
//  Families: index 0 is the player's family (units of Team::Player and Team::Ally), 1.. are rivals
//  (Team::Enemy) created by the mission scripts (Lua family.setname / buildingcmd.buildingbuy).
//
//  Store managers: every business with a StoreManagerType gets that character at its counter (the
//  "operate" work point). Send a unit to him (right click) to open the dialog.
//
//  Recruits (milestone 7.3): businesses your family owns or extorts have men for hire at their tables -
//  up to TableRecruitSize per part, picked from the part's Recruit1..3 lists by Attraction (the original
//  keeps them in per-part table lists, business +0x90 / +0x9c, and refuses "Not recruitable" elsewhere).
//  They carry the original "for hire" marker; hiring costs the character's RecruitCost.
// =====================================================================================================
#pragma once

#include "core/math_types.h"
#include "core/random.h"
#include "game/business_catalog.h"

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
    };
    std::vector<Recruit> recruits;             // men for hire waiting at the tables
    float nextRecruit = 0;                     // mission time when the next one sits down

    int storeManagerId = 0;
    float storeManagerRespawn = 0;             // mission time when a dead manager is replaced

    /// The name the player sees ("Restaurant / Speak Easy").
    std::string Name() const;
    int Cost() const { return frontPart->cost; }
    bool CanBeOwned() const { return !frontPart->npcBuilding && frontPart->cost > 0; }
    bool MakesMoney() const { return frontPart->baseRevenue > 0 || (backPart && backPart->baseRevenue > 0); }
};

/// Money that changed hands this frame (the game mode shows it).
struct EconomyEvent {
    enum class Kind { Spent, Collected };
    Kind kind = Kind::Spent;
    Vec3 position;
    int amount = 0;
    int family = kNoFamily;
};

/// What the store manager's dialog offers.
enum class DealState { Possible, NotPossible, AlreadyDone, TooExpensive };

class Economy {
public:
    /// Builds the business list for the level (store managers spawn on the first Update).
    void Init(const Level& level, World& world, uint32_t seed);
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
    Business* OfBuilding(int buildingId);
    const Business* OfBuilding(int buildingId) const;
    /// The business at a point of the ground (inside its footprint), or null.
    Business* At(const Vec3& point);
    /// The business whose store manager this agent is, or null.
    Business* ManagedBy(int agentId);
    /// The business where this agent waits to be hired, or null.
    Business* HiringAt(int agentId);
    /// Takes a waiting recruit off his table (he is being hired).
    void TakeRecruit(int agentId);
    /// True if the family may hire in this business (it owns or extorts it).
    static bool CanHireIn(const Business& b, int family) { return b.owner == family || b.extortioner == family; }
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
    void StartExtortion(Business& b, int family, int sharePercent);
    void StopExtortion(Business& b);

    // --- saved games
    void Write(SaveWriter& out) const;
    void Read(const IniFile& save);

private:
    struct Visitor {
        int agentId = 0;
        int business = 0;
        bool back = false;          // spends at the back part's rate
        bool arrived = false;
        float nextRound = 0;        // mission time of the next round
        float giveUpAt = 0;         // not arrived by then: leave
    };

    void UpdateStoreManagers(float time);
    void UpdateCustomers(float time);
    void FindCustomerSpot(Business& b);
    void StartVisit(Agent& civilian, Business& b, float time);
    void EndVisit(Visitor& v, bool walkOut);
    void UpdateCollection(float time);
    void UpdateRecruits(float time);
    bool RandomSpotInside(const Business& b, bool back, Vec3& out);
    void Credit(Business& b, int amount, const Vec3& where);
    bool InBusiness(const Business& b, const Vec3& p, float margin = 0.f) const;

    const Level* mLevel = nullptr;
    World* mWorld = nullptr;
    std::vector<Business> mBusinesses;
    std::vector<int> mBusinessOfBuilding;   // building id -> business index (-1)
    std::vector<Visitor> mVisitors;
    std::vector<EconomyEvent> mEvents;
    std::unordered_map<int, float> mNextConsidered;   // civilian id -> time he may think of going in again
    std::vector<std::string> mFamilyNames;
    Random mRandom;
    float mNextCustomerCheck = 0, mNextCollection = 0;
    float mTime = 0;
};

}  // namespace reborn
