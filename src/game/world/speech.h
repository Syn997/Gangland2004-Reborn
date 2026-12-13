// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/world/speech.h - What people say: the original's speech events (data/text/speech/NN.ini)
// =====================================================================================================
//  Every file NN.ini is one situation the game reports (gangland.exe calls Character::Say(NN, listener),
//  0x4b94f0). Its [General] section says how (see descriptor.ini):
//      Priority     against the man's other sounds          Pool         0 battle, 1 ambience, 2 information,
//      PlayerOnly   only when he or his listener is yours                3 answers to an order, 4 dialog (flat)
//      Probability  chance that it is said                   MinInterval  seconds before he says it again
//  and one section per character type (characters.ini keys: NPCBOSS, STREETCOP ...) lists its samples:
//  data/sound/voice/<SampleN>.ogg (the locale moves them to data/locale/speech/), SampleNLength in ms, and TextN
//  what he says: the original writes it in white over his head while the line plays (the .lcl's "ingametalk"
//  translates it); AlwaysText shows the text even when the sound is dropped (too far from the camera).
//
//  The situations Reborn reports so far (the numbers are the original's, found at the calls in the exe):
//      1 / 3   the boss greets you when his dialog opens (0x57fd00: 1 with something new for you, else 3)
//      5       a fighter's taunt when he attacks (0x4ab2f5)        6   hit (0x4aa910)
//      7       dying (0x4acf93)                                    20  a civilian starts to run (0x48f412)
//      23 / 24 a store manager agrees to pay / to give half        45  healing with a medikit
//      26 / 27 a store manager refuses to pay / to give half (0x4954f0 / 0x495620): his muscle attacks
//      28      "never mind" - you leave him alone
//      59      the priest marries you
//  Milestone Q.6 adds (the calls of the exe's Say wrapper 0x4b00e0 and of 0x4b94f0):
//      25      a store manager your men shoot at (begging, 0x494be6)
//      32      a man takes your order (0x4a9304, the command handler 0x4a9250; Probability 0.2)
//      33      ... an order to attack (he agrees)                34  he gets a new weapon
//      89 / 90 your boss: low on cash / no bullets left (hero types only)
//      94      thrown out of a burning car (0x4dbc1a)                    95  out of breath (0x4acdad, 0x4ac8e0)
//      11      one of your family comes through the door of your safehouse: the call to arms (0x578966)
//      12 / 77 family.setautoattack on / off: the boss orders to fire at will / to hold back (message 0x2B, 0x4f4a80)
//      15      a grown child near his father (0x499dbe, 10 m)           16 - 19 the Chief of Police: impatient,
//              greets you (0x4bb20c), you refuse (0x49eae6), you pay (0x49eb51)
//      21 / 29 a store manager when your men come to talk: a stranger's / your own (Reborn's moment)
//      37 / 38 a man for hire offers himself / is hired (0x4bc117)       41 - 44 a hidden man is found (0x4cc82d)
//      57 / 59 the priest starts the blessing / pronounces you man and wife (0x4966be / 0x4967ef)
//      60      the wife goes home for a child (0x49b3f7)                 87  a beauty: no safehouse (0x4baafd)
//      88      the fiancee asked for a child before the wedding (0x4badf9)
//      47 / 93 a thief starts to steal / got something (0x4a4d95)      48  an infiltrator hides (0x48c95b)
//      51 / 52 a bomber plants a bomb / his bomb brought the building down; 53 a businessman sits down in
//              the office (0x4a368f); 54 a bazooka shot
//      13 / 14 your man asks a store manager to pay / for half; the manager answers when he is done
//      91 / 92 a bouncer picks out your capo / one of your grown-up leaders as his target
//      55      a hurt civilian when cops come to help                  62 / 63 a beauty: engaged / turned down
//      64      a bomber in a burning car
//      any     a script's charactercmd.talk / character.talk(family, character, event) (0x5838a0)
// =====================================================================================================
#pragma once

#include "core/math_types.h"
#include "core/random.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace reborn {

struct Agent;

namespace speech {
inline constexpr int kBossGreetsNews = 1, kBossGreets = 3, kTaunt = 5, kHit = 6, kDie = 7, kPanic = 20;
inline constexpr int kPayUp = 23, kTakeHalf = 24, kWontPay = 26, kWontSell = 27, kNeverMind = 28, kHealed = 45;
inline constexpr int kWedding = 59;
inline constexpr int kDontShoot = 25, kOrderTaken = 32, kAttackOrder = 33, kNewWeapon = 34, kLowOnCash = 89;
inline constexpr int kNoAmmo = 90, kBurning = 94, kOutOfBreath = 95;
inline constexpr int kMattresses = 11, kShootToKill = 12, kHiDad = 15, kChiefImpatient = 16, kChiefGreets = 17;
inline constexpr int kChiefRefused = 18, kChiefPaid = 19, kStranger = 21, kHiBoss = 29, kWantsToJoin = 37, kHired = 38;
inline constexpr int kBlessing = 57, kCandles = 60, kLayLow = 77, kNoSafehouse = 87, kMarryFirst = 88;
inline constexpr int kStealing = 47, kSlipsBy = 48, kBombPlanted = 51, kBuildingDown = 52, kInOffice = 53;
// Q.7: the newspaper boys (World::AddNews)
inline constexpr int kNewsFbi = 71, kNewsChiefMurdered = 72, kNewsBossKilled = 73, kNewsCiviliansKilled = 74;
inline constexpr int kNewsExtortion = 75, kNewsBombing = 76, kNewsWanted1 = 80, kNewsWanted2 = 81, kNewsWanted3 = 82;
inline constexpr int kArmHurts = 101;
// Q.7: the favours (TacticalMode::UpdateFavor)
inline constexpr int kAskFavor = 40, kFavorReturned = 86;
// Q.7: the boss's errands (ConquestMode: 0x4a5ff0 / 0x4a5f70 - MissionManager::AcceptedMission 0x580670 picks)
inline constexpr int kSeeTheOldMan = 9, kDoAsHeSays = 10, kBossWantsYou = 35, kDoYourThing = 36, kOnIt = 65, kForgetIt = 66;
inline constexpr int kBazookaFired = 54, kStolen = 93, kCallsPolice = 55, kEngagedLine = 62, kTurnedDown = 63;
inline constexpr int kNoAirBags = 64, kDemandPay = 13, kDemandHalf = 14, kTheirBoss = 91, kTheirLeader = 92;
}  // namespace speech

class Speech {
public:
    /// Says event `event` if the speaker's type has a line for it and its rules allow it now. `forPlayer`: the
    /// speaker or his listener is yours (PlayerOnly events need it). `listener`: where the camera looks (the
    /// volume falls off with distance; dialog lines stay flat). True if a line was played.
    bool Say(const Agent& speaker, int event, bool forPlayer, const Vec3& listener, float now);
    /// True if the type has at least one line for the event (callers keep their own sound otherwise).
    bool HasLine(const Agent& speaker, int event);
    void Reset() {
        mLast.clear();
        mBusyUntil.clear();
        mCaptions.clear();
    }
    /// A line's text over the speaker's head (in the player's language), shown until `until`.
    struct Caption {
        int speakerId;
        std::string text;
        float until;
    };
    const std::vector<Caption>& Captions() const { return mCaptions; }
    /// Until when he is talking (0: not at all).
    float BusyUntil(int speakerId) const {
        auto it = mBusyUntil.find(speakerId);
        return it == mBusyUntil.end() ? 0.f : it->second;
    }

private:
    struct Event {
        bool loaded = false, present = false;
        int priority = 10, pool = 0;
        bool playerOnly = true, alwaysText = false;
        float probability = 1, minInterval = 0;
        struct Line {
            std::string sample, text;
            float seconds = 0;
        };
        std::unordered_map<std::string, std::vector<Line>> lines;   // by type key (upper case, no underscores)
    };
    Event& Load(int event);
    const std::vector<Event::Line>* LinesFor(const Agent& speaker, Event& e);

    std::unordered_map<int, Event> mEvents;
    std::unordered_map<long long, float> mLast;       // (agent id, event) -> when he last said it
    std::unordered_map<int, float> mBusyUntil;        // agent id -> his current line ends
    std::vector<Caption> mCaptions;
    void ShowText(int speakerId, const std::string& text, float seconds, float now);
    Random mRandom{4711};
};

}  // namespace reborn
