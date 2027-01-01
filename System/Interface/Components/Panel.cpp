// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/Panel.h"

#include "Interface/Toolkit/Shapes.h"

namespace veyrune::toolkit {
void Panel::paint(SkCanvas& canvas, const Appearance& appearance) const {
  if (background_) {
    fillRect(canvas, localBounds(), radius_, appearance.color(*background_));
  }
}

void ScreenPanel::layoutChildren(const Appearance& appearance) {
  const SkRect safe = safeInsets().inside(size());
  for (const auto& child : children()) {
    child->measure({safe.width(), safe.height()}, appearance);
    child->arrange(safe, appearance);
  }
}

EventResult Panel::handle(const TouchEvent& event) {
  if (!background_ && !tapped_) {
    return EventResult::Ignored;
  }
  const bool tap = tap_.handle(event);
  if (tap && localBounds().contains(event.position.x(), event.position.y())) {
    if (const auto callback = tapped_) {
      callback();
    }
  }
  return EventResult::Handled;
}

}  // namespace veyrune::toolkit
