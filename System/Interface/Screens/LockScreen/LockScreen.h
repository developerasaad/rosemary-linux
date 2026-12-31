// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The one lock screen: after a cold boot, a logout, a manual lock and sleep. As
// on Android it has two screens that are never shown together: the lock screen,
// with the time and notifications, and above it, after a swipe up, the password
// screen. It only presents: the authentication authority decides whether it goes
// away.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Interface/Components/Button.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/TextField.h"
#include "Interface/Toolkit/Animation/Animator.h"
#include "Interface/Toolkit/Input.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/View.h"
#include "Services/Authentication/Secret.h"

namespace veyrune::screens {

class LockScreen final : public ui::View {
 public:
  LockScreen();

  // The status indicators, which the root provides.
  void setStatus(std::unique_ptr<ui::View> status);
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

  void paint(SkCanvas& canvas, const ui::Appearance& appearance) const override;
  ui::EventResult handle(const ui::TouchEvent& event) override;
  bool intercept(const ui::TouchEvent& event) override;
  bool handleKey(const ui::KeyEvent& event) override;
  bool onFrame(ui::Time now) override;

 protected:
  void layoutChildren(const ui::Appearance& appearance) override;

 private:
  void submit();
  void setOpen(bool open, bool animated, float velocity = 0);
  // Places the two screens for the progress from the lock screen to the password
  // screen: the one has faded out before the other fades in.
  void apply();
  // The transition has ended.
  void settled();
  void press(const ui::TouchEvent& event);
  void follow();
  // How far a swipe travels from one screen to the other.
  float travel() const;

  int wallpaper_ = 0;
  ui::View* status_ = nullptr;
  // The lock screen.
  ui::View* face_ = nullptr;
  ui::Label* clock_ = nullptr;
  ui::Label* date_ = nullptr;
  ui::View* lines_ = nullptr;
  ui::View* lockMark_ = nullptr;
  ui::Label* hint_ = nullptr;
  // The password screen.
  ui::View* entry_ = nullptr;
  ui::View* back_ = nullptr;
  ui::Label* name_ = nullptr;
  ui::TextField* user_ = nullptr;
  ui::TextField* password_ = nullptr;
  ui::Label* message_ = nullptr;
  ui::Button* unlock_ = nullptr;

  std::string userName_;
  bool editable_ = false;
  bool busy_ = false;
  bool open_ = false;
  ui::Animator progress_{0, 0.002F};
  ui::DragRecognizer drag_{ui::Axis::Vertical, 10};
  float dragStart_ = 0;
  bool dragging_ = false;
  std::function<void(auth::Secret)> submitted_;
  std::function<void()> revealedChanged_;
};

}  // namespace veyrune::screens
