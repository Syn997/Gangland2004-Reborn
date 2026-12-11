// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  ui/font_table.h - Which font the original uses for which text (data/user_interface/fonts.ini)
// =====================================================================================================
//  The original game names a font and size for every kind of text, e.g.
//
//      [TelephoneView]               [BusinessInfo]
//      InfoLine = 17 Impact          Text = 12 Times New Roman
//
//  Reborn reads this file from the game data at start (a mod can replace it) and asks it instead of
//  hard-wiring fonts:
//
//      const FontSpec& spec = GetFontTable().Get("TelephoneView", "InfoLine");   // {"impact", 17}
//      ui.Text(ui.Font(spec.face, spec.size), ...);
//
//  The face is the folder under data/fonts/ansi/ ("Times New Roman" -> "timesnewroman").
// =====================================================================================================
#pragma once

#include <string>
#include <unordered_map>

namespace reborn {

struct FontSpec {
    std::string face = "impact";
    int size = 19;
};

class FontTable {
public:
    /// Reads data/user_interface/fonts.ini (false if missing: every lookup gives Impact 19).
    bool Load();
    /// The font of `section` / `key` (case-insensitive), or `fallback` if the file does not name one.
    const FontSpec& Get(const std::string& section, const std::string& key) const;

private:
    std::unordered_map<std::string, FontSpec> mFonts;   // "section/key" in lower case
    FontSpec mFallback;
};

/// The table, loaded on first use.
FontTable& GetFontTable();

}  // namespace reborn
