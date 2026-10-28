// modes/tactical_hud.cpp - TacticalMode: the HUD (see tactical_mode.h, tactical_internal.h)
#include "modes/tactical_mode.h"
#include "modes/tactical_internal.h"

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
// ================================================================================================ HUD

void TacticalMode::DrawHud(GameContext& ctx) {
    Ui& ui = ctx.ui;
    DrawHealthBars(ctx);
    if (mDragging && IsDragBox()) DrawSelectionBox(ctx);

    // the original's HUD in the four corners (ui/hud/hud.h)
    HudState state;
    FillHud(ctx, state);
    const HudActions actions = mHud.Draw(ui, state, ctx.hudScale);
    if (PlayerInputEnabled()) HandleHudActions(ctx, actions);

    if (PlayerInputEnabled()) DrawCarPanel(ctx);
    mInfoRect = mDealRect = mHireRect = mShopRect = mProposalRect = Rect{};
    if (mDynastyStarted && mFeatures.dynasty && PlayerInputEnabled()) {
        DrawBeautyHint(ctx);
        DrawProposal(ctx);
    }
    if (ActiveEconomy()) {
        DrawRecruitLabels(ctx);
        DrawMoneyPops(ctx);
        if (PlayerInputEnabled()) {
            DrawHireDialog(ctx);
            DrawWeaponShop(ctx);
        }
        // the dialogs show it all
        if ((mDealBusiness < 0 && mShopBusiness < 0) || !PlayerInputEnabled()) DrawBusinessPanel(ctx);
        if (PlayerInputEnabled()) DrawDealDialog(ctx);
    }

    if (ctx.debugOverlay) {   // F11: Reborn's information line
        const long civilians = std::count_if(mWorld.Agents().begin(), mWorld.Agents().end(), [this](const Agent& a) {
            return a.team == Team::Civilian && !(mEconomy.Ready() && mEconomy.ManagedBy(a.id));
        });
        char info[96];
        std::snprintf(info, sizeof(info), "%ld civilians  -  %zu cars", civilians, mWorld.Cars().size());
        ui.Text(ui.Font("impact", 17), info, 12, 36, {0.85f, 0.85f, 0.85f, 0.9f});
    }
}

// What the original HUD shows of your gang (the boss's portrait, the info line and the phone come from the
// conquest mode, see ConquestMode::FillHud).
void TacticalMode::FillHud(GameContext& ctx, HudState& state) {
    (void)ctx;
    state.time = SDL_GetTicks() * 0.001f;

    // top left: the capo and his men (the original's leader bar), the Dynasty's children after them
    auto status = [](const Agent& a) -> std::string {
        if (a.InVehicle()) return "driving";
        if (a.patrolling) return "patroling";
        return "";
    };
    const Agent* capo = mWorld.FindAgent(CapoId());
    if (!capo || !capo->alive) capo = nullptr;
    for (int id : mPlayerIds) {
        const Agent* a = mWorld.FindAgent(id);
        if (!a || !a->alive || a->removed) continue;
        if (!capo) capo = a;
        if (a != capo) state.crew.push_back({a, status(*a)});
    }
    if (capo) state.capo = {capo, status(*capo)};
    if (mDynastyStarted)
        for (const Dynasty::Child& c : mDynasty.Children())
            if (const Agent* a = mWorld.FindAgent(c.id); a && a->alive && !a->removed &&
                std::none_of(state.crew.begin(), state.crew.end(), [a](const HudMan& m) { return m.agent == a; }))
                state.crew.push_back({a, ""});

    // left column: the family's money and stock
    state.showStock = mFeatures.family;
    state.money = mFamily.money;
    for (int i = 0; i < Family::kAmmoTypes && i < (int)state.ammo.size(); ++i) state.ammo[(size_t)i] = mFamily.ammo[(size_t)i];

    // top right: the goods (no production yet - milestone 7.3b - so the original's four kinds of chapter 1 at 0)
    if (ActiveEconomy())
        for (const char* good : {"q_food", "liquor", "jewellery", "spare_parts"}) state.goods.push_back({good, 0});

    // bottom left: the selected men, the capo first
    for (const Agent& a : mWorld.Agents())
        if (a.selected && a.alive && a.team == Team::Player) state.selected.push_back(&a);
    std::stable_sort(state.selected.begin(), state.selected.end(), [capo](const Agent* x, const Agent* y) {
        return (x == capo) > (y == capo);
    });
    if (!state.selected.empty()) {
        const Agent& first = *state.selected.front();
        state.selectedKills = first.kills;
        if (first.weapon && first.weapon->ammoPool >= 0 && first.weapon->ammoPool < 3) state.activePool = first.weapon->ammoPool;
    }
    state.targetMode = mTargetMode;

    // the middle: the message line
    const float age = mTime - mMessageTime;
    if (age < kMessageSeconds && !mMessage.empty())
        state.messages.push_back({mMessage, std::clamp(kMessageSeconds - age, 0.f, 1.f)});
}

void TacticalMode::HandleHudActions(GameContext& ctx, const HudActions& actions) {
    if (actions.select) {
        if (Agent* a = mWorld.FindAgent(actions.select->id); a && !a->busy) {
            ClearSelection();
            a->selected = true;
            if (actions.focus) ctx.camera.target = a->position;   // double click: look at him
        }
    }
    switch (actions.function) {
    case HudFunction::Medikit: HealSelected(); break;
    case HudFunction::Reload: ReloadSelected(); break;
    case HudFunction::Stand: StopSelected(); break;
    case HudFunction::PrimaryAttack: Say("Primary attack"); break;
    case HudFunction::Target:
        mTargetMode = !mTargetMode;
        if (mTargetMode) Say("Click the target");
        break;
    case HudFunction::None: break;
    }
    if (actions.bossClicked) HudBossClicked();
    if (actions.phoneClicked) HudPhoneClicked();
}

void TacticalMode::ReloadSelected() {
    int reloaded = 0;
    for (Agent& a : mWorld.Agents()) {
        if (!a.selected || !a.alive || !a.Armed() || a.team != Team::Player) continue;
        const WeaponDef& weapon = *a.weapon;
        if (weapon.magazine <= 0 || a.ammo >= weapon.magazine || a.reloading) continue;
        if (mFeatures.recruiting && weapon.NeedsAmmo())   // what is left goes back into the stock first
            mFamily.ammo[std::clamp(weapon.ammoPool, 0, Family::kAmmoTypes - 1)] += a.ammo * weapon.ammoUsage;
        const int rounds = ReloadFromStock(a, weapon);
        if (rounds > 0) {
            a.ammo = rounds;
            a.outOfAmmo = false;
            ++reloaded;
        } else {
            a.outOfAmmo = true;
        }
    }
    if (reloaded > 0) Say(reloaded == 1 ? "Reloaded" : std::to_string(reloaded) + " men reloaded");
}

void TacticalMode::StopSelected() {
    for (Agent& a : mWorld.Agents()) {
        if (!a.selected || !a.alive || a.team != Team::Player || a.InVehicle()) continue;
        a.path.clear();
        a.pathIndex = 0;
        a.targetId = 0;
        a.orderedAttack = false;
        a.patrolling = false;
        a.running = false;
    }
}

void TacticalMode::DrawHealthBars(GameContext& ctx) {
    Ui& ui = ctx.ui;
    for (const Agent& a : mWorld.Agents()) {
        if (!a.alive || a.InVehicle() || a.team == Team::Civilian) continue;
        const bool interesting = a.selected || a.targetId || a.health < a.maxHealth;
        if (!interesting) continue;
        float x, y;
        if (!ProjectToCanvas(ctx, a.position + Vec3(0, a.type->Height() + 0.35f, 0), x, y)) continue;
        const float fraction = std::clamp(a.health / std::max(1.f, a.maxHealth), 0.f, 1.f);
        const float w = 34, h = 4;
        ui.Rect(x - w / 2 - 1, y - 1, w + 2, h + 2, {0, 0, 0, 0.7f});
        const UiColor color = a.team == Team::Enemy ? UiColor{0.9f, 0.2f, 0.15f, 1}
                                                    : UiColor{1.f - fraction, 0.35f + 0.6f * fraction, 0.2f, 1};
        ui.Rect(x - w / 2, y, w * fraction, h, color);
    }
}

void TacticalMode::DrawCarPanel(GameContext& ctx) {
    Ui& ui = ctx.ui;
    const UiFont* font = ui.Font("impact", 19);
    const UiFont* small = ui.Font("impact", 17);

    // selected car (bottom right): who is inside
    for (const Car& car : mWorld.Cars()) {
        if (!car.selected || car.traffic) continue;
        const float x = 714, y = 640 - 22.f * std::max<size_t>(car.passengers.size(), 1);
        ui.Rect(x - 10, y - 6, 310, 22.f * (car.passengers.size() + 1) + 12, {0, 0, 0, 0.55f});
        const char* state = !car.HasDriver() ? "parked - nobody inside"
                            : car.routeIndex < car.route.size() ? "driving" : "waiting";
        ui.Text(font, car.vehicle.type->id, x, y, {1, 0.85f, 0.4f, 1});
        ui.Text(small, state, x + 120, y + 2, {0.85f, 0.85f, 0.85f, 1});
        float row = y + 22;
        for (int id : car.passengers)
            if (const Agent* a = mWorld.FindAgent(id)) {
                ui.Text(small, "  " + a->name, x, row, {0.85f, 0.85f, 0.85f, 1});
                row += 22;
            }
        break;
    }
}

void TacticalMode::DrawSelectionBox(GameContext& ctx) {
    float ax, ay, bx, by;
    WindowToCanvas(ctx, std::min(mDragStartX, mDragEndX), std::min(mDragStartY, mDragEndY), ax, ay);
    WindowToCanvas(ctx, std::max(mDragStartX, mDragEndX), std::max(mDragStartY, mDragEndY), bx, by);
    const UiColor fill{0.3f, 1.f, 0.3f, 0.12f}, edge{0.4f, 1, 0.4f, 0.9f};
    Ui& ui = ctx.ui;
    ui.Rect(ax, ay, bx - ax, by - ay, fill);
    ui.Rect(ax, ay, bx - ax, 1.5f, edge);
    ui.Rect(ax, by, bx - ax, 1.5f, edge);
    ui.Rect(ax, ay, 1.5f, by - ay, edge);
    ui.Rect(bx, ay, 1.5f, by - ay, edge);
}

}  // namespace reborn
