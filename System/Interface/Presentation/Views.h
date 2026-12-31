// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The root views of the compositor layers. They arrange what the root
// presentation puts into them; they decide nothing.
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "Interface/Components/Dialog.h"
#include "Interface/Components/Keyboard.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/Panel.h"
#include "Interface/Toolkit/ScreenStack.h"
#include "Interface/Toolkit/Transient.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::interface {

// The wallpaper and the screen in front of it.
class ScreenRoot final : public toolkit::View {
 public:
  ScreenRoot();

  toolkit::ScreenStack& stack() { return *stack_; }
  void setWallpaper(int wallpaper);

  void paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const override;
  bool handleKey(const toolkit::KeyEvent& event) override;
  void setOnEscape(std::function<void()> callback) { escape_ = std::move(callback); }

 private:
  toolkit::ScreenStack* stack_ = nullptr;
  int wallpaper_ = 0;
  std::function<void()> escape_;
};

// Everything over the screen, from the lock screen up to the dialogs.
class OverlayRoot final : public toolkit::View {
 public:
  OverlayRoot();

  toolkit::Transient& lock() { return *lock_; }
  toolkit::Transient& quickSettings() { return *quickSettings_; }
  toolkit::Transient& volume() { return *volume_; }
  toolkit::Transient& banner() { return *banner_; }
  toolkit::Transient& power() { return *power_; }
  toolkit::Dialogs& dialogs() { return *dialogs_; }

  // Shows a short message near the bottom; empty to remove it.
  void setMessage(const std::string& message);
  // Whether anything is shown, and whether something takes the whole screen.
  bool anything() const;
  bool modal() const;

  void setBannerHeight(float height);
  bool accepts(SkPoint point) const override;
  bool handleKey(const toolkit::KeyEvent& event) override;
  void setOnEscape(std::function<void()> callback) { escape_ = std::move(callback); }

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  SkRect volumeArea() const;
  SkRect bannerArea() const;

  toolkit::Transient* lock_ = nullptr;
  toolkit::Transient* quickSettings_ = nullptr;
  toolkit::Transient* volume_ = nullptr;
  toolkit::Transient* banner_ = nullptr;
  toolkit::Transient* power_ = nullptr;
  toolkit::Dialogs* dialogs_ = nullptr;
  toolkit::Panel* message_ = nullptr;
  toolkit::Label* messageText_ = nullptr;
  float bannerHeight_ = 112;
  std::function<void()> escape_;
};

// The on-screen keyboard with a control to hide it.
class KeyboardPanel final : public toolkit::Panel {
 public:
  // The hide control above four rows of keys and their padding.
  static constexpr float kHeight = 44 + 4 * toolkit::Metrics{}.keyHeight + 2 * 8;

  KeyboardPanel(std::function<void(const toolkit::KeyEvent&)> typed, std::function<void()> hide);
};

}  // namespace veyrune::interface
