// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The one lock screen: after a cold boot, a logout, a manual lock and sleep. The
// lock screen, with the time and notifications, is a shutter over the password
// screen, which is already there underneath: a swipe up moves the shutter away
// with the finger, and a swipe down brings it back. The password screen, with
// its keyboard as a part of it, never moves. It only presents: the
// authentication authority decides whether it goes away.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Foundation/Animator.h"
#include "Interface/Components/Keyboard.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/TextField.h"
#include "Interface/Toolkit/Icons/Images.h"
#include "Interface/Toolkit/Input.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/View.h"
#include "Services/Authentication/Secret.h"

namespace veyrune::interface {

class LockScreen final : public toolkit::View {
 public:
  explicit LockScreen(Images& images);

  // The status indicators, which the root provides; they stay above the shutter.
  void setStatus(std::unique_ptr<toolkit::View> status);
  void setWallpaper(int wallpaper);
  void setTime(std::string clock, std::string date);
  // Lines about notifications; empty for none.
  void setNotifications(std::vector<std::string> lines);
  // The account that unlocks.
  void setUser(const std::string& name);
  const std::string& userName() const { return userName_; }

  // Opens the shutter to the password screen.
  void reveal();
  // Closes it, moving, as for Back.
  void dismiss();
  // Closes it at once, forgetting what was typed, as when the display goes off.
  void conceal();
  // Whether the password screen is shown or on the way.
  bool revealed() const { return open_; }

  // While busy, typing and submitting are ignored.
  void setBusy(bool busy);
  // Why the last attempt failed, shown in the password field; empty for none.
  void showMessage(const std::string& message);

  void setOnSubmit(std::function<void(auth::Secret)> callback) { submitted_ = std::move(callback); }
  // Called when the password screen opens or closes.
  void setOnRevealed(std::function<void()> callback) { revealedChanged_ = std::move(callback); }

  void paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const override;
  toolkit::EventResult handle(const toolkit::TouchEvent& event) override;
  bool intercept(const toolkit::TouchEvent& event) override;
  bool handleKey(const toolkit::KeyEvent& event) override;
  bool onFrame(toolkit::Time now) override;

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  class Shutter;

  void submit();
  void setOpen(bool open, bool animated, float velocity = 0);
  // Moves the shutter to the progress from closed to open.
  void apply();
  // A key of the password screen's keyboard.
  void type(const toolkit::KeyEvent& event);
  void press(const toolkit::TouchEvent& event);
  void follow();
  // The finger lifted, or its touch was taken away.
  void release(const toolkit::TouchEvent& event, toolkit::DragRecognizer::State state);
  // How far the shutter moves from closed to open: its whole height.
  float travel() const;

  int wallpaper_ = 0;
  toolkit::View* status_ = nullptr;
  // The password screen, underneath.
  toolkit::View* entry_ = nullptr;
  toolkit::View* monogram_ = nullptr;
  toolkit::Label* name_ = nullptr;
  toolkit::TextField* password_ = nullptr;
  toolkit::Keyboard* keyboard_ = nullptr;
  // The shutter over it.
  Shutter* shutter_ = nullptr;
  toolkit::Label* clock_ = nullptr;
  toolkit::Label* date_ = nullptr;
  toolkit::View* lines_ = nullptr;
  toolkit::View* lockMark_ = nullptr;
  toolkit::Label* hint_ = nullptr;

  std::string userName_;
  bool busy_ = false;
  bool checked_ = false;  // an attempt's answer is due
  bool open_ = false;
  toolkit::Animator progress_{0, 0.002F};
  toolkit::DragRecognizer drag_{toolkit::Axis::Vertical, 10};
  float dragStart_ = 0;
  bool dragging_ = false;
  std::function<void(auth::Secret)> submitted_;
  std::function<void()> revealedChanged_;
};

}  // namespace veyrune::interface
