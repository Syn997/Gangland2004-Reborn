// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  modes/viewer_mode.cpp - Scenario type "viewer": free camera over a level, no simulation
// =====================================================================================================
//  Used by free roam and the city test scenarios. The App already provides camera control, the clock
//  and the HUD bars, so the viewer needs no code of its own; it is also the fallback for unknown types.
// =====================================================================================================
#include "app/game_mode.h"

namespace reborn {

class ViewerMode : public GameMode {};

REBORN_REGISTER_GAME_MODE("viewer", ViewerMode);

}  // namespace reborn
