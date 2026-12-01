// vectorpaste-server: local web UI that turns raster images into SVG with
// the baidu/Unlimited-SVG model running on llama.cpp.

#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

#include "config.h"
#include "http_server.h"
#include "logging.h"
#include "svg_engine.h"

namespace {

constexpr int kExitSuccess = 0;
constexpr int kExitRuntimeError = 1;
constexpr int kExitUsageError = 2;

std::optional<std::string> ReadEnvironment(std::string_view name) {
  const char* value = std::getenv(std::string(name).c_str());
  if (value == nullptr) return std::nullopt;
  return std::string(value);
}

int Run(const std::vector<std::string>& arguments,
        const std::string& program_name) {
  using vectorpaste::LogError;
  using vectorpaste::LogInfo;

  const auto loaded =
      vectorpaste::LoadConfig(arguments, ReadEnvironment,
                                vectorpaste::ReadTextFile);
  if (!loaded.ok()) {
    LogError(loaded.error().message());
    std::fputs(vectorpaste::UsageText(program_name).c_str(), stderr);
    return kExitUsageError;
  }
  if (loaded.value().action == vectorpaste::StartupAction::kShowHelp) {
    std::fputs(vectorpaste::UsageText(program_name).c_str(), stdout);
    return kExitSuccess;
  }
  const vectorpaste::ServerConfig& config = loaded.value().config;
  vectorpaste::SetLogLevel(config.verbose ? vectorpaste::LogLevel::kDebug
                                            : vectorpaste::LogLevel::kInfo);

  if (const auto status = vectorpaste::ValidateModelFiles(config);
      !status.ok()) {
    LogError(status.error().message());
    return kExitUsageError;
  }

  LogInfo("loading " + config.model_path.string() + " and " +
          config.mmproj_path.string());
  vectorpaste::EngineOptions options;
  options.model_path = config.model_path;
  options.mmproj_path = config.mmproj_path;
  options.gpu_layers = config.gpu_layers;
  options.context_size = config.context_size;
  options.max_tokens = config.max_tokens;
  options.threads = config.threads;
  options.loop_min_bytes = config.loop_min_bytes;
  options.print_timings = config.verbose;
  auto engine = vectorpaste::SvgEngine::Create(options);
  if (!engine.ok()) {
    LogError(engine.error().message());
    return kExitRuntimeError;
  }

  if (const auto status = vectorpaste::RunHttpServer(config, *engine.value());
      !status.ok()) {
    LogError(status.error().message());
    return kExitRuntimeError;
  }
  return kExitSuccess;
}

}  // namespace

int main(int argc, char** argv) {
  const std::string program_name =
      argc > 0 && argv[0] != nullptr ? argv[0] : "vectorpaste-server";
  std::vector<std::string> arguments;
  for (int i = 1; i < argc; ++i) {
    arguments.emplace_back(argv[i]);
  }
  return Run(arguments, program_name);
}
