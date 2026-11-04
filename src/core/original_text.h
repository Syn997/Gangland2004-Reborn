// =====================================================================================================
//  core/original_text.h - Texts of the original game, read from the player's own gangland.exe
// =====================================================================================================
//  Gangland's English texts (messages, dialogs, button labels) live in its executable; data/locale/*.lcl
//  translates them. Reborn does not carry copies of them: the code names a text by its address in
//  gangland.exe, reads it from the install at run time and translates it like the original (Tr).
//
//      Say(OriginalText(text::kEngaged));                           // in the language of the copy
//      Say(OriginalFormat(text::kBeautyDress, {Dollars(price)}));   // %d / %s filled in order
//
//  Without the file (or at an address that holds no text) the result is empty.
// =====================================================================================================
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace reborn {

/// The text at this address of gangland.exe (virtual address, as in docs/formats.md), untranslated.
std::string OriginalTextRaw(uint32_t address);
/// The same, translated to the current language (data/locale, see core/localization.h).
std::string OriginalText(uint32_t address);
/// OriginalText with its %d / %s / %i placeholders replaced by `args` in order.
std::string OriginalFormat(uint32_t address, const std::vector<std::string>& args);
/// `count` 32-bit numbers at this address of gangland.exe (tables the game keeps in its data); empty if the
/// file or the address is missing.
std::vector<int32_t> OriginalInts(uint32_t address, int count);

/// Where the texts Reborn uses are (gangland.exe 1.x, the version every copy has).
namespace text {
// the Dynasty (FUN_00492620 proposal dialog, FUN_004f4a80 engagement, FUN_004964b0 wedding, 0x49b540)
inline constexpr uint32_t kBeautyName = 0x689e50;       // her name on the dialog
inline constexpr uint32_t kBeautyDress = 0x689e6c;      // proposal, look SPOUSESEDUCTIVE ($%d)
inline constexpr uint32_t kBeautyBook = 0x689f48;       // proposal, look SPOUSEINTELLECTUAL ($%d)
inline constexpr uint32_t kBeautySurfBoard = 0x68a04c;  // proposal, look SPOUSESPORTY ($%d)
inline constexpr uint32_t kBuyIt = 0x689f38;            // button, dress and book
inline constexpr uint32_t kPayIt = 0x68a040;            // button, surf board
inline constexpr uint32_t kForgetIt = 0x689e40;         // button: no
inline constexpr uint32_t kMarryMe = 0x689e60;          // dialog title
inline constexpr uint32_t kEngaged = 0x68dfd8;
inline constexpr uint32_t kGotWife = 0x68a240;
inline constexpr uint32_t kMarriageCancelled = 0x68a21c;
inline constexpr uint32_t kWifeAttacked = 0x68a3e8;
inline constexpr uint32_t kChildBoy = 0x68a3b4;         // "%s ..." (the father's name)
inline constexpr uint32_t kChildGirl = 0x68a3cc;
// the boss and the phone (FUN_00480570, 0x4f70a0)
inline constexpr uint32_t kOnlyBossPhones = 0x68931c;
inline constexpr uint32_t kLeaderInOffice = 0x689340;
inline constexpr uint32_t kNeedToTalk = 0x694db0;
inline constexpr uint32_t kOnIt = 0x694e28;
inline constexpr uint32_t kBossDead = 0x68e01c;         // "<boss> is dead! ..." (names Vincenzo)
// winning and losing (World::UpdateWinningCriteria 0x5bdf00)
inline constexpr uint32_t kYouDied = 0x699ca4;
inline constexpr uint32_t kSafehouseLostFinal = 0x699c84;
inline constexpr uint32_t kOtherBossesDied = 0x699c58;
inline constexpr uint32_t kSafehouseLost = 0x68dddc;
inline constexpr uint32_t kSafehouseTaken = 0x68ddc0;
// experience (0x4c9d60)
inline constexpr uint32_t kMaxXp = 0x68c058;
inline constexpr uint32_t kGainedLevel = 0x68c024;       // "%s ..." a man of yours
inline constexpr uint32_t kCombatLevel = 0x68c038;       // "%s ... %d" the hero
inline constexpr uint32_t kBusinessLevel = 0x68c000;
inline constexpr uint32_t kLeadershipLevel = 0x68bfdc;
// the function bar's help lines (0x428b20: slot 0 medikit, 1 reload, 2 crouch / stand, 3 primary / secondary
// attack, 4 auto attack / hold fire - the original's screenshot of the first job shows places 0-3 and the target
// button)
inline constexpr uint32_t kHelpMedikit = 0x6858d0;      // [F1] Use medic-kit
inline constexpr uint32_t kHelpReload = 0x6858bc;       // [F2] Reload
inline constexpr uint32_t kHelpStand = 0x68589c;        // [F3] Change to Stand up      (icon "sit")
inline constexpr uint32_t kHelpCrouch = 0x685880;       // [F3] Change to Crouch        (icon "stand")
inline constexpr uint32_t kHelpCrouchAll = 0x68585c;    // [F3] Change All to Crouch    (icon "sit_slash_stand")
inline constexpr uint32_t kHelpSecondaryAttack = 0x68582c;   // [F4] Change to secondary attack (icon "primaryattack")
// goods (game/goods.h)
inline constexpr uint32_t kHelpLiquor = 0x6856bc;       // [F4] Toggle whether liquor is used or not in the speak-easy
inline constexpr uint32_t kDeliverPerMinute = 0x684744; // Deliver: %d / minute (the weapon shop)
inline constexpr uint32_t kStoleLiquor = 0x68a684;      // You stole %d liquer (sic)
inline constexpr uint32_t kStoleAmmo = 0x68a640;        // You stole a total of %d ammunition
inline constexpr uint32_t kNothingToSteal = 0x68a698;   // Nothing to steal!
}  // namespace text

}  // namespace reborn
