// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// What passes between an operation's worker thread and the scheduler: requests
// to stop, and how far the work has come.

#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <utility>

namespace veyrune::services {

// Set by the scheduler, read by the worker between steps.
struct TransferControl {
  std::atomic<bool> pause{false};
  std::atomic<bool> cancel{false};
  bool stopRequested() const { return pause.load() || cancel.load(); }
};

// Written by the worker, read by the scheduler at any time.
class TransferProgress {
 public:
  std::atomic<std::uint64_t> bytesDone{0};
  std::atomic<std::uint64_t> bytesTotal{0};
  std::atomic<std::uint64_t> itemsDone{0};
  std::atomic<std::uint64_t> itemsTotal{0};
  std::atomic<bool> preparing{false};
  std::atomic<bool> cleaning{false};

  void setCurrent(std::string name) {
    const std::lock_guard lock(mutex_);
    current_ = std::move(name);
  }
  std::string current() const {
    const std::lock_guard lock(mutex_);
    return current_;
  }

 private:
  mutable std::mutex mutex_;
  std::string current_;
};

}  // namespace veyrune::services
