// =====================================================================================================
//  ui/ui.h - 2D drawing and immediate-mode widgets for menus and the HUD
// =====================================================================================================
//  The original menus are laid out on a 1024 x 768 canvas. Reborn keeps that: every coordinate in
//  this API is in canvas units, and the canvas is scaled (letterboxed) into the window. Wider windows
//  show extra space left and right (VisibleLeft() < 0).
//
//  Artwork and fonts come from the game itself:
//      images  data/user_interface/**.png / .tga / .dds
//      fonts   data/fonts/ansi/<face>/<size>.mmf   (Font("impact", 19) picks the closest size)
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

#include "render/gl_api.h"
#include "render/shader.h"
#include "ui/font_table.h"

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace reborn {

struct UiColor {
    float r = 1, g = 1, b = 1, a = 1;
};

struct UiImage {
    GLuint texture = 0;
    int width = 0, height = 0;
};

struct UiFont {
    struct Glyph {
        float u0, v0, u1, v1;
        float advance;
    };
    GLuint texture = 0;          // single-channel coverage atlas
    int atlasWidth = 0, atlasHeight = 0;
    float size = 0;              // line height in pixels
    int nominal = 0;             // the size in the file name (data/fonts/ansi/impact/19.mmf -> 19)
    Glyph glyphs[256] = {};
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
    /// Word-wrapped text; returns the height used.
    float TextBox(const UiFont* font, const std::string& text, float x, float y, float width, UiColor color,
                  float scale = 1.f);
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
    /// A text input box (the text itself is edited by the caller from SDL text events).
    void TextField(const std::string& text, float x, float y, float w, float h, bool focused, bool caretVisible);
    /// A framed panel with an optional heading (the original rounded dialog frame look).
    void Panel(float x, float y, float w, float h, const std::string& heading = "");

    // --- input in canvas units
    float MouseX() const { return mMouseX; }
    float MouseY() const { return mMouseY; }
    bool Hover(float x, float y, float w, float h) const {
        return !mInputBlocked && mMouseX >= x && mMouseX < x + w && mMouseY >= y && mMouseY < y + h;
    }
    bool Clicked() const { return mClicked && !mInputBlocked; }
    /// While blocked, widgets ignore the mouse (screens under a confirmation box).
    void BlockInput(bool blocked) { mInputBlocked = blocked; }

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
    void Quad(GLuint texture, float x, float y, float w, float h, float u0, float v0, float u1, float v1,
              UiColor color, bool coverageTexture);
    std::unique_ptr<UiFont> LoadFont(const std::string& vfsPath);

    UiTheme mTheme;
    ShaderProgram mProgram;
    GLuint mVao = 0, mVbo = 0, mWhite = 0;
    // quads are collected and drawn together while they share a texture (milestone 9.6: a big fight's health bars
    // and the HUD's letters were a draw call each): x, y, u, v, r, g, b, a, coverage per vertex
    void Flush();
    std::vector<float> mBatch;
    GLuint mBatchTexture = 0;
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
};

}  // namespace reborn
