// SPDX-License-Identifier: GPL-3.0-or-later
// hud/hud_layout.cpp - see hud_layout.h
#include "hud/hud_layout.h"

#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"

#include <algorithm>
#include <cmath>

namespace reborn {

namespace {

using A = HudAnchor;

/// The original's HUD, measured from gangland.exe screenshots at 1600 x 1196 (window client area): the icons
/// were found by matching the game's own pictures against the screenshot (exact to the pixel).
/// Bottom anchors count from the bottom edge (1196) to the box's top.
const std::vector<std::pair<const char*, HudBox>>& Defaults() {
    static const std::vector<std::pair<const char*, HudBox>> boxes = {
        // --- top left: the capo (leaderbar/boss_background.png, 128 x 128 with the frame in its left part)
        {"CapoPortrait", {A::TopLeft, 4, 2, 128, 128}},
        {"CapoFace", {A::TopLeft, 7, 5, 86, 86}},          // the picture inside the frame's blue window
        {"CapoHealth", {A::TopLeft, 9, 97, 82, 4}},        // green bar in the frame's black strip
        {"CapoXp", {A::TopLeft, 9, 106, 82, 4}},           // yellow: the way to the next level (0x4524c0)
        {"CapoStar", {A::TopLeft, 8, 8, 16, 16}},          // leaderbar/staranim.dds, a second one 16 px right
        // the caposottos: leaderbar/child_background.png panels (92 x 116 of the 128 x 128 picture) right of the
        // capo, 94 px apart (0x44ff60: at 94 / 188 / 282 in the bar); portrait 86 x 70 at 4, 6 (0x450fc3)
        {"CaposottoPanel", {A::TopLeft, 98, 2, 128, 128}},
        {"CaposottoFace", {A::TopLeft, 102, 8, 86, 70}},
        {"CaposottoHealth", {A::TopLeft, 105, 87, 80, 5}},   // in the panel's black strip (0x409df0: 7, 85)
        {"CaposottoXp", {A::TopLeft, 105, 97, 80, 5}},       // 0x409df0: 7, 96, yellow
        {"CaposottoStar", {A::TopLeft, 103, 10, 16, 16}},    // 0x409df0: 5, 9
        {"CaposottoStep", {A::TopLeft, 94, 0, 0, 0}},        // x = distance between two panels, the men move on as much
        // his men (campaign review 2.6, the original's screenshots): 32 x 32 icons in a grid of two rows, filled
        // down first, 34 px apart; the health strip (dark green, the bar inset by 1 px) over the icon's lower edge
        {"CrewIcon", {A::TopLeft, 108, 4, 32, 32}},
        {"CrewHealth", {A::TopLeft, 108, 32, 32, 5}},
        {"CrewStatus", {A::TopLeft, 124, 4, 16, 16}},      // (Reborn) his status icon, small in the icon's corner
        {"CrewStep", {A::TopLeft, 34, 34, 0, 0}},          // x / y = distance between two columns / rows
        {"DrivingLabel", {A::TopLeft, 31, 76, 36, 11}},    // the yellow "DRIVING" over the capo's picture
        // --- left column: money, medikits, explosives, chemicals, the three kinds of bullets
        {"Money", {A::TopLeft, 2, 144, 32, 32}},
        {"Medikits", {A::TopLeft, 2, 195, 32, 32}},
        {"Explosives", {A::TopLeft, 2, 228, 32, 32}},
        {"Chemicals", {A::TopLeft, 2, 261, 32, 32}},
        {"AmmoPool0", {A::TopLeft, 2, 312, 32, 32}},
        {"AmmoPool1", {A::TopLeft, 2, 345, 32, 32}},
        {"AmmoPool2", {A::TopLeft, 2, 378, 32, 32}},
        {"ColumnText", {A::TopLeft, 40, 7, 0, 0}},         // the number: x / y from the icon's top left
        {"Wanted", {A::TopLeft, 2, 429, 32, 32}},          // T.8: the police's wanted level (a street cop's icon) ...
        {"WantedBar", {A::TopLeft, 40, 451, 60, 5}},       // ... and its bar under the number
        // --- top right: the minimap (milestone 8e) and the goods under it
        {"Minimap", {A::TopRight, 253, -6, 256, 256}},     // minimap.png's glass centred at (1475, 122)
        {"Goods", {A::TopRight, 38, 252, 32, 32}},         // first good; the next ones 40 px lower
        {"GoodsStep", {A::TopRight, 0, 40, 0, 0}},
        {"GoodsText", {A::TopRight, 54, 7, 0, 0}},         // right end of the number (x from the right edge)
        // T.3 / T.4 (Reborn): under the minimap, left of the goods - the game speed (- 2x +) and the roster's pages
        {"SpeedDown", {A::TopRight, 250, 256, 24, 24}},
        {"SpeedLabel", {A::TopRight, 224, 256, 40, 24}},
        {"SpeedUp", {A::TopRight, 182, 256, 24, 24}},
        {"RosterButton", {A::TopRight, 250, 284, 74, 24}},
        {"EmpireButton", {A::TopRight, 174, 284, 78, 24}},
        {"AlertButton", {A::TopRight, 248, 214, 32, 32}},  // T.8: the alert history (left under the minimap's rim)
        // --- bottom left: the selected man
        {"SelectedPortrait", {A::BottomLeft, 4, 179, 128, 128}},
        {"SelectedFace", {A::BottomLeft, 7, 176, 86, 86}},
        {"SelectedHealth", {A::BottomLeft, 9, 82, 82, 4}},
        {"SelectedXp", {A::BottomLeft, 9, 73, 82, 4}},
        {"SelectedStar", {A::BottomLeft, 8, 171, 16, 16}},
        {"WeaponIcon", {A::BottomLeft, 97, 180, 32, 32}},
        {"KillsIcon", {A::BottomLeft, 97, 146, 32, 32}},
        {"PanelText", {A::BottomLeft, 37, 7, 0, 0}},       // number next to an icon: x / y from its top left
        {"OtherSelected", {A::BottomLeft, 4, 216, 32, 32}},   // more selected men: a row above the portrait, 5 px clear of its top edge (179)
        {"FunctionBar", {A::BottomLeft, 2, 53, 32, 32}},   // first button; the next ones 33 px to the right
        {"FunctionStep", {A::BottomLeft, 33, 0, 0, 0}},
        {"HoldFireButton", {A::BottomLeft, 134, 53, 32, 32}},      // place 4: hold fire / auto attack
        {"TargetButton", {A::BottomLeft, 167, 53, 32, 32}},        // place 5 (formats.md: function bar)
        {"StanceButton", {A::BottomLeft, 205, 53, 32, 32}},        // T.8: the stance ...
        {"AutoMedikitButton", {A::BottomLeft, 238, 53, 32, 32}},   // ... and the medikit by himself
        {"CarPassengers", {A::BottomLeft, 167, 53, 32, 32}},       // a car's people (the next 33 px to the right)
        {"Tooltip", {A::BottomLeft, 2, 16, 0, 0}},                 // the help line, yellow, under the function bar
        // --- bottom right: the boss's portrait and the info line (objective, text 0x694db0)
        {"BossPortrait", {A::BottomRight, 131, 128, 128, 128}},
        {"BossEyeLeft", {A::BottomRight, 131 - 41, 128 - 32, 16, 16}},   // vincenzoparts/l1-4 (blinking)
        {"BossEyeRight", {A::BottomRight, 131 - 61, 128 - 32, 16, 16}},
        {"InfoLine", {A::BottomRight, 18, 181, 0, 0}},     // right end of the text
        {"Phone", {A::BottomRight, 200, 84, 64, 64}},       // only while it rings
        // you are the boss (NOBOSS / WAR): the TelephoneView instead (0x47f6d0) - the 128 x 128 phone in the corner, the
        // "Tasks:" panel's right edge 20 px from the screen's, its top 50 px over the phone, 16 px a line
        {"TelephonePanel", {A::BottomRight, 128, 128, 128, 128}},
        {"TasksText", {A::BottomRight, 20, 178, 0, 0}},     // right end of the text
        {"TasksStep", {A::BottomRight, 0, 16, 0, 0}},
        // --- the middle
        {"Messages", {A::TopCentre, 0, 200, 0, 0}},        // on-screen messages (OnScreenMessageList)
        {"MessageStep", {A::TopCentre, 0, 38, 0, 0}},
        // the talk dialog (telephoneview/dialogbackgroundnew*.png), the store manager's deal dialog
        {"NpcDialog", {A::Centre, -256, -128, 512, 256}},   // centred (gangland.exe 0x442263)
        {"DealDialog", {A::TopCentre, -256, 515, 512, 256}},
        // the weapon shop (0x406300): 512 x 475 (its background drawn at 2, 21; the title above it), centred
        {"ShopWindow", {A::Centre, -256, -238, 512, 475}},
        {"CharInfo", {A::Centre, -300, -170, 600, 340}},   // the character window (key G / the bars), centred
    };
    return boxes;
}

HudAnchor ParseAnchor(const std::string& text, HudAnchor fallback) {
    const std::string t = ToLower(Trim(text));
    if (t == "topleft") return A::TopLeft;
    if (t == "topright") return A::TopRight;
    if (t == "bottomleft") return A::BottomLeft;
    if (t == "bottomright") return A::BottomRight;
    if (t == "topcentre" || t == "topcenter") return A::TopCentre;
    if (t == "centre" || t == "center") return A::Centre;
    return fallback;
}

bool IsRight(HudAnchor a) { return a == A::TopRight || a == A::BottomRight; }
bool IsBottom(HudAnchor a) { return a == A::BottomLeft || a == A::BottomRight; }

}  // namespace

HudBox HudBox::Moved(float dx, float dy) const {
    HudBox b = *this;
    b.x += IsRight(anchor) ? -dx : dx;
    b.y += IsBottom(anchor) ? -dy : dy;
    return b;
}

void HudLayout::Load() {
    mBoxes.clear();
    for (const auto& [name, box] : Defaults()) mBoxes[ToLower(name)] = box;
    IniFile ini;
    if (!ini.Load("data/reborn/hud_layout.ini")) return;
    int changed = 0;
    for (const IniFile::Section& section : ini.Sections()) {
        auto it = mBoxes.find(section.name);
        if (it == mBoxes.end()) continue;
        HudBox& b = it->second;
        b.anchor = ParseAnchor(section.Get("anchor"), b.anchor);
        b.x = section.GetFloat("x", b.x);
        b.y = section.GetFloat("y", b.y);
        b.w = section.GetFloat("w", b.w);
        b.h = section.GetFloat("h", b.h);
        ++changed;
    }
    LogInfo("hud: %d boxes moved by data/reborn/hud_layout.ini", changed);
}

const HudBox& HudLayout::Box(const std::string& name) const {
    static const HudBox kEmpty;
    auto it = mBoxes.find(ToLower(name));
    return it != mBoxes.end() ? it->second : kEmpty;
}

void HudLayout::Begin(Ui& ui, float userScale) {
    if (mBoxes.empty()) Load();
    mUi = &ui;
    mWindowWidth = ui.VisibleWidth() * ui.Scale();
    mWindowHeight = ui.VisibleHeight() * ui.Scale();
    mScale = mWindowHeight / kReferenceHeight * std::clamp(userScale, 0.5f, 3.f);
    mClaimedLastFrame.swap(mClaimed);
    mClaimed.clear();
}

HudLayout::CanvasRect HudLayout::ToCanvas(const HudBox& b) const {
    float px = b.x * mScale, py = b.y * mScale;
    if (IsRight(b.anchor)) px = mWindowWidth - px;
    if (b.anchor == A::TopCentre || b.anchor == A::Centre) px = mWindowWidth * 0.5f + px;
    if (b.anchor == A::Centre) py = mWindowHeight * 0.5f + py;
    if (IsBottom(b.anchor)) py = mWindowHeight - py;
    const float s = mScale / mUi->Scale();
    return {mUi->VisibleLeft() + px / mUi->Scale(), mUi->VisibleTop() + py / mUi->Scale(), b.w * s, b.h * s};
}

void HudLayout::Image(const std::string& path, const HudBox& box, UiColor color, float u0, float v0, float u1, float v1) {
    const CanvasRect r = ToCanvas(box);
    if (const UiImage* image = mUi->Image(path)) mUi->Draw(image, r.x, r.y, r.w, r.h, color, u0, v0, u1, v1);
    Claim(box);
}

void HudLayout::Texture(unsigned texture, const HudBox& box, bool flipped, UiColor color) {
    const CanvasRect r = ToCanvas(box);
    UiImage image;
    image.texture = texture;
    mUi->Draw(&image, r.x, r.y, r.w, r.h, color, 0, flipped ? 1.f : 0.f, 1, flipped ? 0.f : 1.f);
    Claim(box);
}

void HudLayout::Rect(const HudBox& box, UiColor color) {
    const CanvasRect r = ToCanvas(box);
    mUi->Rect(r.x, r.y, r.w, r.h, color);
    Claim(box);
}

const UiFont* HudLayout::Font(const FontSpec& spec, float& uiScale) {
    const float pixels = spec.size * mScale;   // wanted size on screen
    const UiFont* font = mUi->Font(spec.face, std::max(1, (int)std::lround(pixels)));
    if (!font) return nullptr;
    const float nominal = font->nominal > 0 ? (float)font->nominal : font->size;
    uiScale = pixels / nominal / mUi->Scale();
    return font;
}

float HudLayout::TextWidth(const FontSpec& spec, const std::string& text) {
    float uiScale = 1;
    const UiFont* font = Font(spec, uiScale);
    return font ? mUi->TextWidth(font, text, uiScale) * mUi->Scale() / mScale : 0;
}

void HudLayout::Text(const FontSpec& spec, const std::string& text, const HudBox& at, HudAlign align, UiColor color,
                     bool shadow) {
    if (text.empty()) return;
    float uiScale = 1;
    const UiFont* font = Font(spec, uiScale);
    if (!font) return;
    const CanvasRect r = ToCanvas(at);
    const float width = mUi->TextWidth(font, text, uiScale);
    const float x = align == HudAlign::Left ? r.x : align == HudAlign::Right ? r.x - width : r.x - width * 0.5f;
    if (shadow) {
        const float one = mScale / mUi->Scale();   // one reference pixel
        mUi->Text(font, text, x + one, r.y + one, {0, 0, 0, color.a * 0.85f}, uiScale);
    }
    mUi->Text(font, text, x, r.y, color, uiScale);
}

void HudLayout::MouseIn(const HudBox& box, float& u, float& v) const {
    const CanvasRect r = ToCanvas(box);
    u = r.w > 0 ? (mUi->MouseX() - r.x) / r.w : 0;
    v = r.h > 0 ? (mUi->MouseY() - r.y) / r.h : 0;
}

float HudLayout::TextBox(const FontSpec& font, const std::string& text, const HudBox& box, UiColor color,
                         float lineSpacing) {
    const float lineHeight = font.size * lineSpacing;
    std::vector<std::string> lines;
    std::string line, word;
    auto flushWord = [&] {
        if (word.empty()) return;
        const std::string candidate = line.empty() ? word : line + " " + word;
        if (!line.empty() && TextWidth(font, candidate) > box.w) {
            lines.push_back(line);
            line = word;
        } else {
            line = candidate;
        }
        word.clear();
    };
    for (char c : text) {
        if (c == ' ' || c == '\n') {
            flushWord();
            if (c == '\n') {
                lines.push_back(line);
                line.clear();
            }
        } else {
            word += c;
        }
    }
    flushWord();
    if (!line.empty()) lines.push_back(line);
    HudBox at = box;
    for (const std::string& l : lines) {
        Text(font, l, at, HudAlign::Left, color);
        at = at.Moved(0, lineHeight);
    }
    return lineHeight * (float)lines.size();
}

bool HudLayout::Pressable(const HudBox& box) {
    const CanvasRect r = ToCanvas(box);
    return mUi->Pressable(r.x, r.y, r.w, r.h);
}

bool HudLayout::Hover(const HudBox& box) const {
    const CanvasRect r = ToCanvas(box);
    return mUi->Hover(r.x, r.y, r.w, r.h);
}

void HudLayout::Claim(const HudBox& box) {
    const CanvasRect r = ToCanvas(box);
    mClaimed.push_back({mUi->ToPixelX(r.x), mUi->ToPixelY(r.y), r.w * mUi->Scale(), r.h * mUi->Scale()});
}

bool HudLayout::Contains(int windowX, int windowY) const {
    for (const CanvasRect& r : mClaimedLastFrame)
        if (windowX >= r.x && windowX < r.x + r.w && windowY >= r.y && windowY < r.y + r.h) return true;
    return false;
}

}  // namespace reborn
