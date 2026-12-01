// Image comparison metrics between an input raster and a rendered SVG.
//
// The approach follows libodtrender's visual checks: foreground ("ink") is
// matched in both directions with a small positional tolerance and normalised
// by the amount of foreground, so white background cannot dilute errors, and
// every tile is checked separately, so a small missing object cannot hide
// behind an otherwise good image. Colour fidelity (CIEDE2000) and structural
// similarity (SSIM) complement the geometry metrics.
//
// The limits behind these numbers are engineering choices, not a validated
// perceptual model.

#ifndef VECTORPASTE_QUALITY_METRICS_H_
#define VECTORPASTE_QUALITY_METRICS_H_

#include <cstdint>
#include <optional>
#include <string_view>

#include "image_decoder.h"
#include "image_ops.h"
#include "status.h"

namespace vectorpaste {

// A pixel is foreground if any channel is darker than this.
inline constexpr std::uint8_t kInkThreshold = 245;
// Foreground matches if the other image has foreground this close (pixels);
// this is the positional tolerance ("accuracy level") of the comparison.
inline constexpr std::uint32_t kDefaultMatchRadius = 2;
inline constexpr std::uint32_t kMaxMatchRadius = 8;
// Edge pixels: foreground with a neighbour differing by more than this.
inline constexpr int kEdgeContrast = 32;
// Edge length of the tiles checked separately.
inline constexpr std::uint32_t kTileSize = 64;
// Tiles with less foreground (both images together) are not rated.
inline constexpr std::uint32_t kMinTileInk = 64;
// CIEDE2000 difference regarded as clearly visible.
inline constexpr double kVisibleDeltaE = 5.0;

struct TileFinding {
  PixelRect area;      // in the coordinates of the compared images
  double error = 0.0;  // unmatched foreground / foreground in the tile
};

struct CompareOptions {
  // 0 = exact position, larger values forgive small offsets and
  // anti-aliasing. At most kMaxMatchRadius.
  std::uint32_t match_radius = kDefaultMatchRadius;
};

// Overall judgement derived from the metrics, from best to worst.
enum class Verdict {
  kMatch,         // no relevant difference at the chosen tolerance
  kMinor,         // small deviations, typically only visible when zoomed in
  kVisible,       // differences visible at normal size
  kPoor,          // large parts missing or wrong
};

struct QualityMetrics {
  // Positional tolerance the foreground and edge metrics were computed with.
  std::uint32_t match_radius = kDefaultMatchRadius;
  // Share of the reference foreground without SVG foreground nearby.
  double missing_ratio = 0.0;
  // Share of the SVG foreground without reference foreground nearby.
  double extra_ratio = 0.0;
  double recall = 1.0;     // 1 - missing_ratio
  double precision = 1.0;  // 1 - extra_ratio
  double f1 = 1.0;
  // Share of edge pixels (both images) without a counterpart nearby.
  double edge_error = 0.0;
  // Worst rated tile; empty if no tile has enough foreground.
  std::optional<TileFinding> worst_tile;
  // Mean SSIM of the luminance inside the content box.
  double ssim = 1.0;
  // CIEDE2000 on foreground away from edges (colour of flat areas).
  double mean_delta_e = 0.0;
  double p95_delta_e = 0.0;
  double visible_color_ratio = 0.0;  // share with delta E > kVisibleDeltaE
  // Mean of the largest channel difference / 255 inside the content box.
  double mean_absolute_error = 0.0;
  // Bounding box of the foreground of both images plus a small margin.
  PixelRect content_box;
};

// Compares two images of equal size. `reference` is the input image,
// `candidate` the rendered SVG. Fails for an invalid size or match radius.
[[nodiscard]] Result<QualityMetrics> CompareImages(
    const RgbImage& reference, const RgbImage& candidate,
    const CompareOptions& options = {});

// Thresholds of JudgeQuality (engineering choices, see README).
inline constexpr double kMatchMinF1 = 0.99;
inline constexpr double kMatchMaxTileError = 0.10;
inline constexpr double kMinorMinF1 = 0.95;
inline constexpr double kMinorMaxTileError = 0.30;
inline constexpr double kVisibleMinF1 = 0.80;

// Judges the shape agreement: F1 of the foreground and the worst tile, so a
// small missing object cannot hide behind an otherwise good image. Colour is
// reported separately (mean_delta_e) and does not enter the verdict.
[[nodiscard]] Verdict JudgeQuality(const QualityMetrics& metrics);
// "match", "minor", "visible" or "poor".
[[nodiscard]] std::string_view VerdictName(Verdict verdict);

// CIE L*a*b* colour (D65 white point).
struct LabColor {
  double l = 0.0;
  double a = 0.0;
  double b = 0.0;
};

// Converts an 8-bit sRGB colour (3 bytes) to CIE L*a*b*.
[[nodiscard]] LabColor SrgbToLab(const std::uint8_t* rgb);

// CIEDE2000 colour difference (Sharma, Wu, Dalal 2005; kL = kC = kH = 1).
[[nodiscard]] double DeltaE2000(const LabColor& first, const LabColor& second);

}  // namespace vectorpaste

#endif  // VECTORPASTE_QUALITY_METRICS_H_
