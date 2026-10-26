// game/dynasty.cpp - see dynasty.h
#include "game/dynasty.h"

#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/character_library.h"
#include "game/economy.h"
#include "game/save_game.h"
#include "game/world.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace reborn {

namespace {

constexpr float kFollowDistance = 3.f;      // Reborn: the fiancee keeps this close to the capo
constexpr float kChildLeash = 4.f;          // Reborn: children stay this close to their mother
constexpr float kHomeRadius = 2.5f;         // "arrived" at the safehouse spot
constexpr float kPriestStand = 1.6f;        // where the couple stands in front of the priest
constexpr float kMinCeremonySeconds = 4.f;  // Reborn: the blessing lasts at least this long

const char* const kChildTypes[] = {"BOYENFORCER", "BOYLAWYER", "GIRLSEDUCTRESS"};

/// The grown-up character of a child type (gangland.exe 0x4999c0 / 0x499a30 / 0x499aa0).
std::string GrownType(const std::string& child) {
    const std::string t = ToUpper(child);
    return t == "BOYENFORCER" ? "FAMILYHENCHMAN" : t == "BOYLAWYER" ? "LAWYER" : "SEDUCTRESS";
}

/// The child type that takes after a mother of this kind (2 x 6000 XP more).
const char* MothersChild(Dynasty::Kind kind) {
    switch (kind) {
    case Dynasty::Kind::Sporty: return "BOYENFORCER";
    case Dynasty::Kind::Intellectual: return "BOYLAWYER";
    case Dynasty::Kind::Seductive: return "GIRLSEDUCTRESS";
    default: return "";
    }
}

const char* KindName(Dynasty::Kind kind) {
    switch (kind) {
    case Dynasty::Kind::Seductive: return "SEDUCTIVE";
    case Dynasty::Kind::Intellectual: return "INTELLECTUAL";
    case Dynasty::Kind::Sporty: return "SPORTY";
    default: return "NONE";
    }
}

void Face(Agent& a, const Vec3& target) {
    a.yaw = std::atan2(-(target.x - a.position.x), -(target.z - a.position.z));
}

bool Alive(const Agent* a) { return a && a->alive; }

}  // namespace

// ================================================================================================ beauties

Dynasty::Kind Dynasty::KindOfType(const std::string& characterType) {
    const std::string t = ToUpper(characterType);
    return t == "SPOUSESEDUCTIVE" ? Kind::Seductive : t == "SPOUSEINTELLECTUAL" ? Kind::Intellectual
           : t == "SPOUSESPORTY"  ? Kind::Sporty    : Kind::None;
}

int Dynasty::BasePrice(Kind kind) {
    switch (kind) {
    case Kind::Seductive: return 8000;
    case Kind::Intellectual: return 5000;
    case Kind::Sporty: return 3000;
    default: return 0;
    }
}

void Dynasty::Init(World& world, uint32_t seed, bool wifeEngagement, bool childrenGrowUp) {
    mWorld = &world;
    mRandom.Seed(seed);
    mWifeEngagement = wifeEngagement;
    mChildrenGrowUp = childrenGrowUp;
}

void Dynasty::AdoptBeauties() {
    if (!mWorld) return;
    for (Agent& a : mWorld->Agents()) {
        if (!a.alive || a.team != Team::Civilian || mBeauties.count(a.id)) continue;
        const Kind kind = KindOfType(a.type->Id());
        if (kind == Kind::None) continue;
        // FUN_00492470: base + floor(random * 80) * 100
        Beauty b{a.id, kind, BasePrice(kind) + (int)std::floor(mRandom.Next01() * 80.f) * 100};
        mBeauties[a.id] = b;
        a.name = "Civilian Beauty";
    }
}

const Dynasty::Beauty* Dynasty::BeautyOf(int agentId) const {
    if (!mWifeEngagement) return nullptr;
    auto it = mBeauties.find(agentId);
    return it == mBeauties.end() ? nullptr : &it->second;
}

std::string Dynasty::ProposalText(const Beauty& b) {
    char text[512];
    switch (b.kind) {
    case Kind::Seductive:
        std::snprintf(text, sizeof text,
                      "Hi there bad boy... I just love parties, caviar and men with MONEY. And yesterday I saw this "
                      "BEAUTIFUL dress that I simply must HAVE. It only costs $%d, and if you buy it for me I'll be "
                      "yours ETERNALLY.", b.price);
        break;
    case Kind::Intellectual:
        std::snprintf(text, sizeof text,
                      "Hi Honey! My interests are mathematics, a nice glass of red wine and READING books. Now that "
                      "we're talking about books I saw a really interesting one at the store yesterday. But it COSTS "
                      "$%d. Will you buy it for me? If you do I'm yours FOREVER.", b.price);
        break;
    default:
        std::snprintf(text, sizeof text,
                      "Hi good looking! My interests are WATER SPORTS and para-gliding! But yesterday my surf board "
                      "broke and I can't AFFORD to get it fixed. Can you PAY for it big guy? It only COSTS $%d, and if "
                      "you pay I'll be yours FOREVER.", b.price);
        break;
    }
    return text;
}

std::string Dynasty::AcceptLabel(const Beauty& b) { return b.kind == Kind::Sporty ? "I'll pay!" : "I'll buy it!"; }

// ================================================================================================ actions

std::string Dynasty::Engage(int beautyId, const FamilyView& family) {
    const Beauty* beauty = BeautyOf(beautyId);
    Agent* her = mWorld->FindAgent(beautyId);
    Agent* capo = mWorld->FindAgent(family.capoId);
    if (!beauty || !Alive(her) || !Alive(capo)) return "She is gone.";
    if (mSpouse && Alive(mWorld->FindAgent(mSpouse))) return mMarried ? "You already have a wife!" : "You are already engaged!";
    if (DistanceXZ(capo->position, her->position) > kTalkDistance) return "Your capo must talk to her himself.";
    if (!family.money || *family.money < beauty->price) return "Not enough money.";
    // family command 0x13: pay, and she becomes the fiancee (type SPOUSE with her look)
    *family.money -= beauty->price;
    mSpouse = her->id;
    mKind = beauty->kind;
    mXpBoost = (float)(beauty->price - BasePrice(beauty->kind)) / 8000.f;   // FUN_00492570
    mMarried = false;
    mBeauties.erase(beautyId);
    her->team = Team::Ally;
    her->family = family.family;
    her->stationary = false;
    her->fleeing = false;
    her->name = "Fiancee";
    LogInfo("dynasty: engaged to a %s beauty for $%d (xpboost %.2f)", KindName(mKind), beauty->price, mXpBoost);
    Say("You're engaged! Get married at the church!", true, true);
    return "";
}

std::string Dynasty::StartWedding(int priestId, const FamilyView& family) {
    Agent* priest = mWorld->FindAgent(priestId);
    Agent* capo = mWorld->FindAgent(family.capoId);
    Agent* bride = mWorld->FindAgent(mSpouse);
    // FUN_004bcc50: the capo, his fiancee (not yet married), a free priest, the fiancee close to the capo
    if (!Alive(priest) || !Alive(capo)) return "";
    if (!Alive(bride)) return "You need a fiancee first - find a beauty in the streets.";
    if (mMarried) return "You are already married.";
    if (mWeddingPhase != 0) return "The priest is busy.";
    if (DistanceXZ(bride->position, capo->position) > kTalkDistance) return "Your fiancee must be with you.";
    mPriest = priestId;
    mWeddingPhase = 1;
    // side by side in front of the priest (at his counter: where his visitors stand)
    Vec3 front = priest->position + priest->Facing() * kPriestStand;
    if (family.economy)
        if (const Business* church = family.economy->ManagedBy(priestId)) front = church->customerSpot;
    const Vec3 side(-priest->Facing().z * 0.55f, 0, priest->Facing().x * 0.55f);
    capo->targetId = 0;
    mWorld->MoveTo(*capo, front + side, false);
    mWorld->MoveTo(*bride, front - side, false);
    LogInfo("dynasty: walking to the priest");
    return "";
}

std::string Dynasty::StartChild(const FamilyView& family) {
    Agent* wife = mWorld->FindAgent(mSpouse);
    Agent* capo = mWorld->FindAgent(family.capoId);
    if (!Alive(wife) || !Alive(capo) || !mMarried) return "";
    if (mChildPhase >= 0) return "Do not disturb!";
    // FUN_004f66b0: you must be the boss, have no child right now, and fewer than 3 leaders
    if (!family.isBoss) return "Only the boss of the family can have children.";
    int leaders = 1;
    for (int id : mGrown)
        if (Alive(mWorld->FindAgent(id))) ++leaders;
    if (!mChildren.empty() || leaders >= kMaxLeaders) return "One child at a time is enough!";
    if (!HomeSpot(family, mHome)) return "You need a safehouse for your family.";
    // FUN_0049b3c0: she walks to the safehouse, the sequence starts at state 0
    mChildPhase = 0;
    wife->invulnerable = true;   // spouse +0x200 >= 0: she takes no damage (FUN_0049b540)
    mWorld->MoveTo(*wife, mHome, false);
    capo->targetId = 0;
    mWorld->MoveTo(*capo, mHome + Vec3(1.f, 0, 0), false);
    LogInfo("dynasty: going home to make a child");
    return "";
}

void Dynasty::CapoOrdered() {
    if (mWeddingPhase == 1) {
        mWeddingPhase = 0;
        mPriest = 0;
    }
    if (mChildPhase == 0 || mChildPhase == 1) EndChildSequence();
}

void Dynasty::SetSpouse(Agent& agent, bool married, int family) {
    mSpouse = agent.id;
    mKind = KindOfType(agent.type->Id());
    mXpBoost = 0;
    mMarried = married;
    mBeauties.erase(agent.id);
    agent.team = Team::Ally;
    agent.family = family;
    agent.stationary = false;
    agent.name = married ? "Wife" : "Fiancee";
}

// ================================================================================================ update

bool Dynasty::HomeSpot(const FamilyView& family, Vec3& out) {
    if (!family.economy) return false;
    for (Business& b : family.economy->Businesses())
        if (b.kind == BusinessKind::Safehouse && b.owner == family.family) {
            // keep the old spot while it is still in a safehouse of ours
            if (mHasHome) {
                const Business* at = family.economy->At(mHome);
                if (at && at->kind == BusinessKind::Safehouse && at->owner == family.family) {
                    out = mHome;
                    return true;
                }
            }
            if (!family.economy->SpotInside(b, false, out)) out = b.entrance;
            mHome = out;
            mHasHome = true;
            return true;
        }
    mHasHome = false;
    return false;
}

void Dynasty::FollowCapo(Agent& wife, const Agent& capo) {
    const float d = DistanceXZ(wife.position, capo.position);
    if (d <= kFollowDistance) return;
    // a new path only when the old one does not end near him any more
    if (wife.IsMoving() && DistanceXZ(wife.path.back(), capo.position) < kFollowDistance) return;
    mWorld->MoveTo(wife, capo.position, d > 10.f || capo.running);
}

void Dynasty::Update(float time, const FamilyView& family) {
    if (!mWorld) return;
    UpdateWedding(time, family);
    UpdateChild(time, family);
    UpdateHousehold(time, family);
}

void Dynasty::UpdateWedding(float time, const FamilyView& family) {
    if (mWeddingPhase == 0) return;
    Agent* priest = mWorld->FindAgent(mPriest);
    Agent* capo = mWorld->FindAgent(family.capoId);
    Agent* bride = mWorld->FindAgent(mSpouse);
    if (mWeddingPhase == 1) {
        if (!Alive(priest) || !Alive(capo) || !Alive(bride)) {
            mWeddingPhase = 0;
            return;
        }
        const bool there = DistanceXZ(capo->position, priest->position) < kCeremonyDistance &&
                           DistanceXZ(bride->position, priest->position) < kCeremonyDistance;
        if (there && !capo->IsMoving() && !bride->IsMoving()) {
            // FUN_004bc770: both face the priest; FUN_00496230 starts his ceremony
            Face(*capo, priest->position);
            Face(*bride, priest->position);
            Face(*priest, (capo->position + bride->position) * 0.5f);
            mWorld->PlayOnce(*priest, "bless");
            mCeremonyStarted = time;
            mWeddingPhase = 2;
            LogInfo("dynasty: the priest blesses the couple");
        } else if (!capo->IsMoving() && !bride->IsMoving() && !there) {
            mWeddingPhase = 0;
            Say("Can't get to the priest.");
        }
        return;
    }
    // the blessing ends: both alive and close to the priest (squared 9)
    if (Alive(priest) && (priest->oneShotPlaying || time - mCeremonyStarted < kMinCeremonySeconds)) return;
    mWeddingPhase = 0;
    const bool ok = Alive(priest) && Alive(capo) && Alive(bride) &&
                    DistanceXZ(capo->position, priest->position) < kCeremonyDistance &&
                    DistanceXZ(bride->position, priest->position) < kCeremonyDistance;
    if (ok) {
        mMarried = true;
        bride->name = "Wife";
        LogInfo("dynasty: married");
        Say("YOU'VE GOT A WIFE!", true, true);
    } else {
        LogInfo("dynasty: the marriage was cancelled");
        Say("YOUR MARRIAGE HAS BEEN CANCELLED!", false, true);
    }
}

void Dynasty::EndChildSequence() {
    if (Agent* wife = mWorld->FindAgent(mSpouse)) wife->invulnerable = false;
    for (Agent& a : mWorld->Agents()) a.busy = false;
    mChildPhase = -1;
}

void Dynasty::UpdateChild(float time, const FamilyView& family) {
    if (mChildPhase < 0) return;
    Agent* wife = mWorld->FindAgent(mSpouse);
    Agent* capo = mWorld->FindAgent(family.capoId);
    if (!Alive(wife) || !Alive(capo)) {
        EndChildSequence();
        return;
    }
    if (mChildPhase == 0) {   // both walk to the safehouse spot
        if (DistanceXZ(wife->position, mHome) < kHomeRadius && !wife->IsMoving()) mChildPhase = 1;
        else if (!wife->IsMoving()) mWorld->MoveTo(*wife, mHome, false);
        return;
    }
    if (mChildPhase == 1) {   // the capo comes close: do not disturb (FUN_004b5ed0)
        if (DistanceXZ(capo->position, wife->position) < kTalkDistance && !capo->IsMoving()) {
            mChildPhase = 2;
            mChildStarted = time;
            capo->busy = true;
            capo->selected = false;
            capo->targetId = 0;
            Face(*capo, wife->position);
            Face(*wife, capo->position);
            LogInfo("dynasty: do not disturb");
            Say("Do not disturb!");
        } else if (!capo->IsMoving() && DistanceXZ(capo->position, wife->position) >= kTalkDistance) {
            mWorld->MoveTo(*capo, wife->position, false);
        }
        return;
    }
    capo->busy = true;   // (again after loading a saved game)
    if (time - mChildStarted < kChildSeconds) return;
    // FUN_0049a530 state 2: the child is born in the safehouse
    EndChildSequence();
    const std::string type = kChildTypes[mRandom.Index(3)];
    Agent* child = mWorld->Spawn(type, Team::Ally, mHome, wife->yaw);
    if (!child) {
        LogWarn("dynasty: no character type %s", type.c_str());
        return;
    }
    child->family = family.family;
    int xp = (int)(kChildXp * mXpBoost);
    if (type == MothersChild(mKind)) xp += 2 * kChildXp;   // takes after its mother
    child->xp = xp;
    mChildren.push_back({child->id, type, xp, time});
    const bool girl = type == "GIRLSEDUCTRESS";
    LogInfo("dynasty: a child is born: %s with %d XP", type.c_str(), xp);
    Say(girl ? "You just got a young girl!" : "You just got a young boy!", true, true);
}

void Dynasty::UpdateHousehold(float time, const FamilyView& family) {
    Agent* wife = mWorld->FindAgent(mSpouse);
    const Agent* capo = mWorld->FindAgent(family.capoId);
    const bool sequence = mWeddingPhase != 0 || mChildPhase >= 0;
    if (Alive(wife) && !sequence && !wife->fleeing) {
        Vec3 home;
        if (mMarried && HomeSpot(family, home)) {
            // the wife lives in the safehouse: home, and a short stroll inside now and then
            if (DistanceXZ(wife->position, home) > 8.f) {
                if (!wife->IsMoving() || DistanceXZ(wife->path.back(), home) > 8.f) mWorld->MoveTo(*wife, home, false);
            } else if (time > mNextStroll && !wife->IsMoving()) {
                mNextStroll = time + mRandom.Range(15.f, 35.f);
                for (Business& b : family.economy->Businesses())
                    if (family.economy->At(home) == &b) {
                        Vec3 spot;
                        if (family.economy->SpotInside(b, false, spot)) mWorld->MoveTo(*wife, spot, false);
                        break;
                    }
            }
        } else if (Alive(capo)) {
            FollowCapo(*wife, *capo);   // the fiancee (or a wife without a home) stays with her man
        }
    }
    // children stay close to their mother; after 100 s they grow up (in the safehouse, or anywhere once
    // the capo is dead)
    for (size_t i = 0; i < mChildren.size();) {
        Agent* child = mWorld->FindAgent(mChildren[i].id);
        if (!Alive(child)) {
            mChildren.erase(mChildren.begin() + (long)i);
            continue;
        }
        if (Alive(wife) && DistanceXZ(child->position, wife->position) > kChildLeash && !child->IsMoving())
            mWorld->MoveTo(*child, wife->position, false);
        bool atHome = false;
        if (family.economy)
            if (const Business* b = family.economy->At(child->position))
                atHome = b->kind == BusinessKind::Safehouse && b->owner == family.family;
        if (mChildrenGrowUp && time - mChildren[i].bornAt > kGrowUpSeconds && (atHome || !Alive(capo))) {
            Agent* grown = mWorld->Spawn(GrownType(mChildren[i].type), Team::Player, child->position, child->yaw);
            if (grown) {
                grown->family = family.family;
                grown->xp = child->xp;
                mGrown.push_back(grown->id);
                mWorld->Remove(*child);
                LogInfo("dynasty: %s grew up into %s", mChildren[i].type.c_str(), grown->type->Id().c_str());
                Say(grown->name + " has grown up and leads men for the family!", true, true);
                if (onGrownUp) onGrownUp(*grown);
            }
            mChildren.erase(mChildren.begin() + (long)i);
            continue;
        }
        ++i;
    }
}

void Dynasty::OnHit(const Agent& victim, float time) {
    if (!IsSpouse(victim.id) || time - mLastAttackWarning < kAttackWarningSeconds) return;
    mLastAttackWarning = time;
    Say("Your wife is under attack!", false, true);
}

void Dynasty::OnDeath(const Agent& victim) {
    mBeauties.erase(victim.id);
    if (IsSpouse(victim.id)) {
        LogInfo("dynasty: the %s was killed", mMarried ? "wife" : "fiancee");
        Say(mMarried ? "Your wife has been killed!" : "Your fiancee has been killed!", false, true);
        if (mChildPhase >= 0) EndChildSequence();
        mWeddingPhase = 0;
        mSpouse = 0;
        mMarried = false;
        mKind = Kind::None;
    }
    for (const Child& c : mChildren)
        if (c.id == victim.id) Say("Your child has been killed!", false, true);
}

std::vector<Dynasty::Note> Dynasty::TakeNotes() {
    std::vector<Note> out;
    out.swap(mNotes);
    return out;
}

// ================================================================================================ saving

void Dynasty::Write(SaveWriter& out) const {
    out.Section("Dynasty");
    out.Set("Spouse", mSpouse);
    out.Set("Kind", KindName(mKind));
    out.Set("XpBoost", mXpBoost);
    out.Set("Married", mMarried);
    // "do not disturb" goes on after loading; walking home has to be ordered again
    out.Set("ChildPhase", mChildPhase == 2 ? 2 : -1);
    out.Set("ChildStarted", mChildStarted);
    out.Set("HasHome", mHasHome);
    out.Set("HomeX", mHome.x);
    out.Set("HomeZ", mHome.z);
    std::string children;
    for (const Child& c : mChildren) {
        char entry[96];
        std::snprintf(entry, sizeof entry, "%s%d:%s:%d:%.1f", children.empty() ? "" : ";", c.id, c.type.c_str(), c.xp, c.bornAt);
        children += entry;
    }
    out.Set("Children", children);
    std::string grown;
    for (int id : mGrown) grown += (grown.empty() ? "" : ",") + std::to_string(id);
    out.Set("Grown", grown);
}

void Dynasty::Read(const IniFile& save) {
    if (!save.Find("dynasty")) return;
    mSpouse = save.GetInt("dynasty", "spouse", 0);
    const std::string kind = ToUpper(SaveValue(save, "dynasty", "kind"));
    mKind = kind == "SEDUCTIVE" ? Kind::Seductive : kind == "INTELLECTUAL" ? Kind::Intellectual
            : kind == "SPORTY"  ? Kind::Sporty    : Kind::None;
    mXpBoost = save.GetFloat("dynasty", "xpboost", 0);
    mMarried = save.GetInt("dynasty", "married", 0) != 0;
    mChildPhase = save.GetInt("dynasty", "childphase", -1);
    mChildStarted = save.GetFloat("dynasty", "childstarted", 0);
    mHasHome = save.GetInt("dynasty", "hashome", 0) != 0;
    mHome = Vec3(save.GetFloat("dynasty", "homex", 0), 0, save.GetFloat("dynasty", "homez", 0));
    mChildren.clear();
    for (const std::string& entry : SplitList(SaveValue(save, "dynasty", "children"), ';')) {
        const std::vector<std::string> p = SplitList(entry, ':');
        if (p.size() == 4) mChildren.push_back({std::atoi(p[0].c_str()), p[1], std::atoi(p[2].c_str()), (float)std::atof(p[3].c_str())});
    }
    mGrown.clear();
    for (const std::string& id : SplitList(SaveValue(save, "dynasty", "grown"))) mGrown.push_back(std::atoi(id.c_str()));
    // the agents are restored by the game mode before this
    if (Agent* wife = mWorld ? mWorld->FindAgent(mSpouse) : nullptr) {
        wife->invulnerable = mChildPhase == 2;
        mBeauties.erase(mSpouse);
    }
    for (const Child& c : mChildren)
        if (Agent* a = mWorld ? mWorld->FindAgent(c.id) : nullptr) a->xp = c.xp;
}

}  // namespace reborn
