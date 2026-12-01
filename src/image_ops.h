// Basic operations on RgbImage: geometry, cropping and resampling.

#ifndef UNLIMITED_SVG_IMAGE_OPS_H_
#define UNLIMITED_SVG_IMAGE_OPS_H_

#include <cstdint>

#include "image_decoder.h"

namespace unlimited_svg {

struct PixelRect {
  std::uint32_t x = 0;
  std::uint32_t y = 0;
  std::uint32_t width = 0;
  std::uint32_t height = 0;
};

// Largest rectangle with the aspect ratio of `content_width`×`content_height`
// that fits into the frame, centred (like PIL's ImageOps.pad, which the model's
// preprocessing uses). Preconditions: all sizes > 0.
[[nodiscard]] PixelRect ContainCentered(std::uint32_t content_width,
                                        std::uint32_t content_height,
                                        std::uint32_t frame_width,
                                        std::uint32_t frame_height);

// Copies `area` out of `image`. Precondition: `area` lies inside the image.
[[nodiscard]] RgbImage CropImage(const RgbImage& image, const PixelRect& area);

// Resamples to the given size: box filter when shrinking (no aliasing),
// nearest neighbour when enlarging (keeps pixel art sharp, matching the web
// UI's pixel-art mode). Preconditions: all sizes > 0.
[[nodiscard]] RgbImage ResizeImage(const RgbImage& image, std::uint32_t width,
                                   std::uint32_t height);

}  // namespace unlimited_svg

#endif  // UNLIMITED_SVG_IMAGE_OPS_H_
