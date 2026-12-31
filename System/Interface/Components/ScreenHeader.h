// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>
#include <string>
#include <utility>

#include "Interface/Components/Label.h"
#include "Interface/Components/Panel.h"
#include "Interface/Toolkit/Layout/Layouts.h"

class SkCanvas;

namespace veyrune::toolkit {

// The title of a screen, with a back control where there is a screen to return to.
class ScreenHeader final : public Linear {
 public:
  static constexpr float kHeight = 56;
  ScreenHeader(std::string title, std::function<void()> back);

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;
};

// The title of a group of rows.
class SectionHeader final : public Label {
 public:
  explicit SectionHeader(std::string title)
      : Label(std::move(title), TextRole::Label, ColorRole::Accent) {}

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;
};

// A screen of rows below a header, on the background colour. topInset keeps the
// header clear of the status bar.
class ListScreen : public Panel {
 public:
  ListScreen(std::string title, std::function<void()> back, float topInset);

  // The rows of the screen. The scroll position stays when they change.
  Linear& rows() { return *rows_; }
  // A row of the screen that does not scroll, below the header.
  Linear& top() { return *top_; }

 private:
  Linear* top_ = nullptr;
  Linear* rows_ = nullptr;
};

}  // namespace veyrune::toolkit
