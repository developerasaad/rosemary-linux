// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>

#include "Interface/Components/Context.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/Panel.h"
#include "Interface/Components/Slider.h"

namespace veyrune::screens {

// The volume, shown for a moment as the volume keys change it.
class VolumePanel final : public ui::Panel {
 public:
  explicit VolumePanel(Context& context);

  // Called on each touch, so that the panel stays while it is used.
  void setOnUse(std::function<void()> callback) { used_ = std::move(callback); }
  void refresh();

  bool intercept(const ui::TouchEvent& event) override;

 private:
  Context& context_;
  ui::Slider* slider_ = nullptr;
  ui::Label* title_ = nullptr;
  ImageSlot icon_;
  std::function<void()> used_;
  services::Subscription subscription_;
};

}  // namespace veyrune::screens
