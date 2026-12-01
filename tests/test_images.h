// Helpers to build synthetic RGB test images.

#ifndef UNLIMITED_SVG_TESTS_TEST_IMAGES_H_
#define UNLIMITED_SVG_TESTS_TEST_IMAGES_H_

#include <array>
#include <cstddef>
#include <cstdint>

#include "image_decoder.h"
#include "image_ops.h"

namespace unlimited_svg::testing {

using Rgb = std::array<std::uint8_t, 3>;
inline constexpr Rgb kWhite = {255, 255, 255};
inline constexpr Rgb kBlack = {0, 0, 0};
inline constexpr Rgb kRed = {220, 30, 40};

inline RgbImage SolidImage(std::uint32_t width, std::uint32_t height,
                           Rgb color) {
  RgbImage image;
  image.width = width;
  image.height = height;
  image.pixels.resize(static_cast<std::size_t>(width) * height * 3);
  for (std::size_t i = 0; i < image.pixels.size(); i += 3) {
    image.pixels[i] = color[0];
    image.pixels[i + 1] = color[1];
    image.pixels[i + 2] = color[2];
  }
  return image;
}

inline void FillRect(RgbImage& image, const PixelRect& rect, Rgb color) {
  for (std::uint32_t y = rect.y; y < rect.y + rect.height; ++y) {
    for (std::uint32_t x = rect.x; x < rect.x + rect.width; ++x) {
      std::uint8_t* pixel =
          &image.pixels[(static_cast<std::size_t>(y) * image.width + x) * 3];
      pixel[0] = color[0];
      pixel[1] = color[1];
      pixel[2] = color[2];
    }
  }
}

inline Rgb PixelAt(const RgbImage& image, std::uint32_t x, std::uint32_t y) {
  const std::uint8_t* pixel =
      &image.pixels[(static_cast<std::size_t>(y) * image.width + x) * 3];
  return {pixel[0], pixel[1], pixel[2]};
}

}  // namespace unlimited_svg::testing

#endif  // UNLIMITED_SVG_TESTS_TEST_IMAGES_H_
