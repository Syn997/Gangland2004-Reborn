// SPDX-License-Identifier: GPL-3.0-or-later
// game/campaign/save_game.cpp - see save_game.h
#include "game/campaign/save_game.h"

#include "core/localization.h"
#include "core/log.h"
#include "core/strings.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace reborn {

// ------------------------------------------------------------------------------------------ writer

void SaveWriter::Section(const std::string& name) {
    if (!mText.empty()) mText += "\n";
    mText += "[" + name + "]\n";
}

void SaveWriter::Set(const std::string& key, const std::string& value) {
    mText += key + " = " + EncodeValue(value) + "\n";
}

void SaveWriter::Set(const std::string& key, float value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.4f", value);
    mText += key + " = " + text + "\n";
}

void SaveWriter::Set(const std::string& key, int value) {
    mText += key + " = " + std::to_string(value) + "\n";
}

bool SaveWriter::WriteFile(const std::string& diskPath) const {
    // write to a temporary file first, so a crash never leaves half a save behind
    const fs::path target = fs::u8path(diskPath), temp = fs::u8path(diskPath + ".tmp");
    {
        std::ofstream out(temp, std::ios::binary);
        if (!out) return false;
        out << "; Gangland Reborn saved game\n" << mText;
        if (!out) return false;
    }
    std::error_code ec;
    fs::rename(temp, target, ec);
    if (ec) {   // some systems do not replace on rename
        fs::remove(target, ec);
        fs::rename(temp, target, ec);
    }
    return !ec;
}

std::string SaveValue(const IniFile::Section& section, const std::string& key, const std::string& fallback) {
    return section.Has(key) ? DecodeValue(section.Get(key)) : fallback;
}

std::string SaveValue(const IniFile& ini, const std::string& section, const std::string& key,
                      const std::string& fallback) {
    const IniFile::Section* s = ini.Find(section);
    return s ? SaveValue(*s, key, fallback) : fallback;
}

// ------------------------------------------------------------------------------------------ encoding

std::string EncodeValue(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        const unsigned char c = (unsigned char)text[i];
        // "//" would start a comment, ';' and '#' do at the start of a value; '/' alone stays readable
        const bool comment = c == '/' && ((i + 1 < text.size() && text[i + 1] == '/') || (i > 0 && text[i - 1] == '/'));
        if (c == '%' || comment || c == ';' || c == '#' || c < 32) {
            char escape[4];
            std::snprintf(escape, sizeof(escape), "%%%02X", c);
            out += escape;
        } else {
            out += (char)c;
        }
    }
    return out;
}

std::string DecodeValue(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size()) {
            out += (char)std::stoi(text.substr(i + 1, 2), nullptr, 16);
            i += 2;
        } else {
            out += text[i];
        }
    }
    return out;
}

std::string HexEncode(const std::string& bytes) {
    static const char* digits = "0123456789abcdef";
    std::string out;
    out.reserve(bytes.size() * 2);
    for (unsigned char c : bytes) {
        out += digits[c >> 4];
        out += digits[c & 15];
    }
    return out;
}

std::string HexDecode(const std::string& hex) {
    std::string out;
    for (size_t i = 0; i + 1 < hex.size(); i += 2) out += (char)std::stoi(hex.substr(i, 2), nullptr, 16);
    return out;
}

// ------------------------------------------------------------------------------------------ reading

namespace {

/// A save's title in the language shown: it is written in English ("chapter - objective"), each part translated on its
/// own (an objective's clock " [2:00]" stays as it is).
std::string ShownTitle(const std::string& title) {
    std::string shown;
    size_t from = 0;
    while (from <= title.size()) {
        size_t to = title.find(" - ", from);
        if (to == std::string::npos) to = title.size();
        const std::string part = title.substr(from, to - from);
        const size_t clock = part.find(" [");
        if (!shown.empty()) shown += " - ";
        shown += Tr(part.substr(0, clock)) + (clock == std::string::npos ? "" : part.substr(clock));
        from = to + 3;
    }
    return shown;
}

}  // namespace

bool ReadSaveFile(const std::string& diskPath, IniFile& out) {
    std::ifstream in(fs::u8path(diskPath), std::ios::binary);
    if (!in) return false;
    std::stringstream text;
    text << in.rdbuf();
    out.Parse(text.str());
    return out.Find("save") != nullptr;
}

bool ReadSaveInfo(const std::string& diskPath, SaveInfo& info) {
    // only the [Save] header (written first): the save list reads every save after each save, and a whole
    // conquest save is large (milestone 9D.12: the autosave's stall)
    std::ifstream in(fs::u8path(diskPath), std::ios::binary);
    if (!in) return false;
    std::string text, line;
    bool inSave = false;
    while (std::getline(in, line)) {
        const size_t first = line.find_first_not_of(" \t");
        if (first != std::string::npos && line[first] == '[') {
            if (inSave) break;
            inSave = ToLower(line).find("[save]") != std::string::npos;
        }
        if (inSave) text += line + "\n";
    }
    IniFile ini;
    ini.Parse(text);
    if (!ini.Find("save")) return false;
    info.path = diskPath;
    info.thumbnail = fs::u8path(diskPath).replace_extension(".bmp").u8string();
    info.title = ShownTitle(SaveValue(ini, "save", "title", fs::u8path(diskPath).stem().u8string()));
    info.profile = SaveValue(ini, "save", "profile");
    info.scenario = SaveValue(ini, "save", "scenario");
    info.campaign = SaveValue(ini, "save", "campaign");
    info.created = SaveValue(ini, "save", "created");
    info.kind = SaveValue(ini, "save", "kind", "manual");
    info.playTime = ini.GetFloat("save", "playtime", 0);
    info.skirmish = !SaveValue(ini, "save", "skirmishboss").empty();
    return true;
}

std::vector<SaveInfo> ListSaves(const std::string& directory, const std::string& profile) {
    std::vector<SaveInfo> saves;
    std::error_code ec;
    for (const auto& entry : fs::recursive_directory_iterator(fs::u8path(directory), ec)) {
        if (!entry.is_regular_file(ec) || ToLower(entry.path().extension().u8string()) != ".sav") continue;
        SaveInfo info;
        if (!ReadSaveInfo(entry.path().u8string(), info)) continue;
        if (!profile.empty() && ToLower(info.profile) != ToLower(profile)) continue;
        saves.push_back(std::move(info));
    }
    // "2026-10-25 17:15:02" sorts as text; newest first
    std::sort(saves.begin(), saves.end(), [](const SaveInfo& a, const SaveInfo& b) {
        return a.created != b.created ? a.created > b.created : a.path > b.path;
    });
    return saves;
}

bool DeleteSave(const SaveInfo& save) {
    std::error_code ec;
    fs::remove(fs::u8path(save.thumbnail), ec);
    return fs::remove(fs::u8path(save.path), ec);
}

std::string FormatPlayTime(float seconds) {
    const int total = (int)seconds;
    char text[32];
    if (total >= 3600) std::snprintf(text, sizeof(text), "%d:%02d:%02d", total / 3600, total / 60 % 60, total % 60);
    else std::snprintf(text, sizeof(text), "%d:%02d", total / 60, total % 60);
    return text;
}

}  // namespace reborn
