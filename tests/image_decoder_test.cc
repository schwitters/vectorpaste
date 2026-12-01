#include "image_decoder.h"

#include <array>
#include <cstdint>
#include <string>

#include <gtest/gtest.h>

namespace unlimited_svg {
namespace {

// 3x1 RGBA PNG: opaque red, fully transparent black, half transparent black.
constexpr std::array<std::uint8_t, 73> kTinyPng = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d,
    0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x01,
    0x08, 0x06, 0x00, 0x00, 0x00, 0x1b, 0xe0, 0x14, 0xb4, 0x00, 0x00, 0x00,
    0x10, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0x00,
    0x44, 0x60, 0xd0, 0x00, 0x00, 0x15, 0x78, 0x02, 0x7f, 0xed, 0x13, 0xea,
    0xa6, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60,
    0x82};
// Offset of the big-endian width in the IHDR chunk.
constexpr std::size_t kWidthOffset = 16;

std::string TinyPngBytes() {
  return std::string(reinterpret_cast<const char*>(kTinyPng.data()),
                     kTinyPng.size());
}

TEST(DecodeImageOnWhiteTest, CompositesAlphaOntoWhite) {
  const auto image = DecodeImageOnWhite(TinyPngBytes());
  ASSERT_TRUE(image.ok()) << image.error().message();
  EXPECT_EQ(image.value().width, 3U);
  EXPECT_EQ(image.value().height, 1U);
  const std::vector<std::uint8_t> expected = {
      255, 0,   0,                 // opaque red stays red
      255, 255, 255,               // transparent becomes white
      127, 127, 127};              // 50 % black over white
  EXPECT_EQ(image.value().pixels, expected);
}

TEST(DecodeImageOnWhiteTest, RejectsEmptyInput) {
  const auto image = DecodeImageOnWhite("");
  ASSERT_FALSE(image.ok());
  EXPECT_EQ(image.error().code(), ErrorCode::kInvalidArgument);
}

TEST(DecodeImageOnWhiteTest, RejectsGarbage) {
  const auto image = DecodeImageOnWhite("this is not an image");
  ASSERT_FALSE(image.ok());
  EXPECT_EQ(image.error().code(), ErrorCode::kInvalidArgument);
}

TEST(DecodeImageOnWhiteTest, RejectsTruncatedPng) {
  const auto image = DecodeImageOnWhite(TinyPngBytes().substr(0, 40));
  EXPECT_FALSE(image.ok());
}

TEST(DecodeImageOnWhiteTest, RejectsOversizedImage) {
  std::string bytes = TinyPngBytes();
  constexpr std::uint32_t kTooWide = kMaxImageEdge + 1;
  bytes[kWidthOffset + 0] = static_cast<char>((kTooWide >> 24U) & 0xFFU);
  bytes[kWidthOffset + 1] = static_cast<char>((kTooWide >> 16U) & 0xFFU);
  bytes[kWidthOffset + 2] = static_cast<char>((kTooWide >> 8U) & 0xFFU);
  bytes[kWidthOffset + 3] = static_cast<char>(kTooWide & 0xFFU);
  const auto image = DecodeImageOnWhite(bytes);
  ASSERT_FALSE(image.ok());
  EXPECT_NE(image.error().message().find("exceeds the limit"),
            std::string::npos);
}

}  // namespace
}  // namespace unlimited_svg
