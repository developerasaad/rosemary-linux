// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>
#include <string>

#include "Interface/Controls.h"
#include "Interface/Keyboard.h"
#include "Interface/TextField.h"
#include "Session/Secret.h"

namespace veyrune::session {

// What the lock screen and the login screen show: the time, the password field,
// a message and the screen's own keyboard, as the system's keyboard cannot show
// above a lock. The login screen also asks for the user name.
class AccessScreen final : public ui::Panel {
 public:
  explicit AccessScreen(bool askUser);

  // Return was pressed with a password entered, while not busy.
  void setOnSubmit(std::function<void()> callback) { submitted_ = std::move(callback); }

  // The password, which the field then forgets.
  Secret takePassword();
  // Forgets what was typed and the message, and accepts typing again.
  void reset();
  // While busy, the keyboard and Return are ignored.
  void setBusy(bool busy);
  void showMessage(std::string message);
  void setTime(std::string clock, std::string date);

  std::string userName() const;
  void setUserName(const std::string& name);
  // Gives the password field the keys; needs the view to be in a scene.
  void focusPassword();

  ui::Keyboard& keyboard() { return *keyboard_; }
  ui::TextField& password() { return *password_; }
  const std::string& message() const { return message_->text(); }

 private:
  void type(const ui::KeyEvent& event);
  void submit();

  ui::Label* clock_ = nullptr;
  ui::Label* date_ = nullptr;
  ui::TextField* user_ = nullptr;
  ui::TextField* password_ = nullptr;
  ui::Label* message_ = nullptr;
  ui::Keyboard* keyboard_ = nullptr;
  std::function<void()> submitted_;
  bool busy_ = false;
};

}  // namespace veyrune::session
