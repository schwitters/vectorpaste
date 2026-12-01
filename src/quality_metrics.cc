#include "quality_metrics.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <numbers>
#include <string>
#include <vector>

namespace vectorpaste {
namespace {

constexpr std::size_t kChannels = 3;
// Margin around the content box, relative to the longer image edge.
constexpr double kContentMarginRatio = 0.02;
// SSIM window edge length and stabilising constants (Wang et al. 2004).
constexpr std::uint32_t kSsimWindow = 7;
constexpr double kSsimC1 = (0.01 * 255) * (0.01 * 255);
constexpr double kSsimC2 = (0.03 * 255) * (0.03 * 255);
constexpr double kPercentile95 = 0.95;

using Mask = std::vector<std::uint8_t>;

// Helper giving 2-D access to an image of known size.
class Grid {
 public:
  Grid(std::uint32_t width, std::uint32_t height)
      : width_(width), height_(height) {}

  [[nodiscard]] std::uint32_t width() const { return width_; }
  [[nodiscard]] std::uint32_t height() const { return height_; }
  [[nodiscard]] std::size_t size() const {
    return static_cast<std::size_t>(width_) * height_;
  }
  [[nodiscard]] std::size_t Index(std::uint32_t x, std::uint32_t y) const {
    return static_cast<std::size_t>(y) * width_ + x;
  }

 private:
  std::uint32_t width_;
  std::uint32_t height_;
};

const std::uint8_t* Pixel(const RgbImage& image, std::size_t index) {
  return &image.pixels[index * kChannels];
}

bool IsInk(const std::uint8_t* rgb) {
  return std::min({rgb[0], rgb[1], rgb[2]}) < kInkThreshold;
}

int ColorDistance(const std::uint8_t* a, const std::uint8_t* b) {
  return std::max({std::abs(a[0] - b[0]), std::abs(a[1] - b[1]),
                   std::abs(a[2] - b[2])});
}

double Luminance(const std::uint8_t* rgb) {
  return 0.299 * rgb[0] + 0.587 * rgb[1] + 0.114 * rgb[2];
}

Mask InkMask(const RgbImage& image, const Grid& grid) {
  Mask mask(grid.size());
  for (std::size_t i = 0; i < grid.size(); ++i) {
    mask[i] = IsInk(Pixel(image, i)) ? 1 : 0;
  }
  return mask;
}

// Foreground pixels with a clearly different 8-neighbour.
Mask EdgeMask(const RgbImage& image, const Mask& ink, const Grid& grid) {
  Mask mask(grid.size());
  for (std::uint32_t y = 0; y < grid.height(); ++y) {
    for (std::uint32_t x = 0; x < grid.width(); ++x) {
      const std::size_t index = grid.Index(x, y);
      if (ink[index] == 0) continue;
      const std::uint32_t y0 = y > 0 ? y - 1 : 0;
      const std::uint32_t y1 = std::min(y + 1, grid.height() - 1);
      const std::uint32_t x0 = x > 0 ? x - 1 : 0;
      const std::uint32_t x1 = std::min(x + 1, grid.width() - 1);
      for (std::uint32_t ny = y0; ny <= y1 && mask[index] == 0; ++ny) {
        for (std::uint32_t nx = x0; nx <= x1; ++nx) {
          if (ColorDistance(Pixel(image, index),
                            Pixel(image, grid.Index(nx, ny))) > kEdgeContrast) {
            mask[index] = 1;
            break;
          }
        }
      }
    }
  }
  return mask;
}

// Square dilation by `radius` (separable maximum filter).
Mask Dilate(const Mask& mask, const Grid& grid, std::uint32_t radius) {
  Mask horizontal(grid.size());
  for (std::uint32_t y = 0; y < grid.height(); ++y) {
    for (std::uint32_t x = 0; x < grid.width(); ++x) {
      const std::uint32_t x0 = x > radius ? x - radius : 0;
      const std::uint32_t x1 = std::min(x + radius, grid.width() - 1);
      for (std::uint32_t nx = x0; nx <= x1; ++nx) {
        if (mask[grid.Index(nx, y)] != 0) {
          horizontal[grid.Index(x, y)] = 1;
          break;
        }
      }
    }
  }
  Mask result(grid.size());
  for (std::uint32_t y = 0; y < grid.height(); ++y) {
    const std::uint32_t y0 = y > radius ? y - radius : 0;
    const std::uint32_t y1 = std::min(y + radius, grid.height() - 1);
    for (std::uint32_t x = 0; x < grid.width(); ++x) {
      for (std::uint32_t ny = y0; ny <= y1; ++ny) {
        if (horizontal[grid.Index(x, ny)] != 0) {
          result[grid.Index(x, y)] = 1;
          break;
        }
      }
    }
  }
  return result;
}

std::size_t CountUnmatched(const Mask& source, const Mask& dilated_target) {
  std::size_t count = 0;
  for (std::size_t i = 0; i < source.size(); ++i) {
    if (source[i] != 0 && dilated_target[i] == 0) ++count;
  }
  return count;
}

std::size_t CountSet(const Mask& mask) {
  return static_cast<std::size_t>(std::count(mask.begin(), mask.end(), 1));
}

PixelRect ContentBox(const Mask& ink_a, const Mask& ink_b, const Grid& grid) {
  std::uint32_t x0 = grid.width(), y0 = grid.height(), x1 = 0, y1 = 0;
  bool found = false;
  for (std::uint32_t y = 0; y < grid.height(); ++y) {
    for (std::uint32_t x = 0; x < grid.width(); ++x) {
      const std::size_t index = grid.Index(x, y);
      if (ink_a[index] == 0 && ink_b[index] == 0) continue;
      found = true;
      x0 = std::min(x0, x);
      y0 = std::min(y0, y);
      x1 = std::max(x1, x);
      y1 = std::max(y1, y);
    }
  }
  if (!found) return PixelRect{0, 0, grid.width(), grid.height()};
  const auto margin = static_cast<std::uint32_t>(std::lround(
      std::max(grid.width(), grid.height()) * kContentMarginRatio));
  x0 = x0 > margin ? x0 - margin : 0;
  y0 = y0 > margin ? y0 - margin : 0;
  x1 = std::min(x1 + margin, grid.width() - 1);
  y1 = std::min(y1 + margin, grid.height() - 1);
  return PixelRect{x0, y0, x1 - x0 + 1, y1 - y0 + 1};
}

std::optional<TileFinding> WorstTile(const Mask& ink_a, const Mask& ink_b,
                                     const Mask& matched_by_b,
                                     const Mask& matched_by_a,
                                     const Grid& grid) {
  std::optional<TileFinding> worst;
  for (std::uint32_t ty = 0; ty < grid.height(); ty += kTileSize) {
    for (std::uint32_t tx = 0; tx < grid.width(); tx += kTileSize) {
      const std::uint32_t tw = std::min(kTileSize, grid.width() - tx);
      const std::uint32_t th = std::min(kTileSize, grid.height() - ty);
      std::size_t ink = 0;
      std::size_t unmatched = 0;
      for (std::uint32_t y = ty; y < ty + th; ++y) {
        for (std::uint32_t x = tx; x < tx + tw; ++x) {
          const std::size_t index = grid.Index(x, y);
          if (ink_a[index] != 0) {
            ++ink;
            if (matched_by_b[index] == 0) ++unmatched;
          }
          if (ink_b[index] != 0) {
            ++ink;
            if (matched_by_a[index] == 0) ++unmatched;
          }
        }
      }
      if (ink < kMinTileInk) continue;
      const double error = static_cast<double>(unmatched) / static_cast<double>(ink);
      if (!worst.has_value() || error > worst->error) {
        worst = TileFinding{PixelRect{tx, ty, tw, th}, error};
      }
    }
  }
  return worst;
}

// Mean SSIM over all full windows inside `box` (box-filtered statistics).
double MeanSsim(const RgbImage& a, const RgbImage& b, const Grid& grid,
                const PixelRect& box) {
  const std::uint32_t window =
      std::min({kSsimWindow, box.width, box.height});
  const std::uint32_t w = box.width;
  const std::uint32_t h = box.height;
  // Summed-area tables with one leading zero row/column.
  const std::size_t stride = static_cast<std::size_t>(w) + 1;
  std::vector<double> sa((h + 1) * stride), sb(sa.size()), saa(sa.size()),
      sbb(sa.size()), sab(sa.size());
  for (std::uint32_t y = 0; y < h; ++y) {
    for (std::uint32_t x = 0; x < w; ++x) {
      const std::size_t index = grid.Index(box.x + x, box.y + y);
      const double la = Luminance(Pixel(a, index));
      const double lb = Luminance(Pixel(b, index));
      const std::size_t t = (y + 1) * stride + (x + 1);
      const std::size_t up = y * stride + (x + 1);
      const std::size_t left = (y + 1) * stride + x;
      const std::size_t diag = y * stride + x;
      sa[t] = la + sa[up] + sa[left] - sa[diag];
      sb[t] = lb + sb[up] + sb[left] - sb[diag];
      saa[t] = la * la + saa[up] + saa[left] - saa[diag];
      sbb[t] = lb * lb + sbb[up] + sbb[left] - sbb[diag];
      sab[t] = la * lb + sab[up] + sab[left] - sab[diag];
    }
  }
  const auto window_sum = [&](const std::vector<double>& table,
                              std::uint32_t x, std::uint32_t y) {
    const std::size_t x1 = x + window;
    const std::size_t y1 = y + window;
    return table[y1 * stride + x1] - table[y * stride + x1] -
           table[y1 * stride + x] + table[y * stride + x];
  };
  const double n = static_cast<double>(window) * window;
  double total = 0.0;
  std::size_t windows = 0;
  for (std::uint32_t y = 0; y + window <= h; ++y) {
    for (std::uint32_t x = 0; x + window <= w; ++x) {
      const double mean_a = window_sum(sa, x, y) / n;
      const double mean_b = window_sum(sb, x, y) / n;
      const double var_a = window_sum(saa, x, y) / n - mean_a * mean_a;
      const double var_b = window_sum(sbb, x, y) / n - mean_b * mean_b;
      const double covariance = window_sum(sab, x, y) / n - mean_a * mean_b;
      total += ((2 * mean_a * mean_b + kSsimC1) * (2 * covariance + kSsimC2)) /
               ((mean_a * mean_a + mean_b * mean_b + kSsimC1) *
                (var_a + var_b + kSsimC2));
      ++windows;
    }
  }
  return windows > 0 ? total / static_cast<double>(windows) : 1.0;
}

double SrgbToLinear(std::uint8_t value) {
  const double v = value / 255.0;
  return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
}

}  // namespace

LabColor SrgbToLab(const std::uint8_t* rgb) {
  static const std::array<double, 256> kLinear = [] {
    std::array<double, 256> table{};
    for (std::size_t i = 0; i < table.size(); ++i) {
      table[i] = SrgbToLinear(static_cast<std::uint8_t>(i));
    }
    return table;
  }();
  const double r = kLinear[rgb[0]], g = kLinear[rgb[1]], b = kLinear[rgb[2]];
  // sRGB → XYZ (D65), normalised by the D65 white point.
  const double x = (0.4124564 * r + 0.3575761 * g + 0.1804375 * b) / 0.95047;
  const double y = (0.2126729 * r + 0.7151522 * g + 0.0721750 * b) / 1.0;
  const double z = (0.0193339 * r + 0.1191920 * g + 0.9503041 * b) / 1.08883;
  const auto f = [](double t) {
    constexpr double kEpsilon = 216.0 / 24389.0;
    constexpr double kKappa = 24389.0 / 27.0;
    return t > kEpsilon ? std::cbrt(t) : (kKappa * t + 16.0) / 116.0;
  };
  const double fx = f(x), fy = f(y), fz = f(z);
  return LabColor{116.0 * fy - 16.0, 500.0 * (fx - fy), 200.0 * (fy - fz)};
}

namespace {

double DegreesToRadians(double degrees) {
  return degrees * std::numbers::pi / 180.0;
}

double HueDegrees(double b, double a) {
  if (a == 0.0 && b == 0.0) return 0.0;
  const double hue = std::atan2(b, a) * 180.0 / std::numbers::pi;
  return hue < 0.0 ? hue + 360.0 : hue;
}

}  // namespace

double DeltaE2000(const LabColor& first, const LabColor& second) {
  const double c1 = std::hypot(first.a, first.b);
  const double c2 = std::hypot(second.a, second.b);
  const double c_mean = (c1 + c2) / 2.0;
  const double c_mean7 = std::pow(c_mean, 7.0);
  const double g =
      0.5 * (1.0 - std::sqrt(c_mean7 / (c_mean7 + std::pow(25.0, 7.0))));
  const double a1 = (1.0 + g) * first.a;
  const double a2 = (1.0 + g) * second.a;
  const double c1p = std::hypot(a1, first.b);
  const double c2p = std::hypot(a2, second.b);
  const double h1p = HueDegrees(first.b, a1);
  const double h2p = HueDegrees(second.b, a2);

  const double delta_l = second.l - first.l;
  const double delta_c = c2p - c1p;
  double delta_h_angle = 0.0;
  if (c1p * c2p != 0.0) {
    delta_h_angle = h2p - h1p;
    if (delta_h_angle > 180.0) delta_h_angle -= 360.0;
    if (delta_h_angle < -180.0) delta_h_angle += 360.0;
  }
  const double delta_h =
      2.0 * std::sqrt(c1p * c2p) * std::sin(DegreesToRadians(delta_h_angle) / 2.0);

  const double l_mean = (first.l + second.l) / 2.0;
  const double c_mean_p = (c1p + c2p) / 2.0;
  double h_mean = h1p + h2p;
  if (c1p * c2p != 0.0) {
    if (std::abs(h1p - h2p) <= 180.0) {
      h_mean /= 2.0;
    } else {
      h_mean = (h1p + h2p < 360.0) ? (h1p + h2p + 360.0) / 2.0
                                   : (h1p + h2p - 360.0) / 2.0;
    }
  }
  const double t = 1.0 - 0.17 * std::cos(DegreesToRadians(h_mean - 30.0)) +
                   0.24 * std::cos(DegreesToRadians(2.0 * h_mean)) +
                   0.32 * std::cos(DegreesToRadians(3.0 * h_mean + 6.0)) -
                   0.20 * std::cos(DegreesToRadians(4.0 * h_mean - 63.0));
  const double delta_theta =
      30.0 * std::exp(-std::pow((h_mean - 275.0) / 25.0, 2.0));
  const double c_mean_p7 = std::pow(c_mean_p, 7.0);
  const double r_c = 2.0 * std::sqrt(c_mean_p7 / (c_mean_p7 + std::pow(25.0, 7.0)));
  const double l_offset = (l_mean - 50.0) * (l_mean - 50.0);
  const double s_l = 1.0 + 0.015 * l_offset / std::sqrt(20.0 + l_offset);
  const double s_c = 1.0 + 0.045 * c_mean_p;
  const double s_h = 1.0 + 0.015 * c_mean_p * t;
  const double r_t = -std::sin(DegreesToRadians(2.0 * delta_theta)) * r_c;

  const double term_l = delta_l / s_l;
  const double term_c = delta_c / s_c;
  const double term_h = delta_h / s_h;
  return std::sqrt(term_l * term_l + term_c * term_c + term_h * term_h +
                   r_t * term_c * term_h);
}

namespace {

void MeasureColor(const RgbImage& a, const RgbImage& b, const Mask& ink_a,
                  const Mask& ink_b, const Mask& near_edges,
                  QualityMetrics& metrics) {
  std::vector<double> differences;
  for (std::size_t i = 0; i < ink_a.size(); ++i) {
    if ((ink_a[i] == 0 && ink_b[i] == 0) || near_edges[i] != 0) continue;
    differences.push_back(
        DeltaE2000(SrgbToLab(Pixel(a, i)), SrgbToLab(Pixel(b, i))));
  }
  if (differences.empty()) return;
  double sum = 0.0;
  std::size_t visible = 0;
  for (const double difference : differences) {
    sum += difference;
    if (difference > kVisibleDeltaE) ++visible;
  }
  const auto count = static_cast<double>(differences.size());
  metrics.mean_delta_e = sum / count;
  metrics.visible_color_ratio = static_cast<double>(visible) / count;
  const auto rank = static_cast<std::size_t>(kPercentile95 * (count - 1));
  std::nth_element(differences.begin(),
                   differences.begin() + static_cast<std::ptrdiff_t>(rank),
                   differences.end());
  metrics.p95_delta_e = differences[rank];
}

double MeanAbsoluteError(const RgbImage& a, const RgbImage& b,
                         const Grid& grid, const PixelRect& box) {
  double sum = 0.0;
  for (std::uint32_t y = box.y; y < box.y + box.height; ++y) {
    for (std::uint32_t x = box.x; x < box.x + box.width; ++x) {
      const std::size_t index = grid.Index(x, y);
      sum += ColorDistance(Pixel(a, index), Pixel(b, index));
    }
  }
  return sum / (255.0 * box.width * box.height);
}

}  // namespace

Result<QualityMetrics> CompareImages(const RgbImage& reference,
                                     const RgbImage& candidate,
                                     const CompareOptions& options) {
  if (options.match_radius > kMaxMatchRadius) {
    return Error(ErrorCode::kInvalidArgument,
                 "match radius must be between 0 and " +
                     std::to_string(kMaxMatchRadius));
  }
  if (reference.width == 0 || reference.height == 0 ||
      reference.width != candidate.width ||
      reference.height != candidate.height ||
      reference.pixels.size() != candidate.pixels.size()) {
    return Error(ErrorCode::kInvalidArgument,
                 "images to compare must have the same, non-zero size");
  }
  const Grid grid(reference.width, reference.height);
  const Mask ink_a = InkMask(reference, grid);
  const Mask ink_b = InkMask(candidate, grid);
  const std::uint32_t radius = options.match_radius;
  const Mask near_a = Dilate(ink_a, grid, radius);
  const Mask near_b = Dilate(ink_b, grid, radius);

  QualityMetrics metrics;
  metrics.match_radius = radius;
  const std::size_t total_a = CountSet(ink_a);
  const std::size_t total_b = CountSet(ink_b);
  if (total_a > 0) {
    metrics.missing_ratio =
        static_cast<double>(CountUnmatched(ink_a, near_b)) /
        static_cast<double>(total_a);
  }
  if (total_b > 0) {
    metrics.extra_ratio =
        static_cast<double>(CountUnmatched(ink_b, near_a)) /
        static_cast<double>(total_b);
  }
  metrics.recall = 1.0 - metrics.missing_ratio;
  metrics.precision = 1.0 - metrics.extra_ratio;
  const double sum = metrics.recall + metrics.precision;
  metrics.f1 = sum > 0.0 ? 2.0 * metrics.recall * metrics.precision / sum : 0.0;

  const Mask edges_a = EdgeMask(reference, ink_a, grid);
  const Mask edges_b = EdgeMask(candidate, ink_b, grid);
  const Mask near_edges_a = Dilate(edges_a, grid, radius);
  const Mask near_edges_b = Dilate(edges_b, grid, radius);
  const std::size_t edge_total = CountSet(edges_a) + CountSet(edges_b);
  if (edge_total > 0) {
    metrics.edge_error =
        static_cast<double>(CountUnmatched(edges_a, near_edges_b) +
                            CountUnmatched(edges_b, near_edges_a)) /
        static_cast<double>(edge_total);
  }

  metrics.worst_tile = WorstTile(ink_a, ink_b, near_b, near_a, grid);
  metrics.content_box = ContentBox(ink_a, ink_b, grid);
  metrics.ssim = MeanSsim(reference, candidate, grid, metrics.content_box);
  metrics.mean_absolute_error =
      MeanAbsoluteError(reference, candidate, grid, metrics.content_box);

  Mask near_any_edge(grid.size());
  for (std::size_t i = 0; i < near_any_edge.size(); ++i) {
    near_any_edge[i] = (near_edges_a[i] | near_edges_b[i]);
  }
  MeasureColor(reference, candidate, ink_a, ink_b, near_any_edge, metrics);
  return metrics;
}

Verdict JudgeQuality(const QualityMetrics& metrics) {
  const double tile_error =
      metrics.worst_tile.has_value() ? metrics.worst_tile->error : 0.0;
  if (metrics.f1 >= kMatchMinF1 && tile_error <= kMatchMaxTileError) {
    return Verdict::kMatch;
  }
  if (metrics.f1 >= kMinorMinF1 && tile_error <= kMinorMaxTileError) {
    return Verdict::kMinor;
  }
  if (metrics.f1 >= kVisibleMinF1) return Verdict::kVisible;
  return Verdict::kPoor;
}

std::string_view VerdictName(Verdict verdict) {
  switch (verdict) {
    case Verdict::kMatch:
      return "match";
    case Verdict::kMinor:
      return "minor";
    case Verdict::kVisible:
      return "visible";
    case Verdict::kPoor:
      return "poor";
  }
  return "poor";
}

}  // namespace vectorpaste
