// core/localization.cpp - see localization.h
#include "core/localization.h"

#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "core/vfs.h"

#include <cctype>

namespace reborn {

namespace {

/// Texts Reborn shows that the original's .lcl does not have, in German (Latin-1, like the game's files).
const std::vector<std::pair<const char*, const char*>>& RebornGerman() {
    static const std::vector<std::pair<const char*, const char*>> texts = {
        // HUD and orders
        {"Answer the phone", "Telefon abnehmen"},
        {"Click the target", "Klicken Sie auf das Ziel"},
        {"Reloaded", "Nachgeladen"},
        {"Fist", "Faust"},
        {"Using a medikit", "Medikit wird benutzt"},
        {"Nobody selected is hurt", "Niemand der Ausgew\xE4hlten ist verletzt"},
        {"No medikits left", "Keine Medikits mehr"},
        // dialogs and screens
        {"LATER", "SP\xC4TER"},
        {"CLICK TO CONTINUE", "KLICKEN ZUM FORTFAHREN"},
        {"CLICK TO RETURN TO THE MENU", "KLICKEN, UM ZUM MEN\xDC ZUR\xDC" "CKZUKEHREN"},
        {"CHAPTER COMPLETE", "KAPITEL ABGESCHLOSSEN"},
        {"CHAPTER LOST", "KAPITEL VERLOREN"},
        {"SAFEHOUSE LOST", "UNTERSCHLUPF VERLOREN"},
        // menus and settings
        {"AUDIO", "AUDIO"},
        {"INTERFACE", "OBERFL\xC4" "CHE"},
        {"Building cut-away", "Geb\xE4ude aufschneiden"},
        {"CONTINUE", "WEITER"},
        {"CREATE", "ERSTELLEN"},
        {"CREATE PROFILE", "PROFIL ERSTELLEN"},
        {"DELETE", "L\xD6SCHEN"},
        {"Difficulty", "Schwierigkeit"},
        {"Display mode", "Anzeigemodus"},
        {"FREE ROAM", "FREIES SPIEL"},
        {"Frame limit", "Bildraten-Grenze"},
        {"HUD size", "HUD-Gr\xF6\xDF" "e"},
        {"Language", "Sprache"},
        {"LOAD", "LADEN"},
        {"LOAD GAME", "SPIEL LADEN"},
        {"MAIN MENU", "HAUPTMEN\xDC"},
        {"QUIT GAME", "SPIEL BEENDEN"},
        {"RESET", "ZUR\xDC" "CKSETZEN"},
        {"SAVE", "SPEICHERN"},
        {"SAVE GAME", "SPIEL SPEICHERN"},
        {"SCENARIOS", "SZENARIEN"},
        {"SETTINGS", "EINSTELLUNGEN"},
        {"SINGLE PLAYER", "EINZELSPIELER"},
        {"Show FPS", "FPS anzeigen"},
        {"On", "An"},
        {"Off", "Aus"},
        {"Windowed", "Fenster"},
        {"Borderless", "Randlos"},
        {"Fullscreen", "Vollbild"},
        {"Unlimited", "Unbegrenzt"},
        {"Adaptive", "Adaptiv"},
        {"+  NEW SAVED GAME", "+  NEUER SPIELSTAND"},
        {"COMING SOON", "DEMN\xC4" "CHST"},
        {"PORTRAIT", "PORTR\xC4T"},
        {"DIFFICULTY", "SCHWIERIGKEIT"},
    };
    return texts;
}

/// Latin-1 upper case (the game's text files are Latin-1): a..z, à..þ (not ß, not ÷).
std::string UpperLatin1(std::string s) {
    for (char& c : s) {
        const unsigned char u = (unsigned char)c;
        if (u >= 'a' && u <= 'z') c = (char)(u - 32);
        else if (u >= 0xE0 && u <= 0xFE && u != 0xF7) c = (char)(u - 32);
    }
    return s;
}

/// Latin-1 lower case.
std::string LowerLatin1(std::string s) {
    for (char& c : s) {
        const unsigned char u = (unsigned char)c;
        if (u >= 'A' && u <= 'Z') c = (char)(u + 32);
        else if (u >= 0xC0 && u <= 0xDE && u != 0xD7) c = (char)(u + 32);
    }
    return s;
}

/// "SAVE GAME" yes, "Save game" no.
bool AllCaps(const std::string& s) {
    bool letter = false;
    for (unsigned char c : s) {
        if (std::islower(c)) return false;
        letter = letter || std::isupper(c);
    }
    return letter;
}

/// German if many translations carry umlauts or common German words.
bool LooksGerman(const std::unordered_map<std::string, std::string>& reverse) {
    size_t german = 0, total = 0;
    for (const auto& entry : reverse) {
        const std::string& t = entry.first;
        ++total;
        if (t.find_first_of("\xE4\xF6\xFC\xDF\xC4\xD6\xDC") != std::string::npos || t.find(" der ") != std::string::npos ||
            t.find(" und ") != std::string::npos || t.find(" nicht ") != std::string::npos)
            ++german;
    }
    return total > 0 && german * 10 > total;
}

}  // namespace

Localization& GetLocalization() {
    static Localization instance;
    return instance;
}

std::string Tr(const std::string& english) { return GetLocalization().Get(english); }

std::string Localization::CopyLocale() {
    IniFile ini;
    if (!ini.Load("data/locale/settings.ini")) return "";
    return Trim(ini.Get("startup", "locale"));
}

bool Localization::LoadLcl(const std::string& name, Lcl& out) {
    out = Lcl{};
    std::string text;
    if (name.empty() || !GetVfs().ReadText("data/locale/" + name + ".lcl", text)) return false;
    std::vector<std::string> block;
    auto flush = [&] {
        if (block.size() >= 2) {
            ++out.entries;
            const std::string& category = block[0];
            const std::string& english = block[1];
            const std::string translation = block.size() >= 3 ? block[2] : "";
            if (ToLower(category) == "filename") {
                if (!translation.empty()) out.redirects.push_back({english, translation});
            } else if (!translation.empty()) {
                out.byKey.emplace(ToLower(category) + "\n" + english, translation);
                out.byEnglish.emplace(english, translation);
                out.byLower.emplace(LowerLatin1(english), translation);
                out.reverse.emplace(translation, english);
            }
        }
        block.clear();
    };
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(start, end - start);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
        if (line.empty()) flush();
        else block.push_back(line);
        start = end + 1;
    }
    flush();
    return true;
}

const std::string& Localization::CopyLanguage() {
    if (!mCopyChecked) {
        mCopyChecked = true;
        Lcl lcl;
        const std::string locale = CopyLocale();
        if (LoadLcl(locale, lcl) && !lcl.reverse.empty()) {
            mCopyHasTranslation = true;
            mCopyLanguage = LooksGerman(lcl.reverse) ? "Deutsch" : locale;
        }
    }
    return mCopyLanguage;
}

bool Localization::HasTranslation() {
    CopyLanguage();
    return mCopyHasTranslation;
}

void Localization::AddRebornTexts(const std::string& language) {
    if (language != "Deutsch") return;
    for (const auto& [english, german] : RebornGerman()) {
        mLcl.byEnglish.emplace(english, german);
        mLcl.byLower.emplace(LowerLatin1(english), german);
        mLcl.reverse.emplace(german, english);
    }
}

void Localization::Select(const std::string& setting) {
    mSetting = ToLower(Trim(setting)) == "english" ? "english" : "auto";
    mLcl = Lcl{};
    mTranslated = false;
    if (mSetting == "auto") {
        const std::string locale = CopyLocale();
        if (LoadLcl(locale, mLcl)) {
            mTranslated = !mLcl.reverse.empty();
            AddRebornTexts(CopyLanguage());
        }
    }
    mEntryCount = mLcl.entries;
    mRedirectCount = mLcl.redirects.size();
    // the copy's pictures and voices: only with its language (English = the original files)
    GetVfs().SetRedirects(mTranslated ? mLcl.redirects : std::vector<std::pair<std::string, std::string>>{});
    LogInfo("language: %s (%zu texts, %zu file moves)", Current().c_str(), mLcl.byEnglish.size(),
            mTranslated ? mLcl.redirects.size() : (size_t)0);
}

std::string Localization::Get(const std::string& category, const std::string& english) const {
    if (!mTranslated || english.empty()) return english;
    if (!category.empty()) {
        auto it = mLcl.byKey.find(ToLower(category) + "\n" + english);
        if (it != mLcl.byKey.end()) return it->second;
    }
    auto it = mLcl.byEnglish.find(english);
    if (it == mLcl.byEnglish.end()) {
        it = mLcl.byLower.find(LowerLatin1(english));   // the menus spell some labels differently
        if (it == mLcl.byLower.end()) return english;
    }
    // keep the casing of the English label: "SAVE" -> "SPEICHERN", "Shadows" -> "Schatten" (not "SCHATTEN")
    if (AllCaps(english)) return UpperLatin1(it->second);
    if (AllCaps(it->second)) {
        std::string t = LowerLatin1(it->second);
        t[0] = UpperLatin1(t.substr(0, 1))[0];
        return t;
    }
    return it->second;
}

std::string Localization::English(const std::string& text) const {
    auto it = mLcl.reverse.find(text);
    return it != mLcl.reverse.end() ? it->second : text;
}

}  // namespace reborn
