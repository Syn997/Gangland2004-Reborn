// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  modes/tactical/tactical_internal.h - Constants and small helpers shared by the tactical mode's source files
// =====================================================================================================
//  TacticalMode (tactical_mode.h) is one class spread over several files:
//      tactical_mode.cpp       setup, saving, the frame, selection and orders, features
//      tactical_hud.cpp        the HUD: leader bar, resource bar, health bars, selection panel
//      tactical_economy.cpp    businesses, store manager dialog, hiring, the weapon shop
//      tactical_dynasty.cpp    beauties, the proposal, wedding and children (game/families/dynasty.h)
//      tactical_crowd.cpp      the people in the streets follow the day (W.2b)
//      tactical_test.cpp       automated test runs ([Test] keys)
//  Only these files include this header.
// =====================================================================================================
#pragma once

#include "core/math_types.h"
#include "core/strings.h"
#include "game/economy/business_catalog.h"
#include "game/world/world.h"

#include <SDL.h>

#include <cstdlib>
#include <string>
#include <vector>

namespace reborn {
namespace tactical {

inline const char* const kMoveMarkerModel = "data/models/general/cursor/cursor_move.mmo";
inline const char* const kOrderSound = "data/sound/ui/click.wav";
inline const char* const kCollectSound = "data/sound/fx/reward.wav";
inline const char* const kDealBackground = "data/user_interface/dialogs/dialog_npc_background.png";
inline const char* const kForHireModel = "data/models/general/characters/for_hire/for_hire.mmo";
inline const char* const kShopBackground = "data/user_interface/buy_weapons/background.png";
inline const char* const kShopMarker = "data/user_interface/buy_weapons/weaponmarker.png";
inline const char* const kBeautyTypes[] = {"SPOUSESEDUCTIVE", "SPOUSEINTELLECTUAL", "SPOUSESPORTY"};
inline constexpr float kDealDistance = 2.6f;    // a unit this close to the store manager starts talking
inline constexpr float kTestDialogSeconds = 6.f;   // automated tests close an open dialog after this
inline constexpr Uint32 kDoubleClickMs = 350;
inline constexpr int kDragThresholdPixels = 8;
inline constexpr float kMarkerSeconds = 1.2f;
inline constexpr float kMessageSeconds = 3.f;
inline constexpr float kInteriorFadeSpeed = 6.f;     // the street darkens / brightens in about 0.4 s
inline constexpr float kMinimapReveal = 18.f;       // metres around your men the minimap's fog lifts (Reborn)
inline constexpr float kMinimapEnemySight = 30.f;
// a bribed civilian uncovers VisualRange / 5 tiles in the original (255 m for civilians: the whole district at once);
// Reborn takes the gangsters' 30 m
inline constexpr float kBribedReveal = 30.f;
// ammunition of a man without a family (Reborn): explosives and gas for this many magazines
inline constexpr int kExplosivesPool = 4, kChemicalsPool = 5;
inline constexpr int kOwnThrowMagazines = 2;   // enemies this close to one of your men show as red dots
inline constexpr float kDegrees = kPi / 180.f;

inline bool ParseXZ(const std::string& text, Vec3& out) {
    float v[2];
    if (ParseFloats(text, v, 2) != 2) return false;
    out = Vec3(v[0], 0, v[1]);
    return true;
}

inline const char* TeamName(Team team) {
    switch (team) {
    case Team::Player: return "player";
    case Team::Enemy: return "enemy";
    case Team::Ally: return "ally";
    default: return "civilian";
    }
}

inline Team ParseTeam(const std::string& text) {
    const std::string t = ToLower(text);
    return t == "player" ? Team::Player : t == "enemy" ? Team::Enemy : t == "ally" ? Team::Ally : Team::Civilian;
}

/// 10000 -> "$10,000"
inline std::string Dollars(int amount) {
    std::string digits = std::to_string(std::abs(amount));
    for (int i = (int)digits.size() - 3; i > 0; i -= 3) digits.insert((size_t)i, ",");
    return (amount < 0 ? "-$" : "$") + digits;
}

inline std::string KindLabel(BusinessKind kind) {
    switch (kind) {
    case BusinessKind::Safehouse: return "Safehouse";
    case BusinessKind::Restaurant: return "Restaurant";
    case BusinessKind::Factory: return "Factory";
    case BusinessKind::Church: return "Church";
    case BusinessKind::Residential: return "Residential";
    case BusinessKind::ArmsDealer: return "Arms dealer";
    case BusinessKind::Demolished: return "Demolished";
    case BusinessKind::PoliceStation: return "Police station";
    case BusinessKind::Bank: return "Bank";
    case BusinessKind::Museum: return "Museum";
    case BusinessKind::Parking: return "Parking";
    default: return "Business";
    }
}

inline std::vector<std::string> ListOrDefault(const std::string& value, const std::vector<std::string>& fallback) {
    std::vector<std::string> list = SplitList(value);
    return list.empty() ? fallback : list;
}

}  // namespace tactical
}  // namespace reborn
