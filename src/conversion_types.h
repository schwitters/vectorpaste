// Value types shared by the inference engine and the HTTP API.

#ifndef UNLIMITED_SVG_CONVERSION_TYPES_H_
#define UNLIMITED_SVG_CONVERSION_TYPES_H_

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string_view>

#include "status.h"

namespace unlimited_svg {

// Sampling temperature; 0 means greedy (deterministic) decoding.
class Temperature {
 public:
  static constexpr float kMax = 2.0F;

  [[nodiscard]] static Result<Temperature> Create(float value);
  [[nodiscard]] static Temperature Greedy() { return Temperature(0.0F); }
  [[nodiscard]] float value() const { return value_; }
  [[nodiscard]] bool is_greedy() const { return value_ <= 0.0F; }

 private:
  explicit Temperature(float value) : value_(value) {}
  float value_;
};

enum class ConversionOutcome {
  kComplete,    // the model closed the SVG or emitted end-of-generation
  kTokenLimit,  // stopped at max_tokens or at the context size
  kAborted,     // the piece sink asked to stop (client went away)
  kRepetitionLoop,  // stopped because the model repeated itself endlessly
};

struct ConversionSummary {
  ConversionOutcome outcome = ConversionOutcome::kComplete;
  std::uint32_t prompt_tokens = 0;
  std::uint32_t generated_tokens = 0;
  std::size_t loop_period = 0;  // bytes, set for kRepetitionLoop
  std::chrono::duration<double> prompt_time{0};
  std::chrono::duration<double> generation_time{0};

  [[nodiscard]] double TokensPerSecond() const;
};

// Receives generated text, always on complete UTF-8 characters.
// Returning false aborts the conversion.
using PieceSink = std::function<bool(std::string_view piece)>;

}  // namespace unlimited_svg

#endif  // UNLIMITED_SVG_CONVERSION_TYPES_H_
