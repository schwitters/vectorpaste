#include "svg_rasterizer.h"

#include <cctype>
#include <string>
#include <utility>

#include <lunasvg.h>

namespace unlimited_svg {
namespace {

constexpr std::uint32_t kOpaqueWhiteRgba = 0xFFFFFFFFU;
constexpr std::uint32_t kMaxRenderEdge = 8192;
constexpr std::size_t kArgbBytes = 4;

bool StartsWithIgnoringCase(std::string_view text, std::string_view prefix) {
  if (text.size() < prefix.size()) return false;
  for (std::size_t i = 0; i < prefix.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(text[i])) != prefix[i]) {
      return false;
    }
  }
  return true;
}

}  // namespace

struct SvgDocument::Impl {
  std::unique_ptr<lunasvg::Document> document;
};

SvgStatistics CountSvgElements(std::string_view svg) {
  SvgStatistics statistics;
  statistics.bytes = svg.size();
  for (std::size_t i = 0; i + 1 < svg.size(); ++i) {
    if (svg[i] != '<' ||
        std::isalpha(static_cast<unsigned char>(svg[i + 1])) == 0) {
      continue;
    }
    ++statistics.elements;
    const std::string_view rest = svg.substr(i + 1);
    if (StartsWithIgnoringCase(rest, "path") && rest.size() > 4 &&
        (std::isspace(static_cast<unsigned char>(rest[4])) != 0 ||
         rest[4] == '/' || rest[4] == '>')) {
      ++statistics.paths;
    }
  }
  return statistics;
}

Result<SvgDocument> SvgDocument::Parse(std::string_view svg) {
  if (svg.empty()) {
    return Error(ErrorCode::kInvalidArgument, "SVG markup is empty");
  }
  if (svg.size() > kMaxSvgBytes) {
    return Error(ErrorCode::kInvalidArgument,
                 "SVG markup exceeds " + std::to_string(kMaxSvgBytes) +
                     " bytes");
  }
  auto impl = std::make_unique<Impl>();
  impl->document = lunasvg::Document::loadFromData(svg.data(), svg.size());
  if (!impl->document) {
    return Error(ErrorCode::kInvalidArgument, "SVG markup cannot be parsed");
  }
  if (!(impl->document->width() > 0.0F) || !(impl->document->height() > 0.0F)) {
    return Error(ErrorCode::kInvalidArgument,
                 "SVG has no usable size (width/height or viewBox)");
  }
  return SvgDocument(std::move(impl));
}

SvgDocument::SvgDocument(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
SvgDocument::SvgDocument(SvgDocument&&) noexcept = default;
SvgDocument& SvgDocument::operator=(SvgDocument&&) noexcept = default;
SvgDocument::~SvgDocument() = default;

float SvgDocument::width() const { return impl_->document->width(); }
float SvgDocument::height() const { return impl_->document->height(); }

Result<RgbImage> SvgDocument::RenderOnWhite(std::uint32_t width,
                                            std::uint32_t height) const {
  if (width == 0 || height == 0 || width > kMaxRenderEdge ||
      height > kMaxRenderEdge) {
    return Error(ErrorCode::kInvalidArgument, "invalid render size");
  }
  const lunasvg::Bitmap bitmap = impl_->document->renderToBitmap(
      static_cast<int>(width), static_cast<int>(height), kOpaqueWhiteRgba);
  if (bitmap.isNull() || bitmap.width() != static_cast<int>(width) ||
      bitmap.height() != static_cast<int>(height)) {
    return Error(ErrorCode::kInferenceError, "SVG rendering failed");
  }
  // ARGB32 premultiplied, little endian (B, G, R, A in memory). The background
  // is opaque, so the colour values are already plain.
  RgbImage image;
  image.width = width;
  image.height = height;
  image.pixels.resize(static_cast<std::size_t>(width) * height * 3);
  const auto stride = static_cast<std::size_t>(bitmap.stride());
  for (std::uint32_t y = 0; y < height; ++y) {
    const std::uint8_t* row = bitmap.data() + y * stride;
    for (std::uint32_t x = 0; x < width; ++x) {
      const std::uint8_t* source = row + x * kArgbBytes;
      std::uint8_t* target =
          &image.pixels[(static_cast<std::size_t>(y) * width + x) * 3];
      target[0] = source[2];
      target[1] = source[1];
      target[2] = source[0];
    }
  }
  return image;
}

}  // namespace unlimited_svg
