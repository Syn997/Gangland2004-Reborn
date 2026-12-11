// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/families/dynasty.h - Wife and children: the original's Dynasty system (milestone 7.5)
// =====================================================================================================
//  Reverse engineered from gangland.exe. Everything you see here comes from these places:
//
//  Civilian beauties (World::ActivateCivilian 0x5bb5e0, Civilian Beauty constructor FUN_00492470)
//      Of the civilians the city activates, 80 % are prospects; of the other 20 %, 63 % are ordinary men
//      and women and 37 % are a text 0x689e50 (character class 0x31) with one of three looks:
//      SPOUSESEDUCTIVE (0x35), SPOUSEINTELLECTUAL (0x36), SPOUSESPORTY (0x37). Reborn spawns its civilians
//      once, so 0.2 x 0.37 = 7.4 % of them are beauties (at least one).
//      Her price is  base + floor(random * 80) * 100  dollars - base 8000 seductive, 5000 intellectual,
//      3000 sporty - and the part above the base becomes her "xpboost" = (price - base) / 8000
//      (FUN_00492570), which she passes on to her children.
//
//  Engagement (dialog FUN_00492620, family command 0x13 in FUN_004f4a80)
//      Your capo clicks her: text 0x689e50 asks for a dress / a book / a surf board for $price
//      (text 0x689f38 / text 0x68a040 - text 0x689e40). Paying needs the capo within 4 m (squared
//      distance 16) and the money; she becomes your fiancee (family +0x7C, character type SPOUSE 0x34
//      with her look) and follows the capo: text 0x68dfd8.
//      [Logic] WifeEngagement = 0 in the map's ini switches beauties off (World+0x91).
//
//  Wedding (FUN_004bcc50, FUN_004bc770, priest update FUN_004964b0)
//      Your capo clicks a PRIEST (the church's store manager) with his fiancee near him (4 m). Capo and
//      fiancee walk to the priest and face him, the priest blesses them (his BLESS animation). If both are
//      still alive and within 3 m of him at the end: married (spouse +0x21C) - text 0x68a240 and the
//      reward sound; otherwise text 0x68a21c (she stays your fiancee).
//
//  Married life (spouse update FUN_0049a530)
//      The wife lives in your safehouse and keeps the children close. text 0x68a3e8 at most
//      every 10 s (FUN_0049b540).
//
//  Children (FUN_004f66b0, FUN_0049b3c0, FUN_0049a530 child states at spouse +0x200)
//      Right click your wife with the capo. Only a boss can (boss mode NOBOSS: the boss above you is dead),
//      with a safehouse, no child at the moment, and fewer than 3 leaders (capo + grown children).
//      0: wife and capo walk to the safehouse; 1: when both are there; 2: "do not disturb" for 50 s - the
//      capo cannot be ordered, the wife takes no damage. Then a child is born in the safehouse, 1/3 each
//      BOYENFORCER (0x3A), BOYLAWYER (0x38), GIRLSEDUCTRESS (0x39), with  6000 x xpboost  experience,
//      + 2 x 6000 if it takes after its mother (sporty -> enforcer, intellectual -> lawyer,
//      seductive -> seductress). (XP levels, FUN_004b0070: 1500 / 6000 / 10000.)
//
//  Growing up (FUN_00499dd0; [Logic] ChildrenGrowUp, World+0x90, default on)
//      100 s after its birth a child standing in the family's safehouse (anywhere once the capo is dead)
//      grows up: FAMILYHENCHMAN "Enforcer" (0x0B), LAWYER (0x0C) or SEDUCTRESS (0x0D), keeping its XP.
//      In Reborn the grown child joins your gang as a leader.
//
//  Rival families (milestone 9.5, modes/conquest/conquest_ai.cpp): the map setup gives an AI capo his wife
//  (family.setspouse); the FamilyManager sends him home to make a child (task Mating, 0x5946a0: the same rule
//  FUN_004f66b0, MateMinSeconds after the start, MatePriority above what he does now; family command 1 =
//  0x56dcc0). The grown child is one of the family's men and leads as a caposotto (game/families/leaders.h).
//
//  Not yet in Reborn: carrying wife and children into the next chapter (the
//  original's profile keys spouse_type / child_type_%ld ...; comes with the campaign, milestone 12).
// =====================================================================================================
#pragma once

#include "core/math_types.h"
#include "core/random.h"
#include "game/world/world.h"

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace reborn {

class Economy;
class IniFile;
class SaveWriter;
class World;
struct Agent;

class Dynasty {
public:
    // --- the original's numbers
    static constexpr float kBeautyShare = 0.2f * 0.37f;     // of the city's civilians (ActivateCivilian)
    static constexpr float kTalkDistance = 4.f;             // capo - beauty, capo - fiancee (squared 16)
    static constexpr float kCeremonyDistance = 3.f;         // capo / fiancee - priest at the end (squared 9)
    static constexpr float kChildSeconds = 50.f;            // "do not disturb" (50000 ms)
    static constexpr float kGrowUpSeconds = 100.f;          // child -> leader (> 100000 ms)
    static constexpr float kAttackWarningSeconds = 10.f;    // text 0x68a3e8
    static constexpr int kChildXp = 6000;
    static constexpr int kMaxLeaders = 3;                   // capo + grown children (FUN_004f66b0: < 3)

    enum class Kind { None, Seductive, Intellectual, Sporty };
    /// "SPOUSESEDUCTIVE" -> Kind::Seductive ... (Kind::None for anything else)
    static Kind KindOfType(const std::string& characterType);
    /// The man a child type grows into (BOYENFORCER -> FAMILYHENCHMAN ...).
    static std::string GrownTypeOf(const std::string& childType);
    static int BasePrice(Kind kind);   // 8000 / 5000 / 3000

    struct Beauty {
        int id = 0;
        Kind kind = Kind::None;
        int price = 0;
    };
    struct Child {
        int id = 0;
        std::string type;     // BOYENFORCER / BOYLAWYER / GIRLSEDUCTRESS
        int xp = 0;
        float bornAt = 0;     // world seconds
    };
    /// What the dynasty needs to know about the family each frame.
    struct FamilyView {
        int capoId = 0;
        int* money = nullptr;
        bool isBoss = false;          // boss mode NOBOSS: you are the boss
        Economy* economy = nullptr;   // the safehouse (null: none)
        int family = 0;
    };
    /// Something the player should hear about.
    struct Note {
        std::string text;
        bool reward = false;          // with the reward sound
        bool big = false;             // the original's big centre message
    };

    void Init(World& world, uint32_t seed, bool wifeEngagement, bool childrenGrowUp);
    bool WifeEngagement() const { return mWifeEngagement; }
    /// Civilians with a beauty's look (the spouse types) become beauties with a price. Call after the
    /// civilians are spawned (also after loading: beauties are civilians and are not saved).
    void AdoptBeauties();
    const Beauty* BeautyOf(int agentId) const;
    /// The proposal: text 0x689e6c with her price.
    static std::string ProposalText(const Beauty& beauty);
    static std::string AcceptLabel(const Beauty& beauty);   // text 0x689f38 / text 0x68a040

    // --- the player's actions; each returns what to tell him ("" = it worked)
    std::string Engage(int beautyId, const FamilyView& family);
    std::string StartWedding(int priestId, const FamilyView& family);
    std::string StartChild(const FamilyView& family);
    /// The capo got another order: walking to the priest / to the safehouse ends.
    void CapoOrdered();

    void Update(float time, const FamilyView& family);
    void OnHit(const Agent& victim, float time);
    void OnDeath(const Agent& victim);
    std::vector<Note> TakeNotes();

    // --- state
    int SpouseId() const { return mSpouse; }
    bool Married() const { return mMarried; }
    Kind SpouseKind() const { return mKind; }
    float XpBoost() const { return mXpBoost; }
    bool IsSpouse(int id) const { return id != 0 && id == mSpouse; }
    const std::vector<Child>& Children() const { return mChildren; }
    const std::vector<int>& Grown() const { return mGrown; }
    bool Busy() const { return mChildPhase == 2; }
    bool InChildSequence() const { return mChildPhase >= 0; }
    float ChildSecondsLeft(float time) const { return mChildPhase == 2 ? kChildSeconds - (time - mChildStarted) : 0.f; }
    bool InCeremony(int priestId) const { return mWeddingPhase == 2 && mPriest == priestId; }
    /// Lua family.setspouse (the map setup's setupSpouse): this character is your wife.
    void SetSpouse(Agent& agent, bool married, int family);

    /// The teams of the spouse and children, and of a grown child (yours: Ally / Player; an AI family: Enemy).
    void SetTeams(Team household, Team grown) {
        mHouseholdTeam = household;
        mGrownTeam = grown;
    }
    /// A child was born / grew up (the game mode adds the grown one to the gang).
    std::function<void(Agent& grown)> onGrownUp;

    /// The family has a safehouse to live in (a beauty listens only then, 0x4baaa5).
    bool HasHome(const FamilyView& family) {
        Vec3 spot;
        return HomeSpot(family, spot);
    }

    void Write(SaveWriter& out, const std::string& section = "Dynasty") const;
    void Read(const IniFile& save, const std::string& section = "Dynasty");

private:
    bool HomeSpot(const FamilyView& family, Vec3& out);
    void FollowCapo(Agent& wife, const Agent& capo);
    void UpdateWedding(float time, const FamilyView& family);
    void UpdateChild(float time, const FamilyView& family);
    void UpdateHousehold(float time, const FamilyView& family);
    void EndChildSequence();
    void Say(const std::string& text, bool reward = false, bool big = false) { mNotes.push_back({text, reward, big}); }

    World* mWorld = nullptr;
    Random mRandom;
    Team mHouseholdTeam = Team::Ally, mGrownTeam = Team::Player;
    bool mWifeEngagement = true, mChildrenGrowUp = true;
    std::unordered_map<int, Beauty> mBeauties;

    int mSpouse = 0;
    Kind mKind = Kind::None;
    float mXpBoost = 0;
    bool mMarried = false;

    int mPriest = 0;
    int mWeddingPhase = 0;         // 0 none, 1 walking to the priest, 2 the blessing
    float mCeremonyStarted = 0;

    int mChildPhase = -1;          // -1 none, 0 walking home, 1 both home, 2 do not disturb (spouse +0x200)
    float mChildStarted = 0;
    Vec3 mHome;
    bool mHasHome = false;
    float mNextStroll = 0;
    float mLastAttackWarning = -100;

    std::vector<Child> mChildren;  // still children
    std::vector<int> mGrown;       // grown up: leaders in the gang
    std::vector<Note> mNotes;
};

}  // namespace reborn
