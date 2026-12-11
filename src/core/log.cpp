// SPDX-License-Identifier: GPL-3.0-or-later
// core/log.cpp - see log.h
#include "core/log.h"

#include <cstdarg>
#include <cstdio>
#include <mutex>

namespace reborn {

namespace {
FILE* gLogFile = nullptr;
std::mutex gLogMutex;

void Write(const char* prefix, const char* fmt, va_list args) {
    char message[4096];
    vsnprintf(message, sizeof(message), fmt, args);

    std::lock_guard<std::mutex> lock(gLogMutex);
    fprintf(stdout, "%s%s\n", prefix, message);
    fflush(stdout);
    if (gLogFile) {
        fprintf(gLogFile, "%s%s\n", prefix, message);
        fflush(gLogFile);
    }
}
}  // namespace

void LogOpen(const std::string& path) {
    std::lock_guard<std::mutex> lock(gLogMutex);
    if (gLogFile) fclose(gLogFile);
    gLogFile = fopen(path.c_str(), "w");
}

void LogInfo(const char* fmt, ...)  { va_list a; va_start(a, fmt); Write("", fmt, a);          va_end(a); }
void LogWarn(const char* fmt, ...)  { va_list a; va_start(a, fmt); Write("WARNING: ", fmt, a); va_end(a); }
void LogError(const char* fmt, ...) { va_list a; va_start(a, fmt); Write("ERROR: ", fmt, a);   va_end(a); }

}  // namespace reborn
