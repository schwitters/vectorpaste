#include "api_messages.h"

#include <charconv>
#include <system_error>

#include <nlohmann/json.hpp>

namespace unlimited_svg {
namespace {

using Json = nlohmann::json;

// Model output may contain invalid UTF-8; replace it instead of throwing.
std::string ToLine(const Json& value) {
  return value.dump(/*indent=*/-1, /*indent_char=*/' ', /*ensure_ascii=*/false,
                    Json::error_handler_t::replace) +
         "\n";
}

}  // namespace

std::string StatusLine(bool engine_busy) {
  return ToLine(Json{{"status", engine_busy ? "queued" : "running"}});
}

std::string TextLine(std::string_view text) {
  return ToLine(Json{{"t", std::string(text)}});
}

std::string SummaryLine(const ConversionSummary& summary) {
  return ToLine(Json{
      {"done", true},
      {"complete", summary.outcome == ConversionOutcome::kComplete},
      {"aborted", summary.outcome == ConversionOutcome::kAborted},
      {"prompt_tokens", summary.prompt_tokens},
      {"tokens", summary.generated_tokens},
      {"prompt_seconds", summary.prompt_time.count()},
      {"gen_seconds", summary.generation_time.count()},
      {"tokens_per_second", summary.TokensPerSecond()},
  });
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

}  // namespace unlimited_svg
