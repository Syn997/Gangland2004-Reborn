// SPDX-License-Identifier: GPL-3.0-or-later
// modes/tactical/tactical_dynasty.cpp - TacticalMode: the Dynasty glue (game/families/dynasty.h) (see tactical_mode.h, tactical_internal.h)
#include "modes/tactical/tactical_mode.h"
#include "modes/tactical/tactical_internal.h"

#include "core/localization.h"
#include "core/original_text.h"

#include "audio/audio.h"
#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/characters/character_library.h"
#include "game/city/level.h"
#include "game/campaign/profiles.h"
#include "game/campaign/save_game.h"
#include "game/campaign/scenario.h"
#include "game/characters/weapons.h"
#include "modes/view_helpers.h"
#include "render/scene/camera.h"
#include "render/scene/lighting.h"
#include "render/renderer.h"
#include "ui/hud/npc_dialog.h"
#include "ui/ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace reborn {

using namespace tactical;
// ================================================================================================ dynasty

void TacticalMode::StartDynasty(GameContext& ctx, const IniFile* save) {
    const IniFile& ini = ctx.scenario.ini;
    // the map's [Logic] switches (World::Init 0x5ba1a0), the scenario's [Dynasty] on top
    const bool engagement = ini.GetInt("dynasty", "wifeengagement", ctx.level.Info().GetInt("logic", "wifeengagement", 1)) == 1;
    const bool growUp = ini.GetInt("dynasty", "childrengrowup", ctx.level.Info().GetInt("logic", "childrengrowup", 1)) == 1;
    const uint32_t seed = (uint32_t)ini.GetInt("units", "seed", 7);
    mDynasty.Init(mWorld, seed + 23, engagement, growUp);
    if (!mBeautiesSpawned) SpawnBeauties(ctx);   // switched on during play
    mDynasty.AdoptBeauties();
    if (save) mDynasty.Read(*save);
    mDynasty.onGrownUp = [this](Agent& grown) {
        mPlayerIds.push_back(grown.id);
        grown.selected = false;
    };
    mDynastyStarted = true;
}

void TacticalMode::SpawnBeauties(GameContext& ctx) {
    const IniFile& ini = ctx.scenario.ini;
    mBeautiesSpawned = true;
    if (ini.GetInt("dynasty", "wifeengagement", ctx.level.Info().GetInt("logic", "wifeengagement", 1)) != 1) return;
    // the city's beauties: 7.4 % of its civilians (World::ActivateCivilian), at least one
    const uint32_t seed = (uint32_t)ini.GetInt("units", "seed", 7);
    const int civilians = ini.GetInt("units", "civilians", 40);
    const int count = std::max(1, ini.GetInt("dynasty", "beauties", (int)std::lround(civilians * Dynasty::kBeautyShare)));
    Random pick(seed + 29);
    std::vector<std::string> types;
    for (int i = 0; i < count; ++i) types.push_back(kBeautyTypes[pick.Index(3)]);   // 1/3 each look
    mWorld.SpawnCivilians(count, seed + 31, 0.f, types);
}

Dynasty::FamilyView TacticalMode::DynastyView() {
    Dynasty::FamilyView view;
    view.capoId = CapoId();
    view.money = &mFamily.money;
    view.isBoss = mFamily.bossMode == BossMode::NoBoss;
    view.economy = ActiveEconomy();
    view.family = kPlayerFamily;
    return view;
}

bool TacticalMode::DynastyOrder(Agent* clicked, const std::vector<Agent*>& units, bool run) {
    Agent* capo = nullptr;
    for (Agent* a : units)
        if (a->id == CapoId()) capo = a;
    const bool beauty = mDynasty.BeautyOf(clicked->id) != nullptr;
    const bool priest = ToUpper(clicked->type->Id()) == "PRIEST" && !mDynasty.Married() && mDynasty.SpouseId() != 0;
    const bool wife = mDynasty.IsSpouse(clicked->id) && mDynasty.Married();
    if (!beauty && !priest && !wife && mDynasty.IsSpouse(clicked->id) && clicked->alive) {
        mWorld.Say(*clicked, speech::kMarryFirst, true);   // the fiancee: "Marry me first, baby" (0x4badf9)
        Say("Marry her in the church first");
        return true;
    }
    if (!beauty && !priest && !wife) return false;
    if (!capo) {
        Say("Only your capo can do that - select him");
        return true;
    }
    if (beauty) {
        ApproachBeauty(*capo, *clicked, run);
        return true;
    }
    if (priest && !mDynasty.Married()) {
        OrderWedding(*capo, *clicked, run);
        return true;
    }
    const std::string why = priest ? mDynasty.StartWedding(clicked->id, DynastyView()) : mDynasty.StartChild(DynastyView());
    Say(!why.empty() ? why : priest ? "To the priest!" : "Home to the safehouse...");
    mMarker = clicked->position;
    mMarkerTime = mTime;
    mMarkerTint = Vec3(1.f, 0.5f, 0.75f);
    return true;
}

void TacticalMode::OrderWedding(Agent& capo, Agent& priest, bool run) {
    const Business* church = ActiveEconomy() ? mEconomy.ManagedBy(priest.id) : nullptr;
    const bool inChurch = !church || mEconomy.InsideBusiness(*church, capo.position);
    if (inChurch && DistanceXZ(capo.position, priest.position) <= Dynasty::kTalkDistance) {
        const std::string why = mDynasty.StartWedding(priest.id, DynastyView());
        Say(!why.empty() ? why : "To the priest!");
        mPendingPriest = 0;
        return;
    }
    // into the church first, to where his visitors stand (0x4ba5b0 only asks him when he is there)
    capo.targetId = 0;
    capo.orderedAttack = false;
    mWorld.MoveTo(capo, church ? church->customerSpot : priest.position, run);
    mPendingPriest = priest.id;
    mPendingPriestSince = mTime;
    mMarker = priest.position;
    mMarkerTime = mTime;
    mMarkerTint = Vec3(1.f, 0.5f, 0.75f);
    Say("To the church!");
}

void TacticalMode::ApproachBeauty(Agent& capo, Agent& beauty, bool run) {
    // the capo walks up to her; she waits (FUN_004ba5b0 opens her dialog when he is there)
    capo.targetId = 0;
    capo.orderedAttack = false;
    mWorld.MoveTo(capo, beauty.position, run);
    beauty.path.clear();
    beauty.pathIndex = 0;
    beauty.stationary = true;
    mPendingBeauty = beauty.id;
    mMarker = beauty.position;
    mMarkerTime = mTime;
    mMarkerTint = Vec3(1.f, 0.5f, 0.75f);
    Say("Go and talk to her");
}

void TacticalMode::UpdateDynasty(GameContext& ctx) {
    // her live portrait for the proposal dialog (drawn with the frame, P.9)
    if (const Agent* her = mProposalBeauty ? mWorld.FindAgent(mProposalBeauty) : nullptr) mWorld.AppendPortrait(ctx.renderer, *her);
    if (mPendingBeauty) {
        Agent* her = mWorld.FindAgent(mPendingBeauty);
        Agent* capo = mWorld.FindAgent(CapoId());
        if (!her || !her->alive || !capo || !capo->alive || !mDynasty.BeautyOf(her->id)) {
            mPendingBeauty = 0;
        } else if (DistanceXZ(capo->position, her->position) < Dynasty::kTalkDistance - 1.f) {
            capo->path.clear();
            capo->pathIndex = 0;
            capo->yaw = std::atan2(-(her->position.x - capo->position.x), -(her->position.z - capo->position.z));
            if (!mDynasty.HasHome(DynastyView())) {
                // 0x4baaa5: without a safehouse she will not listen ("Get a safehouse first Valentino!", 87)
                mWorld.Say(*her, speech::kNoSafehouse, true);
                Say("She wants a man with a safehouse");
            } else {
                mProposalBeauty = mPendingBeauty;
                mProposalOpenedAt = mTime;
            }
            mPendingBeauty = 0;
        } else if (!capo->IsMoving()) {
            mWorld.MoveTo(*capo, her->position, false);
        }
    }
    if (mPendingPriest) {   // P.9: in the church - the wedding begins when his fiancee is with him
        Agent* priest = mWorld.FindAgent(mPendingPriest);
        Agent* capo = mWorld.FindAgent(CapoId());
        if (!priest || !priest->alive || !capo || !capo->alive || mDynasty.Married() || !mDynasty.SpouseId()) {
            mPendingPriest = 0;
        } else if (!capo->IsMoving()) {
            const Business* church = ActiveEconomy() ? mEconomy.ManagedBy(priest->id) : nullptr;
            const bool there = (!church || mEconomy.InsideBusiness(*church, capo->position)) &&
                               DistanceXZ(capo->position, priest->position) <= Dynasty::kTalkDistance + 1.f;
            if (there) {   // 0x4bcc50 asks only for the capo; she walks to her place at the priest
                const int id = mPendingPriest;
                mPendingPriest = 0;
                const std::string why = mDynasty.StartWedding(id, DynastyView());
                if (!why.empty()) Say(why);
            } else if (mTime - mPendingPriestSince > 20.f) {   // could not get there, or she did not come
                mPendingPriest = 0;
                Say("Can't get to the priest.");
            }
        }
    }
    if (mProposalBeauty) {   // the dialog closes when she or the capo is gone
        const Agent* her = mWorld.FindAgent(mProposalBeauty);
        const Agent* capo = mWorld.FindAgent(CapoId());
        if (!her || !her->alive || !capo || !capo->alive || !mDynasty.BeautyOf(her->id) ||
            DistanceXZ(capo->position, her->position) > Dynasty::kTalkDistance + 2.f) {
            if (Agent* h = mWorld.FindAgent(mProposalBeauty); h && h->team == Team::Civilian) h->stationary = false;
            mProposalBeauty = 0;
        }
    }
    mDynasty.Update(mWorldTime, DynastyView());
    for (const Dynasty::Note& note : mDynasty.TakeNotes()) {
        if (note.big) Notice(note.text);
        else Say(note.text);
        if (note.reward) GetAudio().PlaySound(kCollectSound, 0.8f);
    }
    if (mTestDynasty) TestDynasty();
}

void TacticalMode::AcceptProposal() {
    const int beautyId = mProposalBeauty;
    const std::string why = mDynasty.Engage(mProposalBeauty, DynastyView());
    if (!why.empty()) {
        Say(why);
        if (why != "Not enough money.") mProposalBeauty = 0;
        return;
    }
    if (const Agent* her = mWorld.FindAgent(beautyId)) mWorld.Say(*her, speech::kEngagedLine, true);   // 62
    mProposalBeauty = 0;
}

void TacticalMode::DrawProposal(GameContext& ctx) {
    const Dynasty::Beauty* beauty = mProposalBeauty ? mDynasty.BeautyOf(mProposalBeauty) : nullptr;
    if (!beauty) return;
    // the original's proposal (FUN_00492620): its NPC dialog (0x4424b0 / 0x442b10 / 0x442950) with her live portrait,
    // "Civilian Beauty", her wish and price, "I'll buy it!" / "I'll pay!" and "Forget it baby!"; the game waits (P.9)
    const Agent* her = mWorld.FindAgent(mProposalBeauty);
    if (!her) return;
    NpcDialog dialog;
    dialog.portraitTexture = ctx.renderer.PortraitTexture(her->id);
    dialog.name = OriginalText(text::kBeautyName);
    dialog.text = Dynasty::ProposalText(*beauty);
    dialog.buttons = {Dynasty::AcceptLabel(*beauty), OriginalText(text::kForgetIt)};
    const int clicked = DrawNpcDialog(HudBoxes(), dialog);
    if (clicked == 0) {
        if (mFamily.money < beauty->price) {
            Say(OriginalText(text::kLowOnCash));   // the original's "low on cash" message
            mWorld.BossSays(speech::kLowOnCash);
            return;
        }
        AcceptProposal();
    } else if (clicked == 1) {
        if (Agent* h = mWorld.FindAgent(mProposalBeauty)) {
            h->stationary = false;
            mWorld.Say(*h, speech::kTurnedDown, true);   // "Are YOU rejecting ME!!" (63)
        }
        mProposalBeauty = 0;
    }
}

void TacticalMode::DrawBeautyHint(GameContext& ctx) {
    // the original's cursor text over a beauty: text 0x689e60 (with your capo selected)
    const Agent* capo = mWorld.FindAgent(CapoId());
    if (!capo || !capo->selected || mProposalBeauty) return;
    int mx = 0, my = 0;
    SDL_GetMouseState(&mx, &my);
    const Agent* a = AgentUnderCursor(ctx, mx, my);
    if (!a) return;
    const Dynasty::Beauty* beauty = mDynasty.BeautyOf(a->id);
    std::string text = beauty ? OriginalText(reborn::text::kMarryMe) : "";
    if (!beauty && ToUpper(a->type->Id()) == "PRIEST" && mDynasty.SpouseId() && !mDynasty.Married()) text = "Get married";
    if (!beauty && mDynasty.IsSpouse(a->id) && mDynasty.Married()) text = "Have a child";
    float x, y;
    if (text.empty() || !ProjectToCanvas(ctx, a->position + Vec3(0, a->type->Height() + 0.6f, 0), x, y)) return;
    const UiFont* font = ctx.ui.Font("impact", 17);
    const float w = ctx.ui.TextWidth(font, text) + 12;
    ctx.ui.Rect(x - w * 0.5f, y - 2, w, 21, {0, 0, 0, 0.6f});
    ctx.ui.TextCentered(font, text, x, y, {1, 0.6f, 0.8f, 1});
}

}  // namespace reborn
