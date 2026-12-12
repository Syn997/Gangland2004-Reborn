// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  script/mod_event.h - something that happened in the game, for the mods' scripts (milestone T.7)
// =====================================================================================================
//  The game modes collect these (GameMode::TakeModEvents); the App hands them to ModScripts::Event.
// =====================================================================================================
#pragma once

#include <string>

namespace reborn {

struct ModEvent {
    std::string name;   // "mankilled", "buildingtaken"
    std::string text;   // mankilled: the victim's character type; buildingtaken: the business's name
    int a = 0, b = 0;   // mankilled: the victim's team (0 yours, 1 enemy, 2 ally, 3 civilian), 1 if you killed him;
                        // buildingtaken: the new owner's family (0 yours, -1 nobody), the previous one
};

}  // namespace reborn
