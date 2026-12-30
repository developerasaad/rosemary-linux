// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Shell/Prompt.h"

#include <memory>

#include "Interface/Appearance.h"
#include "Interface/Layouts.h"

namespace veyrune::shell {
namespace {

constexpr float kMargin = 16;
constexpr float kPadding = 24;
constexpr float kSpacing = 12;

}  // namespace

Prompt::Prompt(PromptContent content)
    : ui::Panel(ui::ColorRole::Scrim, 0, ui::Insets::all(kMargin)), confirmTitle_(content.confirm) {
  const ui::Metrics metrics;
  auto& dialog =
      emplace<ui::Panel>(ui::ColorRole::Surface, metrics.radiusLarge, ui::Insets::all(kPadding));
  dialog.setAlign(ui::Align::Stretch, ui::Align::Center);
  auto& form = dialog.emplace<ui::Linear>(ui::Axis::Vertical, kSpacing);
  title_ = &form.emplace<ui::Label>(std::move(content.title), ui::TextRole::Title);
  title_->setMaxLines(2);
  auto& message = form.emplace<ui::Label>(std::move(content.message), ui::TextRole::Body,
                                          ui::ColorRole::TextSecondary);
  message.setMaxLines(4);
  field_ = &form.emplace<ui::TextField>(std::move(content.field), content.secret
                                                                      ? ui::TextFieldKind::Password
                                                                      : ui::TextFieldKind::Plain);
  field_->setOnSubmit([this] { submit(); });
  error_ = &form.emplace<ui::Label>("", ui::TextRole::Label, ui::ColorRole::Accent);
  error_->setMaxLines(2);
  error_->setVisible(false);
  auto& buttons = form.emplace<ui::Linear>(ui::Axis::Horizontal, kSpacing);
  cancel_ = &buttons.emplace<ui::Button>("Cancel", ui::ButtonStyle::Tonal);
  cancel_->setFlex(1);
  cancel_->setOnClick([this] {
    if (cancelled_) {
      cancelled_();
    }
  });
  confirm_ = &buttons.emplace<ui::Button>(confirmTitle_, ui::ButtonStyle::Filled);
  confirm_->setFlex(1);
  confirm_->setOnClick([this] { submit(); });
}

std::string Prompt::takeInput() {
  std::string input = field_->text();
  field_->clear();
  return input;
}

void Prompt::showError(std::string error) {
  error_->setVisible(!error.empty());
  error_->setText(std::move(error));
}

void Prompt::setBusy(bool busy) {
  busy_ = busy;
  confirm_->setEnabled(!busy);
  confirm_->setTitle(busy ? "Checking\u2026" : confirmTitle_);
}

void Prompt::submit() {
  if (!busy_) {
    if (const auto callback = submitted_) {
      callback();
    }
  }
}

}  // namespace veyrune::shell
