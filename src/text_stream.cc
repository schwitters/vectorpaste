#include "text_stream.h"

#include <algorithm>
#include <cstdint>

namespace unlimited_svg {
namespace {

constexpr std::size_t kMaxUtf8SequenceLength = 4;
constexpr std::string_view kSvgEndTag = "</svg>";

// Number of bytes of the UTF-8 sequence that starts with `lead_byte`. Invalid
// lead bytes count as a complete single byte so they never block the stream.
std::size_t Utf8SequenceLength(std::uint8_t lead_byte) {
  if ((lead_byte & 0x80U) == 0x00U) return 1;
  if ((lead_byte & 0xE0U) == 0xC0U) return 2;
  if ((lead_byte & 0xF0U) == 0xE0U) return 3;
  if ((lead_byte & 0xF8U) == 0xF0U) return 4;
  return 1;
}

bool IsContinuationByte(std::uint8_t byte) { return (byte & 0xC0U) == 0x80U; }

}  // namespace

std::size_t Utf8CompletePrefixLength(std::string_view text) {
  const std::size_t size = text.size();
  for (std::size_t back = 1; back <= kMaxUtf8SequenceLength && back <= size;
       ++back) {
    const auto byte = static_cast<std::uint8_t>(text[size - back]);
    if (IsContinuationByte(byte)) {
      continue;
    }
    return back >= Utf8SequenceLength(byte) ? size : size - back;
  }
  return size;
}

bool SvgEndDetector::Append(std::string_view piece) {
  tail_.append(piece);
  const bool found = tail_.find(kSvgEndTag) != std::string::npos;
  if (tail_.size() > kTailSize) {
    tail_.erase(0, tail_.size() - kTailSize);
  }
  return found;
}

RepetitionDetector::RepetitionDetector(std::size_t min_repeated_bytes)
    : min_repeated_bytes_(min_repeated_bytes),
      window_size_(std::max(min_repeated_bytes, kMinRepeats * kMaxPeriod)) {}

std::optional<RepetitionLoop> RepetitionDetector::Append(
    std::string_view piece) {
  if (min_repeated_bytes_ == 0) return std::nullopt;
  tail_.append(piece);
  // Keep at most two windows; trimming in larger steps keeps it cheap.
  if (tail_.size() > 2 * window_size_) {
    tail_.erase(0, tail_.size() - window_size_);
  }
  bytes_since_check_ += piece.size();
  if (bytes_since_check_ < kCheckInterval) return std::nullopt;
  bytes_since_check_ = 0;
  return FindLoop();
}

std::optional<RepetitionLoop> RepetitionDetector::FindLoop() const {
  const std::size_t size = tail_.size();
  const std::size_t max_period = std::min(kMaxPeriod, size / kMinRepeats);
  for (std::size_t period = 1; period <= max_period; ++period) {
    const std::size_t required =
        std::max(min_repeated_bytes_, kMinRepeats * period);
    if (required > size) continue;
    // Length of the tail in which every byte equals the byte one period
    // earlier; the repeating region is that plus one period.
    std::size_t matching = 0;
    while (matching + period < required &&
           tail_[size - 1 - matching] == tail_[size - 1 - matching - period]) {
      ++matching;
    }
    if (matching + period >= required) {
      return RepetitionLoop{period, matching + period};
    }
  }
  return std::nullopt;
}

}  // namespace unlimited_svg
