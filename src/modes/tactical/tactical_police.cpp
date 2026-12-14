// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  modes/tactical/tactical_police.cpp - The Chief of Police and his visits (milestone P.8, a part of TacticalMode)
// =====================================================================================================
//  The original (gangland.exe; the CHIEFOFPOLICE's update 0x49c970, World::SetSafeHousePoliceStationRelations
//  0x5be2c0, the talk 0x4ba5b0 / 0x4bce40, the answer 0x49ea90):
//      * every police station has its chief; the station is linked to the nearest safehouse that has an owner
//      * between 16.9 and 17.3 o'clock he takes four cops (STREETCOP; FBIAGENT when the station is bigger) and
//        walks to that safehouse, where he waits 50 s. To the family's player, if it has no boss above it
//        (Family+0x194 NOBOSS): data/sound/ui/police.wav and a message that he waits in your
//        safehouse, 20 s before the end one that he is getting impatient
//      * one of the family's men inside talks to him: he wants $3000. Paid (0x4f3d60): he goes home.
//        Refused or not enough money: the family's wanted level +1000 (999) and the raid. Not talked to in
//        time: the same (a family of the computer is let off: 0x4f6220)
//      * the raid: 40 s in the building, then he ends the family's extortion of it (0x574860) or goes for the
//        man in its office (+0x70, 0x4a9b00); on to the family's nearest next business (0x49e8d0), and so on;
//        at the end back to the station (state 8)
//      * under a boss (ALL / PARTIAL / WAR) he only comes, waits and goes: nobody may talk to him
//  Reborn: the same; the cops are street cops who follow him (World's partner rule) and go when he is home.
//  The minimap alert every 2 s while he waits; the visit is kept in a saved game. His escort is FBIAGENT when the
//  station's value +0xc8 is above 5 (0x57d450) - what that value counts is not known yet, Reborn sends street cops.
//  A computer family is let off (0x4f6220 is the slot's AI flag), as in the original.
// =====================================================================================================
#include "modes/tactical/tactical_mode.h"
#include "game/city/building_cost_map.h"
#include "game/city/level.h"
#include "game/campaign/save_game.h"
#include "modes/tactical/tactical_internal.h"

#include "audio/audio.h"
#include "core/localization.h"
#include "core/log.h"
#include "core/original_text.h"
#include "core/strings.h"
#include "game/characters/character_library.h"
#include "render/renderer.h"
#include "hud/npc_dialog.h"

#include <algorithm>
#include <cmath>

namespace reborn {

using namespace tactical;

namespace {

constexpr float kVisitFrom = 16.9f, kVisitTo = 17.3f;   // game hours (0x49c970: [0x6703e4], [0x6703e0])
constexpr int kEscorts = 4;                            // he leaves with four cops
constexpr float kWaitSeconds = 50.f;                   // in the safehouse (0x30d4 x 4 ms)
constexpr float kImpatientSeconds = 20.f;              // ... "getting impatient" this long before the end
constexpr float kRaidSeconds = 40.f;                   // in each business of the raid (10000 x 4 ms)
constexpr int kTaxes = 3000;                           // 0x49ea90
constexpr float kWantedRefused = 1000.f;               // 0x49ea90 / 0x49d401 (AddWanted caps at 999)
constexpr float kTalkDistance = 3.f;
constexpr float kArrive = 4.f;
const char* const kChiefType = "CHIEFOFPOLICE";
const char* const kEscortType = "STREETCOP";
const char* const kPoliceSound = "data/sound/ui/police.wav";

}  // namespace

void TacticalMode::StartPolice() {
    mPoliceStarted = true;
    if (!mChiefAllowed) return;   // [Units] Chief = 0 (the sandbox, milestone U.4)
    for (const Business& b : mEconomy.Businesses()) {
        if (b.kind != BusinessKind::PoliceStation || b.destroyed) continue;
        Vec3 spot;
        if (!mEconomy.SpotInside(b, false, spot)) spot = b.entrance;
        Agent* chief = mWorld.Spawn(kChiefType, Team::Civilian, spot, 0.f);
        if (!chief) continue;
        chief->stationary = true;
        ChiefVisit v;
        v.chiefId = chief->id;
        v.station = b.index;
        v.home = spot;
        mChiefs.push_back(v);
        LogInfo("police: the Chief of Police sits in %s", b.Name().c_str());
    }
    for (const IniFile::Section& saved : mSavedChiefs)
        for (ChiefVisit& v : mChiefs)
            if (v.station == saved.GetInt("station", -1)) RestoreChief(v, saved);
    mSavedChiefs.clear();
}

void TacticalMode::WriteChiefs(SaveWriter& out) const {
    int n = 0;
    for (const ChiefVisit& v : mChiefs) {
        out.Section("Chief" + std::to_string(++n));
        out.Set("Station", v.station);
        out.Set("State", (int)v.state);
        out.Set("Family", v.family);
        out.Set("Safehouse", v.safehouse);
        out.Set("Target", v.target);
        out.Set("Left", std::max(0.f, v.deadline - mWorldTime));
        out.Set("LastDay", v.lastDay);
        out.Set("Impatient", v.impatientSaid);
        std::string visited;
        for (int b : v.visited) visited += (visited.empty() ? "" : ",") + std::to_string(b);
        out.Set("Visited", visited);
    }
}

void TacticalMode::RestoreChief(ChiefVisit& v, const IniFile::Section& saved) {
    // he comes back where he was: on his way / waiting in the safehouse, raiding, or at home (cops beside him)
    v.lastDay = saved.GetInt("lastday", -1);
    const auto state = (ChiefVisit::State)std::clamp(saved.GetInt("state", 0), 0, (int)ChiefVisit::State::Back);
    if (state == ChiefVisit::State::Home || state == ChiefVisit::State::Back) return;
    Agent* chief = mWorld.FindAgent(v.chiefId);
    v.family = saved.GetInt("family", -1);
    v.safehouse = saved.GetInt("safehouse", -1);
    v.target = saved.GetInt("target", v.safehouse);
    v.impatientSaid = saved.GetInt("impatient", 0) != 0;
    for (const std::string& b : SplitList(SaveValue(saved, "visited"))) v.visited.push_back(std::atoi(b.c_str()));
    if (!chief || v.target < 0 || v.target >= (int)mEconomy.Businesses().size()) return;
    Vec3 spot;
    const Business& b = mEconomy.Businesses()[(size_t)v.target];
    if (!mEconomy.SpotInside(b, false, spot)) spot = b.entrance;
    chief->position = spot;
    for (int i = 0; i < kEscorts; ++i)
        if (Agent* cop = mWorld.Spawn(kEscortType, Team::Civilian, mWorld.Nav().NearestWalkable(spot + Vec3((float)i - 1.5f, 0, 1.f), 3.f), 0.f)) {
            cop->police = true;
            cop->partnerId = chief->id;
            cop->stationary = true;
            v.cops.push_back(cop->id);
        }
    const bool walking = state == ChiefVisit::State::ToSafehouse || state == ChiefVisit::State::ToBusiness;
    v.state = walking ? (state == ChiefVisit::State::ToSafehouse ? ChiefVisit::State::Waiting : ChiefVisit::State::Raiding) : state;
    v.deadline = mWorldTime + (walking ? (v.state == ChiefVisit::State::Waiting ? kWaitSeconds : kRaidSeconds) : saved.GetFloat("left", kWaitSeconds));
    LogInfo("police: the Chief of Police is back in %s (restored)", b.Name().c_str());
}

bool TacticalMode::ChiefSpot(const Business& b, Vec3& spot) const {
    // in a safehouse he comes to the boss's desk and stands before it, his men around him (the user's memory of
    // the original, 2026-12-14; not yet read in gangland.exe): the desk is the building's work point, the chair
    // the cost map's work spot behind it
    if (b.kind != BusinessKind::Safehouse || !mEconomy.GetLevel()) return false;
    Vec3 desk;
    int office = b.front;
    for (int id : {b.front, b.back})
        if (id >= 0 && mEconomy.GetLevel()->BusinessWorkPoint(id, desk, &office)) {
            const Vec3 centre = mEconomy.GetLevel()->Buildings()[office].centre;
            Vec3 toRoom(centre.x - desk.x, 0, centre.z - desk.z);
            const float length = Length(toRoom);
            if (length < 0.01f) return false;
            const Vec3 wanted = desk + toRoom * (1.6f / length);
            spot = mWorld.Nav().NearestWalkable(wanted, 2.5f);
            return mWorld.Nav().WalkableAt(spot);
        }
    return false;
}

void TacticalMode::ChiefGoTo(ChiefVisit& v, int business) {
    Agent* chief = mWorld.FindAgent(v.chiefId);
    if (!chief || business < 0) return;
    const Business& b = mEconomy.Businesses()[(size_t)business];
    Vec3 spot;
    if (!ChiefSpot(b, spot) && !mEconomy.SpotInside(b, false, spot)) spot = b.entrance;
    mWorld.MoveTo(*chief, spot, false);
    if (chief->path.empty()) mWorld.MoveTo(*chief, b.entrance, false);
    v.target = business;
}

void TacticalMode::StartChiefVisit(ChiefVisit& v) {
    Agent* chief = mWorld.FindAgent(v.chiefId);
    if (!chief || !chief->alive) return;
    // the station's safehouse: the nearest one somebody owns (0x5be2c0)
    const Business& station = mEconomy.Businesses()[(size_t)v.station];
    int best = -1;
    float bestDistance = 1e9f;
    for (const Business& b : mEconomy.Businesses())
        if (b.kind == BusinessKind::Safehouse && b.owner != kNoFamily && !b.destroyed &&
            std::none_of(mChiefs.begin(), mChiefs.end(), [&](const ChiefVisit& o) {   // Reborn: one chief at a time
                return o.state != ChiefVisit::State::Home && o.safehouse == b.index;
            }))
            if (const float d = DistanceXZ(b.entrance, station.entrance); d < bestDistance) {
                bestDistance = d;
                best = b.index;
            }
    if (best < 0) return;
    v.safehouse = best;
    v.family = mEconomy.Businesses()[(size_t)best].owner;
    v.visited.clear();
    v.impatientSaid = false;
    // his four cops come out of the station and follow him (World::UpdatePolice: a cop keeps up with his partner)
    for (int i = 0; i < kEscorts; ++i) {
        const Vec3 at = mWorld.Nav().NearestWalkable(station.entrance + Vec3((float)(i % 2) * 1.2f - 0.6f, 0, (float)(i / 2) * 1.2f), 3.f);
        if (Agent* cop = mWorld.Spawn(kEscortType, Team::Civilian, at, 0.f)) {
            cop->police = true;
            cop->partnerId = chief->id;
            cop->stationary = true;
            v.cops.push_back(cop->id);
        }
    }
    chief->stationary = true;
    ChiefGoTo(v, best);
    v.state = ChiefVisit::State::ToSafehouse;
    LogInfo("police: the Chief of Police and %zu cops go to %s (family %d)", v.cops.size(),
            mEconomy.Businesses()[(size_t)best].Name().c_str(), v.family);
}

void TacticalMode::ChiefGoHome(ChiefVisit& v) {
    if (Agent* chief = mWorld.FindAgent(v.chiefId)) mWorld.MoveTo(*chief, v.home, false);
    v.state = ChiefVisit::State::Back;
    v.target = -1;
    LogInfo("police: the Chief of Police goes back to his station");
}

void TacticalMode::ChiefRaid(ChiefVisit& v) {
    // 0x49c970 state 5: the business is no longer extorted by the family, or its man in the office is attacked
    Business& b = mEconomy.Businesses()[(size_t)v.target];
    v.visited.push_back(v.target);
    LogInfo("police: the raid of %s", b.Name().c_str());
    if (b.locked) {   // 0x5794b0: the police break a locked door open
        b.locked = false;
        LogInfo("police: break the locked door of %s", b.Name().c_str());
    }
    if (b.extortioner == v.family) {
        mEconomy.StopExtortion(b);
        LogInfo("police: the raid ends family %d's extortion of %s", v.family, b.Name().c_str());
        if (v.family == kPlayerFamily) Say(TrF("The police closed your racket in the %1", {Tr(b.Name())}));
    } else if (b.owner == v.family) {
        Agent* chief = mWorld.FindAgent(v.chiefId);
        for (Agent& a : mWorld.Agents())
            if (chief && a.alive && a.seated && Economy::FamilyOf(a) == v.family &&
                mEconomy.InsideBusiness(b, a.position)) {
                mWorld.Attack(*chief, a, true);
                for (int id : v.cops)
                    if (Agent* cop = mWorld.FindAgent(id); cop && cop->alive) mWorld.Attack(*cop, a, true);
                LogInfo("police: the raid goes for %s in the office of %s", a.name.c_str(), b.Name().c_str());
                break;
            }
    }
    // on to the family's nearest next business (0x49e8d0), not a safehouse
    Agent* chief = mWorld.FindAgent(v.chiefId);
    int next = -1;
    float nearest = 1e9f;
    for (const Business& o : mEconomy.Businesses()) {
        if ((o.owner != v.family && o.extortioner != v.family) || o.kind == BusinessKind::Safehouse || o.destroyed) continue;
        if (std::find(v.visited.begin(), v.visited.end(), o.index) != v.visited.end()) continue;
        const float d = chief ? DistanceXZ(o.entrance, chief->position) : 0.f;
        if (d < nearest) {
            nearest = d;
            next = o.index;
        }
    }
    if (next < 0) {
        ChiefGoHome(v);
        return;
    }
    ChiefGoTo(v, next);
    v.state = ChiefVisit::State::ToBusiness;
}

void TacticalMode::ChiefAnswered(int visit, bool paid) {
    if (visit < 0 || visit >= (int)mChiefs.size()) return;
    ChiefVisit& v = mChiefs[(size_t)visit];
    if (v.state != ChiefVisit::State::Waiting) return;
    if (paid && mFamily.money >= kTaxes) {   // 0x49ea90: paid - he goes home
        mFamily.money -= kTaxes;
        if (const Agent* chief = mWorld.FindAgent(v.chiefId)) mWorld.Say(*chief, speech::kChiefPaid, true);   // 0x49eb51
        GetAudio().PlaySound(kCollectSound, 0.6f);
        LogInfo("police: family %d pays the Chief of Police $%d", v.family, kTaxes);
        ChiefGoHome(v);
        return;
    }
    // refused (or not enough money): wanted +1000 and the raid, 40 s here first
    if (const Agent* chief = mWorld.FindAgent(v.chiefId)) mWorld.Say(*chief, speech::kChiefRefused, true);   // 0x49eae6
    mWorld.SetWanted(v.family, std::min(999.f, mWorld.Wanted(v.family) + kWantedRefused));
    LogInfo("police: family %d does not pay - wanted %.0f, the raid begins", v.family, mWorld.Wanted(v.family));
    v.target = v.safehouse;
    v.state = ChiefVisit::State::Raiding;
    v.deadline = mWorldTime + kRaidSeconds;
}

int TacticalMode::TalkableChief(const Agent& agent) const {
    if (mFamily.bossMode != BossMode::NoBoss) return -1;   // 0x4bce40: only a family without a boss above it
    for (size_t i = 0; i < mChiefs.size(); ++i)
        if (mChiefs[i].chiefId == agent.id && mChiefs[i].state == ChiefVisit::State::Waiting &&
            mChiefs[i].family == kPlayerFamily)
            return (int)i;
    return -1;
}

bool TacticalMode::ChiefOrder(Agent& clicked, const std::vector<Agent*>& units, bool run) {
    const int visit = TalkableChief(clicked);
    if (visit < 0 || units.empty()) return false;
    Agent* nearest = nullptr;
    for (Agent* a : units)
        if (a->alive && !a->InVehicle() && (!nearest || DistanceXZ(a->position, clicked.position) < DistanceXZ(nearest->position, clicked.position)))
            nearest = a;
    if (!nearest) return false;
    nearest->targetId = 0;
    mWorld.MoveTo(*nearest, mWorld.Nav().NearestWalkable(clicked.position, 2.f), run);
    mChiefTalker = nearest->id;
    mChiefTalkVisit = visit;
    return true;
}

void TacticalMode::UpdatePolice(GameContext& ctx) {
    if (!mPoliceStarted) StartPolice();
    const float hour = ctx.clock.hour;
    // [Test] ChiefVisit = seconds[, pay | refuse]: the visit at once; the dialog answered when it opens
    const bool testNow = mTestChiefAt >= 0 && mWorldTime > mTestChiefAt;
    if (testNow) mTestChiefAt = -1;
    // your man on his way to talk to him: the dialog when he is there (0x4ba5b0, the same building)
    if (mChiefTalker && mChiefDialog < 0) {
        const Agent* a = mWorld.FindAgent(mChiefTalker);
        const ChiefVisit* v = mChiefTalkVisit >= 0 && mChiefTalkVisit < (int)mChiefs.size() ? &mChiefs[(size_t)mChiefTalkVisit] : nullptr;
        const Agent* chief = v ? mWorld.FindAgent(v->chiefId) : nullptr;
        if (!a || !a->alive || !v || !chief || v->state != ChiefVisit::State::Waiting || (!a->IsMoving() && DistanceXZ(a->position, chief->position) > kTalkDistance + 1.f)) {
            mChiefTalker = 0;
        } else if (DistanceXZ(a->position, chief->position) <= kTalkDistance) {
            mChiefDialog = mChiefTalkVisit;
            mChiefTalker = 0;
            mWorld.Say(*chief, speech::kChiefGreets, true);   // his greeting (0x4bb20c)
            LogInfo("police: you talk to the Chief of Police");
        }
    }
    for (size_t i = 0; i < mChiefs.size(); ++i) {
        ChiefVisit& v = mChiefs[i];
        Agent* chief = mWorld.FindAgent(v.chiefId);
        if (!chief || !chief->alive) {   // shot: his cops are on their own (street cops again)
            if (v.state != ChiefVisit::State::Home) LogInfo("police: the Chief of Police is dead");
            v.state = ChiefVisit::State::Home;
            v.cops.clear();
            continue;
        }
        if (chief->targetId) continue;   // fighting
        switch (v.state) {
        case ChiefVisit::State::Home:
            if (testNow || (hour >= kVisitFrom && hour < kVisitTo && v.lastDay != ctx.clock.day)) {
                v.lastDay = ctx.clock.day;
                StartChiefVisit(v);
            }
            break;
        case ChiefVisit::State::ToSafehouse:
        case ChiefVisit::State::ToBusiness: {
            if (chief->IsMoving()) break;
            const Business& b = mEconomy.Businesses()[(size_t)v.target];
            if (!mEconomy.InsideBusiness(b, chief->position) && DistanceXZ(chief->position, b.entrance) > kArrive) {
                ChiefGoTo(v, v.target);   // stopped on the way: on again
                break;
            }
            if (v.state == ChiefVisit::State::ToBusiness) {
                v.state = ChiefVisit::State::Raiding;
                v.deadline = mWorldTime + kRaidSeconds;
                break;
            }
            v.state = ChiefVisit::State::Waiting;
            v.deadline = mWorldTime + kWaitSeconds;
            LogInfo("police: the Chief of Police waits in %s", b.Name().c_str());
            if (v.family == kPlayerFamily && mFamily.bossMode == BossMode::NoBoss) {
                GetAudio().PlaySound(kPoliceSound, 0.8f);
                Say(OriginalText(text::kChiefWaiting));
            }
            break;
        }
        case ChiefVisit::State::Waiting:
            if (v.family == kPlayerFamily && mFamily.bossMode == BossMode::NoBoss && mWorldTime >= mNextChiefAlert) {
                mNextChiefAlert = mWorldTime + 2.f;   // the minimap alert every 2 s while he waits
                MinimapAlert(chief->position);
            }
            // [Test] ChiefVisit = seconds, pay / refuse / show: your man talks to him 3 s after he arrived
            if (ctx.automatedTest && mTestChiefAnswer && v.family == kPlayerFamily && mChiefDialog < 0 &&
                v.deadline - mWorldTime < kWaitSeconds - 3.f && TalkableChief(*chief) >= 0) {
                mChiefDialog = (int)i;
                if (mTestChiefAnswer == 3) mTestChiefAnswer = 0;   // shown once, left to the test's dialog timeout
            }
            if (!v.impatientSaid && v.deadline - mWorldTime < kImpatientSeconds) {
                v.impatientSaid = true;
                if (v.family == kPlayerFamily && mFamily.bossMode == BossMode::NoBoss) {
                    GetAudio().PlaySound(kPoliceSound, 0.8f);
                    Say(OriginalText(text::kChiefImpatient));
                    mWorld.Say(*chief, speech::kChiefImpatient, true);   // impatient (16)
                }
            }
            if (mWorldTime > v.deadline) {
                // nobody paid: a player's family without a boss above it is raided, everybody else let off
                const bool raid = v.family == kPlayerFamily && mFamily.bossMode == BossMode::NoBoss;
                if (raid) {
                    mWorld.Say(*chief, speech::kChiefRefused, true);
                    mWorld.SetWanted(v.family, std::min(999.f, mWorld.Wanted(v.family) + kWantedRefused));
                    LogInfo("police: nobody talked to the Chief of Police - wanted %.0f, the raid begins", mWorld.Wanted(v.family));
                    v.target = v.safehouse;
                    v.state = ChiefVisit::State::Raiding;
                    v.deadline = mWorldTime + kRaidSeconds;
                } else {
                    ChiefGoHome(v);
                }
            }
            break;
        case ChiefVisit::State::Raiding:
            // 40 s in the building: he walks about in it (state 4)
            if (mWorldTime > v.nextStroll && !chief->IsMoving()) {
                v.nextStroll = mWorldTime + 6.f;
                Vec3 spot;
                if (mEconomy.SpotInside(mEconomy.Businesses()[(size_t)v.target], false, spot)) mWorld.MoveTo(*chief, spot, false);
            }
            if (mWorldTime > v.deadline) ChiefRaid(v);
            break;
        case ChiefVisit::State::Back:
            if (chief->IsMoving()) break;
            if (DistanceXZ(chief->position, v.home) > kArrive) {
                mWorld.MoveTo(*chief, v.home, false);
                if (chief->path.empty()) chief->position = v.home;   // no way back: he is there
                break;
            }
            for (int id : v.cops)
                if (Agent* cop = mWorld.FindAgent(id); cop && cop->alive && !cop->targetId) mWorld.Remove(*cop);
            v.cops.clear();
            v.state = ChiefVisit::State::Home;
            LogInfo("police: the Chief of Police is back in his station");
            break;
        }
    }
    if (mChiefDialog >= 0 && mChiefDialog < (int)mChiefs.size()) {
        if (const Agent* chief = mWorld.FindAgent(mChiefs[(size_t)mChiefDialog].chiefId)) mWorld.AppendPortrait(ctx.renderer, *chief);
        if (ctx.automatedTest && (mTestChiefAnswer == 1 || mTestChiefAnswer == 2)) {   // nobody clicks in a test
            const int visit = mChiefDialog;
            mChiefDialog = -1;
            ChiefAnswered(visit, mTestChiefAnswer == 1);
        }
    }
}

void TacticalMode::DrawChiefDialog(GameContext& ctx) {
    if (mChiefDialog < 0 || mChiefDialog >= (int)mChiefs.size()) return;
    const ChiefVisit& v = mChiefs[(size_t)mChiefDialog];
    const Agent* chief = mWorld.FindAgent(v.chiefId);
    if (!chief || !chief->alive || v.state != ChiefVisit::State::Waiting) {
        mChiefDialog = -1;
        return;
    }
    // the original's NPC dialog (0x4ba5b0): his name, the title, the demand, two answers
    NpcDialog dialog;
    dialog.portraitTexture = ctx.renderer.PortraitTexture(chief->id);
    dialog.name = OriginalText(text::kChiefName);
    dialog.text = OriginalText(text::kChiefTaxes) + "\n\n" + OriginalText(text::kChiefDemand);
    dialog.buttons = {OriginalText(text::kChiefPay), OriginalText(text::kChiefRefuse)};
    const int clicked = DrawNpcDialog(HudBoxes(), dialog);
    if (clicked < 0) return;
    const int visit = mChiefDialog;
    mChiefDialog = -1;
    ChiefAnswered(visit, clicked == 0);
}

}  // namespace reborn
