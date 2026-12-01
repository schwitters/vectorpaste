// unlimited-svg-server: local web UI that turns raster images into SVG with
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
  using unlimited_svg::LogError;
  using unlimited_svg::LogInfo;

  const auto loaded =
      unlimited_svg::LoadConfig(arguments, ReadEnvironment,
                                unlimited_svg::ReadTextFile);
  if (!loaded.ok()) {
    LogError(loaded.error().message());
    std::fputs(unlimited_svg::UsageText(program_name).c_str(), stderr);
    return kExitUsageError;
  }
  if (loaded.value().action == unlimited_svg::StartupAction::kShowHelp) {
    std::fputs(unlimited_svg::UsageText(program_name).c_str(), stdout);
    return kExitSuccess;
  }
  const unlimited_svg::ServerConfig& config = loaded.value().config;
  unlimited_svg::SetLogLevel(config.verbose ? unlimited_svg::LogLevel::kDebug
                                            : unlimited_svg::LogLevel::kInfo);

  if (const auto status = unlimited_svg::ValidateModelFiles(config);
      !status.ok()) {
    LogError(status.error().message());
    return kExitUsageError;
  }

  LogInfo("loading " + config.model_path.string() + " and " +
          config.mmproj_path.string());
  unlimited_svg::EngineOptions options;
  options.model_path = config.model_path;
  options.mmproj_path = config.mmproj_path;
  options.gpu_layers = config.gpu_layers;
  options.context_size = config.context_size;
  options.max_tokens = config.max_tokens;
  options.threads = config.threads;
  options.loop_min_bytes = config.loop_min_bytes;
  options.print_timings = config.verbose;
  auto engine = unlimited_svg::SvgEngine::Create(options);
  if (!engine.ok()) {
    LogError(engine.error().message());
    return kExitRuntimeError;
  }

  if (const auto status = unlimited_svg::RunHttpServer(config, *engine.value());
      !status.ok()) {
    LogError(status.error().message());
    return kExitRuntimeError;
  }
  return kExitSuccess;
}

}  // namespace

int main(int argc, char** argv) {
  const std::string program_name =
      argc > 0 && argv[0] != nullptr ? argv[0] : "unlimited-svg-server";
  std::vector<std::string> arguments;
  for (int i = 1; i < argc; ++i) {
    arguments.emplace_back(argv[i]);
  }
  return Run(arguments, program_name);
}
