// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  core/localization.h - The game speaks the language of the player's own copy (English / German)
// =====================================================================================================
//  The original game is written in English; a localized copy adds data/locale/:
//
//      settings.ini    [Startup] Locale = default            -> data/locale/default.lcl
//      default.lcl     blocks of three lines, a blank line between them (Latin-1):
//                          objective                         category
//                          Extort the Arms Dealer!           the English text (the scripts use it as the key)
//                          Erpresse den Waffenhändler!       the translation
//                      The "filename" category moves files: data/sound/voice/ -> data/locale/speech/ (the
//                      voices), data/user_interface/winlose/winlarge.png -> data/locale/winlarge.png (art with
//                      text in it) ...
//
//  Reborn does the same: Tr() / Get() translate, and the file moves are handed to the Vfs (Vfs::SetRedirects),
//  so every picture and sound of the copy's language is found by its original path. A copy without
//  data/locale/ (or without translations) is English. Nothing is shipped with Reborn: the language comes from
//  the player's game files.
//
//  The setting ([Interface] Language in Reborn/settings.ini, the "Language" row in the settings):
//      auto      the copy's own language (default)
//      english   the original English texts, voices and pictures (no moves)
//
//  Texts Reborn adds itself (buttons and messages the original does not have) have their German in
//  localization.cpp; they are used when the copy's language is German. Messages with values are templates:
//  TrF("%1 is down!", {name}) translates "%1 is down!" and then puts the values in for %1, %2 ...
//  --report-untranslated logs every text shown in German that has no translation (once each).
//
//      GetLocalization().Select("auto");
//      ui.Text(font, Tr(english), ...);   // english: a text of the game (core/original_text.h)
//      fw.localize(text, category)  ->  GetLocalization().Get(category, text)
// =====================================================================================================
#pragma once

#include <initializer_list>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace reborn {

class Localization {
public:
    /// "auto" (the copy's language) or "english". Loads the .lcl, sets the Vfs file moves.
    void Select(const std::string& setting);
    const std::string& Setting() const { return mSetting; }
    /// The copy's own language name: "Deutsch" if its .lcl has German translations, "English" without
    /// translations, else the locale's name.
    const std::string& CopyLanguage();
    /// The language shown now ("English" or the copy's language).
    std::string Current() { return mTranslated ? CopyLanguage() : std::string("English"); }
    /// True if the copy has a translation to offer (the settings then show the Language row).
    bool HasTranslation();

    /// The translation of an English text of `category` (the .lcl), else of the same text in any category,
    /// else the English text itself.
    std::string Get(const std::string& category, const std::string& english) const;
    std::string Get(const std::string& english) const { return Get("", english); }
    /// The English source of a text shown in the current language (for the test autopilot, which reads
    /// objectives); the text itself if it is not a translation.
    std::string English(const std::string& text) const;

    /// German for a text of Reborn's own content (a scenario's Name_de / Description_de, a mission script's
    /// translate("...", "...")): used whenever the copy's language is German, also after a language change.
    void AddGerman(const std::string& english, const std::string& german);

    /// Log texts that are shown untranslated (--report-untranslated).
    void ReportMissing(bool on) { mReportMissing = on; }

    /// Numbers for the self-test (--locale-test).
    size_t Entries() const { return mEntryCount; }
    size_t Redirects() const { return mRedirectCount; }

private:
    struct Lcl {
        std::unordered_map<std::string, std::string> byKey;       // category + '\n' + english
        std::unordered_map<std::string, std::string> byEnglish;   // first translation of a text
        std::unordered_map<std::string, std::string> byLower;     // ... with the English in lower case ("Shadows" = "SHADOWS")
        std::unordered_map<std::string, std::string> reverse;     // translation -> english
        std::vector<std::pair<std::string, std::string>> redirects;
        size_t entries = 0;
    };
    /// Reads data/locale/<name>.lcl through the Vfs; false if missing.
    static bool LoadLcl(const std::string& name, Lcl& out);
    /// The locale the copy uses (data/locale/settings.ini [Startup] Locale), "" without one.
    static std::string CopyLocale();
    void AddRebornTexts(const std::string& language);
    std::vector<std::pair<std::string, std::string>> mExtraGerman;   // AddGerman's, kept for a language change

    std::string mSetting = "english";
    Lcl mLcl;
    bool mTranslated = false;
    bool mReportMissing = false;
    mutable std::unordered_map<std::string, bool> mMissing;
    bool mCopyChecked = false;
    std::string mCopyLanguage = "English";
    bool mCopyHasTranslation = false;
    size_t mEntryCount = 0, mRedirectCount = 0;
};

Localization& GetLocalization();

/// The current language's text for an English one (any category).
std::string Tr(const std::string& english);
/// A Reborn message with values: the English template ("%1 joins your gang") is translated, then %1 .. %9 are
/// replaced by the values.
std::string TrF(const std::string& english, std::initializer_list<std::string> values);

}  // namespace reborn
