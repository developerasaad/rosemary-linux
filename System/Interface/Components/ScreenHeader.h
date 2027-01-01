// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>
#include <string>
#include <utility>

#include "Interface/Components/Panel.h"
#include "Interface/Toolkit/Icons/Images.h"
#include "Interface/Toolkit/Layout/Layouts.h"

namespace veyrune::toolkit {

// The title of a screen, with a back control where there is a screen to return to.
class ScreenHeader final : public Linear {
 public:
  static constexpr float kHeight = 56;
  ScreenHeader(interface::Images& images, std::string title, std::function<void()> back);

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;
};

// A screen of rows below a header, on the background colour. topInset keeps the
// header clear of the status bar.
class ListScreen : public Panel {
 public:
  ListScreen(interface::Images& images, std::string title, std::function<void()> back,
             float topInset);

  // The rows of the screen. The scroll position stays when they change.
  Linear& rows() { return *rows_; }
  // A row of the screen that does not scroll, below the header.
  Linear& top() { return *top_; }

 private:
  Linear* top_ = nullptr;
  Linear* rows_ = nullptr;
};

}  // namespace veyrune::toolkit
