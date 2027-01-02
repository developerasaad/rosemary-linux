// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <chrono>
#include <deque>

#include "include/core/SkPoint.h"

namespace veyrune::graphics {

// The velocity of a finger over its last tenth of a second.
class VelocityTracker {
 public:
  void reset() { samples_.clear(); }

  // time is on the clock of TouchEvent::time.
  void add(std::chrono::milliseconds time, SkPoint position) {
    samples_.push_back({time, position});
    while (time - samples_.front().time > kWindow) {
      samples_.pop_front();
    }
  }

  // How far the finger moved within that time.
  SkPoint travel() const {
    return samples_.empty() ? SkPoint{0, 0} : samples_.back().position - samples_.front().position;
  }

  // Logical pixels a second.
  SkPoint velocity() const {
    if (samples_.size() < 2) {
      return {0, 0};
    }
    const Sample& first = samples_.front();
    const Sample& last = samples_.back();
    const auto milliseconds = (last.time - first.time).count();
    if (milliseconds <= 0) {
      return {0, 0};
    }
    const float perSecond = 1000.0F / static_cast<float>(milliseconds);
    return {(last.position.x() - first.position.x()) * perSecond,
            (last.position.y() - first.position.y()) * perSecond};
  }

 private:
  static constexpr std::chrono::milliseconds kWindow{100};
  struct Sample {
    std::chrono::milliseconds time;
    SkPoint position;
  };
  std::deque<Sample> samples_;
};

}  // namespace veyrune::graphics
