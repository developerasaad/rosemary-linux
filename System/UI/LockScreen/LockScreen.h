// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The one lock screen: after a cold boot, a logout, a manual lock and sleep. It
// shows the time and asks for the password when unlocking is requested. It only
// presents: the authentication authority decides whether it goes away.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Interface/Components/Controls.h"
#include "Interface/Components/TextField.h"
#include "Interface/Components/View.h"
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

  // Shows or hides the password entry.
  void reveal();
  void conceal();
  bool revealed() const;
  // While busy, submitting is ignored.
  void setBusy(bool busy);
  void showMessage(std::string message);

  void setOnSubmit(std::function<void(auth::Secret)> callback) { submitted_ = std::move(callback); }
  // Called when the entry appears or goes.
  void setOnRevealed(std::function<void()> callback) { revealedChanged_ = std::move(callback); }

  void paint(SkCanvas& canvas, const ui::Appearance& appearance) const override;
  ui::EventResult handle(const ui::TouchEvent& event) override;
  bool handleKey(const ui::KeyEvent& event) override;

 protected:
  void layoutChildren(const ui::Appearance& appearance) override;

 private:
  void submit();

  int wallpaper_ = 0;
  ui::View* status_ = nullptr;
  ui::Label* clock_ = nullptr;
  ui::Label* date_ = nullptr;
  ui::Label* hint_ = nullptr;
  ui::View* lines_ = nullptr;
  ui::Panel* entry_ = nullptr;
  ui::Label* name_ = nullptr;
  ui::TextField* user_ = nullptr;
  ui::TextField* password_ = nullptr;
  ui::Label* message_ = nullptr;
  std::string userName_;
  bool editable_ = false;
  bool busy_ = false;
  ui::TapRecognizer tap_;
  std::function<void(auth::Secret)> submitted_;
  std::function<void()> revealedChanged_;
};

}  // namespace veyrune::screens
