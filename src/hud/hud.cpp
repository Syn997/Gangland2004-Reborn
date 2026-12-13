// SPDX-License-Identifier: GPL-3.0-or-later
// hud/hud.cpp - see hud.h
#include "hud/hud.h"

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
const UiColor kYellow{1, 250.f / 255.f, 0, 1};   // the help line and the "DRIVING" label (the original's screenshots)
// the TelephoneView's panel (0x47fd0b: the heading 230, 235, 200; 0x47f620: the tasks 211, 179, 88, as RGBA)
const UiColor kTasksColour{230.f / 255.f, 235.f / 255.f, 200.f / 255.f, 1};
const UiColor kTaskGold{211.f / 255.f, 179.f / 255.f, 88.f / 255.f, 1};
const UiColor kCyan{0, 210.f / 255.f, 1, 1};     // the experience bars: 0x6a8650 = (0, 210, 255) as RGBA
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

/// T.8: a man's tooltip on the HUD - his name and health.
std::string ManTooltip(const Agent& a) {
    return a.name + "  " + std::to_string((int)std::ceil(a.health)) + " / " + std::to_string((int)a.maxHealth);
}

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
    mState = &state;
    mTime = state.time;
    mLayout.Begin(ui, userScale);
    mTooltip.clear();
    HudActions actions;
    DrawMessages(state);
    DrawLeaderBar(state, actions);
    if (state.showStock) DrawStock(state, actions);
    DrawMinimap(state, actions);
    DrawAlertButton(state, actions);
    DrawGoods(state);
    DrawSelected(state, actions);
    DrawBossCorner(state, actions);
    if (!mTooltip.empty())
        mLayout.Text(GetFontTable().Get("HUD", "HelpBar"), Tr(mTooltip), mLayout.Box("Tooltip"), HudAlign::Left, kYellow);
    mState = nullptr;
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
    StanceMark(agent, face);
}

void Hud::StanceMark(const Agent& agent, const HudBox& box) {
    // T.8: a man who is not in the normal stance has its letter in the top right corner of his picture, one who uses
    // medikits by himself a green cross in the bottom right
    const FontSpec& font = GetFontTable().Get("CharacterInfo", "Text");
    if (agent.stance != AgentStance::Normal) {
        const bool aggressive = agent.stance == AgentStance::Aggressive;
        HudBox at = box.Moved(box.w - 2, 0);
        mLayout.Text(font, aggressive ? Tr("A") : Tr("D"), at, HudAlign::Right,
                     aggressive ? UiColor{1.f, 0.35f, 0.25f, 1} : UiColor{0.45f, 0.75f, 1.f, 1});
    }
    if (agent.autoMedikit > 0) {
        HudBox cross = box.Moved(box.w - 9, box.h - 9);
        cross.w = 7;
        cross.h = 2;
        cross = cross.Moved(0, 2.5f);
        mLayout.Rect(cross, {0.3f, 1.f, 0.35f, 1});
        cross = box.Moved(box.w - 6.5f, box.h - 9);
        cross.w = 2;
        cross.h = 7;
        mLayout.Rect(cross, {0.3f, 1.f, 0.35f, 1});
    }
}

void Hud::LevelMarks(const Agent& agent, const HudBox& bar, const HudBox& star) {
    // the way to the next level: a cyan bar (0x4524c0, colour 0x6a8650: the bytes 00 d2 ff ff are RGBA - the
    // original's screenshots show it cyan; campaign review 2.6), full at the top level
    int done = 0, needed = 0;
    levels::Progress(agent, done, needed);
    mLayout.Rect(bar, {0, 0, 0, 0.8f});
    HudBox fill = bar;
    fill.w *= needed > 0 ? (float)done / (float)needed : 1.f;
    mLayout.Rect(fill, kCyan);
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
    unsigned portrait = 0;
    if (icon.empty() && mState)
        for (const auto& [id, texture] : mState->iconPortraits)
            if (id == agent.id) portrait = texture;
    if (!icon.empty()) mLayout.Image(icon, box, selected ? kWhite : UiColor{0.82f, 0.82f, 0.82f, 1});
    else if (portrait) mLayout.Texture(portrait, box, true);   // (Reborn) his live portrait, as the original's small faces
    else mLayout.Rect(box, {0.05f, 0.12f, 0.2f, 1});            // the frame's blue, empty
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
    StanceMark(agent, box);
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
    if (state.capoInCar) {   // the original's yellow "DRIVING" (0x684964) over the lower edge of his picture
        const HudBox& label = mLayout.Box("DrivingLabel");
        const FontSpec font{"impact", 12};
        const std::string text = OriginalText(text::kDrivingLabel);
        HudBox back = label;
        back.w = std::max(label.w, mLayout.TextWidth(font, text) + 4);
        back.x = label.x + (label.w - back.w) * 0.5f;
        mLayout.Rect(back, kYellow);
        mLayout.Text(font, text, back.Moved(back.w * 0.5f, -1), HudAlign::Centre, {0, 0, 0, 1}, false);
    }
    HudBox clickArea = box;
    clickArea.w = 92;   // the frame fills the left part of its 128 x 128 picture
    if (mLayout.Hover(clickArea)) mTooltip = ManTooltip(capo);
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
        if (mLayout.Hover(click)) mTooltip = ManTooltip(a);
        if (mLayout.Clicked(click)) ManClicked(&a, actions);
        shift += leaderStep;
    }

    // his men in a grid of two rows, filled down first; the car's other seats first while he drives
    const HudBox& stepBox = mLayout.Box("CrewStep");
    size_t cell = 0;
    auto place = [&](size_t n) { return std::pair{shift + stepBox.x * (float)(n / 2), stepBox.y * (float)(n % 2)}; };
    for (const Agent* seat : state.capoCarSeats) {
        const auto [dx, dy] = place(cell++);
        const HudBox icon = mLayout.Box("CrewIcon").Moved(dx, dy);
        if (seat) {
            CrewCell(*seat, icon, mLayout.Box("CrewHealth").Moved(dx, dy), "", actions);
        } else {   // an empty seat: a black box in a grey frame
            mLayout.Rect(icon, {0.5f, 0.48f, 0.47f, 1});
            mLayout.Rect(icon.Moved(1, 1).Sized(icon.w - 2, icon.h - 2), {0, 0, 0, 1});
        }
    }
    for (const HudMan& man : state.crew) {
        if (!man.agent) continue;
        if (std::find(state.capoCarSeats.begin(), state.capoCarSeats.end(), man.agent) != state.capoCarSeats.end()) continue;
        const auto [dx, dy] = place(cell++);
        CrewCell(*man.agent, mLayout.Box("CrewIcon").Moved(dx, dy), mLayout.Box("CrewHealth").Moved(dx, dy), man.status, actions);
    }
}

void Hud::CrewCell(const Agent& a, const HudBox& icon, const HudBox& health, const std::string& status, HudActions& actions) {
    ManIcon(a, icon, a.selected);
    // the original's strip: dark green (0, 119, 0), the bar (0, 255, 0 when well) inset by a pixel
    mLayout.Rect(health, {0, 119.f / 255.f, 0, 1});
    const float fraction = HealthOf(a);
    const HudBox bar = health.Moved(1, 1).Sized((health.w - 2) * fraction, health.h - 2);
    mLayout.Rect(bar, fraction > 0.5f ? UiColor{0, 1, 0, 1} : HealthColor(fraction));
    // (Reborn) busy or a status: its icon small in the corner
    const HudBox mark = mLayout.Box("CrewStatus").Moved(icon.x - mLayout.Box("CrewIcon").x, icon.y - mLayout.Box("CrewIcon").y);
    if (a.busy) mLayout.Image(std::string(kUi) + "leaderbar/donotdisturb.png", mark);
    else if (!status.empty()) mLayout.Image(std::string(kUi) + "leaderbar/statusicons/" + status + ".png", mark);
    if (mLayout.Hover(icon)) mTooltip = ManTooltip(a);
    if (mLayout.Clicked(icon)) ManClicked(&a, actions);
}

// ------------------------------------------------------------------------------------------- left column

void Hud::DrawStock(const HudState& state, HudActions& actions) {
    const FontSpec& font = GetFontTable().Get("ResourceBar", "Texts");
    const HudBox& textAt = mLayout.Box("ColumnText");
    auto row = [&](const char* boxName, const std::string& icon, const std::string& text, UiColor color, bool marked,
                   const char* tooltip) {
        const HudBox& box = mLayout.Box(boxName);
        HudBox hover = box;   // T.8: the icon and its number
        hover.w += 60;
        if (mLayout.Hover(hover)) mTooltip = tooltip;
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
    row("Money", "money", money, kWhite, false, "Your family's money");
    row("Medikits", "medkit", std::to_string(state.ammo[3]), kWhite, false, "Medikits: 30 health each (F1)");
    row("Explosives", "timebomb", std::to_string(state.ammo[4]), kWhite, false, "Explosives: bombs and grenades");
    row("Chemicals", "cyanide", std::to_string(state.ammo[5]), kWhite, false, "Chemicals: gas and poison");   // the green poison sign
    // pool 0 (the 100 rounds you start with) shows bullethi.png, pool 2 bulletlo.png - as in the original
    static const char* const kBullets[3][3] = {{"AmmoPool0", "bullethi", "Normal bullets - click: your men fire these"},
                                               {"AmmoPool1", "bulletmid", "Dum-dum bullets: x 1.5 damage - click: your men fire these"},
                                               {"AmmoPool2", "bulletlo", "Explosive bullets: x 2 damage - click: your men fire these"}};
    for (int pool = 0; pool < 3; ++pool) {
        const bool active = pool == state.activePool;
        // the original (0x402ea7): under 100 rounds the number is red, else white - whichever kind is fired
        row(kBullets[pool][0], kBullets[pool][1], std::to_string(state.ammo[pool]), state.ammo[pool] < 100 ? kRed : kWhite, active,
            kBullets[pool][2]);
        if (mLayout.Clicked(mLayout.Box(kBullets[pool][0]))) actions.bulletPoolClicked = pool;   // Q.10: the bullets to fire
    }
    // T.8 (Reborn): the police's wanted level of your family - a street cop's icon and a bar, yellow to red
    if (state.wanted >= 0) {
        const HudBox& icon = mLayout.Box("Wanted");
        if (state.wanted >= 1) {   // wanted: a police light flashes red and blue behind the cop, faster the higher the level
            const float rate = 1.5f + 2.5f * std::min(1.f, state.wanted / 999.f);
            const bool red = std::fmod(mTime * rate, 1.f) < 0.5f;
            HudBox glow = icon.Moved(-3, -3);
            glow.w += 6;
            glow.h += 6;
            mLayout.Rect(glow, red ? UiColor{0.9f, 0.1f, 0.1f, 0.75f} : UiColor{0.15f, 0.35f, 1.f, 0.75f});
        }
        mLayout.Image(std::string(kUi) + "functionbar/character_icons_32x32/streetcop.png", icon);
        mLayout.Text(font, std::to_string((int)std::lround(state.wanted)), icon.Moved(textAt.x, 1), HudAlign::Left,
                     state.wanted >= 1 ? UiColor{1.f, 0.85f - 0.7f * std::min(1.f, state.wanted / 999.f), 0.3f, 1} : kWhite);
        const HudBox& bar = mLayout.Box("WantedBar");
        HudBox frame = bar.Moved(-1, -1);
        frame.w += 2;
        frame.h += 2;
        mLayout.Rect(frame, {0, 0, 0, 0.8f});
        const float level = std::clamp(state.wanted / 999.f, 0.f, 1.f);
        HudBox fill = bar;
        fill.w *= level;
        if (fill.w > 0) mLayout.Rect(fill, {1.f, 0.85f * (1.f - level) + 0.1f, 0.1f, 1});
        HudBox hover = icon;
        hover.w = bar.x + bar.w - icon.x;
        if (mLayout.Hover(hover)) mTooltip = state.wantedTooltip;
    }
}

// ------------------------------------------------------------------------------------------- top right

void Hud::DrawMinimap(const HudState& state, HudActions& actions) {
    if (!state.minimapTexture) return;
    const HudBox& box = mLayout.Box("Minimap");
    mLayout.Texture(state.minimapTexture, box, false);
    if (mLayout.Hover(box)) mTooltip = "The city around the camera - click: the camera goes there";   // T.8
    if (mLayout.Clicked(box)) {   // the camera goes there
        actions.minimapClicked = true;
        mLayout.MouseIn(box, actions.minimapU, actions.minimapV);
    }
}

void Hud::DrawAlertButton(const HudState& state, HudActions& actions) {
    // T.8 (Reborn): the alert history - the minimap's red ring (its first frame; pulsing while an alert is new) and
    // how many alerts are listed
    if (state.alerts < 0) return;
    const HudBox& box = mLayout.Box("AlertButton");
    mLayout.Rect(box, {0, 0, 0, state.alertListOpen ? 0.8f : 0.55f});
    const int frame = state.alertNew ? 3 + (int)(mTime * 8) % 4 : 6;
    const bool hover = mLayout.Hover(box);
    mLayout.Image(std::string(kUi) + "minimap/alert.png", box, hover || state.alertNew ? kWhite : UiColor{0.8f, 0.8f, 0.8f, 1},
                  (float)frame / 8.f, 0, (float)(frame + 1) / 8.f, 1);
    const FontSpec& font = GetFontTable().Get("ResourceBar", "Texts");
    mLayout.Text(font, std::to_string(state.alerts), box.Moved(box.w * 0.5f, (box.h - font.size) * 0.5f), HudAlign::Centre,
                 kWhite);
    if (hover) mTooltip = TrF("The last alerts [%1] - click one: the camera goes there", {state.alertKey});
    if (hover && mUi->Clicked()) actions.alertsClicked = true;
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
    if (state.car) {
        DrawCarBar(state, actions);
        return;
    }
    if (state.selected.empty()) return;
    const Agent& a = *state.selected.front();
    const FontSpec& font = GetFontTable().Get("CharacterInfo", "Text");
    const HudBox& textAt = mLayout.Box("PanelText");
    Portrait(a, state.selectedPortrait, "boss", mLayout.Box("SelectedPortrait"), mLayout.Box("SelectedFace"), mLayout.Box("SelectedHealth"), true);
    LevelMarks(a, mLayout.Box("SelectedXp"), mLayout.Box("SelectedStar"));
    // the bars open his info window (0x455370)
    HudBox bars = mLayout.Box("SelectedHealth");
    bars.y += 4;
    bars.h = 18;
    if (mLayout.Hover(bars)) mTooltip = OriginalTextRaw(text::kHelpSkillBar);
    if (mLayout.Clicked(bars)) actions.infoClicked = true;
    HudBox portraitArea = mLayout.Box("SelectedPortrait");
    portraitArea.w = 92;
    if (mLayout.Hover(portraitArea)) mTooltip = ManTooltip(a);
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
        if (mLayout.Hover(icon)) mTooltip = ManTooltip(*state.selected[i]);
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
                                                                 : Button{HudFunction::PrimaryAttack, "primaryattack", text::kHelpSecondaryAttack}};
    // place 4: hold fire / auto attack (the icon shows what they do now). (Campaign review 2.6: the original's
    // screenshots show places 0 - 3 and one crosshair at place 5's x, the target button; place 4 was not shown there.)
    const Button holdFire = state.holdFire == HudMix::All    ? Button{HudFunction::HoldFire, "hold_fire", text::kHelpAutoAttack}
                            : state.holdFire == HudMix::Some ? Button{HudFunction::HoldFire, "attack_hold", text::kHelpHoldFireAll}
                                                             : Button{HudFunction::HoldFire, "attack", text::kHelpHoldFire};
    const float step = mLayout.Box("FunctionStep").x;
    for (size_t i = 0; i < std::size(kButtons); ++i) {
        if (i == 3 && !state.anySecondary) continue;   // place 3 only when one of them has a secondary attack (vfunc +0x94)
        const std::string tip = OriginalTextRaw(kButtons[i].tooltip);
        if (FunctionButton(mLayout.Box("FunctionBar").Moved(step * (float)i, 0), kButtons[i].icon, tip, false))
            actions.function = kButtons[i].function;
    }
    if (FunctionButton(mLayout.Box("HoldFireButton"), holdFire.icon, OriginalTextRaw(holdFire.tooltip), false))
        actions.function = holdFire.function;
    DrawStanceButtons(state, actions);
    // the target button (place 5): the next left click names the man to attack
    if (FunctionButton(mLayout.Box("TargetButton"), "attack", "Attack: click the target", state.targetMode))
        actions.function = HudFunction::Target;
}

bool Hud::FunctionButton(const HudBox& box, const std::string& icon, const std::string& tooltip, bool pressed) {
    const bool hover = mLayout.Hover(box);
    if (icon.empty()) {   // an empty place: functionbar/frame.png (the light blue frame, dark inside)
        mLayout.Image(std::string(kUi) + "functionbar/frame.png", box);
    } else {
        mLayout.Image(std::string(kUi) + "functionbar/" + icon + ".png", box, hover ? kWhite : UiColor{0.88f, 0.88f, 0.88f, 1});
    }
    if (pressed) {
        HudBox around = box.Moved(-3, -3);
        around.w += 6;
        around.h += 6;
        mLayout.Image(std::string(kUi) + "ammobar/ammomarker.png", around);
    }
    if (hover && !tooltip.empty()) mTooltip = tooltip;
    return hover && !icon.empty() && mUi->Clicked();
}

void Hud::DrawCarBar(const HudState& state, HudActions& actions) {
    // campaign review 2.9, the original's screenshot of a car: its bar has the get-out icon in place 0 and three empty
    // places, the people inside follow where place 4 stands; no portrait panel
    const float step = mLayout.Box("FunctionStep").x;
    for (int i = 0; i < 4; ++i) {
        const HudBox box = mLayout.Box("FunctionBar").Moved(step * (float)i, 0);
        if (i == 0) {
            if (FunctionButton(box, state.carPassengers.empty() ? "" : "vehicle_leave_all", state.carTooltip, false))
                actions.carLeaveClicked = true;
        } else {
            FunctionButton(box, "", "", false);
        }
    }
    const HudBox& first = mLayout.Box("CarPassengers");
    for (size_t i = 0; i < state.carPassengers.size() && i < 8; ++i) {
        const Agent& a = *state.carPassengers[i];
        const HudBox icon = first.Moved(step * (float)i, 0);
        ManIcon(a, icon, false);
        if (mLayout.Hover(icon)) mTooltip = ManTooltip(a);
    }
}

void Hud::DrawStanceButtons(const HudState& state, HudActions& actions) {
    // T.8 (Reborn): the stance - the original's function bar pictures: the eye (watching: normal), the skull
    // (aggressive), the boarded-up door of "to the mattresses" (defensive) - and the medikit he uses by himself (dim:
    // never, else the share of health it starts at)
    const std::string folder = std::string(kUi) + "functionbar/";
    const HudBox& stance = mLayout.Box("StanceButton");
    const bool stanceHover = mLayout.Hover(stance);
    static const char* const kStanceIcons[3] = {"patrol", "contract", "matresses"};
    mLayout.Image(folder + kStanceIcons[std::clamp(state.stance, 0, 2)] + ".png", stance,
                  stanceHover ? kWhite : UiColor{0.88f, 0.88f, 0.88f, 1});
    static const char* const kStanceTips[3] = {
        "Stance: normal - fights who comes within reach, stays where he is [%1]: the next stance",
        "Stance: aggressive - goes after every enemy he sees [%1]: the next stance",
        "Stance: defensive - goes after attackers near where he was put, then back [%1]: the next stance"};
    if (stanceHover) mTooltip = TrF(kStanceTips[std::clamp(state.stance, 0, 2)], {state.stanceKey});
    if (stanceHover && mUi->Clicked()) actions.stanceClicked = true;

    const HudBox& medikit = mLayout.Box("AutoMedikitButton");
    const bool medikitHover = mLayout.Hover(medikit);
    const bool on = state.autoMedikit > 0;
    mLayout.Image(folder + "med_kit.png", medikit,
                  on ? (medikitHover ? kWhite : UiColor{0.88f, 0.88f, 0.88f, 1}) : UiColor{0.4f, 0.4f, 0.4f, medikitHover ? 1.f : 0.85f});
    const std::string percent = std::to_string((int)std::lround(state.autoMedikit * 100)) + "%";
    if (on)
        mLayout.Text(GetFontTable().Get("CharacterInfo", "Text"), percent, medikit.Moved(medikit.w, medikit.h - 14), HudAlign::Right,
                     kWhite);
    if (medikitHover)
        mTooltip = on ? TrF("Medikit by himself below %1 health - click: change", {percent})
                      : std::string("Medikit by himself: off - click: on");
    if (medikitHover && mUi->Clicked()) actions.autoMedikitClicked = true;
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
        if (mLayout.Hover(box)) mTooltip = "Your boss - click: call him";   // T.8
        if (mLayout.Clicked(box)) actions.bossClicked = true;
    }
    if (state.bossPhone) {
        DrawTelephone(state, actions);
        return;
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

void Hud::DrawTelephone(const HudState& state, HudActions& actions) {
    // the original's TelephoneView (gangland.exe 0x47f6d0 builds it, 0x47fbd0 updates it every frame): the phone in the
    // bottom right corner - phone_00 at rest, while it rings a random one of phone_00 - 02 every frame of the first 3 s
    // of each 5 s ring, phoneoff during a call; the panel over it right-aligned 20 px from the edge, 16 px a line
    const HudBox& box = mLayout.Box("TelephonePanel");
    std::string picture = "telephoneview/phone_00.dds";
    if (state.phoneOffHook) picture = "telephoneview/phoneoff.dds";
    else if (state.phoneRinging && std::fmod(mTime, 5.f) < 3.f)
        picture = "telephoneview/phone_0" + std::to_string((int)(mTime * 30) * 7 % 3) + ".dds";
    mLayout.Image(std::string(kUi) + picture, box);
    if (mLayout.Hover(box)) mTooltip = state.phoneRinging ? "Answer the phone" : state.phoneOffHook ? "Hang up" : "Your telephone";
    if (mLayout.Clicked(box)) actions.phoneClicked = true;
    const FontSpec& font = GetFontTable().Get("TelephoneView", "InfoLine");
    HudBox line = mLayout.Box("TasksText");
    const float step = mLayout.Box("TasksStep").y;
    mLayout.Text(font, OriginalText(text::kTasks), line, HudAlign::Right, kTasksColour);
    for (size_t i = 0; i < state.tasks.size() && i < 2; ++i) {   // the panel's lines 1 and 2 (0x47fe83)
        line = line.Moved(0, step);
        mLayout.Text(font, Tr(state.tasks[i]), line, HudAlign::Right, kTaskGold);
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
