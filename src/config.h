// Server configuration: defaults, optional JSON config file, environment
// variables and command line, in this order of increasing precedence.

#ifndef UNLIMITED_SVG_CONFIG_H_
#define UNLIMITED_SVG_CONFIG_H_

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "status.h"

namespace unlimited_svg {

// Every option --foo-bar maps to the environment variable UNLIMITED_SVG_FOO_BAR
// and to the key "foo-bar" in the JSON config file.
inline constexpr std::string_view kEnvironmentPrefix = "UNLIMITED_SVG_";

struct ServerConfig {
  std::filesystem::path model_path;
  std::filesystem::path mmproj_path;
  std::string host = "127.0.0.1";
  std::uint16_t port = 8765;
  std::uint32_t gpu_layers = 99;      // 0 = CPU only
  std::uint32_t context_size = 32768;
  std::uint32_t max_tokens = 30000;   // generated tokens per image
  std::uint32_t threads = 0;          // 0 = let llama.cpp decide
  std::uint32_t loop_min_bytes = 512; // repetition loop detection, 0 = off
  bool verbose = false;
};

enum class StartupAction { kRunServer, kShowHelp };

struct LoadedConfig {
  StartupAction action = StartupAction::kRunServer;
  ServerConfig config;
};

// Returns the value of an environment variable, or nullopt if it is unset.
using EnvironmentLookup =
    std::function<std::optional<std::string>(std::string_view name)>;
// Returns the content of a text file.
using TextFileReader =
    std::function<Result<std::string>(const std::filesystem::path& path)>;

// Builds and validates the configuration. `arguments` excludes the program
// name. The config file is taken from --config or UNLIMITED_SVG_CONFIG;
// relative paths inside it are resolved against the file's directory.
[[nodiscard]] Result<LoadedConfig> LoadConfig(
    const std::vector<std::string>& arguments, const EnvironmentLookup& env,
    const TextFileReader& read_file);

// Checks that the model files exist and are regular files.
[[nodiscard]] Status ValidateModelFiles(const ServerConfig& config);

// Reads a whole text file from disk.
[[nodiscard]] Result<std::string> ReadTextFile(
    const std::filesystem::path& path);

[[nodiscard]] std::string UsageText(std::string_view program_name);

}  // namespace unlimited_svg

#endif  // UNLIMITED_SVG_CONFIG_H_
