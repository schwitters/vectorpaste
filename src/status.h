// Explicit error handling without exceptions: Error, Status and Result<T>.

#ifndef UNLIMITED_SVG_STATUS_H_
#define UNLIMITED_SVG_STATUS_H_

#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace unlimited_svg {

enum class ErrorCode {
  kInvalidArgument,  // bad configuration, request or input data
  kNotFound,         // missing file
  kIoError,          // file or network operation failed
  kModelError,       // model or projector could not be loaded
  kInferenceError,   // tokenisation, encoding or decoding failed
};

[[nodiscard]] constexpr std::string_view ErrorCodeName(ErrorCode code) {
  switch (code) {
    case ErrorCode::kInvalidArgument:
      return "invalid argument";
    case ErrorCode::kNotFound:
      return "not found";
    case ErrorCode::kIoError:
      return "I/O error";
    case ErrorCode::kModelError:
      return "model error";
    case ErrorCode::kInferenceError:
      return "inference error";
  }
  return "unknown error";
}

class Error {
 public:
  Error(ErrorCode code, std::string message)
      : code_(code), message_(std::move(message)) {}

  [[nodiscard]] ErrorCode code() const { return code_; }
  [[nodiscard]] const std::string& message() const { return message_; }

 private:
  ErrorCode code_;
  std::string message_;
};

// Outcome of an operation that produces no value.
class [[nodiscard]] Status {
 public:
  static Status Ok() { return Status(); }
  Status(Error error) : error_(std::move(error)) {}  // NOLINT: implicit by design

  [[nodiscard]] bool ok() const {
    return std::holds_alternative<std::monostate>(error_);
  }
  // Precondition: !ok().
  [[nodiscard]] const Error& error() const { return std::get<Error>(error_); }

 private:
  Status() = default;

  std::variant<std::monostate, Error> error_;
};

// Either a value of type T or an Error.
template <typename T>
class [[nodiscard]] Result {
 public:
  Result(T value) : data_(std::move(value)) {}      // NOLINT: implicit by design
  Result(Error error) : data_(std::move(error)) {}  // NOLINT: implicit by design

  [[nodiscard]] bool ok() const { return std::holds_alternative<T>(data_); }

  // Preconditions: ok() for value(), !ok() for error().
  [[nodiscard]] const T& value() const& { return std::get<T>(data_); }
  [[nodiscard]] T& value() & { return std::get<T>(data_); }
  [[nodiscard]] T&& value() && { return std::get<T>(std::move(data_)); }
  [[nodiscard]] const Error& error() const { return std::get<Error>(data_); }

 private:
  std::variant<T, Error> data_;
};

}  // namespace unlimited_svg

#endif  // UNLIMITED_SVG_STATUS_H_
