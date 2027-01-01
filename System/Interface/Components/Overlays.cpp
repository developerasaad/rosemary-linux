// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/Overlays.h"

#include <algorithm>

namespace veyrune::toolkit {

Overlays::Overlays(std::size_t dialogLayers) {
  names_ = &emplace<NameEditor>();
  for (std::size_t i = 0; i < std::max<std::size_t>(dialogLayers, 1); ++i) {
    dialogs_.push_back(&emplace<Dialogs>());
  }
  menus_ = &emplace<Menus>();
  // A menu never stays over a dialog. Animated, as the dialog may be raised by
  // one of the menu's own items.
  for (Dialogs* each : dialogs_) {
    each->setOnRaise([this] { menus_->close(true); });
  }
}

bool Overlays::back() {
  if (menus_->back()) {
    return true;
  }
  for (auto it = dialogs_.rbegin(); it != dialogs_.rend(); ++it) {
    if ((*it)->shown()) {
      (*it)->reject();
      return true;
    }
  }
  if (names_->editing()) {
    names_->cancel();
    return true;
  }
  return false;
}

bool Overlays::open() const {
  return menus_->shown() || names_->editing() ||
         std::any_of(dialogs_.begin(), dialogs_.end(),
                     [](const Dialogs* each) { return each->shown(); });
}

void Overlays::setInsets(float top, float bottom) {
  for (Dialogs* each : dialogs_) {
    each->setTopInset(top);
    each->setBottomInset(bottom);
  }
  menus_->setInsets(top, bottom);
  names_->setInsets(top, bottom);
}

}  // namespace veyrune::toolkit
