// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  modes/conquest/conquest_internal.h - Constants shared by the conquest mode's source files (see conquest_mode.h)
// =====================================================================================================
#pragma once

namespace reborn {
namespace conquest {

inline const char* const kPhoneIcons[] = {"data/user_interface/telephoneview/phone_00.dds",
                                   "data/user_interface/telephoneview/phone_01.dds",
                                   "data/user_interface/telephoneview/phone_02.dds"};
inline const char* const kPhoneOff = "data/user_interface/telephoneview/phoneoff.dds";
inline const char* const kRingSound = "data/sound/fx/telephone_ring.wav";
inline const char* const kAnswerSound = "data/sound/fx/phone_answer.wav";
inline const char* const kMarkerModel = "data/models/general/cursor/cursor_move.mmo";
// mission.addbuildingmarker: two green arrows on the street pointing at the door (gangland.exe text 0x689718)
inline const char* const kBuildingMarkerModel = "data/models/general/buildings/building_marker/building_marker.mmo";
inline const char* const kWinBanner = "data/user_interface/winlose/winlarge.png";
inline const char* const kLoseBanner = "data/user_interface/winlose/loselarge.png";
// the win / lose window's sounds (gangland.exe 0x4823f0) and how long it stays after the second one (0x482910)
inline const char* const kSlamSounds[2] = {"data/sound/fx/logo_slam1.wav", "data/sound/fx/logo_slam2.wav"};
inline constexpr float kWinLoseSeconds = 10.f;
inline constexpr float kShakeSeconds = 0.4f;   // the slams' camera shake
// seconds after the start until the boss calls - milestone Q.11: the original's chapter 1 shows "I need to talk to
// you." (0x694db0) 2 s after the start already (side-by-side captures); 4 s left Reborn's info line on the objective
inline constexpr float kFirstJobDelay = 1.f;
inline constexpr float kNextJobDelay = 1.f;       // ... and between jobs (8 s before: he had "nothing" for you meanwhile)
inline constexpr float kGuardRetry = 20.f;        // a job that cannot be played now is tried again later
inline constexpr float kRingInterval = 2.5f;
inline constexpr float kTestAnswerSeconds = 2.f;  // automated runs answer the phone by themselves
inline constexpr float kCallBackSeconds = 60.f;   // a job offer put off with LATER rings again
inline constexpr float kSafehouseGraceSeconds = 300.f;   // without a safehouse for 5 minutes: lost (FUN_004f6560)
inline constexpr float kTalkDistance = 4.f;       // the capo this close to the boss talks to him (Reborn; the original's
                                           // interactions use squared distance 16)
inline constexpr float kBuildingMarkerDoorDistance = 1.5f;   // Level::BuildingEntrance stands this far out
inline constexpr float kTalkAnswerSeconds = 3.f;  // what the boss says this soon after you talked to him opens by itself
inline constexpr float kRoomTalkDistance = 12.f;  // ... or he walks into the boss's room (Reborn: up to this far)

}  // namespace conquest
}  // namespace reborn
