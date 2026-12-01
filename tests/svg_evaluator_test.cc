#include "svg_evaluator.h"

#include <string>

#include <gtest/gtest.h>

#include "svg_rasterizer.h"
#include "test_images.h"

namespace unlimited_svg {
namespace {

using testing::FillRect;
using testing::kBlack;
using testing::kWhite;
using testing::PixelAt;
using testing::SolidImage;

constexpr std::string_view kSquareSvg =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="1024" height="1024" )"
    R"(viewBox="0 0 1024 1024"><path fill="#000" d="M256 256H768V768H256Z"/>)"
    R"(</svg>)";

TEST(SvgDocumentTest, RendersOnWhite) {
  auto document = SvgDocument::Parse(kSquareSvg);
  ASSERT_TRUE(document.ok()) << document.error().message();
  EXPECT_FLOAT_EQ(document.value().width(), 1024.0F);
  const auto image = document.value().RenderOnWhite(64, 64);
  ASSERT_TRUE(image.ok());
  EXPECT_EQ(PixelAt(image.value(), 2, 2), kWhite);
  EXPECT_EQ(PixelAt(image.value(), 32, 32), kBlack);
}

TEST(SvgDocumentTest, KeepsColourChannelOrder) {
  auto document = SvgDocument::Parse(
      R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 10 10">)"
      R"(<rect width="10" height="10" fill="#dc1e28"/></svg>)");
  ASSERT_TRUE(document.ok());
  const auto image = document.value().RenderOnWhite(10, 10);
  ASSERT_TRUE(image.ok());
  EXPECT_EQ(PixelAt(image.value(), 5, 5), testing::kRed);
}

TEST(SvgDocumentTest, RejectsInvalidMarkup) {
  EXPECT_FALSE(SvgDocument::Parse("").ok());
  EXPECT_FALSE(SvgDocument::Parse("not svg at all").ok());
  EXPECT_FALSE(SvgDocument::Parse(std::string(kMaxSvgBytes + 1, ' ')).ok());
}

TEST(SvgDocumentTest, RejectsInvalidRenderSize) {
  auto document = SvgDocument::Parse(kSquareSvg);
  ASSERT_TRUE(document.ok());
  EXPECT_FALSE(document.value().RenderOnWhite(0, 10).ok());
}

TEST(CountSvgElementsTest, CountsElementsAndPaths) {
  const SvgStatistics statistics = CountSvgElements(
      "<svg><g><path d=\"M0 0\"/><path/><pathology/></g><!-- x --></svg>");
  EXPECT_EQ(statistics.elements, 5U);
  EXPECT_EQ(statistics.paths, 2U);
}

TEST(ExtractSvgMarkupTest, FindsCompleteElement) {
  const auto svg = ExtractSvgMarkup("noise <svg a='1'><g/></svg> tail");
  ASSERT_TRUE(svg.has_value());
  EXPECT_EQ(*svg, "<svg a='1'><g/></svg>");
  EXPECT_FALSE(ExtractSvgMarkup("<svg><g>").has_value());
  EXPECT_FALSE(ExtractSvgMarkup("").has_value());
}

TEST(CompleteSvgMarkupTest, KeepsCompleteSvg) {
  const auto svg = CompleteSvgMarkup("x<svg><g/></svg>y");
  ASSERT_TRUE(svg.has_value());
  EXPECT_EQ(*svg, "<svg><g/></svg>");
}

TEST(CompleteSvgMarkupTest, ClosesTruncatedSvg) {
  const auto svg = CompleteSvgMarkup(
      "<svg viewBox=\"0 0 8 8\"><!-- c --><g id=\"a\"><rect/><g><path d=\"M0 0 0 0 0");
  ASSERT_TRUE(svg.has_value());
  EXPECT_EQ(*svg,
            "<svg viewBox=\"0 0 8 8\"><!-- c --><g id=\"a\"><rect/><g></g></g></svg>");
  EXPECT_TRUE(SvgDocument::Parse(*svg).ok());
}

TEST(CompleteSvgMarkupTest, NoSvg) {
  EXPECT_FALSE(CompleteSvgMarkup("hello").has_value());
  EXPECT_FALSE(CompleteSvgMarkup("<svg").has_value());
}

TEST(EvaluateSvgTest, MatchingImageScoresWell) {
  RgbImage input = SolidImage(512, 512, kWhite);
  FillRect(input, PixelRect{128, 128, 256, 256}, kBlack);
  const auto evaluation = EvaluateSvg(input, kSquareSvg);
  ASSERT_TRUE(evaluation.ok()) << evaluation.error().message();
  EXPECT_GT(evaluation.value().metrics.f1, 0.99);
  EXPECT_GT(evaluation.value().metrics.ssim, 0.95);
  EXPECT_EQ(evaluation.value().grid_width, kEvaluationLongEdge);
  EXPECT_EQ(evaluation.value().svg.paths, 1U);
}

TEST(EvaluateSvgTest, WideInputIsComparedInsideItsArea) {
  // A 4:1 input; the model sees it centred in the square SVG frame.
  RgbImage input = SolidImage(400, 100, kWhite);
  FillRect(input, PixelRect{0, 0, 400, 100}, kBlack);
  const std::string svg =
      R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1024 1024">)"
      R"(<rect x="0" y="384" width="1024" height="256" fill="#000"/>)"
      R"(<rect x="0" y="0" width="1024" height="100" fill="#f00"/></svg>)";
  const auto evaluation = EvaluateSvg(input, svg);
  ASSERT_TRUE(evaluation.ok()) << evaluation.error().message();
  // The red bar lies outside the input area and is ignored.
  EXPECT_GT(evaluation.value().metrics.f1, 0.99);
  EXPECT_EQ(evaluation.value().grid_width, 1024U);
  EXPECT_EQ(evaluation.value().grid_height, 256U);
}

TEST(EvaluateSvgTest, WorstTileIsReportedInInputPixels) {
  RgbImage input = SolidImage(2048, 2048, kWhite);
  FillRect(input, PixelRect{512, 512, 1024, 1024}, kBlack);
  FillRect(input, PixelRect{1800, 1800, 100, 100}, kBlack);  // not in the SVG
  const auto evaluation = EvaluateSvg(input, kSquareSvg);
  ASSERT_TRUE(evaluation.ok());
  ASSERT_TRUE(evaluation.value().worst_tile_in_input.has_value());
  const TileFinding& tile = *evaluation.value().worst_tile_in_input;
  EXPECT_GT(tile.error, 0.9);
  EXPECT_LE(tile.area.x, 1800U);
  EXPECT_GE(tile.area.x + tile.area.width, 1800U);
  EXPECT_EQ(tile.area.width, 128U);  // 64 grid pixels at scale 2
}

TEST(EvaluateSvgTest, RejectsUnparsableSvg) {
  const RgbImage input = SolidImage(10, 10, kWhite);
  EXPECT_FALSE(EvaluateSvg(input, "<svg").ok());
}

}  // namespace
}  // namespace unlimited_svg
