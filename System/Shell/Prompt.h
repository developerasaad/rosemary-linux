// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>
#include <string>
#include <utility>

#include "Interface/Controls.h"
#include "Interface/TextField.h"

namespace veyrune::shell {

struct PromptContent {
  std::string title = {};
  std::string message = {};
  std::string field = {};    // the placeholder of the text field
  std::string confirm = {};  // the button that submits
  bool secret = true;        // hide what is typed
};

// A dialog that asks for one line, such as a password. It needs the keyboard, so
// its surface takes the focus and the system's on-screen keyboard opens.
class Prompt final : public ui::Panel {
 public:
  explicit Prompt(PromptContent content);

  const std::string& title() const { return title_->text(); }
  ui::TextField& field() { return *field_; }
  ui::Button& confirm() { return *confirm_; }
  ui::Button& cancel() { return *cancel_; }
  // What was typed, which the field then forgets.
  std::string takeInput();
  // Why the last answer was not accepted; empty to remove it.
  void showError(std::string error);
  const std::string& error() const { return error_->text(); }
  // While busy, nothing can be submitted.
  void setBusy(bool busy);

  void setOnSubmit(std::function<void()> callback) { submitted_ = std::move(callback); }
  void setOnCancel(std::function<void()> callback) { cancelled_ = std::move(callback); }

 private:
  void submit();

  std::string confirmTitle_;
  ui::Label* title_ = nullptr;
  ui::TextField* field_ = nullptr;
  ui::Label* error_ = nullptr;
  ui::Button* cancel_ = nullptr;
  ui::Button* confirm_ = nullptr;
  bool busy_ = false;
  std::function<void()> submitted_;
  std::function<void()> cancelled_;
};

}  // namespace veyrune::shell
