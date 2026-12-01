// JSON messages of the HTTP API. /api/convert answers with NDJSON: one status
// line, any number of text lines, then a summary or an error line.

#ifndef VECTORPASTE_API_MESSAGES_H_
#define VECTORPASTE_API_MESSAGES_H_

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "status.h"
#include "conversion_types.h"
#include "svg_evaluator.h"

namespace vectorpaste {

// {"status":"running"} or {"status":"queued"} (another conversion runs).
[[nodiscard]] std::string StatusLine(bool engine_busy);
// {"t":"<generated text>"}
[[nodiscard]] std::string TextLine(std::string_view text);
// {"done":true,"complete":...,"aborted":...,"loop":...,"prompt_tokens":...,
//  "tokens":...,"prompt_seconds":...,"gen_seconds":...,"tokens_per_second":...}
// ("loop_period" in bytes when a repetition loop stopped the generation)
// plus "quality" (see EvaluationJson) or "quality_error" if an evaluation
// was requested.
[[nodiscard]] std::string SummaryLine(
    const ConversionSummary& summary,
    const std::optional<Result<SvgEvaluation>>& evaluation = std::nullopt);
// Quality metrics of one SVG (answer of POST /api/evaluate, not
// newline-terminated). Ratios are in [0, 1].
[[nodiscard]] std::string EvaluationJson(const SvgEvaluation& evaluation);
// {"error":"<message>"}
[[nodiscard]] std::string ErrorLine(const Error& error);
// Answer of GET /api/status (not newline-terminated).
[[nodiscard]] std::string ServerStatusJson(const std::filesystem::path& model,
                                           bool engine_busy,
                                           std::uint32_t max_tokens);

// Parses an optional boolean query parameter such as ?evaluate=true;
// absent means false.
[[nodiscard]] Result<bool> ParseFlagParameter(
    std::string_view name, const std::optional<std::string>& text);

// Parses the optional ?tolerance= query parameter (match radius in pixels of
// the comparison grid, 0 to kMaxMatchRadius); absent means the default.
[[nodiscard]] Result<CompareOptions> ParseToleranceParameter(
    const std::optional<std::string>& text);

// Parses the optional ?temperature= query parameter; absent means greedy.
[[nodiscard]] Result<Temperature> ParseTemperatureParameter(
    const std::optional<std::string>& text);

}  // namespace vectorpaste

#endif  // VECTORPASTE_API_MESSAGES_H_
