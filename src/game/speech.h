// =====================================================================================================
//  game/speech.h - What people say: the original's speech events (data/text/speech/NN.ini)
// =====================================================================================================
//  Every file NN.ini is one situation the game reports (gangland.exe calls Character::Say(NN, listener),
//  0x4b94f0). Its [General] section says how (see descriptor.ini):
//      Priority     against the man's other sounds          Pool         0 battle, 1 ambience, 2 information,
//      PlayerOnly   only when he or his listener is yours                3 answers to an order, 4 dialog (flat)
//      Probability  chance that it is said                   MinInterval  seconds before he says it again
//  and one section per character type (characters.ini keys: NPCBOSS, STREETCOP ...) lists its samples:
//  data/sound/voice/<SampleN>.ogg (the locale moves them to data/locale/speech/), SampleNLength in ms.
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
//      25      a store manager your men shoot at ("Please don't shoot me!", 0x494be6)
//      32      a man takes your order (0x4a9304, the command handler 0x4a9250; Probability 0.2)
//      33      ... an order to attack ("Anything for you boss...")      34  he gets a new weapon
//      89 / 90 your boss: low on cash / no bullets left (hero types only)
//      94      thrown out of a burning car (0x4dbc1a)                    95  out of breath (0x4acdad, 0x4ac8e0)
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
}  // namespace speech

class Speech {
public:
    /// Says event `event` if the speaker's type has a line for it and its rules allow it now. `forPlayer`: the
    /// speaker or his listener is yours (PlayerOnly events need it). `listener`: where the camera looks (the
    /// volume falls off with distance; dialog lines stay flat). True if a line was played.
    bool Say(const Agent& speaker, int event, bool forPlayer, const Vec3& listener, float now);
    /// True if the type has at least one line for the event (callers keep their own sound otherwise).
    bool HasLine(const Agent& speaker, int event);
    void Reset() { mLast.clear(); mBusyUntil.clear(); }

private:
    struct Event {
        bool loaded = false, present = false;
        int priority = 10, pool = 0;
        bool playerOnly = true;
        float probability = 1, minInterval = 0;
        struct Line {
            std::string sample;
            float seconds = 0;
        };
        std::unordered_map<std::string, std::vector<Line>> lines;   // by type key (upper case, no underscores)
    };
    Event& Load(int event);
    const std::vector<Event::Line>* LinesFor(const Agent& speaker, Event& e);

    std::unordered_map<int, Event> mEvents;
    std::unordered_map<long long, float> mLast;       // (agent id, event) -> when he last said it
    std::unordered_map<int, float> mBusyUntil;        // agent id -> his current line ends
    Random mRandom{4711};
};

}  // namespace reborn
