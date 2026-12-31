// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/PowerMenu.h"

#include <algorithm>
#include <utility>

#include "Interface/Components/Button.h"
#include "Interface/Components/Panel.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"

namespace veyrune::screens {

PowerMenu::PowerMenu(Available available, std::function<void(Action)> chosen,
                     std::function<void()> close)
    : close_(std::move(close)) {
  card_ = &emplace<ui::Panel>(ui::ColorRole::Surface, 28.0F, ui::Insets::all(16));
  auto& column = card_->emplace<ui::Linear>(ui::Axis::Vertical, 8.0F);
  const auto add = [&column, &chosen](bool wanted, const char* title, Action action) {
    if (!wanted) {
      return;
    }
    auto& button = column.emplace<ui::Button>(title, ui::ButtonStyle::Tonal);
    button.setOnClick([chosen, action] {
      const auto call = chosen;
      call(action);
    });
  };
  add(available.lock, "Lock", Action::Lock);
  add(available.suspend, "Sleep", Action::Suspend);
  add(available.restart, "Restart", Action::Restart);
  add(available.powerOff, "Power off", Action::PowerOff);
  add(available.logOut, "Log out", Action::LogOut);
}

void PowerMenu::paint(SkCanvas& canvas, const ui::Appearance& appearance) const {
  SkPaint paint;
  paint.setColor(appearance.color(ui::ColorRole::Scrim));
  canvas.drawRect(localBounds(), paint);
}

ui::EventResult PowerMenu::handle(const ui::TouchEvent& event) {
  if (tap_.handle(event) && !card_->bounds().contains(event.position.x(), event.position.y())) {
    const auto close = close_;
    close();
  }
  return ui::EventResult::Handled;
}

void PowerMenu::layoutChildren(const ui::Appearance& appearance) {
  const float width = std::min(size().width() - 64, 280.0F);
  const SkSize wanted = card_->measure({width, size().height()}, appearance);
  card_->arrange(SkRect::MakeXYWH((size().width() - width) / 2,
                                  (size().height() - wanted.height()) / 2, width, wanted.height()),
                 appearance);
}

}  // namespace veyrune::screens
