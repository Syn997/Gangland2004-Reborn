// SPDX-License-Identifier: GPL-3.0-or-later
// ui/font_table.cpp - see font_table.h
#include "ui/font_table.h"

#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"

#include <cctype>
#include <cstdlib>

namespace reborn {

bool FontTable::Load() {
    mFonts.clear();
    IniFile ini;
    if (!ini.Load("data/user_interface/fonts.ini")) {
        LogWarn("fonts: data/user_interface/fonts.ini not found, using Impact 19 everywhere");
        return false;
    }
    for (const IniFile::Section& section : ini.Sections()) {
        for (const auto& [key, value] : section.values) {
            // "17 Impact", "12 Times New Roman"
            const std::string text = Trim(value);
            const size_t space = text.find(' ');
            if (space == std::string::npos) continue;
            FontSpec spec;
            spec.size = std::atoi(text.c_str());
            spec.face.clear();
            for (char c : text.substr(space + 1))
                if (!std::isspace((unsigned char)c)) spec.face += (char)std::tolower((unsigned char)c);
            if (spec.size <= 0 || spec.face.empty()) continue;
            mFonts[section.name + "/" + key] = spec;
        }
    }
    LogInfo("fonts: %zu entries from fonts.ini", mFonts.size());
    return true;
}

const FontSpec& FontTable::Get(const std::string& section, const std::string& key) const {
    auto it = mFonts.find(ToLower(section) + "/" + ToLower(key));
    return it != mFonts.end() ? it->second : mFallback;
}

FontTable& GetFontTable() {
    static FontTable table;
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        table.Load();
    }
    return table;
}

}  // namespace reborn
