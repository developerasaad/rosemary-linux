// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Session/AccessScreen.h"

#include <memory>
#include <utility>

namespace veyrune::session {
namespace {

constexpr float kMargin = 24;
constexpr float kSpacing = 12;

std::unique_ptr<ui::View> space(float height, float flex = 0) {
  auto view = std::make_unique<ui::View>();
  view->setPreferredSize({0, height});
  view->setFlex(flex);
  return view;
}

std::unique_ptr<ui::Label> centred(ui::TextRole role, ui::ColorRole color) {
  auto label = std::make_unique<ui::Label>("", role, color);
  label->setAlignment(ui::TextAlignment::Center);
  return label;
}

}  // namespace

AccessScreen::AccessScreen(bool askUser) : ui::Panel(ui::ColorRole::Background) {
  auto& column = emplace<ui::Linear>(ui::Axis::Vertical);
  column.add(space(48));
  clock_ = &column.add(centred(ui::TextRole::Display, ui::ColorRole::TextPrimary));
  date_ = &column.add(centred(ui::TextRole::Body, ui::ColorRole::TextSecondary));
  column.add(space(16, 2));

  auto& fields = column.emplace<ui::Linear>(ui::Axis::Vertical, kSpacing,
                                            ui::Insets::symmetric(kMargin, 0));
  if (askUser) {
    user_ = &fields.emplace<ui::TextField>("User name");
    user_->setSystemKeyboard(false);
    user_->setOnSubmit([this] { focusPassword(); });
  }
  password_ = &fields.emplace<ui::TextField>("Password", ui::TextFieldKind::Password);
  password_->setSystemKeyboard(false);
  password_->setOnSubmit([this] { submit(); });
  message_ = &fields.add(centred(ui::TextRole::Label, ui::ColorRole::Accent));
  message_->setPreferredSize({0, 24});

  column.add(space(16, 1));
  keyboard_ = &column.emplace<ui::Keyboard>([this](const ui::KeyEvent& event) { type(event); });
}

Secret AccessScreen::takePassword() {
  Secret secret;
  // A field holds no more than a Secret does.
  if (!secret.append(password_->text())) {
    secret.wipe();
  }
  password_->clear();
  return secret;
}

void AccessScreen::reset() {
  password_->clear();
  showMessage({});
  busy_ = false;
}

void AccessScreen::setBusy(bool busy) {
  busy_ = busy;
  if (busy) {
    showMessage("Checking\u2026");
  }
}

void AccessScreen::showMessage(std::string message) { message_->setText(std::move(message)); }

void AccessScreen::setTime(std::string clock, std::string date) {
  clock_->setText(std::move(clock));
  date_->setText(std::move(date));
}

std::string AccessScreen::userName() const { return user_ ? user_->text() : std::string(); }

void AccessScreen::setUserName(const std::string& name) {
  if (user_) {
    user_->setText(name);
  }
}

void AccessScreen::focusPassword() { password_->focus(); }

void AccessScreen::type(const ui::KeyEvent& event) {
  if (busy_) {
    return;
  }
  ui::TextField* field = user_ && host() && host()->focused() == user_ ? user_ : password_;
  field->handleKey(event);
}

void AccessScreen::submit() {
  if (!busy_ && !password_->text().empty()) {
    if (const auto callback = submitted_) {
      callback();
    }
  }
}

}  // namespace veyrune::session
