#include "image_ops.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace unlimited_svg {
namespace {

constexpr std::size_t kChannels = 3;

std::size_t PixelOffset(const RgbImage& image, std::uint32_t x,
                        std::uint32_t y) {
  return (static_cast<std::size_t>(y) * image.width + x) * kChannels;
}

RgbImage MakeImage(std::uint32_t width, std::uint32_t height) {
  RgbImage image;
  image.width = width;
  image.height = height;
  image.pixels.resize(static_cast<std::size_t>(width) * height * kChannels);
  return image;
}

// Source interval [begin, end) covered by destination index `index`.
std::uint32_t SourceBegin(std::uint32_t index, double scale) {
  return static_cast<std::uint32_t>(std::floor(index * scale));
}

}  // namespace

PixelRect ContainCentered(std::uint32_t content_width,
                          std::uint32_t content_height,
                          std::uint32_t frame_width,
                          std::uint32_t frame_height) {
  const double scale =
      std::min(static_cast<double>(frame_width) / content_width,
               static_cast<double>(frame_height) / content_height);
  PixelRect rect;
  rect.width = std::clamp<std::uint32_t>(
      static_cast<std::uint32_t>(std::lround(content_width * scale)), 1,
      frame_width);
  rect.height = std::clamp<std::uint32_t>(
      static_cast<std::uint32_t>(std::lround(content_height * scale)), 1,
      frame_height);
  rect.x = (frame_width - rect.width) / 2;
  rect.y = (frame_height - rect.height) / 2;
  return rect;
}

RgbImage CropImage(const RgbImage& image, const PixelRect& area) {
  RgbImage result = MakeImage(area.width, area.height);
  const std::size_t row_bytes = static_cast<std::size_t>(area.width) * kChannels;
  for (std::uint32_t y = 0; y < area.height; ++y) {
    const auto source = image.pixels.begin() +
                        static_cast<std::ptrdiff_t>(
                            PixelOffset(image, area.x, area.y + y));
    std::copy(source, source + static_cast<std::ptrdiff_t>(row_bytes),
              result.pixels.begin() + static_cast<std::ptrdiff_t>(
                                          PixelOffset(result, 0, y)));
  }
  return result;
}

RgbImage ResizeImage(const RgbImage& image, std::uint32_t width,
                     std::uint32_t height) {
  RgbImage result = MakeImage(width, height);
  const double scale_x = static_cast<double>(image.width) / width;
  const double scale_y = static_cast<double>(image.height) / height;
  for (std::uint32_t y = 0; y < height; ++y) {
    const std::uint32_t y0 = std::min(SourceBegin(y, scale_y), image.height - 1);
    const std::uint32_t y1 =
        std::clamp(SourceBegin(y + 1, scale_y), y0 + 1, image.height);
    for (std::uint32_t x = 0; x < width; ++x) {
      const std::uint32_t x0 =
          std::min(SourceBegin(x, scale_x), image.width - 1);
      const std::uint32_t x1 =
          std::clamp(SourceBegin(x + 1, scale_x), x0 + 1, image.width);
      // Box average over the covered source pixels; when enlarging this is
      // exactly one pixel, i.e. nearest neighbour.
      std::array<std::uint32_t, kChannels> sum = {0, 0, 0};
      for (std::uint32_t sy = y0; sy < y1; ++sy) {
        for (std::uint32_t sx = x0; sx < x1; ++sx) {
          const std::size_t offset = PixelOffset(image, sx, sy);
          for (std::size_t c = 0; c < kChannels; ++c) {
            sum[c] += image.pixels[offset + c];
          }
        }
      }
      const std::uint32_t count = (y1 - y0) * (x1 - x0);
      const std::size_t target = PixelOffset(result, x, y);
      for (std::size_t c = 0; c < kChannels; ++c) {
        result.pixels[target + c] =
            static_cast<std::uint8_t>((sum[c] + count / 2) / count);
      }
    }
  }
  return result;
}

}  // namespace unlimited_svg
