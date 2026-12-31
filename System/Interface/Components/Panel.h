// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>
#include <optional>
#include <utility>

#include "Interface/Toolkit/Input.h"
#include "Interface/Toolkit/Layout/Layouts.h"

class SkCanvas;

namespace veyrune::toolkit {

// A background with rounded corners, holding its children. An opaque panel takes
// the touches on it, so that they do not reach what it covers.
class Panel : public Overlay {
 public:
  explicit Panel(std::optional<ColorRole> background, float radius = 0, Insets padding = {})
      : Overlay(padding), background_(background), radius_(radius) {}

  // A tap on the panel itself, as for a scrim that closes what is above it.
  void setOnTap(std::function<void()> callback) { tapped_ = std::move(callback); }

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  EventResult handle(const TouchEvent& event) override;

 private:
  std::optional<ColorRole> background_;
  float radius_;
  TapRecognizer tap_;
  std::function<void()> tapped_;
};

}  // namespace veyrune::toolkit
