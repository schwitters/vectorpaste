// Rates a generated SVG against the input image it was made from.

#ifndef UNLIMITED_SVG_SVG_EVALUATOR_H_
#define UNLIMITED_SVG_SVG_EVALUATOR_H_

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "image_decoder.h"
#include "image_ops.h"
#include "quality_metrics.h"
#include "status.h"
#include "svg_rasterizer.h"

namespace unlimited_svg {

// Long edge of the common grid both images are compared on.
inline constexpr std::uint32_t kEvaluationLongEdge = 1024;

struct SvgEvaluation {
  QualityMetrics metrics;
  // Worst tile mapped to input image pixels (if any tile was rated).
  std::optional<TileFinding> worst_tile_in_input;
  SvgStatistics svg;
  std::uint32_t grid_width = 0;   // size of the compared area
  std::uint32_t grid_height = 0;
  std::chrono::duration<double> duration{0};
};

// The model places the input centred into its square view, so the input is
// fitted into the SVG frame the same way; areas outside the input are not
// compared. Fails for SVG that lunasvg cannot parse or render.
[[nodiscard]] Result<SvgEvaluation> EvaluateSvg(const RgbImage& input,
                                                std::string_view svg);

// Returns the <svg ...>...</svg> element of generated text, or nullopt if
// there is no complete element.
[[nodiscard]] std::optional<std::string_view> ExtractSvgMarkup(
    std::string_view text);

// Like ExtractSvgMarkup, but also accepts truncated output (token limit,
// repetition loop, abort): it is cut after the last complete tag and all
// open elements are closed, as the web UI does. nullopt if there is no <svg.
[[nodiscard]] std::optional<std::string> CompleteSvgMarkup(
    std::string_view text);

}  // namespace unlimited_svg

#endif  // UNLIMITED_SVG_SVG_EVALUATOR_H_
