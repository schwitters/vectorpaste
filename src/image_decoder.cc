#include "image_decoder.h"

#include <climits>
#include <cstddef>
#include <memory>
#include <string>

// stb_image is compiled into this translation unit only (static linkage), so
// it cannot clash with the copy inside libmtmd.
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include <stb/stb_image.h>

namespace unlimited_svg {
namespace {

constexpr int kRgbaChannels = 4;
constexpr int kRgbChannels = 3;
constexpr unsigned kOpaque = 255U;

struct StbImageDeleter {
  void operator()(stbi_uc* pixels) const { stbi_image_free(pixels); }
};
using StbImagePtr = std::unique_ptr<stbi_uc, StbImageDeleter>;

// Blends one 8-bit channel over white with rounding.
std::uint8_t BlendOnWhite(unsigned channel, unsigned alpha) {
  return static_cast<std::uint8_t>(
      (channel * alpha + kOpaque * (kOpaque - alpha) + kOpaque / 2) / kOpaque);
}

}  // namespace

Result<RgbImage> DecodeImageOnWhite(std::string_view bytes) {
  if (bytes.empty()) {
    return Error(ErrorCode::kInvalidArgument, "image data is empty");
  }
  if (bytes.size() > static_cast<std::size_t>(INT_MAX)) {
    return Error(ErrorCode::kInvalidArgument, "image data is too large");
  }

  int width = 0;
  int height = 0;
  int channels_in_file = 0;
  const auto* data = reinterpret_cast<const stbi_uc*>(bytes.data());
  const auto size = static_cast<int>(bytes.size());
  if (stbi_info_from_memory(data, size, &width, &height, &channels_in_file) ==
      0) {
    return Error(ErrorCode::kInvalidArgument,
                 std::string("unsupported or corrupt image: ") +
                     stbi_failure_reason());
  }
  if (width <= 0 || height <= 0 ||
      width > static_cast<int>(kMaxImageEdge) ||
      height > static_cast<int>(kMaxImageEdge)) {
    return Error(ErrorCode::kInvalidArgument,
                 "image size " + std::to_string(width) + "x" +
                     std::to_string(height) + " exceeds the limit of " +
                     std::to_string(kMaxImageEdge) + " pixels per edge");
  }

  StbImagePtr rgba(stbi_load_from_memory(data, size, &width, &height,
                                         &channels_in_file, kRgbaChannels));
  if (!rgba) {
    return Error(ErrorCode::kInvalidArgument,
                 std::string("could not decode image: ") +
                     stbi_failure_reason());
  }

  RgbImage image;
  image.width = static_cast<std::uint32_t>(width);
  image.height = static_cast<std::uint32_t>(height);
  const std::size_t pixel_count =
      static_cast<std::size_t>(image.width) * image.height;
  image.pixels.resize(pixel_count * kRgbChannels);
  for (std::size_t i = 0; i < pixel_count; ++i) {
    const stbi_uc* source = rgba.get() + i * kRgbaChannels;
    const unsigned alpha = source[kRgbChannels];
    for (std::size_t c = 0; c < kRgbChannels; ++c) {
      image.pixels[i * kRgbChannels + c] = BlendOnWhite(source[c], alpha);
    }
  }
  return image;
}

}  // namespace unlimited_svg
