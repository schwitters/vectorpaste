#include "text_stream.h"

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

}  // namespace unlimited_svg
