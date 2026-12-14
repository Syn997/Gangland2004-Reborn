// SPDX-License-Identifier: GPL-3.0-or-later
// app/screens/app_save_screens.cpp - saving and loading games, and the SAVE GAME / LOAD GAME screens (see app.h)
//
// Saving happens at the end of the frame it was asked for (pause menu, F6, a mission's autosave):
// right after the world is drawn, its picture becomes the thumbnail, then the [Save] header is written
// and the game mode adds its own sections (game/campaign/save_game.h). Files go to
// Reborn/savefiles/<profile>/ (or Reborn/savefiles/Guest/ without a profile).
//
// Loading reads the save, starts its scenario and hands the save to the game mode's Start()
// (GameContext::restore), which rebuilds units, mission state and so on.
#include "app/app.h"
#include "app/screens/menu_layout.h"

#include "core/localization.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/campaign/sandbox.h"
#include "render/gpu.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>

namespace fs = std::filesystem;

namespace reborn {

namespace {

const UiColor kGold{1.f, 0.78f, 0.32f, 1.f};
const UiColor kText{0.92f, 0.9f, 0.86f, 1.f};
const UiColor kDim{0.65f, 0.63f, 0.6f, 1.f};
const UiColor kCyan{0.35f, 0.9f, 1.f, 1.f};

const char* const kGuestFolder = "Guest";
constexpr int kSaveVersion = 1;
constexpr int kThumbnailWidth = 320, kThumbnailHeight = 180;

// save list: rows of two lines
constexpr float kListX = 34, kListY = 96, kListW = 480, kRowH = 58;
constexpr int kVisibleRows = 10;

std::string KindName(const std::string& kind) {
    if (kind == "autosave") return "Autosave";
    if (kind == "quicksave") return "Quick save";
    return "Saved game";
}

}  // namespace

// ------------------------------------------------------------------------------------------ files

std::string App::SaveDirectory() {
    const Profile* profile = ActiveProfile();
    const fs::path folder = profile ? fs::u8path(profile->folder) : fs::u8path(mProfiles.Directory()) / kGuestFolder;
    std::error_code ec;
    fs::create_directories(folder, ec);
    return folder.u8string();
}

void App::RefreshSaves(bool onlyActiveProfile) {
    const Profile* profile = ActiveProfile();
    mSaves = ListSaves(mProfiles.Directory(), !onlyActiveProfile ? "" : profile ? profile->name : kGuestFolder);
    if (!onlyActiveProfile && mBackScreen == Screen::Skirmish)   // LOAD on the FREE MODE tab: its games only
        mSaves.erase(std::remove_if(mSaves.begin(), mSaves.end(), [](const SaveInfo& s) { return !s.skirmish; }), mSaves.end());
    mSaveSelected = std::clamp(mSaveSelected, 0, std::max(0, (int)mSaves.size()));
}

// ------------------------------------------------------------------------------------------ saving

void App::RequestSave(const std::string& kind, const std::string& overwritePath) {
    mPendingSaveKind = kind;
    mPendingSavePath = overwritePath;
}

void App::CaptureThumbnail() {
    // the middle 16:9 part of the frame, box-filtered down to 320 x 180
    int w, h;
    gpu::DrawableSize(mWindow, w, h);
    std::vector<uint8_t> pixels;
    gpu::ReadFrame(w, h, pixels);
    int cropW = w, cropH = w * 9 / 16;
    if (cropH > h) {
        cropH = h;
        cropW = h * 16 / 9;
    }
    const int left = (w - cropW) / 2, top = (h - cropH) / 2;
    mThumbnail.assign((size_t)kThumbnailWidth * kThumbnailHeight * 3, 0);
    for (int ty = 0; ty < kThumbnailHeight; ++ty)
        for (int tx = 0; tx < kThumbnailWidth; ++tx) {
            const int x0 = left + tx * cropW / kThumbnailWidth, x1 = left + (tx + 1) * cropW / kThumbnailWidth;
            const int y0 = top + ty * cropH / kThumbnailHeight, y1 = top + (ty + 1) * cropH / kThumbnailHeight;
            int sum[3] = {0, 0, 0}, count = 0;
            for (int y = y0; y < std::max(y1, y0 + 1); ++y)
                for (int x = x0; x < std::max(x1, x0 + 1); ++x) {
                    const uint8_t* p = &pixels[((size_t)y * w + x) * 4];
                    sum[0] += p[0];
                    sum[1] += p[1];
                    sum[2] += p[2];
                    ++count;
                }
            uint8_t* out = &mThumbnail[((size_t)ty * kThumbnailWidth + tx) * 3];
            for (int c = 0; c < 3; ++c) out[c] = (uint8_t)(sum[c] / std::max(1, count));
        }
}

bool App::WriteThumbnail(const std::string& path) const {
    if (mThumbnail.empty()) return false;
    SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormatFrom(
        const_cast<uint8_t*>(mThumbnail.data()), kThumbnailWidth, kThumbnailHeight, 24, kThumbnailWidth * 3,
        SDL_PIXELFORMAT_RGB24);
    if (!surface) return false;
    const bool ok = SDL_SaveBMP(surface, path.c_str()) == 0;
    SDL_FreeSurface(surface);
    return ok;
}

void App::PerformPendingSave() {
    const Uint64 started = SDL_GetPerformanceCounter();
    const std::string kind = mPendingSaveKind, overwrite = mPendingSavePath;
    mPendingSaveKind.clear();
    mPendingSavePath.clear();
    std::string reason;
    if (!mMode || !mLevelLoaded || !mMode->CanSave(reason)) {
        if (kind != "autosave") Toast(reason.empty() ? "You cannot save right now." : reason);
        return;
    }

    std::string path = overwrite;
    if (path.empty()) {
        const std::string file = kind == "quicksave"  ? "quicksave.sav"
                                 : kind == "autosave" ? "autosave.sav"
                                                      : "save_" + NowFileStamp() + ".sav";
        path = (fs::u8path(SaveDirectory()) / file).u8string();
    }
    // the scenario relative to the Reborn folder, so the saves survive moving the installation
    std::error_code ec;
    std::string scenario = mScenario.file;
    const fs::path relative = fs::relative(fs::u8path(mScenario.file), fs::u8path(mOptions.rebornRoot), ec);
    if (!ec && !relative.empty() && relative.u8string().rfind("..", 0) != 0) scenario = relative.generic_u8string();

    const Profile* profile = ActiveProfile();
    const std::string moment = mMode->SaveTitle();
    SaveWriter out;
    out.Section("Save");
    out.Set("Version", kSaveVersion);
    out.Set("Kind", kind == "autosave" || kind == "quicksave" ? kind : std::string("manual"));
    out.Set("Title", mScenario.name + (moment.empty() ? "" : " - " + moment));
    out.Set("Profile", profile ? profile->name : std::string(kGuestFolder));
    out.Set("Scenario", scenario);
    if (mScenario.file.empty() && !mScenario.chapter.empty()) out.Set("Chapter", mScenario.chapter);   // no file of its own
    // milestone 10.5: a skirmish keeps its players - your boss and the computer families' AI levels (NO CPU slots are
    // not in the game) - so loading it builds the same game again
    if (const std::string boss = mScenario.ini.Get("players", "type0"); !boss.empty()) {
        std::string levels;
        const int families = mScenario.ini.GetInt("conquest", "aifamilies", 0);
        for (int i = 1; i <= families; ++i)
            levels += (levels.empty() ? "" : ",") + std::to_string(mScenario.ini.GetInt("players", "level" + std::to_string(i), 3));
        out.Set("SkirmishBoss", boss);
        out.Set("SkirmishLevels", levels);
        out.Set("SkirmishVictory", mScenario.ini.Get("conquest", "victory", "all"));
        // milestone U: a sandbox game keeps its rules (game/campaign/sandbox.h)
        bool sandbox = false;
        const SandboxRules rules = SandboxRules::FromIni(mScenario.ini, &sandbox);
        if (sandbox) out.Set("Sandbox", rules.Serialize());
    }
    out.Set("Campaign", mCampaignMissionId);
    out.Set("Created", NowText());
    out.Set("PlayTime", mMode->PlayTime());
    out.Set("Hour", mClock.hour);
    out.Set("Day", mClock.day);   // milestone G.10: the day's weather (and the original's daylight table)
    out.Set("ClockSpeed", mClock.speed);
    char camera[96];
    std::snprintf(camera, sizeof(camera), "%.2f,%.2f,%.4f,%.4f,%.2f", mCamera.target.x, mCamera.target.z, mCamera.yaw,
                  mCamera.pitch, mCamera.distance);
    out.Set("Camera", camera);
    mMode->WriteSave(out);
    if (!out.WriteFile(path)) {
        Toast(TrF("Could not write %1", {path}));
        return;
    }
    const std::string thumbnail = fs::u8path(path).replace_extension(".bmp").u8string();
    WriteThumbnail(thumbnail);
    mUi->ForgetFile(thumbnail);
    Toast(kind == "autosave" ? "Autosaved" : kind == "quicksave" ? "Quick saved (F9 to load)" : "Game saved");
    RefreshSaves(true);
    LogInfo("saved %s (%.0f ms with the save list)", path.c_str(),
            1000.0 * (double)(SDL_GetPerformanceCounter() - started) / (double)SDL_GetPerformanceFrequency());
    if (mScreen == Screen::SaveGame)   // highlight the save that was just written (row 0 is "new")
        for (size_t i = 0; i < mSaves.size(); ++i)
            if (mSaves[i].path == path) mSaveSelected = (int)i + 1;
}

// ------------------------------------------------------------------------------------------ loading

bool App::LoadSavedGame(const std::string& path) {
    IniFile save;
    if (!ReadSaveFile(path, save)) {
        Toast("Could not read the saved game.");
        return false;
    }
    if (save.GetInt("save", "version", 0) > kSaveVersion) {
        Toast("This save is from a newer version of Gangland Reborn.");
        return false;
    }
    std::string scenarioPath = SaveValue(save, "save", "scenario");
    if (fs::u8path(scenarioPath).is_relative()) scenarioPath = (fs::u8path(mOptions.rebornRoot) / fs::u8path(scenarioPath)).u8string();
    Scenario scenario;
    const std::string chapter = SaveValue(save, "save", "chapter");
    if (!chapter.empty()) {   // a campaign chapter: rebuilt from the original files
        const std::string profileName = SaveValue(save, "save", "profile");
        if (mProfiles.Find(profileName)) SelectProfile(profileName);
        scenario = ChapterScenario(chapter);
        if (const std::string boss = SaveValue(save, "save", "skirmishboss"); !boss.empty()) {
            // a skirmish: the same players as when it was saved (MakeSkirmishScenario like the START button)
            SkirmishMap map;
            map.level = chapter;
            for (const SkirmishMap& m : SkirmishMaps())
                if (ToLower(m.level) == ToLower(chapter)) map = m;
            for (const SkirmishMap& m : SandboxMaps())   // the joined city is no skirmish map
                if (ToLower(m.level) == ToLower(chapter)) map = m;
            std::vector<int> levels;
            for (const std::string& level : SplitList(SaveValue(save, "save", "skirmishlevels"), ','))
                levels.push_back(std::atoi(level.c_str()));
            const Profile* active = ActiveProfile();
            const std::string victory = ToLower(SaveValue(save, "save", "skirmishvictory"));
            const std::string name = active ? active->name : std::string();
            if (const std::string sandbox = SaveValue(save, "save", "sandbox"); !sandbox.empty())
                scenario = MakeSandboxScenario(map, name, boss, levels, SandboxRules::Parse(sandbox));
            else scenario = MakeSkirmishScenario(map, name, boss, levels, victory == "endless" ? 1 : victory == "none" ? 2 : 0);
        }
    } else if (!LoadScenarioFile(scenarioPath, "Saved game", scenario)) {
        Toast("The scenario of this save is missing.");
        LogError("load: scenario %s not found", scenarioPath.c_str());
        return false;
    }
    const std::string profile = SaveValue(save, "save", "profile");
    if (mProfiles.Find(profile)) SelectProfile(profile);
    mCampaignMissionId = SaveValue(save, "save", "campaign");
    mConfirmText.clear();
    mRestoreData = save;
    mRestorePending = true;
    LogInfo("loading %s", path.c_str());
    StartScenario(scenario);
    return true;
}

void App::QuickLoad() {
    const std::string path = (fs::u8path(SaveDirectory()) / "quicksave.sav").u8string();
    std::error_code ec;
    if (!fs::exists(fs::u8path(path), ec)) {
        Toast("No quick save yet (F6 saves).");
        return;
    }
    LoadSavedGame(path);
}

// ------------------------------------------------------------------------------------------ screens

void App::DrawSaveDetails(const SaveInfo* save, float x, float y, float w) {
    const float thumbH = w * 9.f / 16.f;
    if (!save) return;
    if (const UiImage* thumb = mUi->ImageFile(save->thumbnail)) mUi->Draw(thumb, x, y, w, thumbH);
    else mUi->Rect(x, y, w, thumbH, {0, 0, 0, 0.6f});
    y += thumbH + 14;
    mUi->TextBox(mUi->Font("impact", 23), save->title, x, y, w, kGold);
    y += 62;
    const UiFont* body = mUi->Font("impact", 18);
    auto line = [&](const std::string& label, const std::string& value) {
        mUi->Text(body, label, x, y, kDim);
        mUi->Text(body, value, x + 120, y, kText);
        y += 25;
    };
    line("Player", save->profile);
    line("Saved", save->created.substr(0, 16));
    line("Play time", FormatPlayTime(save->playTime));
    line("Type", KindName(save->kind));
}

void App::DrawLoadGame() {
    // a sub-screen of the PROFILE, CAMPAIGN and FREE MODE tabs, and of the pause menu (milestone X: in the menu's shell)
    using namespace menu;
    const MenuTab tab = mBackScreen == Screen::PlayerSelect ? MenuTab::Profile
                        : mBackScreen == Screen::Skirmish   ? MenuTab::FreeMode
                                                            : MenuTab::Campaign;
    DrawMenuShell(tab, "LOAD GAME", {}, -1, true);

    // --- list (left)
    const float listX = kLeft + 8, listY = kPanelTop + 8, listW = 424, rowH = 54;
    const int visibleRows = (int)((kPanelBottom - kPanelTop - 14) / rowH);
    mUi->Frame(kLeft, kPanelTop, 440, kPanelBottom - kPanelTop);
    if (mUi->Hover(listX, listY, listW, visibleRows * rowH)) mScroll -= (int)mWheel;
    mScroll = std::clamp(mScroll, 0, std::max(0, (int)mSaves.size() - visibleRows));
    mSaveSelected = std::clamp(mSaveSelected, 0, std::max(0, (int)mSaves.size() - 1));
    const UiFont* titleFont = mUi->Font("impact", 19);
    const UiFont* small = mUi->Font("impact", 15);
    for (int row = 0; row < visibleRows && mScroll + row < (int)mSaves.size(); ++row) {
        const int index = mScroll + row;
        const SaveInfo& s = mSaves[index];
        const float y = listY + row * rowH;
        const bool selected = index == mSaveSelected;
        if (mUi->ListItem("", listX, y, listW, rowH - 4, selected)) mSaveSelected = index;
        std::string title = s.title;
        while (title.size() > 4 && mUi->TextWidth(titleFont, title) > listW - 20) title = title.substr(0, title.size() - 4) + "...";
        mUi->Text(titleFont, title, listX + 10, y + 4, selected ? kGold : kText);
        mUi->TextFit(small, s.profile + "   " + s.created.substr(0, 16) + "   " + FormatPlayTime(s.playTime) + "   " + Tr(KindName(s.kind)),
                     listX + 10, y + 28, listW - 20, kDim);
    }
    if (mSaves.empty())
        mUi->TextBox(mUi->Font("impact", 20), "No saved games yet. Save during a mission from the pause "
                     "menu (Esc), with F6, or let the missions autosave.", listX + 12, listY + 12, listW - 24, kText, 0.9f);

    // --- details (right)
    const bool hasSelection = !mSaves.empty();
    const float px = kLeft + 454, pw = kRight - px;
    mUi->Frame(px, kPanelTop, pw, kPanelBottom - kPanelTop);
    if (hasSelection) DrawSaveDetails(&mSaves[mSaveSelected], px + (pw - 250) * 0.5f, kPanelTop + 14, 250);

    if (mUi->PrimaryButton("LOAD", kPrimaryX, kPrimaryY, kPrimaryW, kPrimaryH, hasSelection)) {
        const std::string path = mSaves[mSaveSelected].path;
        if (mBackScreen == Screen::Paused)
            Confirm("Load this game? Progress since your last save is lost.", [this, path] { LoadSavedGame(path); });
        else
            LoadSavedGame(path);
    }
    if (mUi->Button("DELETE", kLeft + 160, kButtonY, 144, kButtonH, hasSelection)) {
        const SaveInfo save = mSaves[mSaveSelected];
        Confirm(TrF("Delete \"%1\"?", {save.title}), [this, save] {
            DeleteSave(save);
            mUi->ForgetFile(save.thumbnail);
            RefreshSaves(false);
            Toast("Saved game deleted");
        });
    }
}

void App::DrawSaveGame() {
    mUi->Rect(mUi->VisibleLeft(), 0, mUi->VisibleWidth(), Ui::kCanvasHeight, {0, 0, 0, 0.7f});
    mUi->Text(mUi->Font("impact", 50), Tr("SAVE GAME"), 34, 22, kGold, 0.9f);
    const Profile* profile = ActiveProfile();
    const UiFont* small = mUi->Font("impact", 15);
    mUi->Text(mUi->Font("impact", 17), "Player: " + (profile ? profile->name : std::string(kGuestFolder)), 300, 44, kText);

    // --- list: row 0 creates a new save, the others are overwritten
    const int rows = (int)mSaves.size() + 1;
    mUi->Rect(kListX - 6, kListY - 6, kListW + 12, kVisibleRows * kRowH + 12, {0, 0, 0, 0.55f});
    if (mUi->Hover(kListX, kListY, kListW, kVisibleRows * kRowH)) mScroll -= (int)mWheel;
    mScroll = std::clamp(mScroll, 0, std::max(0, rows - kVisibleRows));
    mSaveSelected = std::clamp(mSaveSelected, 0, rows - 1);
    const UiFont* titleFont = mUi->Font("impact", 19);
    for (int row = 0; row < kVisibleRows && mScroll + row < rows; ++row) {
        const int index = mScroll + row;
        const float y = kListY + row * kRowH;
        const bool selected = index == mSaveSelected;
        if (mUi->ListItem("", kListX, y, kListW, kRowH - 4, selected)) mSaveSelected = index;
        if (index == 0) {
            mUi->Text(titleFont, Tr("+  NEW SAVED GAME"), kListX + 10, y + 16, selected ? kGold : kCyan);
            continue;
        }
        const SaveInfo& s = mSaves[index - 1];
        mUi->Text(titleFont, s.title, kListX + 10, y + 5, selected ? kGold : kText);
        mUi->Text(small, s.created.substr(0, 16) + "   " + FormatPlayTime(s.playTime) + "   " + KindName(s.kind),
                  kListX + 10, y + 30, kDim);
    }

    // --- details
    mUi->Panel(540, kListY - 6, 456, 590);
    const SaveInfo* existing = mSaveSelected > 0 ? &mSaves[mSaveSelected - 1] : nullptr;
    if (existing) {
        DrawSaveDetails(existing, 560, kListY + 14, 416);
        mUi->Text(mUi->Font("impact", 17), "Saving here replaces this game.", 560, kListY + 520, {1, 0.6f, 0.4f, 1});
    } else {
        const std::string moment = mMode ? mMode->SaveTitle() : "";
        mUi->Text(mUi->Font("impact", 23), mScenario.name, 560, kListY + 20, kGold);
        if (!moment.empty()) mUi->Text(mUi->Font("impact", 19), moment, 560, kListY + 52, kText);
        mUi->TextBox(mUi->Font("impact", 20), "Creates a new saved game with a picture of the current moment. "
                     "F6 quick saves at any time, F9 loads the quick save.", 560, kListY + 92, 416, kText, 0.9f);
    }

    std::string reason;
    const bool canSave = mMode && mMode->CanSave(reason);
    if (!canSave) mUi->Text(mUi->Font("impact", 17), reason, 560, kListY + 548, {1, 0.4f, 0.3f, 1});
    if (mUi->Button("SAVE", 796, 700, 200, 48, canSave)) {
        if (existing) {
            const std::string path = existing->path;
            Confirm(TrF("Replace \"%1\"?", {existing->title}), [this, path] { RequestSave("manual", path); });
        } else {
            RequestSave("manual");
        }
    }
    if (mUi->Button("DELETE", 580, 700, 200, 48, existing != nullptr)) {
        const SaveInfo save = *existing;
        Confirm(TrF("Delete \"%1\"?", {save.title}), [this, save] {
            DeleteSave(save);
            mUi->ForgetFile(save.thumbnail);
            RefreshSaves(true);
            Toast("Saved game deleted");
        });
    }
    if (mUi->Button("BACK", 34, 700, 200, 48)) GoBack();
}

}  // namespace reborn
