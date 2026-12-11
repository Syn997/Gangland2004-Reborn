// SPDX-License-Identifier: GPL-3.0-or-later
// core/strings.cpp - see strings.h
#include "core/strings.h"

#include <cctype>
#include <cstdlib>
#include <sstream>

namespace reborn {

std::string ToLower(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

std::string ToUpper(std::string s) {
    for (auto& c : s) c = (char)std::toupper((unsigned char)c);
    return s;
}

std::string Trim(const std::string& s) {
    size_t begin = 0, end = s.size();
    while (begin < end && std::isspace((unsigned char)s[begin])) ++begin;
    while (end > begin && std::isspace((unsigned char)s[end - 1])) --end;
    return s.substr(begin, end - begin);
}

std::vector<std::string> SplitWhitespace(const std::string& s) {
    std::vector<std::string> parts;
    std::istringstream in(s);
    std::string token;
    while (in >> token) parts.push_back(token);
    return parts;
}

std::vector<std::string> SplitList(const std::string& s, char separator) {
    std::vector<std::string> parts;
    std::string current;
    std::istringstream in(s);
    while (std::getline(in, current, separator)) {
        current = Trim(current);
        if (!current.empty()) parts.push_back(current);
    }
    return parts;
}

bool StartsWith(const std::string& s, const std::string& prefix) {
    return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

bool EndsWith(const std::string& s, const std::string& suffix) {
    return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

int ParseFloats(const std::string& s, float* out, int maxCount) {
    int count = 0;
    for (const auto& part : SplitList(s, ',')) {
        if (count >= maxCount) break;
        out[count++] = (float)std::atof(part.c_str());
    }
    return count;
}

}  // namespace reborn
