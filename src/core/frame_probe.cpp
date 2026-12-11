// SPDX-License-Identifier: GPL-3.0-or-later
// core/frame_probe.cpp - see frame_probe.h
#include "core/frame_probe.h"

#include <SDL.h>

#include <cstdio>

namespace reborn::probe {

namespace {
struct Part {
    const char* name;
    double ms;
};
Part gParts[48];
int gCount = 0;
struct Counter {
    const char* name;
    long n;
};
Counter gCounters[16];
int gCounterCount = 0;
Uint64 gLast = 0;
}  // namespace

void Begin() {
    gCount = 0;
    gCounterCount = 0;
    gLast = SDL_GetPerformanceCounter();
}

void Mark(const char* part) {
    const Uint64 now = SDL_GetPerformanceCounter();
    const double ms = 1000.0 * (double)(now - gLast) / (double)SDL_GetPerformanceFrequency();
    gLast = now;
    for (int i = 0; i < gCount; ++i)
        if (gParts[i].name == part) {
            gParts[i].ms += ms;
            return;
        }
    if (gCount < 48) gParts[gCount++] = {part, ms};
}

void Count(const char* what, int n) {
    for (int i = 0; i < gCounterCount; ++i)
        if (gCounters[i].name == what) {
            gCounters[i].n += n;
            return;
        }
    if (gCounterCount < 16) gCounters[gCounterCount++] = {what, n};
}

std::string Report(float minMs) {
    std::string out;
    char buffer[96];
    for (int i = 0; i < gCount; ++i) {
        if (gParts[i].ms < minMs) continue;
        std::snprintf(buffer, sizeof(buffer), "%s%s %.0f ms", out.empty() ? "" : ", ", gParts[i].name, gParts[i].ms);
        out += buffer;
    }
    for (int i = 0; i < gCounterCount; ++i) {
        std::snprintf(buffer, sizeof(buffer), "; %s %ld", gCounters[i].name, gCounters[i].n);
        out += buffer;
    }
    return out;
}

}  // namespace reborn::probe
