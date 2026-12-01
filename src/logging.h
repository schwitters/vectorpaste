// Central logging abstraction. All diagnostics of the application go through
// these functions; the backend (currently stderr) is an implementation detail.

#ifndef UNLIMITED_SVG_LOGGING_H_
#define UNLIMITED_SVG_LOGGING_H_

#include <string_view>

namespace unlimited_svg {

enum class LogLevel { kDebug, kInfo, kWarning, kError };

// Messages below `level` are dropped. Thread-safe.
void SetLogLevel(LogLevel level);
[[nodiscard]] bool IsLogLevelEnabled(LogLevel level);

// Writes one log line with timestamp and level. Thread-safe.
void Log(LogLevel level, std::string_view message);

// Forwards already formatted output of a third-party library (llama.cpp,
// ggml, mtmd) verbatim, subject to the level filter. Thread-safe.
void LogLibraryOutput(LogLevel level, std::string_view text);

inline void LogDebug(std::string_view message) {
  Log(LogLevel::kDebug, message);
}
inline void LogInfo(std::string_view message) { Log(LogLevel::kInfo, message); }
inline void LogWarning(std::string_view message) {
  Log(LogLevel::kWarning, message);
}
inline void LogError(std::string_view message) {
  Log(LogLevel::kError, message);
}

}  // namespace unlimited_svg

#endif  // UNLIMITED_SVG_LOGGING_H_
