#include "api_messages.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <system_error>

#include <nlohmann/json.hpp>

namespace vectorpaste {
namespace {

using Json = nlohmann::json;

// Model output may contain invalid UTF-8; replace it instead of throwing.
std::string ToLine(const Json& value) {
  return value.dump(/*indent=*/-1, /*indent_char=*/' ', /*ensure_ascii=*/false,
                    Json::error_handler_t::replace) +
         "\n";
}

Json RectJson(const PixelRect& rect) {
  return Json{{"x", rect.x},
              {"y", rect.y},
              {"width", rect.width},
              {"height", rect.height}};
}

Json EvaluationObject(const SvgEvaluation& evaluation) {
  const QualityMetrics& metrics = evaluation.metrics;
  Json worst_tile = nullptr;
  if (evaluation.worst_tile_in_input.has_value()) {
    worst_tile = RectJson(evaluation.worst_tile_in_input->area);
    worst_tile["error"] = evaluation.worst_tile_in_input->error;
  }
  return Json{
      {"verdict", VerdictName(JudgeQuality(metrics))},
      {"tolerance_px", metrics.match_radius},
      {"missing_ratio", metrics.missing_ratio},
      {"extra_ratio", metrics.extra_ratio},
      {"recall", metrics.recall},
      {"precision", metrics.precision},
      {"f1", metrics.f1},
      {"edge_error", metrics.edge_error},
      {"worst_tile", worst_tile},
      {"ssim", metrics.ssim},
      {"mean_delta_e", metrics.mean_delta_e},
      {"p95_delta_e", metrics.p95_delta_e},
      {"visible_color_ratio", metrics.visible_color_ratio},
      {"mean_absolute_error", metrics.mean_absolute_error},
      {"compared_width", evaluation.grid_width},
      {"compared_height", evaluation.grid_height},
      {"svg_bytes", evaluation.svg.bytes},
      {"svg_elements", evaluation.svg.elements},
      {"svg_paths", evaluation.svg.paths},
      {"evaluation_seconds", evaluation.duration.count()},
  };
}

std::string Lowercase(std::string_view text) {
  std::string lower(text);
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return lower;
}

}  // namespace

std::string StatusLine(bool engine_busy) {
  return ToLine(Json{{"status", engine_busy ? "queued" : "running"}});
}

std::string TextLine(std::string_view text) {
  return ToLine(Json{{"t", std::string(text)}});
}

std::string SummaryLine(
    const ConversionSummary& summary,
    const std::optional<Result<SvgEvaluation>>& evaluation) {
  Json line{
      {"done", true},
      {"complete", summary.outcome == ConversionOutcome::kComplete},
      {"aborted", summary.outcome == ConversionOutcome::kAborted},
      {"loop", summary.outcome == ConversionOutcome::kRepetitionLoop},
      {"prompt_tokens", summary.prompt_tokens},
      {"tokens", summary.generated_tokens},
      {"prompt_seconds", summary.prompt_time.count()},
      {"gen_seconds", summary.generation_time.count()},
      {"tokens_per_second", summary.TokensPerSecond()},
  };
  if (summary.outcome == ConversionOutcome::kRepetitionLoop) {
    line["loop_period"] = summary.loop_period;
  }
  if (evaluation.has_value()) {
    if (evaluation->ok()) {
      line["quality"] = EvaluationObject(evaluation->value());
    } else {
      line["quality_error"] = evaluation->error().message();
    }
  }
  return ToLine(line);
}

std::string EvaluationJson(const SvgEvaluation& evaluation) {
  return EvaluationObject(evaluation)
      .dump(-1, ' ', false, Json::error_handler_t::replace);
}

Result<bool> ParseFlagParameter(std::string_view name,
                                const std::optional<std::string>& text) {
  if (!text.has_value()) return false;
  const std::string value = Lowercase(*text);
  if (value.empty() || value == "1" || value == "true" || value == "yes") {
    return true;
  }
  if (value == "0" || value == "false" || value == "no") return false;
  return Error(ErrorCode::kInvalidArgument,
               std::string(name) + " '" + *text + "' must be true or false");
}

std::string ErrorLine(const Error& error) {
  return ToLine(Json{{"error", error.message()}});
}

std::string ServerStatusJson(const std::filesystem::path& model,
                             bool engine_busy, std::uint32_t max_tokens) {
  return Json{{"model", model.filename().string()},
              {"busy", engine_busy},
              {"max_tokens", max_tokens}}
      .dump(-1, ' ', false, Json::error_handler_t::replace);
}

Result<CompareOptions> ParseToleranceParameter(
    const std::optional<std::string>& text) {
  CompareOptions options;
  if (!text.has_value()) return options;
  std::uint32_t value = 0;
  const char* begin = text->data();
  const char* end = text->data() + text->size();
  const auto [rest, error] = std::from_chars(begin, end, value);
  if (text->empty() || error != std::errc() || rest != end ||
      value > kMaxMatchRadius) {
    return Error(ErrorCode::kInvalidArgument,
                 "tolerance '" + *text + "' must be a whole number from 0 to " +
                     std::to_string(kMaxMatchRadius));
  }
  options.match_radius = value;
  return options;
}

Result<Temperature> ParseTemperatureParameter(
    const std::optional<std::string>& text) {
  if (!text.has_value()) return Temperature::Greedy();
  float value = 0.0F;
  const char* begin = text->data();
  const char* end = text->data() + text->size();
  const auto [rest, error] = std::from_chars(begin, end, value);
  if (text->empty() || error != std::errc() || rest != end) {
    return Error(ErrorCode::kInvalidArgument,
                 "temperature '" + *text + "' is not a number");
  }
  return Temperature::Create(value);
}

}  // namespace vectorpaste
