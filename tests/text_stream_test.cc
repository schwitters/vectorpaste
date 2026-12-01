#include "text_stream.h"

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

}  // namespace
}  // namespace unlimited_svg
