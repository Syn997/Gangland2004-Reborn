// SPDX-License-Identifier: GPL-3.0-or-later
// core/frame_probe.h - where the time of a slow frame went (milestone 9D.12)
//
// The frame calls Begin(); the code marks the end of each part with Mark("name"); a frame the App finds slow logs
// Report() ("world 12 ms, economy 3 ms, ..."). A mark costs one clock read.
#pragma once

#include <string>

namespace reborn::probe {

void Begin();
void Mark(const char* part);   // the time since the last mark (or Begin) goes to this part; the name must stay valid
std::string Report(float minMs = 2.f);
void Count(const char* what, int n = 1);   // a counter of this frame, reported with the times

}  // namespace reborn::probe
