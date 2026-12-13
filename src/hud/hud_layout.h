// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  hud/hud_layout.h - Where the in-game HUD's elements sit: the original's corners, in its pixel size
// =====================================================================================================
//  The original draws its HUD at a fixed pixel size in the four corners of the screen, so the centre
//  stays free for the city (measured from screenshots of gangland.exe at 1600 x 1200, see
//  docs/milestone8_gui_plan.md). Reborn keeps those sizes as "reference pixels" and scales them with the
//  window height:
//
//      scale = window height / 1200 * the player's HUD size setting (Settings: [Interface] HudScale)
//
//  so a 4K screen shows the same picture as the original at 1600 x 1200.
//
//  Every element is a box: an anchor corner and its distance from that corner, in reference pixels:
//      x  = from the left edge (Left anchors) / from the right edge to the box's left side (Right anchors)
//           / from the middle of the screen (TopCentre, Centre)
//      y  = from the top edge (Top anchors)   / from the bottom edge to the box's top (Bottom anchors)
//           / from the middle of the screen (Centre)
//
//  The boxes have built-in defaults (HudLayout::Defaults) and can be moved by a mod with
//  data/reborn/hud_layout.ini:
//
//      [CapoPortrait]
//      Anchor = TopLeft          TopLeft | TopRight | BottomLeft | BottomRight | TopCentre | Centre
//      X = 4
//      Y = 2
//      W = 128
//      H = 128
//
//  Drawing goes through the Ui (ui/ui.h); HudLayout converts reference pixels into the Ui's canvas units.
//  It also remembers where the HUD drew this frame, so a click there does not reach the city (Contains).
// =====================================================================================================
#pragma once

#include "ui/font_table.h"
#include "ui/ui.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace reborn {

enum class HudAnchor { TopLeft, TopRight, BottomLeft, BottomRight, TopCentre, Centre };
enum class HudAlign { Left, Right, Centre };

struct HudBox {
    HudAnchor anchor = HudAnchor::TopLeft;
    float x = 0, y = 0, w = 0, h = 0;   // reference pixels

    /// The same box moved by (dx, dy) reference pixels (dy > 0 = further down the screen).
    HudBox Moved(float dx, float dy) const;
    /// The same box with another size (its anchor point kept).
    HudBox Sized(float width, float height) const {
        HudBox b = *this;
        b.w = width;
        b.h = height;
        return b;
    }
};

class HudLayout {
public:
    static constexpr float kReferenceHeight = 1200.f;   // the original's screen the numbers come from

    /// Loads the defaults and the optional data/reborn/hud_layout.ini.
    void Load();
    /// A named box ("CapoPortrait", "MoneyIcon" ...; see Defaults()). Unknown names give an empty box.
    const HudBox& Box(const std::string& name) const;

    /// Starts a frame: the window size comes from the Ui (call between ui.Begin and ui.End).
    void Begin(Ui& ui, float userScale);
    float Scale() const { return mScale; }

    // --- drawing (reference pixels)
    void Image(const std::string& path, const HudBox& box, UiColor color = {}, float u0 = 0, float v0 = 0, float u1 = 1,
               float v1 = 1);
    void Rect(const HudBox& box, UiColor color);
    /// A GL texture (a rendered portrait); `flipped` for render targets (stored bottom-up).
    void Texture(unsigned texture, const HudBox& box, bool flipped, UiColor color = {});
    /// Text with the original's 1 px shadow; `size` comes from fonts.ini; (x, y) is the left/right/centre
    /// point of the text's top.
    void Text(const FontSpec& font, const std::string& text, const HudBox& at, HudAlign align, UiColor color,
              bool shadow = true);
    float TextWidth(const FontSpec& font, const std::string& text);   // reference pixels

    // --- mouse
    bool Hover(const HudBox& box) const;
    bool Clicked(const HudBox& box) const { return Hover(box) && mUi->Clicked(); }
    /// Hover() with the button sounds (Ui::Pressable).
    bool Pressable(const HudBox& box);
    /// Where the mouse is inside a box: 0..1 from its left / top edge.
    void MouseIn(const HudBox& box, float& u, float& v) const;
    /// Marks a box as HUD (clicks on it belong to the HUD). Image/Rect do this by themselves.
    void Claim(const HudBox& box);
    /// True if the window pixel lay on the HUD last frame.
    bool Contains(int windowX, int windowY) const;
    /// Word-wrapped text inside `box` (its width; lines `lineSpacing` x the font size apart); returns the height used in reference pixels.
    float TextBox(const FontSpec& font, const std::string& text, const HudBox& box, UiColor color,
                  float lineSpacing = 1.15f);

    /// A box in the Ui's canvas units (for code that draws with the Ui directly).
    struct CanvasRect {
        float x, y, w, h;
    };
    CanvasRect ToCanvas(const HudBox& box) const;

private:
    /// The loaded font nearest to the wanted size and the Ui text scale that gives exactly that size.
    const UiFont* Font(const FontSpec& font, float& uiScale);

    std::unordered_map<std::string, HudBox> mBoxes;
    Ui* mUi = nullptr;
    float mScale = 1, mWindowWidth = 0, mWindowHeight = 0;
    std::vector<CanvasRect> mClaimed, mClaimedLastFrame;   // window pixels
};

}  // namespace reborn
