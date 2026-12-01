// Helpers for streaming generated SVG text.

#ifndef UNLIMITED_SVG_TEXT_STREAM_H_
#define UNLIMITED_SVG_TEXT_STREAM_H_

#include <cstddef>
#include <string>
#include <string_view>

namespace unlimited_svg {

// Length of the longest prefix of `text` that does not end inside a UTF-8
// multi-byte sequence. Tokens may split a character, so only this prefix may
// be sent to a client.
[[nodiscard]] std::size_t Utf8CompletePrefixLength(std::string_view text);

// Detects the closing "</svg>" tag across token boundaries.
class SvgEndDetector {
 public:
  // Appends a piece of generated text; returns true once "</svg>" was seen.
  [[nodiscard]] bool Append(std::string_view piece);

 private:
  // Only the last few bytes are kept; enough to find a tag split over pieces.
  static constexpr std::size_t kTailSize = 64;
  std::string tail_;
};

}  // namespace unlimited_svg

#endif  // UNLIMITED_SVG_TEXT_STREAM_H_
