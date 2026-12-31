// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The root views of the interface's surfaces. They arrange what the root
// presentation puts into them; they decide nothing.
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Interface/Components/Dialog.h"
#include "Interface/Components/Keyboard.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/Panel.h"
#include "Interface/Components/QuickSettings/QuickSettings.h"
#include "Interface/Screens/LockScreen/LockScreen.h"
#include "Interface/Toolkit/ScreenStack.h"
#include "Interface/Toolkit/Transient.h"
#include "Interface/Toolkit/View.h"
#include "include/core/SkRect.h"
#include "include/core/SkSize.h"

namespace veyrune::interface {

// The wallpaper, the screen in front of it, and recents over that screen.
class ScreenRoot final : public toolkit::View {
 public:
  ScreenRoot();

  // Home, or the setup assistant.
  toolkit::ScreenStack& stack() { return *stack_; }
  toolkit::View& setRecents(std::unique_ptr<toolkit::View> recents);
  // The screen below stays as it is, out of sight, while recents is shown.
  void showRecents(bool shown);
  void setWallpaper(int wallpaper);
  // Room that the on-screen keyboard takes at the bottom.
  void setBottomInset(float inset);
  void setOnResized(std::function<void(SkISize)> callback) { resized_ = std::move(callback); }

  void paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const override;

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  toolkit::ScreenStack* stack_ = nullptr;
  toolkit::View* recents_ = nullptr;
  int wallpaper_ = 0;
  float bottomInset_ = 0;
  SkISize reported_ = SkISize::MakeEmpty();
  std::function<void(SkISize)> resized_;
};

// Everything over the screen: the shade, the volume panel, notification banners,
// the power menu, dialogs and messages. The session has one, and the lock screen
// one of its own.
class OverlayRoot final : public toolkit::View {
 public:
  OverlayRoot();

  QuickSettings& setShade(std::unique_ptr<QuickSettings> shade);
  QuickSettings* shade() { return shade_; }
  toolkit::Transient& volume() { return *volume_; }
  toolkit::Transient& banner() { return *banner_; }
  toolkit::Dialogs& dialogs() { return *dialogs_; }
  // The power menu and what it asks, above the other dialogs, so that neither
  // ends the other.
  toolkit::Dialogs& power() { return *power_; }

  // Shows a short message near the bottom; empty to remove it.
  void setMessage(const std::string& message);
  // What shows the message.
  toolkit::Transient& toast() { return *message_; }
  // How far the backdrop behind what is shown is dimmed and blurred, from 0 to 1.
  float backdrop() const;
  // The lock screen's overlay blurs what lies below it in its own surface; the
  // compositor blurs what lies behind the session's.
  void setBlursSurface(bool blurs) { blursSurface_ = blurs; }
  // Called with backdrop() as the overlay is drawn, so that the compositor can
  // blur what lies behind in step with it.
  void setOnBackdrop(std::function<void(float)> callback) { backdropDrawn_ = std::move(callback); }
  void paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const override;
  // Whether anything is shown, and whether something takes the whole screen.
  bool anything() const;
  bool modal() const;
  // Where touches belong to the overlay: nullopt for the whole surface.
  std::optional<std::vector<SkIRect>> inputArea() const;

  void setBannerHeight(float height);
  // Room that the navigation area and the on-screen keyboard take at the bottom.
  void setBottomInset(float inset);
  void setOnArranged(std::function<void()> callback) { arranged_ = std::move(callback); }
  bool handleKey(const toolkit::KeyEvent& event) override;
  void setOnEscape(std::function<void()> callback) { escape_ = std::move(callback); }

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  SkRect volumeArea() const;
  SkRect bannerArea() const;

  toolkit::View* shadeSlot_ = nullptr;
  QuickSettings* shade_ = nullptr;
  toolkit::Transient* volume_ = nullptr;
  toolkit::Transient* banner_ = nullptr;
  toolkit::Dialogs* dialogs_ = nullptr;
  toolkit::Dialogs* power_ = nullptr;
  toolkit::Transient* message_ = nullptr;
  toolkit::Label* messageText_ = nullptr;
  bool blursSurface_ = false;
  std::function<void(float)> backdropDrawn_;
  float bannerHeight_ = 112;
  float bottomInset_ = 0;
  std::function<void()> arranged_;
  std::function<void()> escape_;
};

// The lock screen's surface: the lock screen under its own overlay. It leaves
// with the unlock transition.
class LockRoot final : public toolkit::View {
 public:
  explicit LockRoot(std::unique_ptr<LockScreen> screen);

  LockScreen& screen() { return *screen_; }
  OverlayRoot& overlay() { return *overlay_; }
  // Plays the unlock transition and then calls done, from within a frame.
  void leave(std::function<void()> done);
  // Back in place, as when locked again during the transition.
  void stay();

  bool handleKey(const toolkit::KeyEvent& event) override;

 private:
  toolkit::Transient* leaving_ = nullptr;
  LockScreen* screen_ = nullptr;
  OverlayRoot* overlay_ = nullptr;
};

// The on-screen keyboard of the session, which slides in from the bottom of its
// surface and out again.
class KeyboardPanel final : public toolkit::View {
 public:
  static constexpr float kHeight = toolkit::Keyboard::height(toolkit::Metrics{}.keyHeight);

  explicit KeyboardPanel(std::function<void(const toolkit::KeyEvent&)> typed);

  toolkit::Keyboard& keyboard() { return *keyboard_; }
  toolkit::Transient& slide() { return *slide_; }

 private:
  toolkit::Transient* slide_ = nullptr;
  toolkit::Keyboard* keyboard_ = nullptr;
};

}  // namespace veyrune::interface
