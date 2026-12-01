#include "quality_metrics.h"

#include <array>
#include <optional>

#include <gtest/gtest.h>

#include "test_images.h"

namespace vectorpaste {
namespace {

using testing::FillRect;
using testing::kBlack;
using testing::kRed;
using testing::kWhite;
using testing::SolidImage;

constexpr std::uint32_t kSize = 256;

RgbImage ImageWithSquare(const PixelRect& square,
                         testing::Rgb color = kBlack) {
  RgbImage image = SolidImage(kSize, kSize, kWhite);
  FillRect(image, square, color);
  return image;
}

TEST(CompareImagesTest, IdenticalImagesArePerfect) {
  const RgbImage image = ImageWithSquare(PixelRect{40, 40, 100, 60}, kRed);
  const auto metrics = CompareImages(image, image);
  ASSERT_TRUE(metrics.ok());
  EXPECT_DOUBLE_EQ(metrics.value().missing_ratio, 0.0);
  EXPECT_DOUBLE_EQ(metrics.value().extra_ratio, 0.0);
  EXPECT_DOUBLE_EQ(metrics.value().f1, 1.0);
  EXPECT_DOUBLE_EQ(metrics.value().edge_error, 0.0);
  EXPECT_NEAR(metrics.value().ssim, 1.0, 1e-9);
  EXPECT_DOUBLE_EQ(metrics.value().mean_delta_e, 0.0);
  EXPECT_DOUBLE_EQ(metrics.value().mean_absolute_error, 0.0);
  ASSERT_TRUE(metrics.value().worst_tile.has_value());
  EXPECT_DOUBLE_EQ(metrics.value().worst_tile->error, 0.0);
}

TEST(CompareImagesTest, BlankImagesHaveNoRatedTile) {
  const RgbImage image = SolidImage(kSize, kSize, kWhite);
  const auto metrics = CompareImages(image, image);
  ASSERT_TRUE(metrics.ok());
  EXPECT_FALSE(metrics.value().worst_tile.has_value());
  EXPECT_DOUBLE_EQ(metrics.value().f1, 1.0);
}

TEST(CompareImagesTest, SmallShiftIsTolerated) {
  const RgbImage reference = ImageWithSquare(PixelRect{40, 40, 100, 60});
  const RgbImage shifted = ImageWithSquare(PixelRect{42, 41, 100, 60});
  const auto metrics = CompareImages(reference, shifted);
  ASSERT_TRUE(metrics.ok());
  EXPECT_DOUBLE_EQ(metrics.value().missing_ratio, 0.0);
  EXPECT_DOUBLE_EQ(metrics.value().extra_ratio, 0.0);
  EXPECT_DOUBLE_EQ(metrics.value().edge_error, 0.0);
}

TEST(CompareImagesTest, LargeShiftIsDetected) {
  const RgbImage reference = ImageWithSquare(PixelRect{40, 40, 60, 60});
  const RgbImage shifted = ImageWithSquare(PixelRect{70, 40, 60, 60});
  const auto metrics = CompareImages(reference, shifted);
  ASSERT_TRUE(metrics.ok());
  EXPECT_GT(metrics.value().missing_ratio, 0.4);
  EXPECT_GT(metrics.value().extra_ratio, 0.4);
  EXPECT_LT(metrics.value().f1, 0.6);
}

TEST(CompareImagesTest, MissingSmallObjectShowsInWorstTile) {
  RgbImage reference = ImageWithSquare(PixelRect{10, 10, 160, 160});
  FillRect(reference, PixelRect{220, 220, 12, 12}, kBlack);  // small logo
  const RgbImage candidate = ImageWithSquare(PixelRect{10, 10, 160, 160});
  const auto metrics = CompareImages(reference, candidate);
  ASSERT_TRUE(metrics.ok());
  // Globally almost nothing is missing ...
  EXPECT_LT(metrics.value().missing_ratio, 0.01);
  EXPECT_DOUBLE_EQ(metrics.value().extra_ratio, 0.0);
  // ... but the tile with the logo is completely wrong.
  ASSERT_TRUE(metrics.value().worst_tile.has_value());
  EXPECT_DOUBLE_EQ(metrics.value().worst_tile->error, 1.0);
  EXPECT_EQ(metrics.value().worst_tile->area.x, 192U);
  EXPECT_EQ(metrics.value().worst_tile->area.y, 192U);
}

TEST(CompareImagesTest, ExtraObjectCountsAsExtra) {
  const RgbImage reference = ImageWithSquare(PixelRect{40, 40, 60, 60});
  RgbImage candidate = ImageWithSquare(PixelRect{40, 40, 60, 60});
  FillRect(candidate, PixelRect{150, 150, 60, 60}, kBlack);
  const auto metrics = CompareImages(reference, candidate);
  ASSERT_TRUE(metrics.ok());
  EXPECT_DOUBLE_EQ(metrics.value().missing_ratio, 0.0);
  EXPECT_NEAR(metrics.value().extra_ratio, 0.5, 0.01);
  EXPECT_NEAR(metrics.value().precision, 0.5, 0.01);
}

TEST(CompareImagesTest, ColourChangeIsMeasuredButGeometryIsFine) {
  const RgbImage reference = ImageWithSquare(PixelRect{40, 40, 100, 100}, kRed);
  const RgbImage candidate =
      ImageWithSquare(PixelRect{40, 40, 100, 100}, {40, 60, 220});
  const auto metrics = CompareImages(reference, candidate);
  ASSERT_TRUE(metrics.ok());
  EXPECT_DOUBLE_EQ(metrics.value().f1, 1.0);
  EXPECT_GT(metrics.value().mean_delta_e, 30.0);
  EXPECT_DOUBLE_EQ(metrics.value().visible_color_ratio, 1.0);
}

TEST(CompareImagesTest, SlightColourChangeIsBelowTheVisibleLimit) {
  const RgbImage reference =
      ImageWithSquare(PixelRect{40, 40, 100, 100}, {219, 227, 255});
  const RgbImage candidate =
      ImageWithSquare(PixelRect{40, 40, 100, 100}, {219, 228, 255});
  const auto metrics = CompareImages(reference, candidate);
  ASSERT_TRUE(metrics.ok());
  EXPECT_LT(metrics.value().mean_delta_e, 1.0);
  EXPECT_DOUBLE_EQ(metrics.value().visible_color_ratio, 0.0);
}

TEST(CompareImagesTest, ContentBoxCoversBothImages) {
  const RgbImage reference = ImageWithSquare(PixelRect{40, 40, 20, 20});
  const RgbImage candidate = ImageWithSquare(PixelRect{100, 120, 20, 20});
  const auto metrics = CompareImages(reference, candidate);
  ASSERT_TRUE(metrics.ok());
  const PixelRect box = metrics.value().content_box;
  EXPECT_LE(box.x, 40U);
  EXPECT_LE(box.y, 40U);
  EXPECT_GE(box.x + box.width, 120U);
  EXPECT_GE(box.y + box.height, 140U);
}

TEST(CompareImagesTest, RejectsDifferentSizes) {
  const auto metrics = CompareImages(SolidImage(10, 10, kWhite),
                                     SolidImage(10, 11, kWhite));
  ASSERT_FALSE(metrics.ok());
  EXPECT_EQ(metrics.error().code(), ErrorCode::kInvalidArgument);
}

TEST(CompareImagesTest, RejectsEmptyImages) {
  EXPECT_FALSE(CompareImages(RgbImage{}, RgbImage{}).ok());
}

TEST(CompareImagesTest, ToleranceDecidesWhetherAShiftCounts) {
  const RgbImage reference = ImageWithSquare(PixelRect{40, 40, 100, 60});
  const RgbImage shifted = ImageWithSquare(PixelRect{43, 40, 100, 60});
  const auto exact = CompareImages(reference, shifted, CompareOptions{0});
  const auto normal = CompareImages(reference, shifted, CompareOptions{2});
  const auto coarse = CompareImages(reference, shifted, CompareOptions{4});
  ASSERT_TRUE(exact.ok() && normal.ok() && coarse.ok());
  EXPECT_EQ(exact.value().match_radius, 0U);
  EXPECT_EQ(coarse.value().match_radius, 4U);
  EXPECT_GT(exact.value().missing_ratio, normal.value().missing_ratio);
  EXPECT_GT(normal.value().missing_ratio, 0.0);
  EXPECT_DOUBLE_EQ(coarse.value().missing_ratio, 0.0);
  EXPECT_DOUBLE_EQ(coarse.value().f1, 1.0);
}

TEST(CompareImagesTest, RejectsTooLargeTolerance) {
  const RgbImage image = SolidImage(10, 10, kWhite);
  const auto metrics =
      CompareImages(image, image, CompareOptions{kMaxMatchRadius + 1});
  ASSERT_FALSE(metrics.ok());
  EXPECT_EQ(metrics.error().code(), ErrorCode::kInvalidArgument);
}

QualityMetrics MetricsWith(double f1, std::optional<double> tile_error) {
  QualityMetrics metrics;
  metrics.f1 = f1;
  if (tile_error.has_value()) {
    metrics.worst_tile = TileFinding{PixelRect{0, 0, 64, 64}, *tile_error};
  }
  return metrics;
}

TEST(JudgeQualityTest, Levels) {
  EXPECT_EQ(JudgeQuality(MetricsWith(1.0, std::nullopt)), Verdict::kMatch);
  EXPECT_EQ(JudgeQuality(MetricsWith(0.995, 0.05)), Verdict::kMatch);
  EXPECT_EQ(JudgeQuality(MetricsWith(0.995, 0.2)), Verdict::kMinor);
  EXPECT_EQ(JudgeQuality(MetricsWith(0.96, 0.1)), Verdict::kMinor);
  EXPECT_EQ(JudgeQuality(MetricsWith(0.99, 0.5)), Verdict::kVisible);
  EXPECT_EQ(JudgeQuality(MetricsWith(0.85, 0.0)), Verdict::kVisible);
  EXPECT_EQ(JudgeQuality(MetricsWith(0.5, 0.0)), Verdict::kPoor);
}

TEST(JudgeQualityTest, Names) {
  EXPECT_EQ(VerdictName(Verdict::kMatch), "match");
  EXPECT_EQ(VerdictName(Verdict::kMinor), "minor");
  EXPECT_EQ(VerdictName(Verdict::kVisible), "visible");
  EXPECT_EQ(VerdictName(Verdict::kPoor), "poor");
}

// Reference values from Sharma, Wu, Dalal: "The CIEDE2000 Color-Difference
// Formula: Implementation Notes, Supplementary Test Data".
TEST(DeltaE2000Test, SharmaTestData) {
  struct Case {
    LabColor first;
    LabColor second;
    double expected;
  };
  const std::array<Case, 5> cases = {{
      {{50.0, 2.6772, -79.7751}, {50.0, 0.0, -82.7485}, 2.0425},
      {{50.0, 0.0, 0.0}, {50.0, -1.0, 2.0}, 2.3669},
      {{50.0, 2.5, 0.0}, {73.0, 25.0, -18.0}, 27.1492},
      {{60.2574, -34.0099, 36.2677}, {60.4626, -34.1751, 39.4387}, 1.2644},
      {{22.7233, 20.0904, -46.6940}, {23.0331, 14.9730, -42.5619}, 2.0373},
  }};
  for (const Case& test_case : cases) {
    EXPECT_NEAR(DeltaE2000(test_case.first, test_case.second),
                test_case.expected, 1e-4);
    EXPECT_NEAR(DeltaE2000(test_case.second, test_case.first),
                test_case.expected, 1e-4);
  }
}

TEST(SrgbToLabTest, WhiteAndBlack) {
  const std::array<std::uint8_t, 3> white = {255, 255, 255};
  const std::array<std::uint8_t, 3> black = {0, 0, 0};
  const LabColor lab_white = SrgbToLab(white.data());
  EXPECT_NEAR(lab_white.l, 100.0, 1e-3);
  EXPECT_NEAR(lab_white.a, 0.0, 1e-2);
  EXPECT_NEAR(lab_white.b, 0.0, 1e-2);
  EXPECT_NEAR(SrgbToLab(black.data()).l, 0.0, 1e-9);
}

}  // namespace
}  // namespace vectorpaste
