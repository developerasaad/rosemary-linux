// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>
#include <memory>
#include <utility>

#include "Interface/Toolkit/Animation/Animator.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::toolkit {

// Something that comes and goes over the screen, such as a panel or a banner:
// it moves in from an offset while it fades, and leaves the same way. It is
// invisible, and takes no touches, while hidden.
class Transient final : public View {
 public:
  explicit Transient(SkPoint from) : from_(from) { setVisible(false); }

  // Replaces the content.
  View& set(std::unique_ptr<View> content);
  View* content() const { return children().empty() ? nullptr : children().front().get(); }

  // Shown, or on the way to being shown.
  bool shown() const { return shown_; }
  void show(bool animated = true);
  void hide(bool animated = true);
  // Called once it has left the screen.
  void setOnHidden(std::function<void()> callback) { hidden_ = std::move(callback); }

  bool onFrame(Time now) override;

 private:
  void apply();
  void finishHiding();

  SkPoint from_;
  Animator progress_{0, 0.002F};
  bool shown_ = false;
  std::function<void()> hidden_;
};

}  // namespace veyrune::toolkit
