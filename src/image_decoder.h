// Decoding of uploaded raster images.

#ifndef VECTORPASTE_IMAGE_DECODER_H_
#define VECTORPASTE_IMAGE_DECODER_H_

#include <cstdint>
#include <string_view>
#include <vector>

#include "status.h"

namespace vectorpaste {

// 8-bit RGB image, rows top to bottom, 3 bytes per pixel, no padding.
struct RgbImage {
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  std::vector<std::uint8_t> pixels;
};

// Largest accepted edge length; protects against decompression bombs.
inline constexpr std::uint32_t kMaxImageEdge = 16384;

// Decodes PNG, JPEG, GIF (first frame), BMP, TGA, PSD, HDR, PIC or PNM bytes
// and composites any alpha channel onto white, as the model's reference
// pipeline does, so transparent areas do not turn black.
[[nodiscard]] Result<RgbImage> DecodeImageOnWhite(std::string_view bytes);

}  // namespace vectorpaste

#endif  // VECTORPASTE_IMAGE_DECODER_H_
