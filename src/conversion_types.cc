#include "conversion_types.h"

#include <cmath>
#include <sstream>
#include <string>

namespace unlimited_svg {
namespace {

std::string FormatNumber(float value) {
  std::ostringstream stream;
  stream << value;
  return stream.str();
}

}  // namespace

Result<Temperature> Temperature::Create(float value) {
  if (!std::isfinite(value) || value < 0.0F || value > kMax) {
    return Error(ErrorCode::kInvalidArgument,
                 "temperature must be between 0 and " + FormatNumber(kMax));
  }
  return Temperature(value);
}

double ConversionSummary::TokensPerSecond() const {
  const double seconds = generation_time.count();
  return seconds > 0.0 ? generated_tokens / seconds : 0.0;
}

}  // namespace unlimited_svg
