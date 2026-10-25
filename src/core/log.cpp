#include "core/log.h"
#include <cstdarg>
#include <cstdio>
#include <mutex>

namespace gl {

static FILE* gLogFile = nullptr;
static std::mutex gLogMutex;

void LogOpen(const std::string& path) {
    std::lock_guard<std::mutex> lock(gLogMutex);
    if (gLogFile) fclose(gLogFile);
    gLogFile = fopen(path.c_str(), "w");
}

static void Write(const char* tag, const char* fmt, va_list ap) {
    char buf[4096];
    vsnprintf(buf, sizeof(buf), fmt, ap);
    std::lock_guard<std::mutex> lock(gLogMutex);
    fprintf(stdout, "%s%s\n", tag, buf);
    fflush(stdout);
    if (gLogFile) {
        fprintf(gLogFile, "%s%s\n", tag, buf);
        fflush(gLogFile);
    }
}

void LogInfo(const char* fmt, ...)  { va_list ap; va_start(ap, fmt); Write("", fmt, ap); va_end(ap); }
void LogWarn(const char* fmt, ...)  { va_list ap; va_start(ap, fmt); Write("WARNING: ", fmt, ap); va_end(ap); }
void LogError(const char* fmt, ...) { va_list ap; va_start(ap, fmt); Write("ERROR: ", fmt, ap); va_end(ap); }

} // namespace gl
