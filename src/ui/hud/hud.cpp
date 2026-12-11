// SPDX-License-Identifier: GPL-3.0-or-later
// ui/hud/hud.cpp - see hud.h
#include "ui/hud/hud.h"

#include "core/original_text.h"
#include "game/characters/character_levels.h"
#include "core/localization.h"
#include "core/strings.h"
#include "core/vfs.h"
#include "game/characters/character_library.h"
#include "game/characters/weapons.h"
#include "game/world/world.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <unordered_map>

namespace reborn {

namespace {

const char* const kUi = "data/user_interface/";
const UiColor kWhite{1, 1, 1, 1};
const UiColor kRed{0.95f, 0.08f, 0.05f, 1};
const UiColor kGold{0.91f, 0.70f, 0.24f, 1};   // the info line and messages
constexpr float kDoubleClickSeconds = 0.4f;

bool FileExists(const std::string& path) {
    static std::unordered_map<std::string, bool> cache;
    auto it = cache.find(path);
    if (it != cache.end()) return it->second;
    std::vector<uint8_t> bytes;
    return cache[path] = GetVfs().Read(path, bytes);
}

float HealthOf(const Agent& a) { return std::clamp(a.health / std::max(1.f, a.maxHealth), 0.f, 1.f); }

/// The original's health bar: green, turning red as the man gets hurt.
UiColor HealthColor(float fraction) { return {std::min(1.f, 2 * (1 - fraction)), std::min(1.f, 2 * fraction) * 0.85f, 0.1f, 1}; }

}  // namespace

std::string Hud::CharacterIcon(const CharacterType* type) {
    const std::string folder = std::string(kUi) + "functionbar/character_icons_32x32/";
    if (type) {
        for (const std::string& name : {ToLower(type->Id()), ToLower(type->Name())}) {
            std::string file;
            for (char c : name)
                if (c != ' ') file += c;
            if (!file.empty() && FileExists(folder + file + ".png")) return folder + file + ".png";
        }
    }
    return "";   // (the game's default.png is a red "not allowed" sign: better nothing)
}

std::string Hud::WeaponIcon(const WeaponDef* weapon) {
    // weaponproperties: AmmoIcon = bulletlo / icon_fist / ammomarker ...; the pictures are in characterinfo/
    const std::string folder = std::string(kUi) + "characterinfo/";
    if (!weapon) return folder + "icon_fist.png";
    if (!weapon->ammoIcon.empty()) {
        if (FileExists(folder + weapon->ammoIcon + ".png")) return folder + weapon->ammoIcon + ".png";
        if (FileExists(std::string(kUi) + "ammobar/" + weapon->ammoIcon + ".png"))
            return std::string(kUi) + "ammobar/" + weapon->ammoIcon + ".png";
    }
    return weapon->IsMelee() ? folder + "icon_fist.png" : folder + "bulletlo.png";
}

HudActions Hud::Draw(Ui& ui, const HudState& state, float userScale) {
    mUi = &ui;
    mTime = state.time;
    mLayout.Begin(ui, userScale);
    mTooltip.clear();
    HudActions actions;
    DrawMessages(state);
    DrawLeaderBar(state, actions);
    if (state.showStock) DrawStock(state, actions);
    DrawMinimap(state, actions);
    DrawGoods(state);
    DrawSelected(state, actions);
    DrawBossCorner(state, actions);
    if (!mTooltip.empty())
        mLayout.Text(GetFontTable().Get("HUD", "HelpBar"), Tr(mTooltip), mLayout.Box("Tooltip"), HudAlign::Left, kWhite);
    return actions;
}

void Hud::Portrait(const Agent& agent, unsigned picture, const std::string& frame, const HudBox& box, const HudBox& face,
                   const HudBox& health, bool selected) {
    const std::string folder = std::string(kUi) + "leaderbar/";
    mLayout.Image(folder + frame + "_background.png", box);
    // the picture: his live portrait (rendered like the original's), else his 32 x 32 icon
    if (picture) {
        mLayout.Texture(picture, face, true);
    } else {
        const std::string icon = CharacterIcon(agent.type);
        if (!icon.empty()) mLayout.Image(icon, face);
    }
    if (selected) mLayout.Image(folder + frame + "_selected.png", box);
    const float fraction = HealthOf(agent);
    HudBox bar = health;
    bar.w *= fraction;
    mLayout.Rect(bar, HealthColor(fraction));
    if (agent.busy) mLayout.Image(folder + "donotdisturb.png", box, {1, 1, 1, 0.9f});
}

void Hud::LevelMarks(const Agent& agent, const HudBox& bar, const HudBox& star) {
    // the way to the next level: a yellow bar (0x4524c0, colour 0xffd200), full at the top level
    int done = 0, needed = 0;
    levels::Progress(agent, done, needed);
    mLayout.Rect(bar, {0, 0, 0, 0.8f});
    HudBox fill = bar;
    fill.w *= needed > 0 ? (float)done / (float)needed : 1.f;
    mLayout.Rect(fill, {1.f, 0.82f, 0.f, 1.f});
    // the level as stars: one from level 2, a second from level 4; white, gold or orange by level
    if (agent.level <= 0) return;
    const int l = agent.level;
    const UiColor color = l == 2 || l == 5 ? UiColor{0.78f, 0.59f, 0.2f, 1} : l == 3 ? UiColor{1.f, 0.42f, 0.f, 1} : kWhite;
    const std::string stars = std::string(kUi) + "leaderbar/staranim.dds";   // 16 frames of 16 x 16
    mLayout.Image(stars, star, color, 0, 0, 1.f / 16.f, 1);
    if (l > 2) mLayout.Image(stars, star.Moved(star.w, 0), color, 0, 0, 1.f / 16.f, 1);
}

void Hud::ManIcon(const Agent& agent, const HudBox& box, bool selected) {
    const std::string icon = CharacterIcon(agent.type);
    if (icon.empty()) mLayout.Rect(box, {0.05f, 0.12f, 0.2f, 1});   // the frame's blue, empty
    else mLayout.Image(icon, box, selected ? kWhite : UiColor{0.82f, 0.82f, 0.82f, 1});
    if (selected) {   // a light-blue outline (the original's selected frames)
        const UiColor edge{0.55f, 0.85f, 1.f, 1};
        HudBox line = box;
        line.h = 1.5f;
        mLayout.Rect(line, edge);
        mLayout.Rect(line.Moved(0, box.h - 1.5f), edge);
        line = box;
        line.w = 1.5f;
        mLayout.Rect(line, edge);
        mLayout.Rect(line.Moved(box.w - 1.5f, 0), edge);
    }
}

void Hud::ManClicked(const Agent* agent, HudActions& actions) {
    actions.select = agent;
    actions.focus = agent == mLastClicked && mTime - mLastClickTime < kDoubleClickSeconds;
    mLastClicked = agent;
    mLastClickTime = mTime;
}

// ------------------------------------------------------------------------------------------- top left

void Hud::DrawLeaderBar(const HudState& state, HudActions& actions) {
    if (!state.capo.agent) return;
    const Agent& capo = *state.capo.agent;
    const HudBox& box = mLayout.Box("CapoPortrait");
    Portrait(capo, state.capoPortrait, "boss", box, mLayout.Box("CapoFace"), mLayout.Box("CapoHealth"), capo.selected);
    LevelMarks(capo, mLayout.Box("CapoXp"), mLayout.Box("CapoStar"));
    HudBox clickArea = box;
    clickArea.w = 92;   // the frame fills the left part of its 128 x 128 picture
    if (mLayout.Hover(clickArea)) mTooltip = capo.name;
    if (mLayout.Clicked(clickArea)) ManClicked(&capo, actions);

    // the caposottos in their child panels
    const float leaderStep = mLayout.Box("CaposottoStep").x;
    float shift = 0;
    for (size_t i = 0; i < state.caposottos.size(); ++i) {
        const HudMan& man = state.caposottos[i];
        if (!man.agent) continue;
        const Agent& a = *man.agent;
        const unsigned picture = i < state.caposottoPortraits.size() ? state.caposottoPortraits[i] : 0;
        const HudBox panel = mLayout.Box("CaposottoPanel").Moved(shift, 0);
        Portrait(a, picture, "child", panel, mLayout.Box("CaposottoFace").Moved(shift, 0),
                 mLayout.Box("CaposottoHealth").Moved(shift, 0), a.selected);
        LevelMarks(a, mLayout.Box("CaposottoXp").Moved(shift, 0), mLayout.Box("CaposottoStar").Moved(shift, 0));
        HudBox click = panel;
        click.w = 92;
        click.h = 116;
        if (mLayout.Hover(click)) mTooltip = a.name;
        if (mLayout.Clicked(click)) ManClicked(&a, actions);
        shift += leaderStep;
    }

    const float step = mLayout.Box("CrewStep").x;
    for (size_t i = 0; i < state.crew.size(); ++i) {
        const HudMan& man = state.crew[i];
        if (!man.agent) continue;
        const Agent& a = *man.agent;
        const float dx = shift + step * (float)i;
        const HudBox icon = mLayout.Box("CrewIcon").Moved(dx, 0);
        ManIcon(a, icon, a.selected);
        HudBox bar = mLayout.Box("CrewHealth").Moved(dx, 0);
        mLayout.Rect(bar, {0, 0, 0, 0.8f});
        bar.w *= HealthOf(a);
        mLayout.Rect(bar, HealthColor(HealthOf(a)));
        const HudBox status = mLayout.Box("CrewStatus").Moved(dx, 0);
        mLayout.Rect(status, {0, 0, 0, 0.85f});
        if (a.busy) mLayout.Image(std::string(kUi) + "leaderbar/donotdisturb.png", status);
        else if (!man.status.empty()) mLayout.Image(std::string(kUi) + "leaderbar/statusicons/" + man.status + ".png", status);
        if (mLayout.Hover(icon)) mTooltip = a.name;
        if (mLayout.Clicked(icon)) ManClicked(&a, actions);
    }
}

// ------------------------------------------------------------------------------------------- left column

void Hud::DrawStock(const HudState& state, HudActions& actions) {
    const FontSpec& font = GetFontTable().Get("ResourceBar", "Texts");
    const HudBox& textAt = mLayout.Box("ColumnText");
    auto row = [&](const char* boxName, const std::string& icon, const std::string& text, UiColor color, bool marked) {
        const HudBox& box = mLayout.Box(boxName);
        mLayout.Image(std::string(kUi) + "ammobar/" + icon + ".png", box);
        if (marked) {   // the white corners around the bullets the selected man uses
            HudBox around = box.Moved(-2, -2);
            around.w += 4;
            around.h += 4;
            mLayout.Image(std::string(kUi) + "ammobar/ammomarker.png", around);
        }
        mLayout.Text(font, text, box.Moved(textAt.x, textAt.y), HudAlign::Left, color);
    };
    char money[32];
    std::snprintf(money, sizeof money, "$%d", state.money);
    row("Money", "money", money, kWhite, false);
    row("Medikits", "medkit", std::to_string(state.ammo[3]), kWhite, false);
    row("Explosives", "timebomb", std::to_string(state.ammo[4]), kWhite, false);
    row("Chemicals", "cyanide", std::to_string(state.ammo[5]), kWhite, false);   // the green poison sign
    // pool 0 (the 100 rounds you start with) shows bullethi.png, pool 2 bulletlo.png - as in the original
    static const char* const kBullets[3][2] = {{"AmmoPool0", "bullethi"}, {"AmmoPool1", "bulletmid"}, {"AmmoPool2", "bulletlo"}};
    for (int pool = 0; pool < 3; ++pool) {
        const bool active = pool == state.activePool;
        row(kBullets[pool][0], kBullets[pool][1], std::to_string(state.ammo[pool]), active ? kWhite : kRed, active);
        if (mLayout.Clicked(mLayout.Box(kBullets[pool][0]))) actions.bulletPoolClicked = pool;   // Q.10: the bullets to fire
    }
}

// ------------------------------------------------------------------------------------------- top right

void Hud::DrawMinimap(const HudState& state, HudActions& actions) {
    if (!state.minimapTexture) return;
    const HudBox& box = mLayout.Box("Minimap");
    mLayout.Texture(state.minimapTexture, box, false);
    if (mLayout.Clicked(box)) {   // the camera goes there
        actions.minimapClicked = true;
        mLayout.MouseIn(box, actions.minimapU, actions.minimapV);
    }
}

void Hud::DrawGoods(const HudState& state) {
    const FontSpec& font = GetFontTable().Get("ResourceBar", "Texts");
    const float step = mLayout.Box("GoodsStep").y;
    const HudBox& text = mLayout.Box("GoodsText");
    for (size_t i = 0; i < state.goods.size(); ++i) {
        const HudBox icon = mLayout.Box("Goods").Moved(0, step * (float)i);
        mLayout.Image(std::string(kUi) + "resourcebar/" + state.goods[i].icon + ".png", icon);
        if (mLayout.Hover(icon) && !state.goods[i].tooltip.empty()) mTooltip = state.goods[i].tooltip;
        HudBox at = text;
        at.y = icon.y + text.y;
        mLayout.Text(font, std::to_string(state.goods[i].count), at, HudAlign::Right, kWhite);
    }
}

// ------------------------------------------------------------------------------------------- bottom left

void Hud::DrawSelected(const HudState& state, HudActions& actions) {
    if (state.selected.empty()) return;
    const Agent& a = *state.selected.front();
    const FontSpec& font = GetFontTable().Get("CharacterInfo", "Text");
    const HudBox& textAt = mLayout.Box("PanelText");
    Portrait(a, state.selectedPortrait, "boss", mLayout.Box("SelectedPortrait"), mLayout.Box("SelectedFace"), mLayout.Box("SelectedHealth"), true);
    LevelMarks(a, mLayout.Box("SelectedXp"), mLayout.Box("SelectedStar"));
    // the bars open his info window (0x455370: "Health and Skill Level Progress. Left Click For Details.")
    HudBox bars = mLayout.Box("SelectedHealth");
    bars.y += 4;
    bars.h = 18;
    if (mLayout.Hover(bars)) mTooltip = OriginalTextRaw(text::kHelpSkillBar);
    if (mLayout.Clicked(bars)) actions.infoClicked = true;
    HudBox portraitArea = mLayout.Box("SelectedPortrait");
    portraitArea.w = 92;
    if (mLayout.Hover(portraitArea)) mTooltip = a.name;
    if (mLayout.Clicked(portraitArea)) ManClicked(&a, actions);

    // weapon and magazine
    const HudBox& weapon = mLayout.Box("WeaponIcon");
    mLayout.Image(WeaponIcon(a.weapon), weapon);
    if (a.weapon && a.weapon->magazine > 0) {
        char ammo[32];
        std::snprintf(ammo, sizeof ammo, "%d/%d", a.ammo, a.weapon->magazine);
        mLayout.Text(font, ammo, weapon.Moved(textAt.x, textAt.y), HudAlign::Left, a.outOfAmmo ? kRed : kWhite);
    }
    if (mLayout.Hover(weapon)) mTooltip = a.weapon ? a.weapon->name : "Fist";
    // kills
    const HudBox& kills = mLayout.Box("KillsIcon");
    mLayout.Image(std::string(kUi) + "characterinfo/kill.png", kills);
    mLayout.Text(font, std::to_string(state.selectedKills), kills.Moved(textAt.x, textAt.y), HudAlign::Left, kWhite);
    if (mLayout.Hover(kills)) mTooltip = "Kills";

    // more men selected: their icons in a row above the portrait
    const float step = mLayout.Box("CrewStep").x;
    for (size_t i = 1; i < state.selected.size() && i < 12; ++i) {
        const HudBox icon = mLayout.Box("OtherSelected").Moved(step * (float)(i - 1), 0);
        ManIcon(*state.selected[i], icon, false);
        if (mLayout.Hover(icon)) mTooltip = state.selected[i]->name;
        if (mLayout.Clicked(icon)) ManClicked(state.selected[i], actions);
    }
    DrawFunctionBar(state, actions);
}

void Hud::DrawFunctionBar(const HudState& state, HudActions& actions) {
    struct Button {
        HudFunction function;
        const char* icon;
        uint32_t tooltip;   // the original's help text (core/original_text.h)
    };
    // the original's places (0x428b20, screenshot of job 1): medikit, reload, crouch / stand (the icon shows how the
    // men stand now), primary / secondary attack (the icon shows the attack they use now)
    const Button crouch = state.crouching == HudMix::All    ? Button{HudFunction::Crouch, "sit", text::kHelpStand}
                          : state.crouching == HudMix::Some ? Button{HudFunction::Crouch, "sit_slash_stand", text::kHelpCrouchAll}
                                                            : Button{HudFunction::Crouch, "stand", text::kHelpCrouch};
    const Button kButtons[] = {{HudFunction::Medikit, "med_kit", text::kHelpMedikit},
                               {HudFunction::Reload, "reload", text::kHelpReload},
                               crouch,
                               state.secondary == HudMix::All    ? Button{HudFunction::PrimaryAttack, "secondaryattack", text::kHelpPrimaryAttack}
                               : state.secondary == HudMix::Some ? Button{HudFunction::PrimaryAttack, "primary_slash_secondaryattack", text::kHelpPrimaryAll}
                                                                 : Button{HudFunction::PrimaryAttack, "primaryattack", text::kHelpSecondaryAttack},
                               // place 4: hold fire / auto attack (the icon shows what they do now)
                               state.holdFire == HudMix::All    ? Button{HudFunction::HoldFire, "hold_fire", text::kHelpAutoAttack}
                               : state.holdFire == HudMix::Some ? Button{HudFunction::HoldFire, "attack_hold", text::kHelpHoldFireAll}
                                                                : Button{HudFunction::HoldFire, "attack", text::kHelpHoldFire}};
    const std::string folder = std::string(kUi) + "functionbar/";
    const float step = mLayout.Box("FunctionStep").x;
    auto button = [&](const HudBox& box, const std::string& icon, const std::string& tooltip, bool pressed) {
        const bool hover = mLayout.Hover(box);
        mLayout.Image(folder + icon + ".png", box, hover ? kWhite : UiColor{0.88f, 0.88f, 0.88f, 1});
        if (pressed) {
            HudBox around = box.Moved(-3, -3);
            around.w += 6;
            around.h += 6;
            mLayout.Image(std::string(kUi) + "ammobar/ammomarker.png", around);
        }
        if (hover) mTooltip = tooltip;
        return hover && mUi->Clicked();
    };
    for (size_t i = 0; i < std::size(kButtons); ++i) {
        const std::string tip = OriginalTextRaw(kButtons[i].tooltip);
        if (button(mLayout.Box("FunctionBar").Moved(step * (float)i, 0), kButtons[i].icon, tip, false))
            actions.function = kButtons[i].function;
    }
    if (button(mLayout.Box("TargetButton"), "attack", "Attack", state.targetMode)) actions.function = HudFunction::Target;
}

// ------------------------------------------------------------------------------------------- bottom right

void Hud::DrawBossCorner(const HudState& state, HudActions& actions) {
    if (!state.bossPortrait.empty()) {
        const HudBox& box = mLayout.Box("BossPortrait");
        mLayout.Image(state.bossPortrait, box);
        // Vincenzo blinks: telephoneview/vincenzoparts/l1-4 and r1-4 (1 = open ... 4 = closed)
        const std::string parts = state.bossPortrait.substr(0, state.bossPortrait.find_last_of('.')) + "parts/";
        if (mTime >= mNextBlink) {
            mBlinkStart = mTime;
            mNextBlink = mTime + 3.f + std::fmod(mTime * 7.31f, 3.f);   // every 3-6 s
        }
        static const int kFrames[] = {2, 3, 4, 3, 2};
        const int index = (int)((mTime - mBlinkStart) / 0.05f);
        if (index >= 0 && index < 5 && FileExists(parts + "l1.png")) {
            const std::string frame = std::to_string(kFrames[index]);
            mLayout.Image(parts + "l" + frame + ".png", mLayout.Box("BossEyeLeft"));
            mLayout.Image(parts + "r" + frame + ".png", mLayout.Box("BossEyeRight"));
        }
        if (mLayout.Clicked(box)) actions.bossClicked = true;
    }
    mLayout.Text(GetFontTable().Get("TelephoneView", "InfoLine"), Tr(state.infoLine), mLayout.Box("InfoLine"), HudAlign::Right,
                 kGold);
    if (state.phoneRinging) {
        const HudBox& phone = mLayout.Box("Phone");
        const int frame = 1 + (int)(mTime * 6) % 2;
        mLayout.Image(std::string(kUi) + "telephoneview/phone_0" + std::to_string(frame) + ".dds", phone);
        if (mLayout.Hover(phone)) mTooltip = "Answer the phone";
        if (mLayout.Clicked(phone)) actions.phoneClicked = true;
    }
}

// ------------------------------------------------------------------------------------------- middle

void Hud::DrawMessages(const HudState& state) {
    const FontSpec& font = GetFontTable().Get("OnScreenMessageList", "Font");
    const float step = mLayout.Box("MessageStep").y;
    HudBox at = mLayout.Box("Messages");
    for (const HudMessage& m : state.messages) {
        if (m.alpha <= 0) continue;
        mLayout.Text(font, Tr(m.text), at, HudAlign::Centre, {kGold.r, kGold.g, kGold.b, m.alpha});
        at = at.Moved(0, step);
    }
}

}  // namespace reborn
