// Rendering of SVG markup to raster images (lunasvg).

#ifndef UNLIMITED_SVG_SVG_RASTERIZER_H_
#define UNLIMITED_SVG_SVG_RASTERIZER_H_

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>

#include "image_decoder.h"
#include "status.h"

namespace unlimited_svg {

// Upper bound for evaluated SVG markup.
inline constexpr std::size_t kMaxSvgBytes = 8U * 1024U * 1024U;

struct SvgStatistics {
  std::size_t bytes = 0;
  std::uint32_t elements = 0;  // start tags
  std::uint32_t paths = 0;     // <path> elements
};

// Counts elements of SVG markup without parsing it fully.
[[nodiscard]] SvgStatistics CountSvgElements(std::string_view svg);

// A parsed SVG document. Only external content is never loaded: lunasvg
// resolves images from data: URLs only.
class SvgDocument {
 public:
  [[nodiscard]] static Result<SvgDocument> Parse(std::string_view svg);

  SvgDocument(SvgDocument&&) noexcept;
  SvgDocument& operator=(SvgDocument&&) noexcept;
  ~SvgDocument();

  // Intrinsic size (width/height attributes, else the viewBox).
  [[nodiscard]] float width() const;
  [[nodiscard]] float height() const;

  // Renders the whole document scaled to width×height on a white background.
  [[nodiscard]] Result<RgbImage> RenderOnWhite(std::uint32_t width,
                                               std::uint32_t height) const;

 private:
  struct Impl;
  explicit SvgDocument(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;
};

}  // namespace unlimited_svg

#endif  // UNLIMITED_SVG_SVG_RASTERIZER_H_
