// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>
#include <string>
#include <utility>

#include "Interface/Components/Pressable.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "include/core/SkImage.h"
#include "include/core/SkRefCnt.h"

class SkCanvas;

namespace veyrune::toolkit {

// A quick setting that is on or off. A tap asks for the other state; the owner
// shows the state that results with setChecked.
class ToggleTile : public Pressable {
 public:
  explicit ToggleTile(std::string title) : title_(std::move(title)) {}

  bool checked() const { return checked_; }
  void setChecked(bool checked);
  void setSubtitle(std::string subtitle);
  void setIcon(sk_sp<SkImage> icon);
  void setOnToggle(std::function<void(bool)> callback) { toggled_ = std::move(callback); }
  // With details, the end of the tile opens them instead of toggling.
  void setOnDetails(std::function<void()> callback) { details_ = std::move(callback); }
  EventResult handle(const TouchEvent& event) override;

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  Semantics semantics() const override;

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;
  void click() override;

 private:
  std::string title_;
  std::string subtitle_;
  bool checked_ = false;
  sk_sp<SkImage> icon_;
  std::function<void(bool)> toggled_;
  std::function<void()> details_;
  float touchedAt_ = 0;
  mutable TextBlock titleBlock_;
  mutable TextBlock subtitleBlock_;
};

}  // namespace veyrune::toolkit
