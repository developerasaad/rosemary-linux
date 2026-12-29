// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <unistd.h>

#include <utility>

namespace veyrune::foundation {

// Unique ownership of a file descriptor. A negative value means none.
class UniqueFd {
 public:
  UniqueFd() = default;
  explicit UniqueFd(int fd) : fd_(fd) {}
  UniqueFd(UniqueFd&& other) noexcept : fd_(other.release()) {}
  UniqueFd& operator=(UniqueFd&& other) noexcept {
    reset(other.release());
    return *this;
  }
  ~UniqueFd() { reset(); }

  int get() const { return fd_; }
  explicit operator bool() const { return fd_ >= 0; }

  // Gives up ownership without closing.
  [[nodiscard]] int release() { return std::exchange(fd_, -1); }

  // Closes the descriptor held so far and takes ownership of fd.
  void reset(int fd = -1) {
    if (const int old = std::exchange(fd_, fd); old >= 0) {
      close(old);
    }
  }

 private:
  int fd_ = -1;
};

}  // namespace veyrune::foundation
