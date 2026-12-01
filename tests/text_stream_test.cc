#include "text_stream.h"

#include <string>

#include <gtest/gtest.h>

namespace unlimited_svg {
namespace {

TEST(Utf8CompletePrefixLengthTest, AsciiIsAlwaysComplete) {
  EXPECT_EQ(Utf8CompletePrefixLength(""), 0U);
  EXPECT_EQ(Utf8CompletePrefixLength("<svg>"), 5U);
}

TEST(Utf8CompletePrefixLengthTest, CompleteMultiByteCharacters) {
  EXPECT_EQ(Utf8CompletePrefixLength("a\xC3\xA4"), 3U);          // a + "ä"
  EXPECT_EQ(Utf8CompletePrefixLength("\xE2\x82\xAC"), 3U);       // "€"
  EXPECT_EQ(Utf8CompletePrefixLength("\xF0\x9F\x98\x80"), 4U);   // emoji
}

TEST(Utf8CompletePrefixLengthTest, HoldsBackIncompleteSequence) {
  EXPECT_EQ(Utf8CompletePrefixLength("ab\xC3"), 2U);
  EXPECT_EQ(Utf8CompletePrefixLength("ab\xE2\x82"), 2U);
  EXPECT_EQ(Utf8CompletePrefixLength("ab\xF0\x9F\x98"), 2U);
}

TEST(Utf8CompletePrefixLengthTest, InvalidLeadByteDoesNotBlock) {
  EXPECT_EQ(Utf8CompletePrefixLength("ab\xFF"), 3U);
}

TEST(SvgEndDetectorTest, FindsTagInOnePiece) {
  SvgEndDetector detector;
  EXPECT_FALSE(detector.Append("<svg><rect/>"));
  EXPECT_TRUE(detector.Append("</svg>"));
}

TEST(SvgEndDetectorTest, FindsTagSplitAcrossPieces) {
  SvgEndDetector detector;
  EXPECT_FALSE(detector.Append("<g/></"));
  EXPECT_FALSE(detector.Append("sv"));
  EXPECT_TRUE(detector.Append("g>"));
}

TEST(SvgEndDetectorTest, IgnoresOtherClosingTags) {
  SvgEndDetector detector;
  EXPECT_FALSE(detector.Append("</g></svgx"));
  EXPECT_FALSE(detector.Append(std::string(200, 'x')));
}

std::optional<RepetitionLoop> FeedInPieces(RepetitionDetector& detector,
                                           const std::string& text,
                                           std::size_t piece_size = 3) {
  for (std::size_t i = 0; i < text.size(); i += piece_size) {
    if (auto loop = detector.Append(text.substr(i, piece_size))) return loop;
  }
  return std::nullopt;
}

std::string Repeat(std::string_view unit, std::size_t times) {
  std::string text;
  for (std::size_t i = 0; i < times; ++i) text += unit;
  return text;
}

TEST(RepetitionDetectorTest, DetectsShortPeriodLoop) {
  RepetitionDetector detector(512);
  const auto loop = FeedInPieces(
      detector, "<path d=\"M1 2 3 4 " + Repeat("0 ", 400));
  ASSERT_TRUE(loop.has_value());
  EXPECT_EQ(loop->period, 2U);
  EXPECT_GE(loop->repeated_bytes, 512U);
}

TEST(RepetitionDetectorTest, DetectsRepeatedElements) {
  RepetitionDetector detector(512);
  const std::string element =
      "<path fill=\"#123456\" d=\"M10 20H30V40H10Z\"/>\n";  // 43 bytes
  const auto loop = FeedInPieces(detector, "<svg>" + Repeat(element, 20));
  ASSERT_TRUE(loop.has_value());
  EXPECT_EQ(loop->period, element.size());
}

TEST(RepetitionDetectorTest, LongUnitNeedsFourRepetitions) {
  std::string unit;
  for (int i = 0; i < 300; ++i) unit += static_cast<char>('a' + (i * 7) % 26);
  RepetitionDetector three(512);
  EXPECT_FALSE(FeedInPieces(three, "x" + Repeat(unit, 3)).has_value());
  RepetitionDetector four(512);
  const auto loop = FeedInPieces(four, "x" + Repeat(unit, 4) + "y" + unit);
  EXPECT_FALSE(loop.has_value());  // the repetition was broken by "y"
  RepetitionDetector five(512);
  EXPECT_TRUE(FeedInPieces(five, "x" + Repeat(unit, 5)).has_value());
}

TEST(RepetitionDetectorTest, IgnoresNormalSvg) {
  RepetitionDetector detector(512);
  std::string svg = "<svg viewBox=\"0 0 1024 1024\">";
  for (int i = 0; i < 300; ++i) {
    svg += "<rect x=\"" + std::to_string(i * 3) + "\" y=\"" +
           std::to_string(1000 - i * 3) + "\" width=\"64\" height=\"64\"/>";
  }
  EXPECT_FALSE(FeedInPieces(detector, svg).has_value());
}

TEST(RepetitionDetectorTest, IgnoresShortRepetitions) {
  // a pixel-art staircase: 16 identical steps are legitimate
  RepetitionDetector detector(512);
  EXPECT_FALSE(
      FeedInPieces(detector, "<path d=\"M0 0" + Repeat("h64v64", 16) + "Z\"/>")
          .has_value());
}

TEST(RepetitionDetectorTest, ZeroDisablesDetection) {
  RepetitionDetector detector(0);
  EXPECT_FALSE(FeedInPieces(detector, Repeat("0 ", 5000)).has_value());
}

}  // namespace
}  // namespace unlimited_svg
