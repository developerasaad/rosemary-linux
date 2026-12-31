// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The one lock screen: after a cold boot, a logout, a manual lock and sleep. As
// on Android it has two states: the lock screen, with the time and
// notifications, and after a swipe up the password screen, with its keyboard as
// a part of it. One gives way to the other as the finger moves, and something of
// the two is always visible. It only presents: the authentication authority
// decides whether it goes away.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Foundation/Animator.h"
#include "Interface/Components/Button.h"
#include "Interface/Components/Keyboard.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/TextField.h"
#include "Interface/Toolkit/Input.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/View.h"
#include "Services/Authentication/Secret.h"

namespace veyrune::interface {

class LockScreen final : public toolkit::View {
 public:
  LockScreen();

  // The status indicators, which the root provides.
  void setStatus(std::unique_ptr<toolkit::View> status);
  void setWallpaper(int wallpaper);
  void setTime(std::string clock, std::string date);
  // Lines about notifications; empty for none.
  void setNotifications(std::vector<std::string> lines);
  // The account that unlocks. An editable name can be changed, as for a system
  // with several accounts.
  void setUser(std::string name, bool editable);
  std::string userName() const;

  // Moves to the password screen.
  void reveal();
  // Returns to the lock screen at once, forgetting what was typed.
  void conceal();
  // Whether the password screen is shown or on the way.
  bool revealed() const { return open_; }
  // While busy, submitting is ignored.
  void setBusy(bool busy);
  // Why the last attempt failed; empty for the request to enter the password.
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
  void submit();
  void setOpen(bool open, bool animated, float velocity = 0);
  // Places the two states for the progress from the lock screen to the password
  // screen: the one fades out as the other fades in.
  void apply();
  // A key of the password screen's keyboard, for the field being typed into.
  void type(const toolkit::KeyEvent& event);
  // The transition has ended.
  void settled();
  void press(const toolkit::TouchEvent& event);
  void follow();
  // How far a swipe travels from one screen to the other.
  float travel() const;

  int wallpaper_ = 0;
  toolkit::View* status_ = nullptr;
  // The lock screen.
  toolkit::View* face_ = nullptr;
  toolkit::Label* clock_ = nullptr;
  toolkit::Label* date_ = nullptr;
  toolkit::View* lines_ = nullptr;
  toolkit::View* lockMark_ = nullptr;
  toolkit::Label* hint_ = nullptr;
  // The password screen.
  toolkit::View* entry_ = nullptr;
  toolkit::View* back_ = nullptr;
  toolkit::Label* name_ = nullptr;
  toolkit::TextField* user_ = nullptr;
  toolkit::TextField* password_ = nullptr;
  toolkit::Label* message_ = nullptr;
  toolkit::Button* unlock_ = nullptr;
  toolkit::Keyboard* keyboard_ = nullptr;

  std::string userName_;
  bool editable_ = false;
  bool busy_ = false;
  bool open_ = false;
  toolkit::Animator progress_{0, 0.002F};
  toolkit::DragRecognizer drag_{toolkit::Axis::Vertical, 10};
  float dragStart_ = 0;
  bool dragging_ = false;
  std::function<void(auth::Secret)> submitted_;
  std::function<void()> revealedChanged_;
};

}  // namespace veyrune::interface
