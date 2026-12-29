// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <optional>
#include <string>
#include <utility>
#include <variant>

#include "Foundation/Handle.h"

namespace veyrune::foundation {

// An expected failure: the component or operation that failed, and why.
struct Error {
  std::string source;
  std::string message;

  // "source: message", for the log line of the boundary that owns the failure.
  std::string describe() const { return source + ": " + message; }
};

// Takes over the GError of a failed GLib call.
inline Error toError(std::string source, GErrorPtr error) {
  return {std::move(source), error ? error->message : "unknown error"};
}

// The value of an operation, or the Error that prevented it.
template <typename T>
class [[nodiscard]] Result {
 public:
  Result(T value) : state_(std::in_place_index<0>, std::move(value)) {}
  Result(Error error) : state_(std::in_place_index<1>, std::move(error)) {}

  explicit operator bool() const { return state_.index() == 0; }

  // Reading the alternative that is not held is a programming error and throws.
  T& value() & { return std::get<0>(state_); }
  const T& value() const& { return std::get<0>(state_); }
  T&& value() && { return std::get<0>(std::move(state_)); }
  const Error& error() const { return std::get<1>(state_); }

 private:
  std::variant<T, Error> state_;
};

// The outcome of an operation that has no value.
template <>
class [[nodiscard]] Result<void> {
 public:
  Result() = default;
  Result(Error error) : error_(std::move(error)) {}

  explicit operator bool() const { return !error_; }
  const Error& error() const { return error_.value(); }

 private:
  std::optional<Error> error_;
};

}  // namespace veyrune::foundation
