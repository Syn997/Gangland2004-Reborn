// ui/ui.cpp - see ui.h
#include "ui/ui.h"

#include "audio/audio.h"
#include "core/localization.h"
#include "core/log.h"
#include "core/vfs.h"
#include "formats/dds_image.h"
#include "formats/mmf_font.h"

#include "stb_image.h"
#include "stb_truetype.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <vector>

namespace fs = std::filesystem;

namespace reborn {

namespace {

const char* const kUiVertex = R"GLSL(
#version 330 core
layout(location = 0) in vec2 aPosition;   // window pixels, origin top left
layout(location = 1) in vec2 aUv;
layout(location = 2) in vec4 aColor;
layout(location = 3) in float aCoverage;  // 1 = single-channel font atlas: red is the alpha
uniform vec2 uScreen;
out vec2 vUv;
out vec4 vColor;
out float vCoverage;
void main() {
    vUv = aUv;
    vColor = aColor;
    vCoverage = aCoverage;
    gl_Position = vec4(aPosition.x / uScreen.x * 2.0 - 1.0, 1.0 - aPosition.y / uScreen.y * 2.0, 0.0, 1.0);
}
)GLSL";

const char* const kUiFragment = R"GLSL(
#version 330 core
in vec2 vUv;
in vec4 vColor;
in float vCoverage;
uniform sampler2D uTexture;
out vec4 oColor;
void main() {
    vec4 t = texture(uTexture, vUv);
    if (vCoverage > 0.5) t = vec4(1.0, 1.0, 1.0, t.r);
    oColor = t * vColor;
}
)GLSL";

GLuint UploadRgba(const uint8_t* rgba, int width, int height) {
    GLuint texture;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return texture;
}

/// Decodes PNG/TGA (stb_image) or DDS into RGBA8.
bool DecodeImage(const std::vector<uint8_t>& bytes, std::vector<uint8_t>& rgba, int& width, int& height) {
    if (bytes.size() > 4 && std::memcmp(bytes.data(), "DDS ", 4) == 0) {
        DdsImage dds;
        if (!dds.Parse(bytes.data(), bytes.size()) || dds.format == DdsImage::Format::RGBA8) return false;
        width = (int)dds.width;
        height = (int)dds.height;
        rgba.resize((size_t)width * height * 4);
        DecodeDxt(dds.format, dds.width, dds.height, dds.levels[0].data, rgba.data());
        return true;
    }
    int channels = 0;
    uint8_t* pixels = stbi_load_from_memory(bytes.data(), (int)bytes.size(), &width, &height, &channels, 4);
    if (!pixels) return false;
    rgba.assign(pixels, pixels + (size_t)width * height * 4);
    stbi_image_free(pixels);
    return true;
}

// ---- sharp text (UiFont): the TrueType files of the game's faces. Windows' own first, then the names other
// systems give the same or a metric-compatible font (checked against the bitmap's advances before use).
std::vector<std::string> TrueTypeNames(const std::string& face) {
    if (face == "impact") return {"impact.ttf", "Impact.ttf"};
    if (face == "arial")
        return {"arial.ttf", "arialbd.ttf", "Arial.ttf", "Arial_Bold.ttf", "LiberationSans-Regular.ttf",
                "LiberationSans-Bold.ttf"};
    if (face == "timesnewroman")
        return {"times.ttf", "timesbd.ttf", "Times_New_Roman.ttf", "Times_New_Roman_Bold.ttf",
                "LiberationSerif-Regular.ttf", "LiberationSerif-Bold.ttf"};
    if (face == "verdana") return {"verdana.ttf", "verdanab.ttf", "Verdana.ttf", "Verdana_Bold.ttf"};
    if (face == "palatinolinotype") return {"pala.ttf", "palab.ttf"};
    return {};   // terminalbold: a bitmap font on Windows as well
}

std::vector<std::string> SystemFontFolders() {
    std::vector<std::string> folders;
#ifdef _WIN32
    const char* windows = std::getenv("WINDIR");
    if (!windows) windows = std::getenv("SystemRoot");
    folders.push_back(std::string(windows ? windows : "C:\\Windows") + "\\Fonts");
    if (const char* local = std::getenv("LOCALAPPDATA")) folders.push_back(std::string(local) + "\\Microsoft\\Windows\\Fonts");
#else
    for (const char* folder : {"/usr/share/fonts/truetype/msttcorefonts", "/usr/share/fonts/truetype/liberation",
                               "/usr/share/fonts/truetype/liberation2", "/Library/Fonts", "/System/Library/Fonts/Supplemental"})
        folders.push_back(folder);
    if (const char* home = std::getenv("HOME")) folders.push_back(std::string(home) + "/.fonts");
#endif
    return folders;
}

/// The game's text is Windows-1252: its codes 0x80 - 0x9f as Unicode (0: none).
int AnsiToUnicode(int code) {
    static const int k80[32] = {0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
                                0x2039, 0x0152, 0, 0x017D, 0, 0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
                                0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178};
    return code >= 0x80 && code < 0xa0 ? k80[code - 0x80] : code;
}

}  // namespace

struct UiTrueType {
    std::vector<uint8_t> data;
    stbtt_fontinfo info{};
    std::string path;
};

bool LoadImageRgba(const std::string& vfsPath, std::vector<uint8_t>& rgba, int& width, int& height) {
    std::vector<uint8_t> bytes;
    return GetVfs().Read(vfsPath, bytes) && DecodeImage(bytes, rgba, width, height);
}

Ui::~Ui() {
    for (auto& entry : mImages)
        if (entry.second) glDeleteTextures(1, &entry.second->texture);
    for (auto& entry : mFonts) {
        if (!entry.second) continue;
        glDeleteTextures(1, &entry.second->texture);
        for (auto& atlas : entry.second->sharp) glDeleteTextures(1, &atlas->texture);
    }
    if (mWhite) glDeleteTextures(1, &mWhite);
    if (mVbo) glDeleteBuffers(1, &mVbo);
    if (mVao) glDeleteVertexArrays(1, &mVao);
}

bool Ui::Init() {
    if (!mProgram.Build("ui", kUiVertex, kUiFragment)) return false;

    glGenVertexArrays(1, &mVao);
    glBindVertexArray(mVao);
    glGenBuffers(1, &mVbo);
    glBindBuffer(GL_ARRAY_BUFFER, mVbo);
    constexpr GLsizei stride = 9 * sizeof(float);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, stride, (const void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, stride, (const void*)(2 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, stride, (const void*)(4 * sizeof(float)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, stride, (const void*)(8 * sizeof(float)));
    glBindVertexArray(0);

    const uint8_t white[4] = {255, 255, 255, 255};
    mWhite = UploadRgba(white, 1, 1);
    return true;
}

// ----------------------------------------------------------------------------------------- resources

const UiImage* Ui::Image(const std::string& path) {
    const std::string key = Vfs::Normalize(path);
    auto it = mImages.find(key);
    if (it != mImages.end()) return it->second.get();

    std::unique_ptr<UiImage> image;
    std::vector<uint8_t> bytes, rgba;
    int width = 0, height = 0;
    if (GetVfs().Read(key, bytes) && DecodeImage(bytes, rgba, width, height)) {
        image = std::make_unique<UiImage>();
        image->width = width;
        image->height = height;
        image->texture = UploadRgba(rgba.data(), width, height);
    } else {
        LogWarn("ui image not found: %s", key.c_str());
    }
    return mImages.emplace(key, std::move(image)).first->second.get();
}

const UiImage* Ui::ImageFile(const std::string& diskPath) {
    const std::string key = "file:" + diskPath;
    auto it = mImages.find(key);
    if (it != mImages.end()) return it->second.get();

    std::unique_ptr<UiImage> image;
    std::ifstream in(fs::u8path(diskPath), std::ios::binary);
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::vector<uint8_t> rgba;
    int width = 0, height = 0;
    if (!bytes.empty() && DecodeImage(bytes, rgba, width, height)) {
        image = std::make_unique<UiImage>();
        image->width = width;
        image->height = height;
        image->texture = UploadRgba(rgba.data(), width, height);
    }
    return mImages.emplace(key, std::move(image)).first->second.get();
}

void Ui::ForgetImages() {
    for (auto& entry : mImages)
        if (entry.second) glDeleteTextures(1, &entry.second->texture);
    mImages.clear();
}

void Ui::ForgetFile(const std::string& diskPath) {
    auto it = mImages.find("file:" + diskPath);
    if (it == mImages.end()) return;
    if (it->second) glDeleteTextures(1, &it->second->texture);
    mImages.erase(it);
}

const UiImage* Ui::ImageMasked(const std::string& colorPath, const std::string& maskPath) {
    const std::string key = Vfs::Normalize(colorPath) + "|" + Vfs::Normalize(maskPath);
    auto it = mImages.find(key);
    if (it != mImages.end()) return it->second.get();

    std::unique_ptr<UiImage> image;
    std::vector<uint8_t> colorBytes, maskBytes, color, mask;
    int w = 0, h = 0, mw = 0, mh = 0;
    if (GetVfs().Read(colorPath, colorBytes) && GetVfs().Read(maskPath, maskBytes) &&
        DecodeImage(colorBytes, color, w, h) && DecodeImage(maskBytes, mask, mw, mh) && w == mw && h == mh) {
        for (int i = 0; i < w * h; ++i) {
            const int luminance = (mask[i * 4] * 30 + mask[i * 4 + 1] * 59 + mask[i * 4 + 2] * 11) / 100;
            color[i * 4 + 3] = (uint8_t)std::min(255, luminance * 2);
        }
        image = std::make_unique<UiImage>();
        image->width = w;
        image->height = h;
        image->texture = UploadRgba(color.data(), w, h);
    } else {
        LogWarn("ui image pair not found: %s", key.c_str());
    }
    return mImages.emplace(key, std::move(image)).first->second.get();
}

std::unique_ptr<UiFont> Ui::LoadFont(const std::string& vfsPath, const std::string& face) {
    std::vector<uint8_t> bytes;
    MmfFont mmf;
    if (!GetVfs().Read(vfsPath, bytes) || !mmf.Parse(bytes.data(), bytes.size())) return nullptr;

    auto font = std::make_unique<UiFont>();
    font->atlasWidth = (int)mmf.atlasWidth;
    font->atlasHeight = (int)mmf.atlasHeight;
    font->size = mmf.size;
    for (int i = 0; i < 256; ++i) {
        const MmfFont::Glyph& g = mmf.glyphs[i];
        font->glyphs[i] = {g.u0, g.v0, g.u1, g.v1, g.advance};
    }
    glGenTextures(1, &font->texture);
    glBindTexture(GL_TEXTURE_2D, font->texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, font->atlasWidth, font->atlasHeight, 0, GL_RED, GL_UNSIGNED_BYTE,
                 mmf.atlas.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    AttachTrueType(*font, face, mmf.atlas);
    return font;
}

std::shared_ptr<UiTrueType> Ui::TrueTypeFile(const std::string& diskPath) {
    auto it = mTrueTypes.find(diskPath);
    if (it != mTrueTypes.end()) return it->second;
    std::shared_ptr<UiTrueType> font;
    std::ifstream in(fs::u8path(diskPath), std::ios::binary);
    if (in) {
        font = std::make_shared<UiTrueType>();
        font->data.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        font->path = diskPath;
        const int offset = stbtt_GetFontOffsetForIndex(font->data.data(), 0);
        if (font->data.size() < 12 || offset < 0 || !stbtt_InitFont(&font->info, font->data.data(), offset))
            font.reset();
    }
    mTrueTypes.emplace(diskPath, font);
    return font;
}

void Ui::AttachTrueType(UiFont& font, const std::string& face, const std::vector<uint8_t>& atlas) {
    // the bitmap's baseline and cap height from its "H"
    const UiFont::Glyph& h = font.glyphs['H'];
    const int x0 = (int)std::lround(h.u0 * font.atlasWidth), x1 = (int)std::lround(h.u1 * font.atlasWidth);
    const int y0 = (int)std::lround(h.v0 * font.atlasHeight), y1 = (int)std::lround(h.v1 * font.atlasHeight);
    int top = -1, bottom = -1;
    for (int y = y0; y < y1 && y < font.atlasHeight; ++y)
        for (int x = x0; x < x1 && x < font.atlasWidth; ++x)
            if (atlas[(size_t)y * font.atlasWidth + x] >= 128) {
                if (top < 0) top = y;
                bottom = y;
                break;
            }
    if (top < 0) return;
    const float baseline = (float)(bottom + 1 - y0), capHeight = (float)(bottom + 1 - top);

    // Reborn/fonts/<face>.ttf is the player's own choice (any look, fitted to the same advances); the system's
    // fonts must be the face itself
    struct Candidate { std::string path; bool own; };
    std::vector<Candidate> candidates;
    for (const std::string& folder : mFontFolders) candidates.push_back({(fs::u8path(folder) / fs::u8path(face + ".ttf")).u8string(), true});
    for (const std::string& name : TrueTypeNames(face))
        for (const std::string& folder : SystemFontFolders()) candidates.push_back({(fs::u8path(folder) / fs::u8path(name)).u8string(), false});
    std::shared_ptr<UiTrueType> best;
    float bestError = 0.06f, bestScale = 0;   // mean advance error of a font we accept (Windows rounds to pixels)
    for (const Candidate& entry : candidates) {
        {
            if (best && bestError < 0) break;   // the player's own
            std::shared_ptr<UiTrueType> candidate = TrueTypeFile(entry.path);
            if (!candidate) continue;
            double bitmap = 0, units = 0;
            for (int c = 33; c < 127; ++c) {
                int advance = 0, bearing = 0;
                const int glyph = stbtt_FindGlyphIndex(&candidate->info, c);
                if (!glyph || font.glyphs[c].advance <= 0) continue;
                stbtt_GetGlyphHMetrics(&candidate->info, glyph, &advance, &bearing);
                bitmap += font.glyphs[c].advance;
                units += advance;
            }
            if (bitmap <= 0 || units <= 0) continue;
            const float scale = (float)(bitmap / units);
            double error = 0;
            for (int c = 33; c < 127; ++c) {
                int advance = 0, bearing = 0;
                const int glyph = stbtt_FindGlyphIndex(&candidate->info, c);
                if (!glyph || font.glyphs[c].advance <= 0) continue;
                stbtt_GetGlyphHMetrics(&candidate->info, glyph, &advance, &bearing);
                error += std::fabs(advance * scale - font.glyphs[c].advance);
            }
            error /= bitmap;
            int bx0, by0, bx1, by1;
            if (!stbtt_GetCodepointBox(&candidate->info, 'H', &bx0, &by0, &bx1, &by1)) continue;
            const float capRatio = by1 * scale / capHeight;
            if (entry.own) {
                if (capRatio < 0.5f || capRatio > 2.f) continue;
                best = candidate;
                bestError = -1;
                bestScale = scale;
                continue;
            }
            if (capRatio < 0.8f || capRatio > 1.25f || error >= bestError) continue;
            best = candidate;
            bestError = (float)error;
            bestScale = scale;
        }
    }
    if (!best) return;
    font.trueType = best;
    font.trueTypeScale = bestScale;
    font.baseline = baseline;
    for (int c = 0; c < 256; ++c) {
        font.trueTypeAdvance[c] = font.glyphs[c].advance;
        const int unicode = AnsiToUnicode(c);
        const int glyph = c >= 32 && unicode ? stbtt_FindGlyphIndex(&best->info, unicode) : 0;
        if (!glyph) continue;
        int advance = 0, bearing = 0;
        stbtt_GetGlyphHMetrics(&best->info, glyph, &advance, &bearing);
        font.trueTypeAdvance[c] = advance * bestScale;
    }
    LogInfo("sharp text: %s %d from %s (%s)", face.c_str(), font.nominal > 0 ? font.nominal : (int)font.size,
            best->path.c_str(), bestError < 0 ? "Reborn/fonts" : "the system's");
}

const UiFont::SharpAtlas* Ui::Sharp(const UiFont& font, float pixelsPerUnit) {
    // drawn for steps of 2^(1/16) (4 %): a resolution or HUD size gets its own, a growing headline a few
    const float wanted = std::clamp(pixelsPerUnit, 0.5f, 4.f);
    const float step = std::pow(2.f, std::ceil(std::log2(wanted) * 16.f - 1e-3f) / 16.f);
    UiFont::SharpAtlas* larger = nullptr;
    UiFont::SharpAtlas* largest = nullptr;
    for (auto& atlas : font.sharp) {
        if (std::fabs(atlas->pixelsPerUnit - step) < 1e-3f) return atlas.get();
        if (atlas->pixelsPerUnit >= wanted && (!larger || atlas->pixelsPerUnit < larger->pixelsPerUnit)) larger = atlas.get();
        if (!largest || atlas->pixelsPerUnit > largest->pixelsPerUnit) largest = atlas.get();
    }
    if (font.sharp.size() >= 16) return larger ? larger : largest;   // an animated size: reuse

    auto atlas = std::make_unique<UiFont::SharpAtlas>();
    atlas->pixelsPerUnit = step;
    const stbtt_fontinfo& info = font.trueType->info;
    const float pixelScale = font.trueTypeScale * step;   // pixels per font unit
    constexpr int kPad = 1;
    struct Box { int glyph = 0, x0 = 0, y0 = 0, w = 0, h = 0, px = 0, py = 0; };
    Box boxes[256];
    long area = 0;
    for (int c = 32; c < 256; ++c) {
        const int unicode = AnsiToUnicode(c);
        Box& b = boxes[c];
        b.glyph = unicode ? stbtt_FindGlyphIndex(&info, unicode) : 0;
        if (!b.glyph) continue;
        int x1, y1;
        stbtt_GetGlyphBitmapBox(&info, b.glyph, pixelScale, pixelScale, &b.x0, &b.y0, &x1, &y1);
        b.w = std::max(0, x1 - b.x0);
        b.h = std::max(0, y1 - b.y0);
        area += (long)(b.w + 2 * kPad) * (b.h + 2 * kPad);
    }
    int width = 256;
    while (width < 4096 && (long)width * width < area * 2) width *= 2;
    int x = 0, y = 0, rowHeight = 0;
    for (int c = 32; c < 256; ++c) {   // shelf packing
        Box& b = boxes[c];
        if (!b.glyph || !b.w || !b.h) continue;
        if (x + b.w + 2 * kPad > width) {
            x = 0;
            y += rowHeight;
            rowHeight = 0;
        }
        b.px = x;
        b.py = y;
        x += b.w + 2 * kPad;
        rowHeight = std::max(rowHeight, b.h + 2 * kPad);
    }
    const int height = std::max(1, y + rowHeight);
    std::vector<uint8_t> pixels((size_t)width * height, 0);
    for (int c = 32; c < 256; ++c) {
        const Box& b = boxes[c];
        UiFont::SharpGlyph& g = atlas->glyphs[c];
        if (!b.glyph) continue;
        g.ok = true;
        if (!b.w || !b.h) continue;   // a space
        stbtt_MakeGlyphBitmap(&info, &pixels[(size_t)(b.py + kPad) * width + b.px + kPad], b.w, b.h, width, pixelScale,
                              pixelScale, b.glyph);
        g.u0 = (float)b.px / width;
        g.v0 = (float)b.py / height;
        g.u1 = (float)(b.px + b.w + 2 * kPad) / width;
        g.v1 = (float)(b.py + b.h + 2 * kPad) / height;
        g.left = (float)(b.x0 - kPad) / step;
        g.top = font.baseline + (float)(b.y0 - kPad) / step;
        g.width = (float)(b.w + 2 * kPad) / step;
        g.height = (float)(b.h + 2 * kPad) / step;
    }
    atlas->width = width;
    atlas->height = height;
    glGenTextures(1, &atlas->texture);
    glBindTexture(GL_TEXTURE_2D, atlas->texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, width, height, 0, GL_RED, GL_UNSIGNED_BYTE, pixels.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    font.sharp.push_back(std::move(atlas));
    return font.sharp.back().get();
}

UiFont* Ui::Font(const std::string& face, int size) {
    const std::string key = face + "/" + std::to_string(size);
    auto it = mFonts.find(key);
    if (it != mFonts.end()) return it->second.get();

    // the game ships a few sizes per face: pick the closest
    const std::string directory = "data/fonts/ansi/" + face + "/";
    int best = -1;
    for (const std::string& file : GetVfs().List(directory)) {
        const int available = std::atoi(file.c_str() + directory.size());
        if (available > 0 && (best < 0 || std::abs(available - size) < std::abs(best - size))) best = available;
    }
    std::unique_ptr<UiFont> font;
    if (best > 0) font = LoadFont(directory + std::to_string(best) + ".mmf", face);
    if (font) font->nominal = best;
    if (!font) LogWarn("font not found: %s", key.c_str());
    return mFonts.emplace(key, std::move(font)).first->second.get();
}

// ----------------------------------------------------------------------------------------- frame

void Ui::Begin(int drawableWidth, int drawableHeight, const UiInput& input) {
    mScale = std::min(drawableWidth / kCanvasWidth, drawableHeight / kCanvasHeight);
    mOffsetX = (drawableWidth - kCanvasWidth * mScale) * 0.5f;
    mOffsetY = (drawableHeight - kCanvasHeight * mScale) * 0.5f;
    mMouseX = ToCanvasX((float)input.mouseX);
    mMouseY = ToCanvasY((float)input.mouseY);
    mMouseDown = input.mouseDown;
    mClicked = input.clicked;
    mInputBlocked = false;
    mHoverKeyBefore = mHoverKey;
    mHoverKey = 0;

    glViewport(0, 0, drawableWidth, drawableHeight);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    mProgram.Use();
    glUniform2f(mProgram.Location("uScreen"), (float)drawableWidth, (float)drawableHeight);
    mProgram.Set("uTexture", 0);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(mVao);
    glBindBuffer(GL_ARRAY_BUFFER, mVbo);
}

void Ui::End() {
    Flush();
    mLastDrawCalls = mDrawCalls;
    mDrawCalls = 0;
    glBindVertexArray(0);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
}

void Ui::SetAdditive(bool additive) {
    Flush();
    glBlendFunc(GL_SRC_ALPHA, additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
}

void Ui::Quad(GLuint texture, float x, float y, float w, float h, float u0, float v0, float u1, float v1,
              UiColor c, bool coverageTexture) {
    const float X = ToPixelX(x), Y = ToPixelY(y), W = w * mScale, H = h * mScale;
    if (texture != mBatchTexture) {
        Flush();
        mBatchTexture = texture;
    }
    const float k = coverageTexture ? 1.f : 0.f;
    const float corners[6][4] = {{X, Y, u0, v0}, {X + W, Y, u1, v0}, {X + W, Y + H, u1, v1},
                                 {X, Y, u0, v0}, {X + W, Y + H, u1, v1}, {X, Y + H, u0, v1}};
    for (const auto& v : corners) mBatch.insert(mBatch.end(), {v[0], v[1], v[2], v[3], c.r, c.g, c.b, c.a, k});
}

void Ui::Flush() {
    if (mBatch.empty()) return;
    glBindVertexArray(mVao);
    glBindBuffer(GL_ARRAY_BUFFER, mVbo);
    // a fresh store for every batch (the driver need not wait for the previous draw)
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(mBatch.size() * sizeof(float)), mBatch.data(), GL_STREAM_DRAW);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, mBatchTexture);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(mBatch.size() / 9));
    ++mDrawCalls;
    mBatch.clear();
}

void Ui::Rect(float x, float y, float w, float h, UiColor color) {
    Quad(mWhite, x, y, w, h, 0, 0, 1, 1, color, false);
}

void Ui::Draw(const UiImage* image, float x, float y, float w, float h, UiColor color, float u0, float v0,
              float u1, float v1) {
    if (!image) {   // visible placeholder instead of nothing
        Rect(x, y, w, h, {0.2f, 0.2f, 0.2f, color.a});
        return;
    }
    Quad(image->texture, x, y, w, h, u0, v0, u1, v1, color, false);
}

// ----------------------------------------------------------------------------------------- text

// Text, TextCentered, TextBox and TextWidth show the current language (Tr): Reborn's own fixed texts are
// translated where they are drawn; texts with values come translated (TrF), names pass unchanged.
float Ui::TextWidth(const UiFont* font, const std::string& text, float scale) const {
    return TextWidthRaw(font, Tr(text), scale);
}

float Ui::TextWidthRaw(const UiFont* font, const std::string& text, float scale) const {
    if (!font) return 0;
    float width = 0;
    for (unsigned char ch : text) width += Advance(*font, ch) * scale;
    return width;
}

void Ui::Text(const UiFont* font, const std::string& text, float x, float y, UiColor color, float scale) {
    TextRaw(font, Tr(text), x, y, color, scale);
}

void Ui::TextRaw(const UiFont* font, const std::string& text, float x, float y, UiColor color, float scale) {
    if (!font) return;
    if (mSharpText && font->trueType) {
        const UiFont::SharpAtlas* atlas = Sharp(*font, mScale * scale);
        for (unsigned char ch : text) {
            const UiFont::SharpGlyph& s = atlas->glyphs[ch];
            if (s.ok && s.width > 0) {
                // on whole screen pixels: the letters are drawn for them
                const float px = std::round(ToPixelX(x + s.left * scale)), py = std::round(ToPixelY(y + s.top * scale));
                Quad(atlas->texture, ToCanvasX(px), ToCanvasY(py), s.width * scale, s.height * scale, s.u0, s.v0, s.u1,
                     s.v1, color, true);
            } else if (!s.ok && ch != ' ') {
                const UiFont::Glyph& g = font->glyphs[ch];
                Quad(font->texture, x, y, (g.u1 - g.u0) * font->atlasWidth * scale, (g.v1 - g.v0) * font->atlasHeight * scale,
                     g.u0, g.v0, g.u1, g.v1, color, true);
            }
            x += font->trueTypeAdvance[ch] * scale;
        }
        return;
    }
    for (unsigned char ch : text) {
        const UiFont::Glyph& g = font->glyphs[ch];
        if (ch != ' ') {
            const float w = (g.u1 - g.u0) * font->atlasWidth * scale;
            const float h = (g.v1 - g.v0) * font->atlasHeight * scale;
            Quad(font->texture, x, y, w, h, g.u0, g.v0, g.u1, g.v1, color, true);
        }
        x += g.advance * scale;
    }
}

void Ui::TextCentered(const UiFont* font, const std::string& text, float centreX, float y, UiColor color,
                      float scale) {
    const std::string shown = Tr(text);
    TextRaw(font, shown, centreX - TextWidthRaw(font, shown, scale) * 0.5f, y, color, scale);
}

float Ui::TextBox(const UiFont* font, const std::string& text, float x, float y, float width, UiColor color,
                  float scale, float wantedLineHeight) {
    if (!font) return 0;
    const float lineHeight = wantedLineHeight > 0 ? wantedLineHeight : font->size * 1.25f * scale;
    float cursorY = y;
    std::istringstream words(Tr(text));
    std::string word, line;
    auto flush = [&] {
        if (line.empty()) return;
        TextRaw(font, line, x, cursorY, color, scale);
        cursorY += lineHeight;
        line.clear();
    };
    while (words >> word) {
        const std::string candidate = line.empty() ? word : line + " " + word;
        if (!line.empty() && TextWidthRaw(font, candidate, scale) > width) {
            flush();
            line = word;
        } else {
            line = candidate;
        }
    }
    flush();
    return cursorY - y;
}

void Ui::DrawCursor() {
    if (const UiImage* cursor = Image(mTheme.cursor))
        Draw(cursor, mMouseX, mMouseY, (float)cursor->width, (float)cursor->height);
}

// ----------------------------------------------------------------------------------------- widgets

bool Ui::Pressable(float x, float y, float w, float h, bool enabled) {
    if (!enabled || !Hover(x, y, w, h)) return false;
    // the same rectangle in two frames is the same pressable (immediate mode widgets have no identity)
    uint32_t key = 2166136261u;
    for (float v : {x, y, w, h}) key = (key ^ (uint32_t)(int)std::lround(v * 4.f)) * 16777619u;
    key |= 1u;
    if (mHoverKey == 0) {
        mHoverKey = key;
        if (key != mHoverKeyBefore) GetAudio().PlaySound("data/sound/ui/highlight.wav", 0.7f);
    }
    if (mClicked) GetAudio().PlaySound("data/sound/ui/click.wav", 0.8f);
    return true;
}

bool Ui::Button(const std::string& label, float x, float y, float w, float h, bool enabled) {
    const bool hover = Pressable(x, y, w, h, enabled);
    const std::string& art = !hover ? mTheme.buttonNormal : mMouseDown ? mTheme.buttonPressed : mTheme.buttonHover;
    Draw(Image(art), x, y, w, h, enabled ? UiColor{} : UiColor{1, 1, 1, 0.45f});

    if (const UiFont* font = Font(mTheme.widgetFont, mTheme.widgetFontSize)) {
        const float scale = h / 40.f;   // the artwork is designed for 40 px high buttons
        const UiColor color = !enabled ? UiColor{0.6f, 0.6f, 0.6f, 0.6f}
                              : hover  ? UiColor{1.f, 0.85f, 0.35f, 1}
                                       : UiColor{0.95f, 0.95f, 0.9f, 1};
        TextCentered(font, Tr(label), x + w * 0.5f, y + (h - font->size * 1.2f * scale) * 0.5f, color, scale);
    }
    return hover && mClicked;
}

bool Ui::ListItem(const std::string& label, float x, float y, float w, float h, bool selected) {
    const bool hover = Pressable(x, y, w, h);
    if (selected) Rect(x, y, w, h, {0.55f, 0.12f, 0.05f, 0.75f});
    else if (hover) Rect(x, y, w, h, {1, 1, 1, 0.08f});
    if (const UiFont* font = Font(mTheme.widgetFont, mTheme.widgetFontSize)) {
        const UiColor color = selected ? UiColor{1, 0.9f, 0.6f, 1} : UiColor{0.9f, 0.9f, 0.88f, 1};
        Text(font, Tr(label), x + 10, y + (h - font->size * 1.15f) * 0.5f, color);
    }
    return hover && mClicked;
}

int Ui::Selector(const std::string& label, const std::string& value, float x, float y, float w, float h,
                 bool enabled) {
    const bool hover = Pressable(x, y, w, h, enabled);
    Rect(x, y, w, h, hover ? UiColor{1, 1, 1, 0.09f} : UiColor{0, 0, 0, 0.35f});
    const UiFont* font = Font(mTheme.widgetFont, mTheme.widgetFontSize);
    const float textY = y + (h - (font ? font->size : 0) * 1.15f) * 0.5f;
    const UiColor labelColor = enabled ? UiColor{0.92f, 0.9f, 0.86f, 1} : UiColor{0.6f, 0.6f, 0.6f, 0.7f};
    Text(font, Tr(label), x + 16, textY, labelColor);

    // "<  value  >" in the right half
    const float arrowW = h * 0.38f, valueLeft = x + w * 0.52f, valueRight = x + w - 10;
    const float centre = (valueLeft + arrowW + valueRight - arrowW) * 0.5f;
    const bool hoverLeft = enabled && Hover(valueLeft, y, arrowW + 8, h);
    const bool hoverRight = enabled && Hover(valueRight - arrowW - 8, y, arrowW + 8, h);
    const UiColor arrowColor = enabled ? UiColor{} : UiColor{1, 1, 1, 0.3f};
    Draw(Image(mTheme.arrowLeft), valueLeft, y + h * 0.12f, arrowW, h * 0.76f,
         hoverLeft ? UiColor{1, 0.85f, 0.4f, 1} : arrowColor);
    Draw(Image(mTheme.arrowRight), valueRight - arrowW, y + h * 0.12f, arrowW, h * 0.76f,
         hoverRight ? UiColor{1, 0.85f, 0.4f, 1} : arrowColor);
    TextCentered(font, Tr(value), centre, textY, enabled ? UiColor{1, 0.82f, 0.38f, 1} : UiColor{0.6f, 0.6f, 0.6f, 0.7f});

    if (!hover || !mClicked) return 0;
    return hoverLeft ? -1 : 1;
}

bool Ui::Slider(const std::string& label, float& value, float x, float y, float w, float h) {
    const bool hover = Hover(x, y, w, h);
    Rect(x, y, w, h, hover ? UiColor{1, 1, 1, 0.09f} : UiColor{0, 0, 0, 0.35f});
    const UiFont* font = Font(mTheme.widgetFont, mTheme.widgetFontSize);
    const float textY = y + (h - (font ? font->size : 0) * 1.15f) * 0.5f;
    Text(font, Tr(label), x + 16, textY, {0.92f, 0.9f, 0.86f, 1});

    const float barX = x + w * 0.52f, barW = w * 0.48f - 70, barY = y + h * 0.5f - 3;
    Rect(barX, barY, barW, 6, {1, 1, 1, 0.18f});
    Rect(barX, barY, barW * value, 6, {0.95f, 0.55f, 0.15f, 1});
    Rect(barX + barW * value - 5, barY - 7, 10, 20, {1, 0.85f, 0.45f, 1});
    char percent[16];
    std::snprintf(percent, sizeof(percent), "%d%%", (int)std::lround(value * 100));
    Text(font, percent, x + w - 58, textY, {1, 0.82f, 0.38f, 1});

    // drag: starts with a click on the bar, continues while the button is held
    const bool onBar = Hover(barX - 8, y, barW + 16, h);
    if (Clicked() && onBar) mDragLabel = label;
    if (!mMouseDown) {
        if (mDragLabel == label) mDragLabel.clear();
        return false;
    }
    if (mDragLabel != label) return false;
    const float newValue = std::clamp((mMouseX - barX) / barW, 0.f, 1.f);
    const bool changed = std::fabs(newValue - value) > 0.001f;
    value = newValue;
    return changed;
}

void Ui::TextField(const std::string& text, float x, float y, float w, float h, bool focused, bool caretVisible) {
    Draw(Image(mTheme.inputField), x, y, w, h, focused ? UiColor{} : UiColor{0.8f, 0.8f, 0.8f, 1});
    const UiFont* font = Font(mTheme.widgetFont, mTheme.widgetFontSize);
    const float textY = y + (h - (font ? font->size : 0) * 1.15f) * 0.5f;
    TextRaw(font, text, x + 14, textY, {1, 1, 1, 1});   // what the player types
    if (focused && caretVisible) Rect(x + 15 + TextWidthRaw(font, text), textY + 2, 2, h * 0.55f, {1, 0.85f, 0.4f, 1});
}

void Ui::Panel(float x, float y, float w, float h, const std::string& heading) {
    Rect(x, y, w, h, {0.02f, 0.04f, 0.07f, 0.93f});
    const UiColor edge{0.1f, 0.75f, 0.95f, 0.85f};   // the cyan border of the original dialogs
    Rect(x, y, w, 2, edge);
    Rect(x, y + h - 2, w, 2, edge);
    Rect(x, y, 2, h, edge);
    Rect(x + w - 2, y, 2, h, edge);
    if (!heading.empty())
        Text(Font("impact", 23), Tr(heading), x + 16, y + 10, {0.35f, 0.9f, 1.f, 1});
}

}  // namespace reborn
