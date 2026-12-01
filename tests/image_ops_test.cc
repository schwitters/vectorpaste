#include "image_ops.h"

#include <gtest/gtest.h>

#include "test_images.h"

namespace unlimited_svg {
namespace {

using testing::kBlack;
using testing::kWhite;
using testing::PixelAt;
using testing::SolidImage;

TEST(ContainCenteredTest, WideContentInSquareFrame) {
  const PixelRect rect = ContainCentered(640, 188, 1024, 1024);
  EXPECT_EQ(rect.width, 1024U);
  EXPECT_EQ(rect.height, 301U);
  EXPECT_EQ(rect.x, 0U);
  EXPECT_EQ(rect.y, (1024U - 301U) / 2);
}

TEST(ContainCenteredTest, SameAspectFillsFrame) {
  const PixelRect rect = ContainCentered(600, 600, 1024, 1024);
  EXPECT_EQ(rect.x, 0U);
  EXPECT_EQ(rect.y, 0U);
  EXPECT_EQ(rect.width, 1024U);
  EXPECT_EQ(rect.height, 1024U);
}

TEST(CropImageTest, CopiesTheArea) {
  RgbImage image = SolidImage(4, 4, kWhite);
  testing::FillRect(image, PixelRect{2, 1, 1, 1}, kBlack);
  const RgbImage crop = CropImage(image, PixelRect{1, 1, 2, 2});
  EXPECT_EQ(crop.width, 2U);
  EXPECT_EQ(crop.height, 2U);
  EXPECT_EQ(PixelAt(crop, 1, 0), kBlack);
  EXPECT_EQ(PixelAt(crop, 0, 0), kWhite);
}

TEST(ResizeImageTest, EnlargingIsNearestNeighbour) {
  RgbImage image = SolidImage(2, 1, kWhite);
  testing::FillRect(image, PixelRect{0, 0, 1, 1}, kBlack);
  const RgbImage large = ResizeImage(image, 8, 4);
  EXPECT_EQ(PixelAt(large, 3, 2), kBlack);
  EXPECT_EQ(PixelAt(large, 4, 2), kWhite);
}

TEST(ResizeImageTest, ShrinkingAverages) {
  RgbImage image = SolidImage(2, 2, kWhite);
  testing::FillRect(image, PixelRect{0, 0, 1, 2}, kBlack);
  const RgbImage small = ResizeImage(image, 1, 1);
  const auto pixel = PixelAt(small, 0, 0);
  EXPECT_NEAR(pixel[0], 128, 1);
}

}  // namespace
}  // namespace unlimited_svg
