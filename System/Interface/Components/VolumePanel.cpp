// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/VolumePanel.h"

#include <cmath>
#include <string>
#include <utility>

#include "Interface/Components/Indicators.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/Panel.h"
#include "Interface/Components/Slider.h"
#include "Interface/Toolkit/Layout/Layouts.h"

namespace veyrune::interface {

VolumePanel::VolumePanel(Context& context)
    : toolkit::Panel(toolkit::ColorRole::Surface, 24.0F, toolkit::Insets::all(12)),
      context_(context) {
  auto& column = emplace<toolkit::Linear>(toolkit::Axis::Vertical, 8.0F);
  title_ = &column.emplace<toolkit::Label>("Volume", toolkit::TextRole::Label);
  slider_ = &column.emplace<toolkit::Slider>("Volume");
  slider_->setOnChange([this](float value) {
    context_.audio.setVolume(static_cast<double>(value), context_.report("Volume"));
  });
  subscription_ = context_.audio.changed().connect([this] { refresh(); });
}

void VolumePanel::refresh() {
  const auto& volume = context_.audio.state();
  if (!volume) {
    title_->setText("No sound output");
    return;
  }
  slider_->setValue(static_cast<float>(volume->level));
  title_->setText(volume->muted
                      ? std::string("Muted")
                      : "Volume " + std::to_string(std::lround(volume->level * 100)) + "%");
  context_.images.symbol(icon_, "status/volume", volumeState(volume), 24,
                         appearance().color(toolkit::ColorRole::TextPrimary),
                         [this](sk_sp<SkImage> image) { slider_->setIcon(std::move(image)); });
}

bool VolumePanel::intercept(const toolkit::TouchEvent&) {
  if (used_) {
    used_();
  }
  return false;
}

}  // namespace veyrune::interface
