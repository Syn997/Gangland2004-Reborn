// modes/tactical_dynasty.cpp - TacticalMode: the Dynasty glue (game/dynasty.h) (see tactical_mode.h, tactical_internal.h)
#include "modes/tactical_mode.h"
#include "modes/tactical_internal.h"

#include "core/localization.h"
#include "core/original_text.h"

#include "audio/audio.h"
#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/character_library.h"
#include "game/level.h"
#include "game/profiles.h"
#include "game/save_game.h"
#include "game/scenario.h"
#include "game/weapons.h"
#include "modes/view_helpers.h"
#include "render/camera.h"
#include "render/lighting.h"
#include "render/renderer.h"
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
    if (!beauty && !priest && !wife) return false;
    if (!capo) {
        Say("Only your capo can do that - select him");
        return true;
    }
    if (beauty) {
        ApproachBeauty(*capo, *clicked, run);
        return true;
    }
    const std::string why = priest ? mDynasty.StartWedding(clicked->id, DynastyView()) : mDynasty.StartChild(DynastyView());
    Say(!why.empty() ? why : priest ? "To the priest!" : "Home to the safehouse...");
    mMarker = clicked->position;
    mMarkerTime = mTime;
    mMarkerTint = Vec3(1.f, 0.5f, 0.75f);
    return true;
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
    (void)ctx;
    if (mPendingBeauty) {
        Agent* her = mWorld.FindAgent(mPendingBeauty);
        Agent* capo = mWorld.FindAgent(CapoId());
        if (!her || !her->alive || !capo || !capo->alive || !mDynasty.BeautyOf(her->id)) {
            mPendingBeauty = 0;
        } else if (DistanceXZ(capo->position, her->position) < Dynasty::kTalkDistance - 1.f) {
            capo->path.clear();
            capo->pathIndex = 0;
            capo->yaw = std::atan2(-(her->position.x - capo->position.x), -(her->position.z - capo->position.z));
            mProposalBeauty = mPendingBeauty;
            mProposalOpenedAt = mWorldTime;
            mPendingBeauty = 0;
        } else if (!capo->IsMoving()) {
            mWorld.MoveTo(*capo, her->position, false);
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
    const std::string why = mDynasty.Engage(mProposalBeauty, DynastyView());
    if (!why.empty()) {
        Say(why);
        if (why != "Not enough money.") mProposalBeauty = 0;
        return;
    }
    mProposalBeauty = 0;
}

void TacticalMode::DrawProposal(GameContext& ctx) {
    const Dynasty::Beauty* beauty = mProposalBeauty ? mDynasty.BeautyOf(mProposalBeauty) : nullptr;
    if (!beauty) return;
    Ui& ui = ctx.ui;
    // the original's proposal (FUN_00492620): text 0x689e50, her wish and price, two answers
    const float w = 560, h = 250, x = (Ui::kCanvasWidth - w) * 0.5f, y = Ui::kCanvasHeight - h - 60;
    mProposalRect = {x, y, w, h};
    ui.Panel(x, y, w, h, OriginalText(text::kBeautyName));
    ui.TextBox(ui.Font(GetFontTable().Get("NPCDialog", "Texts")), Dynasty::ProposalText(*beauty), x + 20, y + 46, w - 40,
               {0.95f, 0.93f, 0.9f, 1}, 0.9f);
    const bool poor = mFamily.money < beauty->price;
    if (poor) ui.Text(ui.Font("impact", 17), "Not enough money.", x + 20, y + h - 82, {1, 0.45f, 0.35f, 1});
    if (ui.Button(Dynasty::AcceptLabel(*beauty), x + 30, y + h - 56, 220, 40, !poor)) {
        AcceptProposal();
        return;
    }
    if (ui.Button(OriginalText(text::kForgetIt), x + w - 250, y + h - 56, 220, 40)) {
        if (Agent* her = mWorld.FindAgent(mProposalBeauty)) her->stationary = false;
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
