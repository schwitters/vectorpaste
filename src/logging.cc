#include "logging.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <mutex>
#include <string>

namespace unlimited_svg {
namespace {

// Process-wide logger state, only reachable through the functions below.
std::atomic<LogLevel> g_min_level{LogLevel::kInfo};
std::mutex g_output_mutex;

std::string_view LevelTag(LogLevel level) {
  switch (level) {
    case LogLevel::kDebug:
      return "DEBUG";
    case LogLevel::kInfo:
      return "INFO ";
    case LogLevel::kWarning:
      return "WARN ";
    case LogLevel::kError:
      return "ERROR";
  }
  return "?    ";
}

std::string CurrentTimeText() {
  const std::time_t now =
      std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
  std::tm local_time{};
#if defined(_WIN32)
  localtime_s(&local_time, &now);
#else
  localtime_r(&now, &local_time);
#endif
  char buffer[32] = {};
  const std::size_t length =
      std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", &local_time);
  return std::string(buffer, length);
}

}  // namespace

void SetLogLevel(LogLevel level) { g_min_level.store(level); }

bool IsLogLevelEnabled(LogLevel level) {
  return static_cast<int>(level) >= static_cast<int>(g_min_level.load());
}

void Log(LogLevel level, std::string_view message) {
  if (!IsLogLevelEnabled(level)) {
    return;
  }
  const std::string line = CurrentTimeText() + " " + std::string(LevelTag(level)) +
                           " " + std::string(message) + "\n";
  const std::lock_guard<std::mutex> lock(g_output_mutex);
  std::fputs(line.c_str(), stderr);
}

void LogLibraryOutput(LogLevel level, std::string_view text) {
  if (!IsLogLevelEnabled(level) || text.empty()) {
    return;
  }
  const std::lock_guard<std::mutex> lock(g_output_mutex);
  std::fwrite(text.data(), 1, text.size(), stderr);
}

}  // namespace unlimited_svg
