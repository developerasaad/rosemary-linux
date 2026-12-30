// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <string.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <string_view>

namespace veyrune::session {

// Bytes that must not stay in memory, such as a password. They live in one fixed
// buffer, which is wiped when it is no longer needed; moving wipes the source.
template <std::size_t Capacity>
class SecretBuffer {
 public:
  SecretBuffer() = default;
  SecretBuffer(const SecretBuffer&) = delete;
  SecretBuffer& operator=(const SecretBuffer&) = delete;
  SecretBuffer(SecretBuffer&& other) noexcept { take(other); }
  SecretBuffer& operator=(SecretBuffer&& other) noexcept {
    if (this != &other) {
      wipe();
      take(other);
    }
    return *this;
  }
  ~SecretBuffer() { wipe(); }

  // False, leaving the buffer as it was, when text does not fit.
  [[nodiscard]] bool append(std::string_view text) {
    if (text.size() > Capacity - size_) {
      return false;
    }
    std::copy(text.begin(), text.end(), data_.begin() + static_cast<std::ptrdiff_t>(size_));
    size_ += text.size();
    return true;
  }

  void wipe() {
    explicit_bzero(data_.data(), data_.size());
    size_ = 0;
  }

  // Followed by a null byte, for C interfaces.
  const char* data() const { return data_.data(); }
  std::size_t size() const { return size_; }
  bool empty() const { return size_ == 0; }
  std::string_view view() const { return {data_.data(), size_}; }

 private:
  void take(SecretBuffer& other) {
    data_ = other.data_;
    size_ = other.size_;
    other.wipe();
  }

  std::array<char, Capacity + 1> data_{};
  std::size_t size_ = 0;
};

// A password, as long as a text field holds.
using Secret = SecretBuffer<512>;

}  // namespace veyrune::session
