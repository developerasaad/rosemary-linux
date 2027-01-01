// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// What floats over a window or a surface of the system: the editing of a name,
// above it its dialogs, in the order of their layers, and above them its menus.
// Each takes the touches outside it and closes as it allows; Back and Escape close
// what is in front first.
#pragma once
#include <cstddef>
#include <vector>

#include "Interface/Components/Dialog.h"
#include "Interface/Components/Menu.h"
#include "Interface/Components/NameEditor.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::toolkit {

class Overlays final : public View {
 public:
  explicit Overlays(std::size_t dialogLayers = 1);

  Dialogs& dialogs(std::size_t layer = 0) { return *dialogs_.at(layer); }
  Menus& menus() { return *menus_; }
  NameEditor& names() { return *names_; }

  // Closes the menu, dialog or editing in front; false when none is open.
  bool back();
  bool open() const;
  // Room at the top and bottom that they keep clear of.
  void setInsets(float top, float bottom);

  // While nothing is open, what lies below takes the touches and clicks.
  bool hits(SkPoint point) const override { return open() && View::hits(point); }

 private:
  NameEditor* names_ = nullptr;
  std::vector<Dialogs*> dialogs_;
  Menus* menus_ = nullptr;
};

}  // namespace veyrune::toolkit
