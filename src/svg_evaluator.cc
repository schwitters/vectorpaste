#include "svg_evaluator.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <utility>
#include <vector>

namespace vectorpaste {
namespace {

constexpr std::string_view kSvgStart = "<svg";
constexpr std::string_view kSvgEnd = "</svg>";

// Size of the comparison grid with the aspect ratio of the SVG.
std::pair<std::uint32_t, std::uint32_t> GridSize(const SvgDocument& document) {
  const double scale = kEvaluationLongEdge /
                       std::max<double>(document.width(), document.height());
  const auto width = static_cast<std::uint32_t>(
      std::max(1L, std::lround(document.width() * scale)));
  const auto height = static_cast<std::uint32_t>(
      std::max(1L, std::lround(document.height() * scale)));
  return {width, height};
}

PixelRect ScaleRect(const PixelRect& rect, double scale_x, double scale_y) {
  const auto scale = [](std::uint32_t value, double factor) {
    return static_cast<std::uint32_t>(std::lround(value * factor));
  };
  return PixelRect{scale(rect.x, scale_x), scale(rect.y, scale_y),
                   std::max(1U, scale(rect.width, scale_x)),
                   std::max(1U, scale(rect.height, scale_y))};
}

}  // namespace

std::optional<std::string_view> ExtractSvgMarkup(std::string_view text) {
  const std::size_t begin = text.find(kSvgStart);
  const std::size_t end = text.rfind(kSvgEnd);
  if (begin == std::string_view::npos || end == std::string_view::npos ||
      end < begin) {
    return std::nullopt;
  }
  return text.substr(begin, end + kSvgEnd.size() - begin);
}

std::optional<std::string> CompleteSvgMarkup(std::string_view text) {
  if (const auto complete = ExtractSvgMarkup(text); complete.has_value()) {
    return std::string(*complete);
  }
  const std::size_t begin = text.find(kSvgStart);
  if (begin == std::string_view::npos) return std::nullopt;
  const std::size_t last_tag_end = text.rfind('>');
  if (last_tag_end == std::string_view::npos || last_tag_end < begin) {
    return std::nullopt;
  }
  std::string markup(text.substr(begin, last_tag_end + 1 - begin));

  // Track open elements: <name ...> opens, </name> closes, <name .../>,
  // comments, declarations and processing instructions do neither.
  std::vector<std::string> open_elements;
  std::size_t position = 0;
  while ((position = markup.find('<', position)) != std::string::npos) {
    const std::size_t end = markup.find('>', position);
    if (end == std::string::npos) break;
    const std::string_view tag(markup.data() + position, end - position + 1);
    position = end + 1;
    if (tag.size() < 3 || tag[1] == '!' || tag[1] == '?') continue;
    if (tag[1] == '/') {
      if (!open_elements.empty()) open_elements.pop_back();
      continue;
    }
    if (tag[tag.size() - 2] == '/') continue;
    std::size_t name_end = 1;
    while (name_end < tag.size() &&
           (std::isalnum(static_cast<unsigned char>(tag[name_end])) != 0 ||
            tag[name_end] == ':' || tag[name_end] == '-' ||
            tag[name_end] == '_' || tag[name_end] == '.')) {
      ++name_end;
    }
    if (name_end > 1) open_elements.emplace_back(tag.substr(1, name_end - 1));
  }
  for (auto it = open_elements.rbegin(); it != open_elements.rend(); ++it) {
    markup += "</" + *it + ">";
  }
  return markup;
}

Result<SvgEvaluation> EvaluateSvg(const RgbImage& input,
                                  std::string_view svg,
                                  const CompareOptions& options) {
  const auto start_time = std::chrono::steady_clock::now();
  if (input.width == 0 || input.height == 0) {
    return Error(ErrorCode::kInvalidArgument, "input image is empty");
  }
  auto document = SvgDocument::Parse(svg);
  if (!document.ok()) return document.error();

  const auto [grid_width, grid_height] = GridSize(document.value());
  auto rendered = document.value().RenderOnWhite(grid_width, grid_height);
  if (!rendered.ok()) return rendered.error();

  const PixelRect input_area =
      ContainCentered(input.width, input.height, grid_width, grid_height);
  const RgbImage candidate = CropImage(rendered.value(), input_area);
  const RgbImage reference =
      ResizeImage(input, input_area.width, input_area.height);

  auto metrics = CompareImages(reference, candidate, options);
  if (!metrics.ok()) return metrics.error();

  SvgEvaluation evaluation;
  evaluation.metrics = std::move(metrics).value();
  evaluation.svg = CountSvgElements(svg);
  evaluation.grid_width = input_area.width;
  evaluation.grid_height = input_area.height;
  if (evaluation.metrics.worst_tile.has_value()) {
    const double scale_x = static_cast<double>(input.width) / input_area.width;
    const double scale_y =
        static_cast<double>(input.height) / input_area.height;
    evaluation.worst_tile_in_input = TileFinding{
        ScaleRect(evaluation.metrics.worst_tile->area, scale_x, scale_y),
        evaluation.metrics.worst_tile->error};
  }
  evaluation.duration = std::chrono::steady_clock::now() - start_time;
  return evaluation;
}

}  // namespace vectorpaste
