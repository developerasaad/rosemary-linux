// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>
#include <string>

#include "Interface/Components/Button.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::interface {

// The header of an application or a screen in front: its title, the keyboard
// control while text can be typed, and the close control. It is the application's
// frame, below the status bar, and it holds no system state.
class ApplicationHeader final : public toolkit::View {
 public:
  static constexpr float kHeight = 44;

  ApplicationHeader();

  void setTitle(std::string title);
  // Shows the keyboard control, for applications that take text.
  void setKeyboardControl(bool shown);
  void setOnClose(std::function<void()> callback);
  void setOnKeyboard(std::function<void()> callback);

  void paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const override;

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  toolkit::GlyphButton* close_ = nullptr;
  toolkit::GlyphButton* keyboard_ = nullptr;
  std::string title_;
  mutable toolkit::TextBlock titleBlock_;
};

}  // namespace veyrune::interface
