// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "include/core/SkPoint.h"
#include "include/core/SkRect.h"

namespace veyrune::graphics {

enum class TouchPhase { Down, Motion, Up, Cancel };

// The id of the touch point that a mouse drives, apart from any finger's.
inline constexpr int kPointerId = -1;

struct TouchEvent {
  TouchPhase phase = TouchPhase::Down;
  int id = 0;
  SkPoint position = {0, 0};  // logical coordinates of the surface
  // The compositor's clock, for velocities; only differences have a meaning.
  std::chrono::milliseconds time{0};
};

struct KeyEvent {
  std::uint32_t keysym = 0;
  std::string text = {};  // UTF-8 that the key types, empty for other keys
  bool pressed = false;
  bool control = false;
  bool shift = false;
  bool repeated = false;  // the key is held down
  bool alt = false;
  bool logo = false;  // Super
};

// What a focused text field tells the input method through text-input-v3.
struct TextInputState {
  // The text around the cursor, with byte offsets into it. Left empty for a
  // password, which the input method does not need to see.
  std::string surrounding = {};
  int cursor = 0;
  int anchor = 0;
  bool password = false;
  SkIRect cursorRect = SkIRect::MakeEmpty();  // logical coordinates of the surface

  bool operator==(const TextInputState&) const = default;
};

// A change that the input method made, to be applied in the order of the members.
// The preedit replaces the previous one and is not yet part of the text.
struct TextInputEvent {
  std::uint32_t deleteBefore = 0;  // bytes before the cursor
  std::uint32_t deleteAfter = 0;   // bytes after it
  std::string commit = {};
  std::string preedit = {};
};

// Collects the events of one text-input-v3 update until its done event.
class TextInputUpdate {
 public:
  void deleteSurrounding(std::uint32_t before, std::uint32_t after) {
    pending_.deleteBefore = before;
    pending_.deleteAfter = after;
  }
  void commit(std::string_view text) { pending_.commit = text; }
  void preedit(std::string_view text) { pending_.preedit = text; }
  // The update, leaving nothing pending.
  TextInputEvent take() { return std::exchange(pending_, {}); }

 private:
  TextInputEvent pending_;
};

// Which surface each active touch point belongs to: the one it started on, until
// it is lifted, cancelled or the surface is destroyed.
template <typename Target>
class TouchTracker {
 public:
  struct Point {
    Target* target = nullptr;
    int id = 0;
    SkPoint position = {0, 0};
  };

  void down(int id, Target* target, SkPoint position) {
    std::erase_if(points_, [id](const Point& point) { return point.id == id; });
    points_.push_back({target, id, position});
  }
  // The point at its new position; nullopt for a point that is not tracked.
  std::optional<Point> move(int id, SkPoint position) {
    const auto found = find(id);
    if (found == points_.end()) {
      return std::nullopt;
    }
    found->position = position;
    return *found;
  }
  // Removes the point, returning its last state.
  std::optional<Point> lift(int id) {
    const auto found = find(id);
    if (found == points_.end()) {
      return std::nullopt;
    }
    const Point point = *found;
    points_.erase(found);
    return point;
  }
  // Removes any one point, to cancel them all one by one.
  std::optional<Point> takeAny() {
    if (points_.empty()) {
      return std::nullopt;
    }
    const Point point = points_.back();
    points_.pop_back();
    return point;
  }
  void forget(const Target* target) {
    std::erase_if(points_, [target](const Point& point) { return point.target == target; });
  }

 private:
  typename std::vector<Point>::iterator find(int id) {
    return std::find_if(points_.begin(), points_.end(),
                        [id](const Point& point) { return point.id == id; });
  }

  std::vector<Point> points_;
};

}  // namespace veyrune::graphics
