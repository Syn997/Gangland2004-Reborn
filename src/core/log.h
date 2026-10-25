// Gangland Reborn - logging
#pragma once
#include <string>

namespace gl {

void LogOpen(const std::string& path);
void LogInfo(const char* fmt, ...);
void LogWarn(const char* fmt, ...);
void LogError(const char* fmt, ...);

} // namespace gl
