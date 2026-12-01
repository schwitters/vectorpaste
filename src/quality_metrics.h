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

#ifndef UNLIMITED_SVG_QUALITY_METRICS_H_
#define UNLIMITED_SVG_QUALITY_METRICS_H_

#include <cstdint>
#include <optional>

#include "image_decoder.h"
#include "image_ops.h"
#include "status.h"

namespace unlimited_svg {

// A pixel is foreground if any channel is darker than this.
inline constexpr std::uint8_t kInkThreshold = 245;
// Foreground matches if the other image has foreground this close (pixels).
inline constexpr std::uint32_t kMatchRadius = 2;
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

struct QualityMetrics {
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
// `candidate` the rendered SVG.
[[nodiscard]] Result<QualityMetrics> CompareImages(const RgbImage& reference,
                                                   const RgbImage& candidate);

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

}  // namespace unlimited_svg

#endif  // UNLIMITED_SVG_QUALITY_METRICS_H_
