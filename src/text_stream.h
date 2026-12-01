// Helpers for streaming generated SVG text.

#ifndef UNLIMITED_SVG_TEXT_STREAM_H_
#define UNLIMITED_SVG_TEXT_STREAM_H_

#include <cstddef>
#include <optional>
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

struct RepetitionLoop {
  std::size_t period = 0;          // length of the repeated unit in bytes
  std::size_t repeated_bytes = 0;  // length of the repeating tail
};

// Detects a degenerate generation loop: the end of the text consists of one
// unit (1..kMaxPeriod bytes) repeated at least kMinRepeats times over at least
// `min_repeated_bytes` bytes, e.g. "0 0 0 0 ...". Legitimate SVG rarely
// repeats identical bytes for long, because coordinates change.
class RepetitionDetector {
 public:
  static constexpr std::size_t kMaxPeriod = 1024;
  static constexpr std::size_t kMinRepeats = 4;

  // `min_repeated_bytes` = 0 disables the detection.
  explicit RepetitionDetector(std::size_t min_repeated_bytes);

  // Appends generated text; returns the loop once one is detected.
  [[nodiscard]] std::optional<RepetitionLoop> Append(std::string_view piece);

 private:
  // Checking after every byte is unnecessary; a loop only grows.
  static constexpr std::size_t kCheckInterval = 16;

  [[nodiscard]] std::optional<RepetitionLoop> FindLoop() const;

  std::size_t min_repeated_bytes_;
  std::size_t window_size_;
  std::size_t bytes_since_check_ = 0;
  std::string tail_;
};

}  // namespace unlimited_svg

#endif  // UNLIMITED_SVG_TEXT_STREAM_H_
