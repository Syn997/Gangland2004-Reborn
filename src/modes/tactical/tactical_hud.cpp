// SPDX-License-Identifier: GPL-3.0-or-later
// modes/tactical/tactical_hud.cpp - TacticalMode: the HUD (see tactical_mode.h, tactical_internal.h)
#include "modes/tactical/tactical_mode.h"
#include "modes/tactical/tactical_internal.h"

#include "audio/audio.h"
#include "core/ini_file.h"
#include "core/keys.h"
#include "core/localization.h"
#include "core/log.h"
#include "core/original_text.h"
#include "core/strings.h"
#include "game/characters/character_levels.h"
#include "game/characters/character_library.h"
#include "game/families/leaders.h"
#include "game/economy/goods.h"
#include "game/city/level.h"
#include "game/navigation/nav_grid.h"
#include "game/campaign/profiles.h"
#include "game/campaign/save_game.h"
#include "game/campaign/scenario.h"
#include "game/characters/weapons.h"
#include "modes/view_helpers.h"
#include "render/scene/camera.h"
#include "render/scene/lighting.h"
#include "render/renderer.h"
#include "ui/ui.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace reborn {

using namespace tactical;
// ================================================================================================ HUD

std::string TacticalMode::CursorAction(GameContext& ctx, int windowX, int windowY) {
    Agent* agent = AgentUnderCursor(ctx, windowX, windowY);
    mWorld.SetHighlighted(agent ? agent->id : 0);
    bool anyUnit = false, capo = false;
    for (const Agent& a : mWorld.Agents())
        if (a.selected && a.team == Team::Player && a.alive && !a.busy) {
            anyUnit = true;
            capo = capo || a.id == CapoId();
        }
    if (!anyUnit) return "";
    if (mTargetMode || mContractMode) return "attack";
    if (agent && (KeyHeld(KeyAction::ForceAttack) || (SDL_GetModState() & KMOD_ALT)) && Attackable(*agent, true)) return "attack";
    // the same order as GiveOrder
    if (agent) {
        if (mDynastyStarted && mFeatures.dynasty && capo) {
            if (mDynasty.BeautyOf(agent->id)) return "marry";
            if (ToUpper(agent->type->Id()) == "PRIEST" && !mDynasty.Married() && mDynasty.SpouseId() != 0) return "bless";
            if (mDynasty.IsSpouse(agent->id) && mDynasty.Married()) return "mate";
        }
        Economy* economy = ActiveEconomy();
        if (economy && mFeatures.recruiting && economy->HiringAt(agent->id, kPlayerFamily)) return "hire";
        if (std::string special = SpecialCursor(agent, agent->position); !special.empty()) return special;
        if (HostileToYou(*agent)) return "attack";
        if (economy && economy->ManagedBy(agent->id)) return "talk";
        if (TalkableChief(*agent) >= 0) return "talk";
        if (TalksTo(*agent)) return "talk";
        return "";
    }
    Vec3 ground;
    if (PickAt(ctx, windowX, windowY, ground)) {
        if (std::string bomb = BombCursor(ground, KeyHeld(KeyAction::ForceAttack)); !bomb.empty()) return bomb;
        if (std::string special = SpecialCursor(nullptr, ground); !special.empty()) return special;
        if (const Car* car = mWorld.CarAt(ground)) return car->traffic || car->npcDriver ? "steal_car" : "entervehicle";
    }
    return "";
}

void TacticalMode::DrawCursorAction(GameContext& ctx) {
    int mx = 0, my = 0;
    SDL_GetMouseState(&mx, &my);
    if (ctx.automatedTest) {   // --mouse: the test's cursor (the window is hidden)
        mx = (int)ctx.ui.ToPixelX(ctx.ui.MouseX());
        my = (int)ctx.ui.ToPixelY(ctx.ui.MouseY());
    }
    if (!PlayerInputEnabled() || mHud.Layout().Contains(mx, my)) {
        mWorld.SetHighlighted(0);
        return;
    }
    const std::string action = CursorAction(ctx, mx, my);
    // T.8: who the mouse points at - his type, weapon and health
    if (const Agent* hovered = mWorld.FindAgent(mWorld.Highlighted()); hovered && !OverEconomyPanel(ctx, mx, my)) DrawAgentTooltip(ctx, *hovered);
    if (action.empty()) return;
    // like the original's cursor (gangland.exe 0x466910): a 32 x 32 icon at (3, 3) under the 32 x 32 arrow
    Ui& ui = ctx.ui;
    if (const UiImage* icon = ui.Image("data/user_interface/targeticons/" + action + ".png"))
        ui.Draw(icon, ui.MouseX() + 3, ui.MouseY() + 3, 32, 32);
}

void TacticalMode::DrawHud(GameContext& ctx) {
    Ui& ui = ctx.ui;
    if (mCityMapOpen && !PlayerInputEnabled()) mCityMapOpen = false;   // a cut scene or a dialog of the script
    if (!PlayerInputEnabled()) mRoster = RosterPage::Closed;
    if (mCityMapOpen) {   // T.1: the map covers the screen, the HUD under it is not drawn (its buttons not pressed)
        DrawCityMap(ctx);
        return;
    }
    if (mRoster != RosterPage::Closed) {   // T.3: the roster and the empire, like the map
        DrawRoster(ctx);
        return;
    }
    DrawHealthBars(ctx);
    if (!ctx.menuOpen) DrawSpeechTexts(ctx);
    if (ctx.damageNumbers) DrawDamageNumbers(ctx);
    if (mDragging && IsDragBox()) DrawSelectionBox(ctx);

    // the original's HUD in the four corners (hud/hud.h)
    HudState state;
    FillHud(ctx, state);
    const HudActions actions = mHud.Draw(ui, state, ctx.hudScale);
    if (PlayerInputEnabled()) HandleHudActions(ctx, actions);
    if (PlayerInputEnabled()) DrawTimeBar(ctx);   // T.3 / T.4: under the minimap

    mInfoRect = mDealRect = mHireRect = mShopRect = mProposalRect = mCharInfoRect = mAlertRect = Rect{};
    if (PlayerInputEnabled() && mAlertListOpen) DrawAlertHistory(ctx);   // T.8
    if (PlayerInputEnabled()) DrawCharacterInfo(ctx);
    DrawChiefDialog(ctx);
    if (mDynastyStarted && mFeatures.dynasty && PlayerInputEnabled()) {
        DrawBeautyHint(ctx);
        DrawProposal(ctx);
    }
    if (ActiveEconomy()) {
        DrawRecruitLabels(ctx);
        DrawMoneyPops(ctx);
        if (PlayerInputEnabled()) {
            DrawHireDialog(ctx);
            DrawFavorDialog(ctx);
            DrawWeaponShop(ctx);
        }
        // the dialogs show it all
        if ((mDealBusiness < 0 && mShopBusiness < 0) || !PlayerInputEnabled()) DrawBusinessPanel(ctx);
        if (PlayerInputEnabled()) DrawDealDialog(ctx);
    }

    DrawCursorAction(ctx);

    if (ctx.debugOverlay) {   // F11: Reborn's information line
        const long civilians = (long)std::count_if(mWorld.Agents().begin(), mWorld.Agents().end(), [this](const Agent& a) {
            return a.team == Team::Civilian && !(mEconomy.Ready() && mEconomy.ManagedBy(a.id));
        });
        char info[96];
        std::snprintf(info, sizeof(info), "%ld civilians  -  %zu cars", civilians, mWorld.Cars().size());
        ui.Text(ui.Font("impact", 17), info, 12, 36, {0.85f, 0.85f, 0.85f, 0.9f});
    }
}

// What the original HUD shows of your gang (the boss's portrait, the info line and the phone come from the
// conquest mode, see ConquestMode::FillHud).
const Agent* TacticalMode::HudCapo() {
    const Agent* capo = mWorld.FindAgent(CapoId());
    if (capo && capo->alive && !capo->removed) return capo;
    for (int id : mPlayerIds)
        if (const Agent* a = mWorld.FindAgent(id); a && a->alive && !a->removed) return a;
    return nullptr;
}

const Agent* TacticalMode::FirstSelected() {
    const Agent* capo = HudCapo();
    if (capo && capo->selected) return capo;
    for (const Agent& a : mWorld.Agents())
        if (a.selected && a.alive && a.team == Team::Player) return &a;
    return nullptr;
}

void TacticalMode::FillHud(GameContext& ctx, HudState& state) {
    state.time = SDL_GetTicks() * 0.001f;

    // top left: the capo and his men (the original's leader bar), the Dynasty's children after them
    auto status = [](const Agent& a) -> std::string {
        if (a.InVehicle()) return "driving";
        if (a.patrolling) return "patroling";
        return "";
    };
    const Agent* capo = HudCapo();
    for (int i = 0; i < leaders::kShownCaposottos; ++i)   // the leaders under him (game/families/leaders.h)
        if (const Agent* a = mWorld.FindAgent(mFamily.caposottos[(size_t)i]); a && a->alive && !a->removed && a != capo) {
            state.caposottos.push_back({a, status(*a)});
            state.caposottoPortraits.push_back(ctx.renderer.PortraitTexture(a->id));
        }
    for (int id : mPlayerIds) {
        const Agent* a = mWorld.FindAgent(id);
        if (!a || !a->alive || a->removed || a == capo) continue;
        if (std::any_of(state.caposottos.begin(), state.caposottos.end(), [a](const HudMan& m) { return m.agent == a; }))
            continue;
        state.crew.push_back({a, status(*a)});
    }
    if (capo) {
        state.capo = {capo, status(*capo)};
        state.capoPortrait = ctx.renderer.PortraitTexture(capo->id);
        // campaign review 2.9: in a car the original shows its other seats first in his men's grid
        if (const Car* car = capo->InVehicle() ? mWorld.FindCar(capo->vehicleId) : nullptr) {
            state.capoInCar = true;
            for (int id : car->passengers)
                if (const Agent* a = mWorld.FindAgent(id); a && a != capo) state.capoCarSeats.push_back(a);
            while ((int)state.capoCarSeats.size() < car->seats - 1) state.capoCarSeats.push_back(nullptr);
        }
    }
    if (mDynastyStarted)
        for (const Dynasty::Child& c : mDynasty.Children())
            if (const Agent* a = mWorld.FindAgent(c.id); a && a->alive && !a->removed &&
                std::none_of(state.crew.begin(), state.crew.end(), [a](const HudMan& m) { return m.agent == a; }))
                state.crew.push_back({a, ""});

    // left column: the family's money and stock
    state.showStock = mFeatures.family;
    state.money = mFamily.money;
    for (int i = 0; i < Family::kAmmoTypes && i < (int)state.ammo.size(); ++i) state.ammo[(size_t)i] = mFamily.ammo[(size_t)i];
    state.activePool = mFamily.bulletPool;   // the family's bullets are marked (Q.10, X / a click on the row)

    // top right: the minimap and the goods the map's businesses make (0x476700; [Logic] NoStoreManagers hides them)
    if (mMinimapVisible) state.minimapTexture = mMinimap.Texture();
    if (Economy* economy = ActiveEconomy(); economy && ctx.level.Info().GetInt("logic", "nostoremanagers", 0) == 0)
        for (int type : economy->AvailableGoods())
            state.goods.push_back({goods::Icon(type), mFamily.goods[(size_t)type], OriginalText(goods::TooltipText(type))});

    // bottom left: the selected men, the capo first
    for (const Agent& a : mWorld.Agents())
        if (a.selected && a.alive && a.team == Team::Player) state.selected.push_back(&a);
    std::stable_sort(state.selected.begin(), state.selected.end(), [capo](const Agent* x, const Agent* y) {
        return (x == capo) > (y == capo);
    });
    if (!state.selected.empty()) {
        const Agent& first = *state.selected.front();
        state.selectedPortrait = ctx.renderer.PortraitTexture(first.id);
        state.selectedKills = first.kills;
    }
    state.targetMode = mTargetMode;
    int selected = 0, sitting = 0, armed = 0, secondary = 0, holding = 0;
    for (const Agent& a : mWorld.Agents())
        if (a.selected && a.alive && a.team == Team::Player) {
            ++selected;
            sitting += a.sitting;
            holding += a.holdFire;
            if (World::SecondaryWeapon(a.type)) {
                ++armed;
                secondary += a.secondary;
            }
        }
    state.crouching = sitting == 0 ? HudMix::None : sitting == selected ? HudMix::All : HudMix::Some;
    state.secondary = secondary == 0 ? HudMix::None : secondary == armed ? HudMix::All : HudMix::Some;
    state.holdFire = holding == 0 ? HudMix::None : holding == selected ? HudMix::All : HudMix::Some;
    state.anySecondary = armed > 0;
    // a car of yours selected (no man): the original's car bar - get out, and who is inside
    if (state.selected.empty())
        for (Car& car : mWorld.Cars()) {
            if (!car.selected || car.traffic) continue;
            state.car = true;
            for (int id : car.passengers)
                if (const Agent* a = mWorld.FindAgent(id)) state.carPassengers.push_back(a);
            state.carTooltip = TrF("[%1] Get out", {KeyName(BoundKey(KeyAction::Secondary))});
            break;
        }
    // (Reborn) the men without a 32 x 32 icon (the heroes) show their live portrait in the small boxes
    auto portraitFor = [&](const Agent* a) {
        if (a && Hud::CharacterIcon(a->type).empty())
            if (const unsigned texture = ctx.renderer.PortraitTexture(a->id)) state.iconPortraits.push_back({a->id, texture});
    };
    for (const Agent* a : state.capoCarSeats) portraitFor(a);
    for (const Agent* a : state.carPassengers) portraitFor(a);
    for (const HudMan& man : state.crew) portraitFor(man.agent);
    // T.8: the first selected man's stance and medikit; the police's wanted level; the alert history's button
    if (!state.selected.empty()) {
        state.stance = (int)state.selected.front()->stance;
        state.autoMedikit = state.selected.front()->autoMedikit;
    }
    state.stanceKey = KeyName(BoundKey(KeyAction::Stance));
    if (mFeatures.family) {
        state.wanted = mWorld.Wanted(kPlayerFamily);
        const int level = (int)std::lround(state.wanted);
        state.wantedTooltip = TrF("Police: your family is wanted %1 of 999 - at each look a cop near your men goes after them "
                                  "with %2 % (it falls by 1 a second)",
                                  {std::to_string(level), std::to_string((int)std::lround(state.wanted * 0.05f))});
        std::string rivals;   // the other families' levels (the police keeps one per family)
        std::vector<std::pair<int, float>> byFamily(mWorld.WantedLevels().begin(), mWorld.WantedLevels().end());
        std::sort(byFamily.begin(), byFamily.end());
        for (const auto& [family, wanted] : byFamily)
            if (family != kPlayerFamily && family >= 0 && wanted >= 1.f) {
                const std::string name = mEconomy.Ready() ? mEconomy.FamilyName(family) : std::string();
                rivals += (rivals.empty() ? "" : ", ") + (name.empty() ? TrF("family %1", {std::to_string(family)}) : name) + " " +
                          std::to_string((int)std::lround(wanted));
            }
        if (!rivals.empty()) state.wantedTooltip += "  -  " + TrF("Others: %1", {rivals});
    }
    state.alerts = (int)mAlertLog.size();
    state.alertNew = !mAlertLog.empty() && mWorldTime - mAlertLog.front().at < 4.f;
    state.alertListOpen = mAlertListOpen;
    state.alertKey = KeyName(BoundKey(KeyAction::AlertHistory));

    // the middle: the message line
    const float age = mTime - mMessageTime;
    if (age < kMessageSeconds && !mMessage.empty())
        state.messages.push_back({mMessage, std::clamp(kMessageSeconds - age, 0.f, 1.f)});
}

void TacticalMode::DrawCharacterInfo(GameContext& ctx) {
    // Milestone P.6: the original's character window (0x455670, stats/top / middle / bottom_window.png, 600 wide):
    // Health, XP and XP To Next Level, then COMBAT, LEADERSHIP and BUSINESS LEVEL with six bars each and the level's
    // description (0x457fb0). Leadership and business only for the heroes, who have those tables (game/families/leaders.h).
    const Agent* a = mCharInfoAgent ? mWorld.FindAgent(mCharInfoAgent) : nullptr;
    if (!a || !a->alive || a->removed) {
        mCharInfoAgent = 0;
        return;
    }
    Ui& ui = ctx.ui;
    const std::string stats = "data/user_interface/stats/";
    const bool hero = leaders::KindOf(a->type) == leaders::Kind::Hero || leaders::HeroThreshold(a->type, 0, 0) >= 0;
    // in the original's pixels at its size next to the HUD (layout box "CharInfo", 600 x 340; 220 high for a man with
    // the combat level only)
    const HudBox& layoutBox = HudBoxes().Box("CharInfo");
    const HudBox sized = layoutBox.Moved(0, hero ? 0.f : 60.f).Sized(layoutBox.w, hero ? layoutBox.h : 220.f);
    const HudLayout::CanvasRect box = HudBoxes().ToCanvas(sized);
    HudBoxes().Claim(sized);
    const float k = box.w / 600.f;   // canvas units per pixel of the original
    const float x = box.x, y = box.y, w = box.w, h = box.h;
    auto X = [&](float v) { return x + v * k; };
    auto Y = [&](float v) { return y + v * k; };
    mCharInfoRect = {x, y, w, h};
    const float u = 600.f / 1024.f;
    ui.Draw(ui.Image(stats + "top_window.png"), x, y, w, 40 * k, {}, 0, 0, u, 40.f / 64.f);
    ui.Draw(ui.Image(stats + "middle_window.png"), x, y + 40 * k, w, h - 80 * k, {}, 0, 0, u, 1);
    ui.Draw(ui.Image(stats + "bottom_window.png"), x, y + h - 40 * k, w, 40 * k, {}, 0, 0, u, 40.f / 64.f);
    // campaign review 2.8, laid out as the original's screenshot (key G, 1600 x 1200): the man's name centred at the
    // top, health and experience in a dark strip, then a dark box per level with its six bars and the level's
    // description under them. Labels cyan (0, 210, 255), values and level titles cream (230, 235, 200), the
    // descriptions orange (255, 150, 0); a reached bar has a cyan frame and fills cyan, the others a grey frame.
    const UiFont* title = ui.Font("impact", 24);
    const UiFont* font = ui.Font("impact", 17);
    const UiColor cyan{0, 210.f / 255.f, 1, 1}, cream{230.f / 255.f, 235.f / 255.f, 200.f / 255.f, 1};
    const UiColor orange{1, 150.f / 255.f, 0, 1}, grey{100.f / 255.f, 100.f / 255.f, 100.f / 255.f, 1};
    const UiColor dark{7.f / 255.f, 17.f / 255.f, 19.f / 255.f, 0.85f}, boxEdge{54.f / 255.f, 67.f / 255.f, 69.f / 255.f, 1};
    // (the original's letters are about 1.3 times as wide as Impact 17's; its level titles 1.2, its descriptions 1.17 times)
    const float big = 1.3f * k, small = 1.17f * k;
    ui.TextCentered(title, a->name, x + w * 0.5f, Y(14), cream, big);
    // close (profileclosewindow2.png)
    const float cx = X(566), cy = Y(20);
    const bool closeHover = ui.Pressable(cx - 4 * k, cy - 4 * k, 24 * k, 24 * k);
    ui.Draw(ui.Image("data/user_interface/preplay/profileview/profileclosewindow2.png"), cx, cy, 16 * k, 16 * k,
            closeHover ? UiColor{1, 1, 1, 1} : UiColor{0.8f, 0.8f, 0.8f, 1});
    if (closeHover && ui.Clicked()) mCharInfoAgent = 0;

    auto frame = [&](float bx, float by, float bw, float bh, UiColor edge) {   // original pixels
        ui.Rect(X(bx), Y(by), bw * k, k, edge);
        ui.Rect(X(bx), Y(by + bh - 1), bw * k, k, edge);
        ui.Rect(X(bx), Y(by), k, bh * k, edge);
        ui.Rect(X(bx + bw - 1), Y(by), k, bh * k, edge);
    };
    auto pair = [&](uint32_t label, const std::string& value, float px, float py) {
        const std::string text = OriginalText(label);
        ui.Text(font, text, X(px), Y(py - 3), cyan, big);
        ui.Text(font, value, X(px) + ui.TextWidth(font, text, big) + 10 * k, Y(py - 3), cream, big);
    };
    const float inner = 518;
    ui.Rect(X(38), Y(54), inner * k, 60 * k, dark);
    pair(text::kHealthLabel, OriginalFormat(text::kValueOfTotal, {std::to_string((int)std::ceil(a->health)), std::to_string((int)a->maxHealth)}),
         48, 60);
    int done = 0, needed = 0;
    levels::Progress(*a, done, needed);
    const int next = needed > 0 ? a->xp - done + needed : a->xp;   // the experience the next level needs
    pair(text::kXpLabel, OriginalFormat(text::kValueOfTotal, {std::to_string(a->xp), std::to_string(next)}), 48, 89);
    pair(text::kXpToNext, std::to_string(next), 288, 89);

    // a level: its box, the title, six bars (64 px apart, 62 x 9; full when passed, the next one filling up) and the
    // level's description
    auto row = [&](uint32_t label, float py, int bars, int passed, float progress, const std::string& description) {
        ui.Rect(X(38), Y(py), inner * k, 50 * k, dark);
        frame(38, py, inner, 50, boxEdge);
        ui.Text(font, OriginalText(label), X(46), Y(py + 6), cream, 1.2f * k);
        for (int i = 0; i < bars; ++i) {
            const float bx = 168 + (float)i * 64, by = py + 10;
            const float fill = i < passed ? 1.f : i == passed ? std::clamp(progress, 0.f, 1.f) : 0.f;
            ui.Rect(X(bx), Y(by), 62 * k, 9 * k, {0, 0, 0, 1});
            if (fill > 0) {
                ui.Rect(X(bx + 1), Y(by + 1), 60 * fill * k, 7 * k, {0, 154.f / 255.f, 187.f / 255.f, 1});
                ui.Rect(X(bx + 1), Y(by + 3), 60 * fill * k, 2 * k, cyan);
            }
            frame(bx, by, 62, 9, i < passed || (i == passed && fill > 0) ? cyan : grey);
        }
        ui.Text(font, description, X(176), Y(py + 28), orange, small);
    };
    if (hero) {
        static const uint32_t kLabels[3] = {text::kCombatLevelTitle, text::kLeadershipLevelTitle, text::kBusinessLevelTitle};
        for (int track = 0; track < 3; ++track) {
            const int passed = leaders::HeroLevel(*a, track);
            const int from = passed > 0 ? leaders::HeroThreshold(a->type, track, passed - 1) : 0;
            const int to = passed < 6 ? leaders::HeroThreshold(a->type, track, passed) : from;
            const float progress = to > from ? (float)(a->xp - from) / (float)(to - from) : 0.f;
            // the original's description of the level reached (0x4569ae: lists of 6 / 7 / 7 texts)
            const uint32_t described = track == 0   ? text::kCombatLevelText[std::clamp(passed, 0, 5)]
                                       : track == 1 ? text::kLeadershipLevelText[std::clamp(passed, 0, 6)]
                                                    : text::kBusinessLevelText[std::clamp(passed, 0, 6)];
            row(kLabels[track], 138 + 61.f * (float)track, 6, passed, progress, OriginalText(described));
        }
    } else {
        row(text::kCombatLevelTitle, 138, std::max(1, levels::LevelCount(a->type) - 1), a->level,
            needed > 0 ? (float)done / (float)needed : 0.f, OriginalText(text::kCombatLevelText[std::clamp(a->level, 0, 5)]));
    }
}

void TacticalMode::HandleHudActions(GameContext& ctx, const HudActions& actions) {
    if (actions.infoClicked) {   // the bars under the portrait: his info window, a second click closes it
        const Agent* first = nullptr;
        for (const Agent& a : mWorld.Agents())
            if (a.selected && a.alive && a.team == Team::Player && (!first || a.id == CapoId())) first = &a;
        mCharInfoAgent = first && first->id != mCharInfoAgent ? first->id : 0;
    }
    if (actions.select) {
        if (Agent* a = mWorld.FindAgent(actions.select->id); a && !a->busy) {
            ClearSelection();
            a->selected = true;
            if (actions.focus) ctx.camera.LookAtMan(a->position);   // double click: look at him
        }
    }
    switch (actions.function) {
    case HudFunction::Medikit: HealSelected(); break;
    case HudFunction::Reload: ReloadSelected(); break;
    case HudFunction::Crouch: CrouchSelected(); break;
    case HudFunction::PrimaryAttack: SecondarySelected(); break;
    case HudFunction::HoldFire: HoldFireSelected(); break;
    case HudFunction::Target:
        mTargetMode = !mTargetMode;
        if (mTargetMode) Say("Click the target");
        break;
    case HudFunction::None: break;
    }
    if (actions.minimapClicked) {   // the camera looks there
        Vec3 there;
        if (mMinimap.ToWorld(actions.minimapU, actions.minimapV, there)) {
            ctx.camera.LookAtMan(there);
        }
    }
    if (actions.stanceClicked) StanceSelected();             // T.8
    if (actions.autoMedikitClicked) AutoMedikitSelected();
    if (actions.alertsClicked) ToggleAlertList();
    if (actions.carLeaveClicked && CarWithPassengersSelected()) UnloadSelectedCars();   // the car bar's get-out button
    if (actions.bossClicked) HudBossClicked();
    if (actions.phoneClicked) HudPhoneClicked();
    if (actions.bulletPoolClicked >= 0) SetBulletPool(actions.bulletPoolClicked, false);
}

bool TacticalMode::Seen(const Vec3& position) const {
    return !mFogOfWar || !mMinimap.HasMap() || mMinimap.Explored(position) > 0.3f;
}

// The original's minimap (hud/minimap.h): the walk grid as the city map, the fog of war lifted around your men,
// people as dots, the camera's view, and what the mode marks.
void TacticalMode::UpdateMinimap(GameContext& ctx) {
    if (!mMinimapVisible) return;
    const NavGrid& nav = mWorld.Nav();
    if (mMinimapDirty || !mMinimap.HasMap()) {
        mMinimapDirty = false;
        std::vector<uint8_t> shades((size_t)nav.CellsX() * nav.CellsZ(), 0);
        const int perTile = (int)std::lround(kTileSize / NavGrid::kCellSize);
        for (int z = 0; z < nav.CellsZ(); ++z)
            for (int x = 0; x < nav.CellsX(); ++x)
                if (nav.Walkable(x, z))   // pavements light, roads a little darker
                    shades[(size_t)z * nav.CellsX() + x] = nav.Road(x / perTile, z / perTile) ? 190 : 235;
        // buildings are black blocks, open or not (the original shows no rooms)
        for (const LevelBuilding& b : ctx.level.Buildings()) {
            const float halfX = b.tilesX * kTileSize * 0.5f, halfZ = b.tilesZ * kTileSize * 0.5f;
            const int x0 = std::max(0, (int)((b.centre.x - halfX) / NavGrid::kCellSize));
            const int x1 = std::min(nav.CellsX(), (int)((b.centre.x + halfX) / NavGrid::kCellSize));
            const int z0 = std::max(0, (int)((b.centre.z - halfZ) / NavGrid::kCellSize));
            const int z1 = std::min(nav.CellsZ(), (int)((b.centre.z + halfZ) / NavGrid::kCellSize));
            for (int z = z0; z < z1; ++z)
                for (int x = x0; x < x1; ++x) shades[(size_t)z * nav.CellsX() + x] = 0;
        }
        mCityMap.SetCity(nav.CellsX(), nav.CellsZ(), NavGrid::kCellSize, shades);   // T.1: the same city, whole
        mMinimap.SetMap(nav.CellsX(), nav.CellsZ(), NavGrid::kCellSize, std::move(shades));
        if (!mRestoredFog.empty()) {   // a saved game: what was explored before
            mMinimap.LoadFog(mRestoredFog);
            mRestoredFog.clear();
        }
    }
    std::vector<Minimap::Dot> dots;
    std::vector<const Agent*> gang;
    for (const Agent& a : mWorld.Agents()) {
        if (!a.alive || a.removed || a.team != Team::Player) continue;
        mMinimap.Reveal(a.position, kMinimapReveal);   // in a car too: it carries him along
        if (!a.InVehicle()) gang.push_back(&a);
    }
    // civilians your businessmen bribed are your eyes (0x490860): the map around them, enemies near them
    std::vector<const Agent*> eyes;
    for (const Agent& a : mWorld.Agents())
        if (a.alive && !a.removed && a.bribedBy == kPlayerFamily) {
            mMinimap.Reveal(a.position, kBribedReveal);
            eyes.push_back(&a);
        }
    // the city itself: black where your men have never been (only with men of yours in it)
    const bool fog = mFogOfWar && std::any_of(mWorld.Agents().begin(), mWorld.Agents().end(),
                                              [](const Agent& a) { return a.alive && a.team == Team::Player; });
    ctx.renderer.SetExploration(fog ? &mMinimap.FogCells() : nullptr, mMinimap.FogWidth(), mMinimap.FogHeight(),
                                Minimap::kFogCell, mMinimap.FogVersion());
    // the picture itself 20 times a second (it costs more than everything else of the HUD)
    if (mTime - mMinimapComposedAt < 0.05f && mTime >= mMinimapComposedAt) return;
    mMinimapComposedAt = mTime;
    UpdateMinimapBusinesses(ctx);
    for (const Agent& a : mWorld.Agents()) {
        if (!a.alive || a.removed || a.InVehicle() || a.team == Team::Player) continue;
        if (mMinimap.Explored(a.position) < 0.5f) continue;
        if (!a.type->Stats().visibleInMinimap) continue;   // ninjas (VisibleInMinimap = 0, 0x463b8d)
        if (a.hidden) continue;                             // hidden (stealth)
        const bool enemy = !a.Muscle() && HostileToYou(a);
        if (enemy && mSeeEverything) {   // the SANDBOX's rule: every rival, in his family's colour
            uint8_t r = 230, g = 30, b = 30;
            if (a.team == Team::Enemy) Minimap::PlayerColour(std::max(0, a.family), r, g, b);
            dots.push_back({a.position, r, g, b, 2.2f});
        } else if (!enemy && a.team == Team::Enemy) {   // an allied family's men
            dots.push_back({a.position, 150, 225, 150, 1.8f});
        } else if (enemy) {   // only near your men
            const auto closeBy = [&a](const Agent* g) { return DistanceXZ(g->position, a.position) < kMinimapEnemySight; };
            const bool seen = std::any_of(gang.begin(), gang.end(), closeBy) || std::any_of(eyes.begin(), eyes.end(), closeBy);
            if (seen) dots.push_back({a.position, 230, 30, 30, 2.2f});
        } else {   // everybody else: small white dots, as in the original
            dots.push_back({a.position, 235, 235, 235, 1.1f});
        }
    }
    for (const Agent* a : gang) dots.push_back({a->position, 40, 225, 40, a->selected ? 3.f : 2.5f});
    for (const Car& car : mWorld.Cars())
        if (!car.traffic && mMinimap.Explored(car.vehicle.position) >= 0.5f) dots.push_back({car.vehicle.position, 40, 225, 40, 3.f});

    // what the screen shows: the window corners on the ground
    std::array<Vec3, 4> view;
    int w = 0, h = 0;
    SDL_GetWindowSize(ctx.window, &w, &h);
    const int corners[4][2] = {{0, 0}, {w, 0}, {w, h}, {0, h}};
    bool viewOk = w > 0 && h > 0;
    for (int i = 0; i < 4 && viewOk; ++i) viewOk = PickGround(ctx, corners[i][0], corners[i][1], view[(size_t)i]);

    std::vector<Minimap::Marker> markers;
    AppendMinimapMarkers(ctx, markers);
    mMinimap.Compose(ctx.camera.target, ctx.camera.yaw, dots, markers, viewOk ? &view : nullptr, SDL_GetTicks() * 0.001f);
}

// Minimap::UpdateBuildings (0x462e50): every business (front and back as one) has an outline - your own and the ones you
// extort always in your colour, a rival's in his while you see one of the two corners at its front (0x5115f0: your men
// or an ally's), else grey. An extorted one is dashed, in the colour of the family that extorts it.
void TacticalMode::UpdateMinimapBusinesses(GameContext& ctx) {
    std::vector<Minimap::Outline> outlines;
    if (const Economy* economy = ActiveEconomy()) {
        std::vector<std::pair<Vec3, float>> eyes;   // where, and how far he sees
        for (const Agent& a : mWorld.Agents()) {
            if (!a.alive || a.removed) continue;
            if (a.bribedBy == kPlayerFamily) eyes.push_back({a.position, kBribedReveal});
            else if (a.team == Team::Player || (a.team == Team::Enemy && !HostileToYou(a))) eyes.push_back({a.position, kMinimapReveal});
        }
        const std::vector<LevelBuilding>& buildings = ctx.level.Buildings();
        for (const Business& b : economy->Businesses()) {
            if (b.front < 0 || b.front >= (int)buildings.size()) continue;
            const LevelBuilding& front = buildings[(size_t)b.front];
            const int partner = ctx.level.BuildingPartner(b.front);
            float x0 = 1e9f, z0 = 1e9f, x1 = -1e9f, z1 = -1e9f;
            for (const int id : {b.front, partner}) {
                if (id < 0) continue;
                const LevelBuilding& part = buildings[(size_t)id];
                x0 = std::min(x0, part.centre.x - part.tilesX * kTileSize * 0.5f);
                x1 = std::max(x1, part.centre.x + part.tilesX * kTileSize * 0.5f);
                z0 = std::min(z0, part.centre.z - part.tilesZ * kTileSize * 0.5f);
                z1 = std::max(z1, part.centre.z + part.tilesZ * kTileSize * 0.5f);
            }
            Minimap::Outline o;
            o.x0 = (int)std::lround(x0);
            o.x1 = (int)std::lround(x1);
            o.z0 = (int)std::lround(z0);
            o.z1 = (int)std::lround(z1);
            const auto seen = [&] {
                if (mSeeEverything || !mFogOfWar) return true;
                const float half = kTileSize * 0.5f, width = std::min(front.tilesX, front.tilesZ) * kTileSize;
                const float depth = std::max(front.tilesX, front.tilesZ) * kTileSize * (partner >= 0 ? 2.f : 1.f);
                for (const float x : {half, width - half}) {
                    Vec3 corner;
                    if (!ctx.level.BuildingToWorld(b.front, x, depth - half, corner)) continue;
                    for (const auto& [from, sight] : eyes)
                        if (DistanceXZ(from, corner) < sight) return true;
                }
                return false;
            };
            const bool yours = b.owner == kPlayerFamily || b.extortioner == kPlayerFamily;
            const bool rivals = b.owner > kPlayerFamily || b.extortioner > kPlayerFamily;
            const bool see = rivals && seen();
            if (b.owner >= 0 && (b.owner == kPlayerFamily || see)) Minimap::PlayerColour(b.owner, o.r, o.g, o.b);
            if (b.extortioner >= 0 && (yours || see)) {
                Minimap::PlayerColour(b.extortioner, o.r, o.g, o.b);
                o.dashed = b.extortioner == kPlayerFamily || see;
            }
            outlines.push_back(o);
        }
    }
    mMinimap.SetOutlines(std::move(outlines));
}

void TacticalMode::UpdateInteriorFocus(GameContext& ctx, float dt) {
    // the building (and its business partner) the selected man stands in, if it is open
    std::vector<int> inside;
    if (const Agent* man = FirstSelected(); man && !man->InVehicle()) {
        const std::vector<LevelBuilding>& buildings = ctx.level.Buildings();
        for (int id : mOpenBuildings) {
            if (id < 0 || id >= (int)buildings.size()) continue;
            const LevelBuilding& b = buildings[id];
            const float halfX = b.tilesX * kTileSize * 0.5f, halfZ = b.tilesZ * kTileSize * 0.5f;
            if (std::fabs(man->position.x - b.centre.x) < halfX && std::fabs(man->position.z - b.centre.z) < halfZ) {
                inside.push_back(id);
                if (const int partner = ctx.level.BuildingPartner(id); partner >= 0) inside.push_back(partner);
                break;
            }
        }
    }
    // fade in and out (0.4 s); while fading out the last building stays lit
    const float target = inside.empty() ? 0.f : 1.f;
    mInteriorDarkness += (target - mInteriorDarkness) * std::min(1.f, dt * kInteriorFadeSpeed);
    if (!inside.empty()) mFocusBuildings = inside;
    if (mInteriorDarkness < 0.01f) mFocusBuildings.clear();
    std::vector<std::array<float, 4>> areas;
    for (int id : mFocusBuildings) {
        const LevelBuilding& b = ctx.level.Buildings()[id];
        const float halfX = b.tilesX * kTileSize * 0.5f, halfZ = b.tilesZ * kTileSize * 0.5f;
        areas.push_back({b.centre.x - halfX, b.centre.z - halfZ, b.centre.x + halfX, b.centre.z + halfZ});
    }
    ctx.renderer.SetInteriorFocus(mFocusBuildings, areas, mInteriorDarkness);
}

void TacticalMode::ReloadSelected() {
    int reloaded = 0;
    for (Agent& a : mWorld.Agents()) {
        if (!a.selected || !a.alive || !a.Armed() || a.team != Team::Player) continue;
        const WeaponDef& weapon = *a.weapon;
        if (weapon.magazine <= 0 || a.ammo >= weapon.magazine || a.reloading) continue;
        if (mFeatures.recruiting && weapon.NeedsAmmo())   // what is left goes back into the stock first
            mFamily.ammo[(size_t)AmmoPoolOf(a)] += a.ammo * weapon.ammoUsage;
        const int rounds = ReloadFromStock(a, weapon);
        if (rounds > 0) {
            a.ammo = rounds;
            a.outOfAmmo = false;
            ++reloaded;
        } else {
            a.outOfAmmo = true;
        }
    }
    if (reloaded > 0) {
        GetAudio().PlaySound("data/sound/ui/reload.wav", 0.8f);   // 0x42abf0: PlayUISound(3) when there is ammunition
        Say(reloaded == 1 ? Tr("Reloaded") : TrF("%1 men reloaded", {std::to_string(reloaded)}));
    }
}

// F3 (0x428b20): all of them crouch when one of them stands, else all stand up
void TacticalMode::CrouchSelected() {
    std::vector<Agent*> men;
    for (Agent& a : mWorld.Agents())
        if (a.selected && a.alive && a.team == Team::Player && !a.InVehicle() && !a.busy) men.push_back(&a);
    if (men.empty()) return;
    const bool down = std::any_of(men.begin(), men.end(), [](const Agent* a) { return !a->sitting; });
    for (Agent* a : men) {
        if (down) {   // he stops where he is and stays down
            a->path.clear();
            a->pathIndex = 0;
            World::EndStandingOrder(*a);
            a->running = a->wantsRun = false;
        }
        a->sitting = down;
    }
}

// The original's F5 (command 0x1E per man, 0x428b20): all hold their fire when one of them does not, else all
// go back to auto attack. Same key in Reborn (quick save is F6; H is the original's go-to-house). A man who holds his fire drops the target he picked.
int TacticalMode::AmmoPoolOf(const Agent& a) const {
    if (!a.weapon) return 0;
    return a.weapon->UsesBulletType() ? std::clamp(a.bulletPool, 0, 2) : std::clamp(a.weapon->ammoPool, 0, Family::kAmmoTypes - 1);
}

void TacticalMode::SetBulletPool(int pool, bool toggle) {
    // the original's X (General_BulletType, 0x57090d): the next of the three bullet stocks that is not empty
    int next = std::clamp(pool, 0, 2);
    if (toggle) {
        next = (mFamily.bulletPool + 1) % 3;
        if (mFamily.ammo[(size_t)next] <= 0) next = (next + 1) % 3;
        if (mFamily.ammo[(size_t)next] <= 0) next = (next + 1) % 3;
    }
    if (next == mFamily.bulletPool) return;
    mFamily.bulletPool = next;
    // Reborn loads a magazine at a time: the men change magazines at once, so the next shot already fires them
    for (int id : mPlayerIds) {
        Agent* a = mWorld.FindAgent(id);
        if (!a || !a->alive || !a->weapon || !a->weapon->UsesBulletType() || a->bulletPool == next) continue;
        if (mFeatures.recruiting) mFamily.ammo[(size_t)AmmoPoolOf(*a)] += a->ammo * a->weapon->ammoUsage;
        a->ammo = ReloadFromStock(*a, *a->weapon);
        a->outOfAmmo = a->ammo <= 0;
    }
    static const char* const kNames[3] = {"Normal bullets", "Dum-dum bullets", "Explosive bullets"};
    Say(Tr(kNames[next]));
}

void TacticalMode::UpdateKeyDriving(GameContext& ctx, float dt) {
    mKeyDrivenCar = 0;
    // [Test] KeyDrive: the phases' keys as if held, the boarded car selected alone
    const std::array<float, 3>* phase = nullptr;
    if (ctx.automatedTest && mTest.active && mTest.step == TestStep::Drive && mTest.keyDrivePhase < mTest.keyDrive.size()) {
        if (Car* car = mTest.carId ? mWorld.FindCar(mTest.carId) : nullptr) {
            if (mTest.keyDriveFrom < 0) mTest.keyDriveFrom = mWorldTime;
            while (mTest.keyDrivePhase < mTest.keyDrive.size() && mWorldTime - mTest.keyDriveFrom > mTest.keyDrive[mTest.keyDrivePhase][2]) {
                mTest.keyDriveFrom += mTest.keyDrive[mTest.keyDrivePhase][2];
                ++mTest.keyDrivePhase;
                LogInfo("autotest: key driving phase %zu done: car at %.1f, %.1f, speed %.1f m/s, health %.0f", mTest.keyDrivePhase,
                        car->vehicle.position.x, car->vehicle.position.z, car->vehicle.speed, car->health);
            }
            if (mTest.keyDrivePhase < mTest.keyDrive.size()) {
                phase = &mTest.keyDrive[mTest.keyDrivePhase];
                ClearSelection();
                car->selected = true;
            }
        }
    }
    if ((!ctx.keyDriving && !phase) || DialogOpen()) return;
    Car* driven = nullptr;
    for (Car& c : mWorld.Cars()) {
        if (!c.selected || c.wrecked || c.passengers.empty()) continue;
        const Agent* driver = mWorld.FindAgent(c.passengers.front());
        if (!driver || driver->team != Team::Player) continue;
        if (driven) return;   // two cars: the keys scroll (a click drives them)
        driven = &c;
    }
    if (!driven) return;
    for (const Agent& a : mWorld.Agents())
        if (a.selected && a.alive && !a.InVehicle() && a.team == Team::Player) return;   // men selected too: they come first
    mKeyDrivenCar = driven->id;
    const Uint8* keys = KeyboardState();
    const bool typing = (SDL_GetModState() & (KMOD_CTRL | KMOD_ALT)) != 0;
    // the scroll keys (CONTROLS screen) and the arrows
    auto held = [&](KeyAction action, SDL_Scancode arrow) { return !typing && (keys[arrow] || KeyHeld(action)); };
    driven->keyDriven = true;
    driven->throttle = (held(KeyAction::ScrollUp, SDL_SCANCODE_UP) ? 1.f : 0.f) -
                       (held(KeyAction::ScrollDown, SDL_SCANCODE_DOWN) ? 1.f : 0.f);
    driven->steer = (held(KeyAction::ScrollLeft, SDL_SCANCODE_LEFT) ? 1.f : 0.f) -
                    (held(KeyAction::ScrollRight, SDL_SCANCODE_RIGHT) ? 1.f : 0.f);
    if (phase) {
        driven->throttle = (*phase)[0];
        driven->steer = (*phase)[1];
    }
    // the camera keeps the car in the middle (and, with E, looks the way it drives)
    const Vehicle& v = driven->vehicle;
    if (ctx.automatedTest && (int)(mWorldTime * 2.f) != (int)((mWorldTime - dt) * 2.f))   // T.6: the drive, twice a second
        LogInfo("autotest: drive %.1f s: car at %.1f, %.1f, heading %.0f, speed %.1f, slide %.1f m/s, health %.0f", mWorldTime,
                v.position.x, v.position.z, v.yaw * 180.f / kPi, v.speed, v.sideSpeed, driven->health);
    if (std::fabs(v.speed) > 0.3f || driven->throttle != 0) ctx.camera.LookAtMan(v.position);
    if (mCameraTurnsWithCar && !ctx.camera.turning) {
        const float wanted = v.yaw - kPi * 0.5f;   // the camera looks along -sin / -cos of its yaw; the car along +X of its own
        float diff = std::remainder(wanted - ctx.camera.yaw, 2.f * kPi);
        ctx.camera.yaw += diff * std::min(1.f, dt * 3.f);
    }
}

void TacticalMode::SelectionGroupKey(GameContext& ctx, int group, RtsCamera& camera, bool define) {
    (void)ctx;
    std::vector<int>& ids = mGroups[(size_t)group];
    if (define) {
        ids.clear();
        for (int id : mPlayerIds)
            if (const Agent* a = mWorld.FindAgent(id); a && a->alive && a->selected) ids.push_back(id);
        Say(TrF("Group %1: %2 men", {std::to_string(group), std::to_string(ids.size())}));
        return;
    }
    ids.erase(std::remove_if(ids.begin(), ids.end(), [&](int id) {
                  const Agent* a = mWorld.FindAgent(id);
                  return !a || !a->alive || a->team != Team::Player;
              }), ids.end());
    if (ids.empty()) return;
    ClearSelection();
    for (int id : ids)
        if (Agent* a = mWorld.FindAgent(id); a && !a->busy) a->selected = true;
    const bool twice = mLastGroup == group && mTime - mLastGroupAt < 0.5f;
    mLastGroup = group;
    mLastGroupAt = mTime;
    Vec3 centre;
    if (twice && SelectionCentre(centre)) camera.LookAtMan(centre);
}

bool TacticalMode::KeysTurnMen() const {
    if (!mKeysTurnMen) return false;
    for (const Agent& a : mWorld.Agents())
        if (a.selected && a.alive && !a.InVehicle() && a.team == Team::Player) return true;
    return false;
}

bool TacticalMode::KeyTurnsMen(GameContext& ctx, SDL_Keycode key) {
    // the turn is relative to the view: up the screen, down, left, right (the models face -Z: yaw = the camera's)
    float turn;
    if (KeyIs(KeyAction::ScrollUp, key)) turn = 0;
    else if (KeyIs(KeyAction::ScrollDown, key)) turn = kPi;
    else if (KeyIs(KeyAction::ScrollLeft, key)) turn = kPi * 0.5f;
    else if (KeyIs(KeyAction::ScrollRight, key)) turn = -kPi * 0.5f;
    else return false;
    if (!KeysTurnMen()) return false;
    int turned = 0;
    for (Agent& a : mWorld.Agents())
        if (a.selected && a.alive && !a.InVehicle() && a.team == Team::Player && !a.IsMoving()) {
            a.yaw = ctx.camera.yaw + turn;
            ++turned;
        }
    if (ctx.automatedTest) LogInfo("autotest: the keys turn %d men to %.2f", turned, ctx.camera.yaw + turn);
    return true;
}

void TacticalMode::CentreView(GameContext& ctx) {
    Vec3 centre;
    if (SelectionCentre(centre)) ctx.camera.LookAtMan(centre);
}

void TacticalMode::GoToHouse(GameContext& ctx) {
    Economy* economy = ActiveEconomy();
    if (!economy) return;
    std::vector<int> houses;
    for (const Business& b : economy->Businesses())
        if (b.kind == BusinessKind::Safehouse && b.owner == kPlayerFamily && !b.destroyed) houses.push_back(b.index);
    if (houses.empty()) return;
    const auto last = std::find(houses.begin(), houses.end(), mLastHouse);
    mLastHouse = last == houses.end() || last + 1 == houses.end() ? houses.front() : *(last + 1);
    ctx.camera.LookAtMan(economy->Businesses()[(size_t)mLastHouse].entrance);
}

void TacticalMode::HoldFireSelected() {
    std::vector<Agent*> men;
    for (Agent& a : mWorld.Agents())
        if (a.selected && a.alive && a.team == Team::Player && !a.busy) men.push_back(&a);
    if (men.empty()) return;
    const bool hold = std::any_of(men.begin(), men.end(), [](const Agent* a) { return !a->holdFire; });
    for (Agent* a : men) {
        a->holdFire = hold;
        if (hold && !a->orderedAttack) a->targetId = 0;
    }
    Say(hold ? "Hold fire" : "Auto attack");
}

// F4 (family commands 0x1D / 0x1C): all of them take the secondary attack when none uses it, else all go back
void TacticalMode::SecondarySelected() {
    std::vector<Agent*> men;
    for (Agent& a : mWorld.Agents())
        if (a.selected && a.alive && a.team == Team::Player && !a.busy && World::SecondaryWeapon(a.type)) men.push_back(&a);
    if (men.empty()) return;
    const bool on = std::none_of(men.begin(), men.end(), [](const Agent* a) { return a->secondary; });
    for (Agent* a : men) mWorld.SetSecondary(*a, on);
}

void TacticalMode::StopSelected() {
    for (Agent& a : mWorld.Agents()) {
        if (!a.selected || !a.alive || a.team != Team::Player || a.InVehicle()) continue;
        a.path.clear();
        a.pathIndex = 0;
        a.targetId = 0;
        a.orderedAttack = false;
        World::EndStandingOrder(a);
        a.running = a.wantsRun = false;
    }
}

void TacticalMode::DrawHealthBars(GameContext& ctx) {
    Ui& ui = ctx.ui;
    const bool everybody = KeyHeld(KeyAction::RotateWorld) && PlayerInputEnabled();
    for (const Agent& a : mWorld.Agents()) {
        if (!a.alive || a.InVehicle() || !a.Fights() || !Seen(a.position)) continue;
        // like the original (side-by-side screenshots): a bar over your selected men and over the man the mouse
        // points at - nobody else, however many fight. T.8: the turn key held (Alt) shows everybody's, as in most
        // strategy games (not the hidden enemies')
        const bool hovered = a.id == mWorld.Highlighted();
        if (!a.selected && !hovered && !(everybody && (a.team == Team::Player || !a.hidden))) continue;
        // Q held (the original's Character_Stamina): every selected man's stamina; otherwise only while not full
        const bool tired = a.team == Team::Player && a.selected && (a.stamina < 1.f || KeyHeld(KeyAction::Stamina));
        float x, y;
        if (!ProjectToCanvas(ctx, a.position + Vec3(0, a.Look()->Height() + 0.35f, 0), x, y)) continue;
        const float fraction = std::clamp(a.health / std::max(1.f, a.maxHealth), 0.f, 1.f);
        // milestone Q.11: the original's bar is the man's size - it grows with the zoom (measured in chapter 1 at
        // 4:3: 36 x 6 pixels of 640 at the nearest zoom, 7.2 m; 11 x 1 at the farthest, 22.9 m), pure green in a
        // black frame
        const float w = std::max(12.f, 415.f / std::max(1.f, ctx.camera.distance)), h = std::max(2.f, w / 6.f);
        const float frame = std::max(1.f, w / 24.f);
        ui.Rect(x - w / 2 - frame, y - frame, w + 2 * frame, h + 2 * frame, {0, 0, 0, 0.85f});
        const UiColor color = HostileToYou(a) ? UiColor{0.9f, 0.2f, 0.15f, 1}
                                                                  : UiColor{1.f - fraction, fraction, 0, 1};
        ui.Rect(x - w / 2, y, w * fraction, h, color);
        // your men's stamina (the original shows it while Q is held): a blue bar below
        // while it is not full - running uses it up, an exhausted man walks
        if (tired) {
            const float sh = std::max(2.f, h * 0.5f);
            ui.Rect(x - w / 2 - frame, y + h + frame, w + 2 * frame, sh + 2 * frame, {0, 0, 0, 0.85f});
            ui.Rect(x - w / 2, y + h + 2 * frame, w * std::clamp(a.stamina, 0.f, 1.f), sh, {0.3f, 0.6f, 1.f, 1});
        }
    }
}

// What people say, in white over their heads while the line plays - the original's speech texts (Speech::Caption;
// its screenshots: Times New Roman, centred above the man, higher than his health bar).
void TacticalMode::DrawSpeechTexts(GameContext& ctx) {
    Ui& ui = ctx.ui;
    const UiFont* font = ui.Font("timesnewroman", 18);
    if (!font) return;
    struct Placed {
        float left, top, right, bottom;
    };
    std::vector<Placed> placed;
    for (const Speech::Caption& c : mWorld.SpeechTexts()) {
        if (c.until <= mWorld.Clock()) continue;
        const Agent* a = mWorld.FindAgent(c.speakerId);
        if (!a || a->removed || !a->type || !Seen(a->position)) continue;
        const Vec3 at = a->InVehicle() ? a->position + Vec3(0, 2.2f, 0) : a->position + Vec3(0, a->Look()->Height() + 1.0f, 0);
        float x, y;
        if (!ProjectToCanvas(ctx, at, x, y)) continue;
        const float w = ui.TextWidthRaw(font, c.text);
        // kept on the screen (a man at its edge still says it readably)
        const float left = std::clamp(x - w * 0.5f, ui.VisibleLeft() + 4, ui.VisibleLeft() + ui.VisibleWidth() - w - 4);
        const float minTop = ui.VisibleTop() + 4, maxTop = ui.VisibleTop() + ui.VisibleHeight() - font->size - 4;
        float top = std::clamp(y - font->size, minTop, maxTop);
        // two men talking side by side (or both pushed to the edge): the later text moves a line up (down at the top)
        const float lineH = font->size * 1.15f;
        const float step = top - lineH < minTop ? lineH : -lineH;
        for (int tries = 0; tries < 6; ++tries) {
            bool overlaps = false;
            for (const Placed& p : placed)
                overlaps |= left < p.right && left + w > p.left && top < p.bottom && top + lineH > p.top;
            if (!overlaps) break;
            top = std::clamp(top + step, minTop, maxTop);
        }
        placed.push_back({left, top, left + w, top + lineH});
        ui.TextRaw(font, c.text, left + 1, top + 1, {0, 0, 0, 0.75f});
        ui.TextRaw(font, c.text, left, top, {1, 1, 1, 1});
    }
}

// Milestone T.5 (Reborn, off by default): each hit's damage rises from the man and fades - white for your hits,
// red for hits on your men, grey for the rest.
void TacticalMode::DrawDamageNumbers(GameContext& ctx) {
    Ui& ui = ctx.ui;
    const UiFont* font = ui.Font("impact", 19);
    for (const World::HitNumber& h : mWorld.HitNumbers()) {
        if (!Seen(h.position)) continue;
        const float t = h.age / World::kHitNumberSeconds;
        float x, y;
        if (!ProjectToCanvas(ctx, h.position + Vec3(0, 0.4f + 1.1f * t, 0), x, y)) continue;
        const float alpha = std::clamp(1.5f * (1.f - t), 0.f, 1.f);
        const UiColor color = h.team == Team::Player ? UiColor{1.f, 0.3f, 0.25f, alpha}
                              : h.byPlayer         ? UiColor{1.f, 0.97f, 0.85f, alpha}
                                                   : UiColor{0.7f, 0.7f, 0.7f, alpha};
        const std::string text = std::to_string((int)std::lround(std::max(1.f, h.amount)));
        ui.TextRaw(font, text, x - ui.TextWidthRaw(font, text) * 0.5f + 1, y + 1, {0, 0, 0, alpha * 0.8f});
        ui.TextRaw(font, text, x - ui.TextWidthRaw(font, text) * 0.5f, y, color);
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
