#include "config.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <fstream>
#include <limits>
#include <sstream>
#include <system_error>
#include <utility>

#include <nlohmann/json.hpp>

namespace unlimited_svg {
namespace {

constexpr std::uint32_t kMaxGpuLayers = 10000;
// The image alone takes 1024 tokens plus the prompt.
constexpr std::uint32_t kMinContextSize = 2048;
constexpr std::uint32_t kMaxContextSize = 1U << 20U;
constexpr std::uint32_t kMaxThreads = 1024;
constexpr std::uint32_t kMaxLoopMinBytes = 1U << 16U;

using Applier = Status (*)(ServerConfig& config, std::string_view value,
                           const std::filesystem::path& base_directory);

struct OptionSpec {
  std::string_view long_name;   // without "--"; also the config file key
  std::string_view short_name;  // with "-", may be empty
  bool is_flag;                 // command line form takes no value
  std::string_view value_name;  // for the usage text
  std::string_view help;
  Applier apply;
};

Error InvalidValue(std::string_view option, std::string_view value,
                   std::string_view expectation) {
  return Error(ErrorCode::kInvalidArgument,
               "invalid value '" + std::string(value) + "' for " +
                   std::string(option) + ": expected " +
                   std::string(expectation));
}

Result<std::uint32_t> ParseUnsigned(std::string_view option,
                                    std::string_view value,
                                    std::uint32_t minimum,
                                    std::uint32_t maximum) {
  std::uint64_t parsed = 0;
  const char* begin = value.data();
  const char* end = value.data() + value.size();
  const auto [rest, error] = std::from_chars(begin, end, parsed);
  const std::string expectation = "an integer from " + std::to_string(minimum) +
                                  " to " + std::to_string(maximum);
  if (value.empty() || error != std::errc() || rest != end ||
      parsed < minimum || parsed > maximum) {
    return InvalidValue(option, value, expectation);
  }
  return static_cast<std::uint32_t>(parsed);
}

Result<bool> ParseBool(std::string_view option, std::string_view value) {
  std::string lower(value);
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return std::tolower(c); });
  if (lower == "1" || lower == "true" || lower == "yes" || lower == "on") {
    return true;
  }
  if (lower == "0" || lower == "false" || lower == "no" || lower == "off") {
    return false;
  }
  return InvalidValue(option, value, "true or false");
}

std::filesystem::path ResolvePath(std::string_view value,
                                  const std::filesystem::path& base) {
  std::filesystem::path path{std::string(value)};
  if (path.is_relative() && !base.empty()) {
    return base / path;
  }
  return path;
}

Status ApplyModel(ServerConfig& config, std::string_view value,
                  const std::filesystem::path& base) {
  if (value.empty()) return InvalidValue("--model", value, "a file path");
  config.model_path = ResolvePath(value, base);
  return Status::Ok();
}

Status ApplyMmproj(ServerConfig& config, std::string_view value,
                   const std::filesystem::path& base) {
  if (value.empty()) return InvalidValue("--mmproj", value, "a file path");
  config.mmproj_path = ResolvePath(value, base);
  return Status::Ok();
}

Status ApplyHost(ServerConfig& config, std::string_view value,
                 const std::filesystem::path& /*base*/) {
  const bool has_space = std::any_of(value.begin(), value.end(), [](char c) {
    return std::isspace(static_cast<unsigned char>(c)) != 0;
  });
  if (value.empty() || has_space) {
    return InvalidValue("--host", value, "an IP address or host name");
  }
  config.host = std::string(value);
  return Status::Ok();
}

Status ApplyPort(ServerConfig& config, std::string_view value,
                 const std::filesystem::path& /*base*/) {
  const auto port = ParseUnsigned("--port", value, 1,
                                  std::numeric_limits<std::uint16_t>::max());
  if (!port.ok()) return port.error();
  config.port = static_cast<std::uint16_t>(port.value());
  return Status::Ok();
}

Status ApplyGpuLayers(ServerConfig& config, std::string_view value,
                      const std::filesystem::path& /*base*/) {
  const auto layers = ParseUnsigned("--gpu-layers", value, 0, kMaxGpuLayers);
  if (!layers.ok()) return layers.error();
  config.gpu_layers = layers.value();
  return Status::Ok();
}

Status ApplyContextSize(ServerConfig& config, std::string_view value,
                        const std::filesystem::path& /*base*/) {
  const auto size = ParseUnsigned("--context-size", value, kMinContextSize,
                                  kMaxContextSize);
  if (!size.ok()) return size.error();
  config.context_size = size.value();
  return Status::Ok();
}

Status ApplyMaxTokens(ServerConfig& config, std::string_view value,
                      const std::filesystem::path& /*base*/) {
  const auto tokens = ParseUnsigned("--max-tokens", value, 1, kMaxContextSize);
  if (!tokens.ok()) return tokens.error();
  config.max_tokens = tokens.value();
  return Status::Ok();
}

Status ApplyThreads(ServerConfig& config, std::string_view value,
                    const std::filesystem::path& /*base*/) {
  const auto threads = ParseUnsigned("--threads", value, 0, kMaxThreads);
  if (!threads.ok()) return threads.error();
  config.threads = threads.value();
  return Status::Ok();
}

Status ApplyLoopMinBytes(ServerConfig& config, std::string_view value,
                         const std::filesystem::path& /*base*/) {
  const auto bytes =
      ParseUnsigned("--loop-min-bytes", value, 0, kMaxLoopMinBytes);
  if (!bytes.ok()) return bytes.error();
  config.loop_min_bytes = bytes.value();
  return Status::Ok();
}

Status ApplyVerbose(ServerConfig& config, std::string_view value,
                    const std::filesystem::path& /*base*/) {
  const auto verbose = ParseBool("--verbose", value);
  if (!verbose.ok()) return verbose.error();
  config.verbose = verbose.value();
  return Status::Ok();
}

// --config and --help are handled separately; they are not part of this table.
constexpr std::array<OptionSpec, 10> kOptions = {{
    {"model", "-m", false, "FILE", "language model GGUF (required)",
     ApplyModel},
    {"mmproj", "", false, "FILE", "vision projector GGUF (required)",
     ApplyMmproj},
    {"host", "", false, "ADDR",
     "listen address (default 127.0.0.1; 0.0.0.0 = all interfaces)",
     ApplyHost},
    {"port", "", false, "N", "listen port (default 8765)", ApplyPort},
    {"gpu-layers", "-ngl", false, "N",
     "layers offloaded to the GPU (default 99, 0 = CPU only)", ApplyGpuLayers},
    {"context-size", "-c", false, "N", "context size in tokens (default 32768)",
     ApplyContextSize},
    {"max-tokens", "-n", false, "N",
     "maximum generated tokens per image (default 30000)", ApplyMaxTokens},
    {"threads", "-t", false, "N", "CPU threads (default 0 = automatic)",
     ApplyThreads},
    {"loop-min-bytes", "", false, "N",
     "stop when the output repeats itself over N bytes (default 512, 0 = off)",
     ApplyLoopMinBytes},
    {"verbose", "-v", true, "", "verbose logging including llama.cpp output",
     ApplyVerbose},
}};

constexpr std::string_view kConfigOption = "config";

std::string EnvironmentName(std::string_view long_name) {
  std::string name(kEnvironmentPrefix);
  for (const char c : long_name) {
    name.push_back(c == '-' ? '_'
                            : static_cast<char>(std::toupper(
                                  static_cast<unsigned char>(c))));
  }
  return name;
}

const OptionSpec* FindByLongName(std::string_view name) {
  for (const OptionSpec& spec : kOptions) {
    if (spec.long_name == name) return &spec;
  }
  return nullptr;
}

const OptionSpec* FindByArgument(std::string_view argument) {
  for (const OptionSpec& spec : kOptions) {
    if (argument.substr(0, 2) == "--" && argument.substr(2) == spec.long_name) {
      return &spec;
    }
    if (!spec.short_name.empty() && argument == spec.short_name) {
      return &spec;
    }
  }
  return nullptr;
}

bool IsHelpArgument(std::string_view argument) {
  return argument == "-h" || argument == "--help";
}

// Converts a JSON scalar to the textual form the appliers expect.
Result<std::string> JsonScalarToText(std::string_view key,
                                     const nlohmann::json& value) {
  if (value.is_string()) return value.get<std::string>();
  if (value.is_boolean()) return std::string(value.get<bool>() ? "true" : "false");
  if (value.is_number_integer()) return value.dump();
  return Error(ErrorCode::kInvalidArgument,
               "config file: value of '" + std::string(key) +
                   "' must be a string, an integer or a boolean");
}

Status ApplyConfigFile(ServerConfig& config, const std::filesystem::path& path,
                       const TextFileReader& read_file) {
  const auto text = read_file(path);
  if (!text.ok()) return text.error();

  const nlohmann::json root = nlohmann::json::parse(
      text.value(), /*cb=*/nullptr, /*allow_exceptions=*/false);
  if (root.is_discarded() || !root.is_object()) {
    return Error(ErrorCode::kInvalidArgument,
                 "config file " + path.string() + " is not a JSON object");
  }
  const std::filesystem::path base = path.parent_path();
  for (const auto& [key, value] : root.items()) {
    const OptionSpec* spec = FindByLongName(key);
    if (spec == nullptr) {
      return Error(ErrorCode::kInvalidArgument,
                   "config file " + path.string() + ": unknown key '" + key +
                       "'");
    }
    const auto text_value = JsonScalarToText(key, value);
    if (!text_value.ok()) return text_value.error();
    if (Status status = spec->apply(config, text_value.value(), base);
        !status.ok()) {
      return status;
    }
  }
  return Status::Ok();
}

Status ApplyEnvironment(ServerConfig& config, const EnvironmentLookup& env) {
  for (const OptionSpec& spec : kOptions) {
    const std::string name = EnvironmentName(spec.long_name);
    const std::optional<std::string> value = env(name);
    if (!value.has_value()) continue;
    if (Status status = spec.apply(config, *value, {}); !status.ok()) {
      return Error(status.error().code(),
                   name + ": " + status.error().message());
    }
  }
  return Status::Ok();
}

Status ApplyCommandLine(ServerConfig& config,
                        const std::vector<std::string>& arguments) {
  for (std::size_t i = 0; i < arguments.size(); ++i) {
    const std::string& argument = arguments[i];
    if (argument == "--" + std::string(kConfigOption)) {
      ++i;  // value was consumed by FindConfigPath
      continue;
    }
    const OptionSpec* spec = FindByArgument(argument);
    if (spec == nullptr) {
      return Error(ErrorCode::kInvalidArgument,
                   "unknown argument '" + argument + "'");
    }
    std::string value = "true";
    if (!spec->is_flag) {
      if (i + 1 >= arguments.size()) {
        return Error(ErrorCode::kInvalidArgument,
                     "missing value for " + argument);
      }
      value = arguments[++i];
    }
    if (Status status = spec->apply(config, value, {}); !status.ok()) {
      return status;
    }
  }
  return Status::Ok();
}

// Config file path from the command line, else from the environment.
Result<std::optional<std::filesystem::path>> FindConfigPath(
    const std::vector<std::string>& arguments, const EnvironmentLookup& env) {
  const std::string option = "--" + std::string(kConfigOption);
  std::optional<std::filesystem::path> path;
  for (std::size_t i = 0; i < arguments.size(); ++i) {
    if (arguments[i] != option) continue;
    if (i + 1 >= arguments.size() || arguments[i + 1].empty()) {
      return Error(ErrorCode::kInvalidArgument, "missing value for " + option);
    }
    path = std::filesystem::path(arguments[i + 1]);
  }
  if (path.has_value()) return path;
  if (const auto from_env = env(EnvironmentName(kConfigOption));
      from_env.has_value() && !from_env->empty()) {
    return std::optional<std::filesystem::path>(*from_env);
  }
  return std::optional<std::filesystem::path>();
}

Status ValidateRequired(const ServerConfig& config) {
  if (config.model_path.empty()) {
    return Error(ErrorCode::kInvalidArgument,
                 "no language model given (--model or " +
                     EnvironmentName("model") + ")");
  }
  if (config.mmproj_path.empty()) {
    return Error(ErrorCode::kInvalidArgument,
                 "no vision projector given (--mmproj or " +
                     EnvironmentName("mmproj") + ")");
  }
  return Status::Ok();
}

Status ValidateRegularFile(std::string_view what,
                           const std::filesystem::path& path) {
  std::error_code error;
  const bool exists = std::filesystem::is_regular_file(path, error);
  if (error || !exists) {
    return Error(ErrorCode::kNotFound,
                 std::string(what) + " not found: " + path.string());
  }
  return Status::Ok();
}

}  // namespace

Result<LoadedConfig> LoadConfig(const std::vector<std::string>& arguments,
                                const EnvironmentLookup& env,
                                const TextFileReader& read_file) {
  LoadedConfig loaded;
  if (std::any_of(arguments.begin(), arguments.end(), IsHelpArgument)) {
    loaded.action = StartupAction::kShowHelp;
    return loaded;
  }

  const auto config_path = FindConfigPath(arguments, env);
  if (!config_path.ok()) return config_path.error();
  if (config_path.value().has_value()) {
    if (Status status =
            ApplyConfigFile(loaded.config, *config_path.value(), read_file);
        !status.ok()) {
      return status.error();
    }
  }
  if (Status status = ApplyEnvironment(loaded.config, env); !status.ok()) {
    return status.error();
  }
  if (Status status = ApplyCommandLine(loaded.config, arguments);
      !status.ok()) {
    return status.error();
  }
  if (Status status = ValidateRequired(loaded.config); !status.ok()) {
    return status.error();
  }
  return loaded;
}

Status ValidateModelFiles(const ServerConfig& config) {
  if (Status status = ValidateRegularFile("language model", config.model_path);
      !status.ok()) {
    return status;
  }
  return ValidateRegularFile("vision projector", config.mmproj_path);
}

Result<std::string> ReadTextFile(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    return Error(ErrorCode::kNotFound, "cannot open " + path.string());
  }
  std::ostringstream content;
  content << stream.rdbuf();
  if (stream.bad()) {
    return Error(ErrorCode::kIoError, "cannot read " + path.string());
  }
  return content.str();
}

std::string UsageText(std::string_view program_name) {
  std::string text = "usage: " + std::string(program_name) +
                     " --model FILE --mmproj FILE [options]\n\noptions:\n";
  const auto add_line = [&text](std::string flags, std::string_view help,
                                std::string_view env_name) {
    constexpr std::size_t kFlagColumn = 30;
    flags.resize(std::max(flags.size() + 1, kFlagColumn), ' ');
    text += "  " + flags + std::string(help) + "\n" +
            std::string(kFlagColumn + 2, ' ') + "env: " + std::string(env_name) +
            "\n";
  };
  add_line("--config FILE", "JSON config file with the keys below",
           EnvironmentName(kConfigOption));
  for (const OptionSpec& spec : kOptions) {
    std::string flags = "--" + std::string(spec.long_name);
    if (!spec.value_name.empty()) flags += " " + std::string(spec.value_name);
    if (!spec.short_name.empty()) flags += ", " + std::string(spec.short_name);
    add_line(flags, spec.help, EnvironmentName(spec.long_name));
  }
  text +=
      "  -h, --help                    show this help\n\n"
      "Precedence: defaults < config file < environment < command line.\n";
  return text;
}

}  // namespace unlimited_svg
