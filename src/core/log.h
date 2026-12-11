// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  core/log.h - Logging
// =====================================================================================================
//  Minimal printf-style logging. Every message goes to stdout and, once LogOpen() was called, to
//  "reborn.log" next to the executable, which is the first place to look when something goes wrong.
//
//      LogInfo("Mounted %s", name.c_str());
//      LogWarn("texture not found: %s", path.c_str());
//      LogError("cannot open %s", path.c_str());
//
//  Thread-safe (the audio thread may log).
// =====================================================================================================
#pragma once

#include <string>

namespace reborn {

/// Starts writing a copy of all messages to `path` (overwrites an existing file).
void LogOpen(const std::string& path);

void LogInfo(const char* fmt, ...);
void LogWarn(const char* fmt, ...);
void LogError(const char* fmt, ...);

}  // namespace reborn
