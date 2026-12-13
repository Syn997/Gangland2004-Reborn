// SPDX-License-Identifier: GPL-3.0-or-later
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
inline constexpr uint32_t kChildBoy = 0x68a3b4;         // a son is born (the father's name filled in)
inline constexpr uint32_t kChildGirl = 0x68a3cc;
// the boss and the phone (FUN_00480570, 0x4f70a0)
inline constexpr uint32_t kOnlyBossPhones = 0x68931c;
inline constexpr uint32_t kLeaderInOffice = 0x689340;
inline constexpr uint32_t kNeedToTalk = 0x694db0;
inline constexpr uint32_t kOnIt = 0x694e28;
inline constexpr uint32_t kTasks = 0x689254;          // "Tasks:" over the phone (TelephoneView, 0x47fd2b)
inline constexpr uint32_t kBossDead = 0x68e01c;         // a family's boss died (names him)
// the Bomber's actions (help texts, table 0x66f144)
inline constexpr uint32_t kPlaceTimebomb = 0x688fc0;
inline constexpr uint32_t kDisarmBomb = 0x688f58;
// the Businessman and the Lawyer (0x4a3040, 0x4f3d60)
inline constexpr uint32_t kBribeCivilian = 0x688f20;   // the Businessman's bribe action and its cost
inline constexpr uint32_t kLowOnCash = 0x68b52c;
// a dead man's crate (0x4877b0): what was found in it, per family stock 0-5
// the character info window (milestone P.6, 0x455370 / 0x455670) and recruitment on / off (0x428b20)
inline constexpr uint32_t kHelpSkillBar = 0x686c0c;     // help line of the health and skill bars
inline constexpr uint32_t kXpProgress = 0x686ca8;       // title of the experience bar
inline constexpr uint32_t kHealthLabel = 0x686ca0;      // label: health
inline constexpr uint32_t kXpLabel = 0x6850b4;          // label: experience
inline constexpr uint32_t kXpToNext = 0x686c8c;         // label: experience to the next level
inline constexpr uint32_t kCombatLevelTitle = 0x686c7c;   // title: combat level
inline constexpr uint32_t kLeadershipLevelTitle = 0x686c68;
inline constexpr uint32_t kBusinessLevelTitle = 0x686c58;
inline constexpr uint32_t kValueOfTotal = 0x686d98;     // "%d / %d" (health, experience)
// the level descriptions under the bars (0x4569ae ...): combat 6 (lousy ... extremely good), leadership 7 (the boss
// controls 2 ... 8 units), business 7 (income boost 0 ... 120 %); each list in the file from its last entry down
inline constexpr uint32_t kCombatLevelText[6] = {0x686fb0, 0x686f8c, 0x686f68, 0x686f44, 0x686f1c, 0x686ef0};
inline constexpr uint32_t kLeadershipLevelText[7] = {0x686ed4, 0x686eb8, 0x686e9c, 0x686e80, 0x686e64, 0x686e48, 0x686e2c};
inline constexpr uint32_t kBusinessLevelText[7] = {0x686e18, 0x686e04, 0x686df0, 0x686ddc, 0x686dc8, 0x686db4, 0x686da0};
inline constexpr uint32_t kDrivingLabel = 0x684964;     // "DRIVING" over the capo's picture while he is in a car
inline constexpr uint32_t kDisableRecruit = 0x685670;   // recruitment off (the man's type filled in)
inline constexpr uint32_t kEnableRecruit = 0x68568c;    // recruitment on (the man's type filled in)
// the Chief of Police (milestone P.8; his update 0x49c970, the talk 0x4ba5b0, the answer 0x49ea90)
inline constexpr uint32_t kChiefWaiting = 0x68a468;     // the police chief arrived at the safehouse
inline constexpr uint32_t kChiefImpatient = 0x68a440;   // the police chief is losing patience
inline constexpr uint32_t kChiefName = 0x68b9dc;        // his name on the dialog
inline constexpr uint32_t kChiefTaxes = 0x68b9ec;       // the dialog's title (the payment)
inline constexpr uint32_t kChiefDemand = 0x68b898;      // his demand ($3000)
inline constexpr uint32_t kChiefPay = 0x68b87c;         // button: pay
inline constexpr uint32_t kChiefRefuse = 0x68b88c;      // button: refuse
// a money bag (MoneyBag 0x488b90, milestone P.5): the money found
inline constexpr uint32_t kFoundMoney = 0x689ad4;
inline constexpr uint32_t kCrateGot[6] = {0x689a48, 0x689a2c, 0x689a0c, 0x6899f8, 0x6899e0, 0x6899cc};
// winning and losing (World::UpdateWinningCriteria 0x5bdf00)
inline constexpr uint32_t kYouDied = 0x699ca4;
inline constexpr uint32_t kSafehouseLostFinal = 0x699c84;
inline constexpr uint32_t kOtherBossesDied = 0x699c58;
inline constexpr uint32_t kSafehouseLost = 0x68dddc;
inline constexpr uint32_t kSafehouseTaken = 0x68ddc0;
// experience (0x4c9d60)
inline constexpr uint32_t kMaxXp = 0x68c058;
inline constexpr uint32_t kGainedLevel = 0x68c024;       // a man of yours gained a level (his name filled in)
inline constexpr uint32_t kCombatLevel = 0x68c038;       // the hero's new combat level (name, level)
inline constexpr uint32_t kBusinessLevel = 0x68c000;
inline constexpr uint32_t kLeadershipLevel = 0x68bfdc;
// the function bar's help lines (0x428b20: slot 0 medikit, 1 reload, 2 crouch / stand, 3 primary / secondary
// attack, 4 auto attack / hold fire - the original's screenshot of the first job shows places 0-3 and the target
// button)
inline constexpr uint32_t kHelpMedikit = 0x6858d0;      // [F1] use the medikit
inline constexpr uint32_t kHelpReload = 0x6858bc;       // [F2] reload
inline constexpr uint32_t kHelpStand = 0x68589c;        // [F3] stand up                 (icon "sit")
inline constexpr uint32_t kHelpCrouch = 0x685880;       // [F3] crouch                   (icon "stand")
inline constexpr uint32_t kHelpCrouchAll = 0x68585c;    // [F3] all crouch               (icon "sit_slash_stand")
inline constexpr uint32_t kHelpSecondaryAttack = 0x68582c;   // [F4] to the secondary attack (icon "primaryattack")
inline constexpr uint32_t kHelpPrimaryAttack = 0x6857fc;     // [F4] to the primary attack   (icon "secondaryattack")
inline constexpr uint32_t kHelpPrimaryAll = 0x6857c8;        // [F4] all to the primary attack (icon "primary_slash_secondaryattack")
inline constexpr uint32_t kHelpHoldFire = 0x68578c;     // [F5] to hold fire            (icon "attack")
inline constexpr uint32_t kHelpAutoAttack = 0x685768;   // [F5] to auto attack          (icon "hold_fire")
inline constexpr uint32_t kHelpHoldFireAll = 0x68573c;  // [F5] all to hold fire        (icon "attack_hold")
// the safehouse's function bar (0x428b20, a building of the player's family selected)
inline constexpr uint32_t kHelpLockDoor = 0x68570c;     // [F1] lock the door           (icon "lock_door")
inline constexpr uint32_t kHelpUnlockDoor = 0x68571c;   // [F1] unlock the door
inline constexpr uint32_t kHelpMattresses = 0x685644;   // [F2] the family on alert    (icon "matresses")
inline constexpr uint32_t kHelpStandDown = 0x685660;    // [F2] end the alert
inline constexpr uint32_t kHelpContract = 0x685620;     // [F3] a contract on a man      (icon "contract" / "contract_disabled")
inline constexpr uint32_t kHelpFamilyAttack = 0x6855fc; // [F4] the family's auto attack on / off (icon "attack" / "hold_fire")
inline constexpr uint32_t kBountyPaid = 0x68e008;       // a bounty was paid (amount)
// goods (game/economy/goods.h)
inline constexpr uint32_t kHelpLiquor = 0x6856bc;       // [F4] the speak-easy uses liquor or not
inline constexpr uint32_t kDeliverPerMinute = 0x684744; // deliveries per minute (the weapon shop)
// the weapon shop's window (0x406300; campaign review 2.5)
inline constexpr uint32_t kShopTitle = 0x6846f0;        // "STOCK & ORDERS", BuyWeapons*Headline over the window
inline constexpr uint32_t kShopLeave = 0x6846c4;        // button: never mind, I'm leaving
inline constexpr uint32_t kShopBuy = 0x684690;          // button: buy
inline constexpr uint32_t kShopBuyAndExit = 0x684654;   // button: buy and leave
inline constexpr uint32_t kShopBought = 0x68475c;       // a card's price line: bought (red)
inline constexpr uint32_t kShopPrice = 0x684764;        // a card's price line: "Price: $%d"
inline constexpr uint32_t kStoleLiquor = 0x68a684;      // liquor stolen (amount)
inline constexpr uint32_t kStoleAmmo = 0x68a640;        // ammunition stolen (amount)
inline constexpr uint32_t kNothingToSteal = 0x68a698;   // nothing to steal
// milestone 10.2: the SKIRMISH screen (main menu 0x458d20, lobby slots 0x41d9a0 / 0x41db00, profile view 0x46da40)
inline constexpr uint32_t kSkirmish = 0x687070;         // the mode's title
inline constexpr uint32_t kSlotNoCpu = 0x684dd0;        // slot: empty
inline constexpr uint32_t kSlotWeak = 0x684e08;         // slot: AI level 1
inline constexpr uint32_t kSlotLocal = 0x684df8;        // slot: AI level 2
inline constexpr uint32_t kSlotNormal = 0x684de8;       // slot: AI level 3
inline constexpr uint32_t kSlotHard = 0x684dd8;         // slot: AI level 4
inline constexpr uint32_t kSlotPlayer = 0x684d98;       // slot: a player
inline constexpr uint32_t kSelectedBoss = 0x687e28;     // title of the boss's profile
inline constexpr uint32_t kBestWeapon = 0x687e18;       // label: best weapon
inline constexpr uint32_t kPrimarySkill = 0x687e08;     // label: primary skill
inline constexpr uint32_t kSecondarySkill = 0x687df4;   // label: secondary skill
inline constexpr uint32_t kWeakness = 0x687de8;         // label: weakness
// milestone 10.5: the lobby's Hall of Fame (tabs 0x42f4f0, COMBAT 0x43b750, KILLS'N'SKILLS 0x435330 / 0x435910,
// BUSINESS 0x430880, HALL OF SHAME 0x43a300)
inline constexpr uint32_t kFameTabs[4] = {0x685a28, 0x685a18, 0x685a0c, 0x6859fc};   // the four tabs: combat, kills and skills, business, shame
inline constexpr uint32_t kFameRank = 0x685a84;         // column: rank
inline constexpr uint32_t kFameName = 0x685a7c;         // column: name
inline constexpr uint32_t kFameGames = 0x685a6c;        // column: games
inline constexpr uint32_t kFameWins = 0x685cd8;         // column: wins
inline constexpr uint32_t kFameKills = 0x685ce0;        // column: kills
inline constexpr uint32_t kFameCash = 0x685a74;         // column: cash
inline constexpr uint32_t kFameTakeOvers = 0x685a60;    // column: take-overs
inline constexpr uint32_t kFameCompleted = 0x685a54;    // column: completed
inline constexpr uint32_t kFameNobody = 0x685b40;       // an empty place
inline constexpr uint32_t kFameUnitKills = 0x685be0;    // unit: kills
inline constexpr uint32_t kFameSeductions = 0x685bd4;   // unit: seductions
inline constexpr uint32_t kFameFamilyUnits = 0x685b58;  // row: family units
inline constexpr uint32_t kFameSuperUnits = 0x685b4c;   // row: super units
inline constexpr uint32_t kFameVictories = 0x685cf4;    // row: victories
inline constexpr uint32_t kFameEnemyKills = 0x685ce8;   // row: enemy kills
inline constexpr uint32_t kFameUnderbossKills = 0x685d00;   // row: underboss kills
inline constexpr uint32_t kFameBossKills = 0x685d10;    // row: boss kills
inline constexpr uint32_t kFameCashPeak = 0x685ae4;     // row: highest cash
inline constexpr uint32_t kFameTakeOversPeak = 0x685ad0;    // row: most take-overs
inline constexpr uint32_t kFameIcm = 0x685ab4;          // row: connection offers completed
inline constexpr uint32_t kFameContracts = 0x685aa0;    // row: contracts completed
/// The Hall of Shame's rows, statistics 0x1c ... 0x24 (civilians killed, first death, fastest death, games given up,
/// killed by the police, killed by Vincenzo, men, businesses and resources lost).
inline constexpr uint32_t kFameShame[9] = {0x685cc4, 0x685cb4, 0x685ca4, 0x685c94, 0x685c80,
                                           0x685c6c, 0x685c60, 0x685c50, 0x685c40};
/// The four brothers as the profile view shows them (0x46da40, profile key Hero 0..3): name, best weapon,
/// primary skill, secondary skill, weakness, description.
struct BossTexts {
    const char* id;   // character type
    uint32_t name, weapon, primary, secondary, weakness, description;
};
inline constexpr BossTexts kBosses[4] = {
    {"MARIO", 0x68851c, 0x688510, 0x688504, 0x6884f8, 0x6884e8, 0x6883fc},    // weapon: tommy gun; weak: accuracy
    {"SONNY", 0x6883f4, 0x6883e4, 0x6883dc, 0x6884f8, 0x6883cc, 0x6882e8},    // weapon: two tommy guns; weak: leadership
    {"ROMANO", 0x6882e0, 0x6882d0, 0x6884f8, 0x6883dc, 0x6882c0, 0x6881d0},   // weapon: sniper rifle; weak: health
    {"ANGELO", 0x6881c8, 0x6881c0, 0x688504, 0x6884f8, 0x6881b4, 0x6880dc},   // weapon: shotgun; weak: stamina
};
// the splash screen (gangland.exe SplashScreen, next to its fonts.ini keys SplashScreen*Headline / *Text)
inline constexpr uint32_t kGoOn = 0x6860b4;             // its button during a level (fw.splashscreen); the start button before one
}  // namespace text

}  // namespace reborn
