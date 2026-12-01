// JSON messages of the HTTP API. /api/convert answers with NDJSON: one status
// line, any number of text lines, then a summary or an error line.

#ifndef UNLIMITED_SVG_API_MESSAGES_H_
#define UNLIMITED_SVG_API_MESSAGES_H_

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "status.h"
#include "conversion_types.h"

namespace unlimited_svg {

// {"status":"running"} or {"status":"queued"} (another conversion runs).
[[nodiscard]] std::string StatusLine(bool engine_busy);
// {"t":"<generated text>"}
[[nodiscard]] std::string TextLine(std::string_view text);
// {"done":true,"complete":...,"aborted":...,"prompt_tokens":...,"tokens":...,
//  "prompt_seconds":...,"gen_seconds":...,"tokens_per_second":...}
[[nodiscard]] std::string SummaryLine(const ConversionSummary& summary);
// {"error":"<message>"}
[[nodiscard]] std::string ErrorLine(const Error& error);
// Answer of GET /api/status (not newline-terminated).
[[nodiscard]] std::string ServerStatusJson(const std::filesystem::path& model,
                                           bool engine_busy,
                                           std::uint32_t max_tokens);

// Parses the optional ?temperature= query parameter; absent means greedy.
[[nodiscard]] Result<Temperature> ParseTemperatureParameter(
    const std::optional<std::string>& text);

}  // namespace unlimited_svg

#endif  // UNLIMITED_SVG_API_MESSAGES_H_
