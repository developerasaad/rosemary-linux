// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once
#include <functional>
#include <memory>
#include <optional>
#include <utility>

#include "Foundation/MainLoop.h"
#include "Interface/Toolkit/View.h"
#include "include/core/SkPoint.h"

namespace veyrune::toolkit {

// The empty space of its content: a long press there, or a right click, asks for
// what the place offers. Items handle their own, so the owner says where there is
// none; a finger that moves, or that a descendant takes for a drag, asks for
// nothing.
class ContextArea final : public View {
 public:
  // Both take points in surface coordinates.
  using Request = std::function<void(SkPoint)>;
  using Empty = std::function<bool(SkPoint)>;

  explicit ContextArea(Request request, Empty empty = {})
      : request_(std::move(request)), empty_(std::move(empty)) {}

  template <typename T>
  T& setContent(std::unique_ptr<T> content) {
    clearChildren();
    return add(std::move(content));
  }

  bool intercept(const TouchEvent& event) override;
  EventResult handle(const TouchEvent& event) override;
  bool contextRequested(SkPoint point) override;

 private:
  void track(const TouchEvent& event);
  bool emptyAt(SkPoint surface) const { return !empty_ || empty_(surface); }

  Request request_;
  Empty empty_;
  std::optional<int> finger_;
  SkPoint start_ = {0, 0};  // in this view
  foundation::Source timer_;
};

}  // namespace veyrune::toolkit
