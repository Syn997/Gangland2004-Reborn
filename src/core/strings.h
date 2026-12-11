// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  core/strings.h - Small string helpers used across the engine
// =====================================================================================================
#pragma once

#include <string>
#include <vector>

namespace reborn {

std::string ToLower(std::string s);
std::string ToUpper(std::string s);
std::string Trim(const std::string& s);

/// Splits on whitespace ("2 2" -> {"2", "2"}).
std::vector<std::string> SplitWhitespace(const std::string& s);

/// Splits on a separator and trims every part ("a, b,c" -> {"a", "b", "c"}). Empty parts are dropped.
std::vector<std::string> SplitList(const std::string& s, char separator = ',');

bool StartsWith(const std::string& s, const std::string& prefix);
bool EndsWith(const std::string& s, const std::string& suffix);

/// Parses "x,z" or "x,y,z,..." into floats. Returns the number of values read.
int ParseFloats(const std::string& s, float* out, int maxCount);

}  // namespace reborn
