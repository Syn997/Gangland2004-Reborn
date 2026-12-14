// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  ui/ui.h - 2D drawing and immediate-mode widgets for menus and the HUD
// =====================================================================================================
//  The original menus are laid out on a 1024 x 768 canvas. Reborn keeps that: every coordinate in
//  this API is in canvas units, and the canvas is scaled (letterboxed) into the window. Wider windows
//  show extra space left and right (VisibleLeft() < 0).
//
//  Artwork and fonts come from the game itself:
//      images  data/user_interface/**.png / .tga / .dds
//      fonts   data/fonts/ansi/<face>/<size>.mmf   (Font("impact", 19) picks the closest size); drawn sharp
//              from the system's TrueType font of that face when there is one (UiFont, "Sharp text")
//
//  Immediate mode: widgets are functions that draw and return whether they were clicked. Their labels are
//  English and shown in the player's language (core/localization.h: Tr).
//
//      ui.Begin(window, mouse);
//      if (ui.Button("START", 690, 680, 200, 48)) StartGame();
//      ui.Text(ui.Font("impact", 19), "Hello", 20, 20, kGold);
//      ui.End();
// =====================================================================================================
#pragma once

#include "render/gpu.h"
#include "render/ui_batch.h"
#include "ui/font_table.h"

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace reborn {

struct UiColor {
    float r = 1, g = 1, b = 1, a = 1;
};

struct UiImage {
    gpu::Texture texture = 0;
    int width = 0, height = 0;
};

struct UiTrueType;

struct UiFont {
    struct Glyph {
        float u0, v0, u1, v1;
        float advance;
    };
    gpu::Texture texture = 0;    // single-channel coverage atlas
    int atlasWidth = 0, atlasHeight = 0;
    float size = 0;              // line height in pixels
    int nominal = 0;             // the size in the file name (data/fonts/ansi/impact/19.mmf -> 19)
    Glyph glyphs[256] = {};

    // Sharp text (milestone R): the game's fonts are bitmaps of 12 - 50 pixels, blurred when the canvas is scaled
    // up to Full HD or 4K. The same face from the system's TrueType font (Windows\Fonts\impact.ttf ...) is fitted
    // to the bitmap's advances and baseline and drawn at the screen's pixel size; without it, the bitmap.
    struct SharpGlyph {
        float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
        float left = 0, top = 0, width = 0, height = 0;   // canvas units at text scale 1, from the pen / line top
        bool ok = false;                                  // false: the TrueType font lacks it (the bitmap's)
    };
    struct SharpAtlas {
        gpu::Texture texture = 0;
        int width = 0, height = 0;
        float pixelsPerUnit = 0;   // screen pixels per canvas unit it was drawn for
        SharpGlyph glyphs[256];
    };
    std::shared_ptr<UiTrueType> trueType;
    float trueTypeScale = 0;           // canvas units per font unit
    float baseline = 0;                // canvas units from the top of the line
    float trueTypeAdvance[256] = {};   // canvas units (the TrueType font's own, fitted)
    mutable std::vector<std::unique_ptr<SharpAtlas>> sharp;
};

/// Mouse state for one frame, in window pixels.
struct UiInput {
    int mouseX = 0, mouseY = 0;
    bool mouseDown = false;      // left button held
    bool clicked = false;        // left button pressed this frame
};

/// Asset paths of the widget look (all from the original game).
struct UiTheme {
    std::string arrowLeft = "data/user_interface/preplay/arrowleft.png";
    std::string arrowRight = "data/user_interface/preplay/arrowright.png";
    std::string inputField = "data/user_interface/preplay/profileview/inputfield.png";
    std::string buttonNormal = "data/user_interface/preplay/main_button_normal.png";
    std::string buttonHover = "data/user_interface/preplay/main_button_over.png";
    std::string buttonPressed = "data/user_interface/preplay/main_button_clicked.png";
    std::string cursor = "data/user_interface/cursor_default.png";
    std::string widgetFont = "impact";
    int widgetFontSize = 19;
};

/// Decodes a picture of the game (PNG / TGA / DDS through the Vfs) into RGBA8, top row first.
bool LoadImageRgba(const std::string& vfsPath, std::vector<uint8_t>& rgba, int& width, int& height);

class Ui {
public:
    static constexpr float kCanvasWidth = 1024.f, kCanvasHeight = 768.f;

    Ui() = default;
    ~Ui();
    Ui(const Ui&) = delete;
    Ui& operator=(const Ui&) = delete;

    bool Init();
    UiTheme& Theme() { return mTheme; }

    /// Starts 2D drawing into a window of drawable size width x height.
    void Begin(int drawableWidth, int drawableHeight, const UiInput& input);
    void End();

    // --- resources (cached; null if missing)
    const UiImage* Image(const std::string& vfsPath);
    /// Colour from one image, alpha from the brightness of another (the game's logo + glow mask).
    const UiImage* ImageMasked(const std::string& colorPath, const std::string& maskPath);
    UiFont* Font(const std::string& face, int size);
    /// The font fonts.ini names for a kind of text: ui.Font(GetFontTable().Get("NPCDialog", "Texts")).
    UiFont* Font(const FontSpec& spec) { return Font(spec.face, spec.size); }
    /// An image from a file on disk (save game thumbnails); ForgetFile() drops the cached copy after
    /// the file was rewritten or deleted.
    const UiImage* ImageFile(const std::string& diskPath);
    void ForgetFile(const std::string& diskPath);
    /// Drops every cached picture (after a language change: the copy's pictures replace some originals).
    void ForgetImages();
    /// Sharp text (UiFont): on by default; the folders searched for the TrueType fonts besides the system's.
    void SetSharpText(bool sharp) { mSharpText = sharp; }
    bool SharpText() const { return mSharpText; }
    void SetFontFolders(const std::vector<std::string>& folders) { mFontFolders = folders; }

    // --- drawing (canvas units)
    void SetAdditive(bool additive);
    void Rect(float x, float y, float w, float h, UiColor color);
    void Draw(const UiImage* image, float x, float y, float w, float h, UiColor color = {},
              float u0 = 0, float v0 = 0, float u1 = 1, float v1 = 1);
    /// Text, TextCentered, TextBox and TextWidth translate the text (Tr) first; the Raw versions draw it as it is.
    float TextWidth(const UiFont* font, const std::string& text, float scale = 1.f) const;
    float TextWidthRaw(const UiFont* font, const std::string& text, float scale = 1.f) const;
    void Text(const UiFont* font, const std::string& text, float x, float y, UiColor color, float scale = 1.f);
    void TextRaw(const UiFont* font, const std::string& text, float x, float y, UiColor color, float scale = 1.f);
    void TextCentered(const UiFont* font, const std::string& text, float centreX, float y, UiColor color,
                      float scale = 1.f);
    /// Word-wrapped text; returns the height used. lineHeight 0: 1.25 x the font's size. maxLines > 0: at most that
    /// many lines, the last one ending in "..." when the text goes on.
    float TextBox(const UiFont* font, const std::string& text, float x, float y, float width, UiColor color,
                  float scale = 1.f, float lineHeight = 0.f, int maxLines = 0);
    /// The lines TextBox would draw (translated, word-wrapped to `width`).
    std::vector<std::string> WrapText(const UiFont* font, const std::string& text, float width, float scale = 1.f) const;
    void DrawCursor();

    // --- widgets
    bool Button(const std::string& label, float x, float y, float w, float h, bool enabled = true);
    bool ListItem(const std::string& label, float x, float y, float w, float h, bool selected);
    /// A settings row: label on the left, "< value >" on the right. Returns -1 / +1 when an arrow (or the
    /// row itself, = +1) was clicked, 0 otherwise.
    int Selector(const std::string& label, const std::string& value, float x, float y, float w, float h,
                 bool enabled = true);
    /// A settings row with a 0..1 slider; drags change `value`. Returns true while it changes.
    bool Slider(const std::string& label, float& value, float x, float y, float w, float h);
    /// A bare slider bar without label or number (the SANDBOX's rows draw their own): drags change `value` (0..1).
    /// `id` names it while it is dragged. True while it changes.
    bool SliderBar(const std::string& id, float& value, float x, float y, float w, float h);
    /// A text input box (the text itself is edited by the caller from SDL text events).
    void TextField(const std::string& text, float x, float y, float w, float h, bool focused, bool caretVisible);
    /// A framed panel with an optional heading (the original rounded dialog frame look).
    void Panel(float x, float y, float w, float h, const std::string& heading = "");

    // --- the main menu's widgets (milestone X, docs/design/main_menu_mockup.html)
    /// A filled rectangle with rounded corners; the second form shades it from `top` to `bottom`.
    void RoundRect(float x, float y, float w, float h, float radius, UiColor color);
    void RoundRect(float x, float y, float w, float h, float radius, UiColor top, UiColor bottom);
    /// The outline of a rounded rectangle, `thickness` units wide, inside x, y, w, h.
    void RoundFrame(float x, float y, float w, float h, float radius, float thickness, UiColor color);
    /// A dark panel in a rounded cyan frame with its heading on the top border (Panel has the heading inside).
    void Frame(float x, float y, float w, float h, const std::string& heading = "");
    /// A tab of the top bar on the original's button art; the active one glows. True when clicked.
    bool Tab(const std::string& label, float x, float y, float w, float h, bool active);
    /// A small framed button: a sub-tab on the stage's rail (the active one white, a disabled one grey).
    bool SubTab(const std::string& label, float x, float y, float w, float h, bool active, bool enabled = true);
    /// A small button of the top bar (MODS, SETTINGS, QUIT): dim, `accent` under the mouse and while active.
    bool ToolButton(const std::string& label, float x, float y, float w, float h, bool active, UiColor accent);
    /// A card of the strip: a dark rounded box that rises 2 units under the mouse; `lift` gets that offset for what
    /// the caller draws on it. True when clicked.
    bool Card(float x, float y, float w, float h, bool selected, bool enabled = true, float* lift = nullptr);
    /// The one primary action of a menu screen (PLAY, START): gold and glowing.
    bool PrimaryButton(const std::string& label, float x, float y, float w, float h, bool enabled = true);
    /// A rounded choice with a coloured border (the campaign's difficulty); the selected one is filled.
    bool Pill(const std::string& label, float x, float y, float w, float h, UiColor border, bool selected);
    /// Text shrunk to fit `width` (German labels are longer), from x or centred in x .. x + width; translated (Tr)
    /// first, the Raw version draws names and other texts as they are.
    void TextFit(const UiFont* font, const std::string& text, float x, float y, float width, UiColor color,
                 float scale = 1.f, bool centred = false);
    void TextFitRaw(const UiFont* font, const std::string& text, float x, float y, float width, UiColor color,
                    float scale = 1.f, bool centred = false);

    // --- input in canvas units
    float MouseX() const { return mMouseX; }
    float MouseY() const { return mMouseY; }
    bool Hover(float x, float y, float w, float h) const {
        return !mInputBlocked && mMouseX >= x && mMouseX < x + w && mMouseY >= y && mMouseY < y + h;
    }
    bool Clicked() const { return mClicked && !mInputBlocked; }
    /// Hover() for something pressable, with the original's button sounds (0x4407c0 / 0x4408b0): highlight.wav
    /// when the mouse moves onto it, click.wav when it is clicked.
    bool Pressable(float x, float y, float w, float h, bool enabled = true);
    /// While blocked, widgets ignore the mouse (screens under a confirmation box).
    void BlockInput(bool blocked) { mInputBlocked = blocked; }
    /// The app's clock in seconds (the menu's glows breathe with it).
    void SetTime(float seconds) { mTime = seconds; }
    /// What is drawn from now on is faded to `alpha` and moved down `dy` units (the menu's panels fading in on a
    /// tab change); Begin resets it.
    void SetFade(float alpha, float dy) {
        mFadeAlpha = alpha;
        mFadeDy = dy;
    }
    /// Enter on a menu screen: the next PrimaryButton drawn and enabled this frame counts as clicked.
    void PressPrimary() { mPrimaryPressed = true; }
    /// The label of the Selector or Slider under the mouse this frame (SETTINGS explains it), else empty.
    const std::string& HoveredRow() const { return mHoveredRow; }

    // --- canvas placement inside the window
    float Scale() const { return mScale; }
    float OffsetX() const { return mOffsetX; }
    float OffsetY() const { return mOffsetY; }
    /// Canvas x of the window's left edge (negative on wide screens) and the full visible width.
    float VisibleLeft() const { return -mOffsetX / mScale; }
    float VisibleWidth() const { return kCanvasWidth + 2 * mOffsetX / mScale; }
    float VisibleTop() const { return -mOffsetY / mScale; }
    float VisibleHeight() const { return kCanvasHeight + 2 * mOffsetY / mScale; }
    /// Window drawable pixels <-> canvas units.
    float ToCanvasX(float pixelX) const { return (pixelX - mOffsetX) / mScale; }
    float ToCanvasY(float pixelY) const { return (pixelY - mOffsetY) / mScale; }
    float ToPixelX(float canvasX) const { return canvasX * mScale + mOffsetX; }
    float ToPixelY(float canvasY) const { return canvasY * mScale + mOffsetY; }

private:
    void Quad(gpu::Texture texture, float x, float y, float w, float h, float u0, float v0, float u1, float v1,
              UiColor color, bool coverageTexture);
    std::unique_ptr<UiFont> LoadFont(const std::string& vfsPath, const std::string& face);
    void AttachTrueType(UiFont& font, const std::string& face, const std::vector<uint8_t>& atlas);
    std::shared_ptr<UiTrueType> TrueTypeFile(const std::string& diskPath);
    const UiFont::SharpAtlas* Sharp(const UiFont& font, float pixelsPerUnit);
    float Advance(const UiFont& font, unsigned char ch) const {
        return mSharpText && font.trueType ? font.trueTypeAdvance[ch] : font.glyphs[ch].advance;
    }
    bool mSharpText = true;
    std::vector<std::string> mFontFolders;
    std::unordered_map<std::string, std::shared_ptr<UiTrueType>> mTrueTypes;

    UiTheme mTheme;
    UiBatch mBatcher;
    gpu::Texture mWhite = 0;
    // quads are collected and drawn together while they share a texture (milestone 9.6: a big fight's health bars
    // and the HUD's letters were a draw call each): x, y, u, v, r, g, b, a, coverage per vertex
    void Flush();
    std::vector<float> mBatch;
    gpu::Texture mBatchTexture = 0;
public:
    /// Draw calls of the 2D layer in the last frame.
    size_t DrawCalls() const { return mLastDrawCalls; }
private:
    size_t mDrawCalls = 0, mLastDrawCalls = 0;
    std::unordered_map<std::string, std::unique_ptr<UiImage>> mImages;
    std::string mDragLabel;   // the slider being dragged (identified by its label)
    std::unordered_map<std::string, std::unique_ptr<UiFont>> mFonts;
    float mScale = 1, mOffsetX = 0, mOffsetY = 0;
    float mMouseX = 0, mMouseY = 0;
    bool mMouseDown = false, mClicked = false;
    bool mInputBlocked = false;
    float mTime = 0;
    float mFadeAlpha = 1, mFadeDy = 0;
    bool mPrimaryPressed = false;
    std::string mHoveredRow;
    uint32_t mHoverKey = 0, mHoverKeyBefore = 0;   // the pressable under the mouse this frame / the last one
};

}  // namespace reborn
