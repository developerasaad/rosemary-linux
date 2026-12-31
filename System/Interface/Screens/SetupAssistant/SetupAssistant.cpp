// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Screens/SetupAssistant/SetupAssistant.h"

#include <utility>

#include "Interface/Components/Button.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/ListRow.h"
#include "Interface/Components/Network/NetworkList.h"
#include "Interface/Components/Panel.h"
#include "Interface/Components/Progress.h"
#include "Interface/Components/ScreenHeader.h"
#include "Interface/Components/TextField.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/View.h"
#include "Services/Configuration/SystemSettings.h"

namespace veyrune::screens {
namespace {

void text(ui::Linear& rows, const std::string& content, ui::ColorRole color) {
  auto& panel = rows.emplace<ui::Panel>(std::nullopt, 0.0F, ui::Insets::symmetric(16, 8));
  auto& label = panel.emplace<ui::Label>(content, ui::TextRole::Body, color);
  label.setMaxLines(5);
}

ui::Button& action(ui::Linear& rows, const std::string& title, std::function<void()> click,
                   ui::ButtonStyle style = ui::ButtonStyle::Filled) {
  auto& panel = rows.emplace<ui::Panel>(std::nullopt, 0.0F, ui::Insets::symmetric(16, 6));
  ui::Button& button = panel.emplace<ui::Button>(title, style);
  button.setOnClick(std::move(click));
  return button;
}

}  // namespace

SetupAssistant::SetupAssistant(Context& context, float topInset, Finished finished)
    : context_(context), topInset_(topInset), finished_(std::move(finished)) {
  stack_ = &emplace<ui::ScreenStack>();
  go(Step::Language, ui::Transition::None);
}

SetupAssistant::~SetupAssistant() = default;

void SetupAssistant::go(Step step, ui::Transition transition) {
  if (auto* target = host()) {
    target->focus(nullptr);
  }
  stack_->show(make(step), transition);
}

std::unique_ptr<ui::ListScreen> SetupAssistant::frame(const std::string& title,
                                                      std::function<void()> back) {
  return std::make_unique<ui::ListScreen>(title, std::move(back), topInset_);
}

std::unique_ptr<ui::View> SetupAssistant::make(Step step) {
  switch (step) {
    case Step::Language: {
      auto screen = frame("Welcome to Veyrune", {});
      text(screen->top(), "Choose your language and region.", ui::ColorRole::TextSecondary);
      action(screen->top(), "Continue with " + request_.locale,
             [this] { go(Step::Region, ui::Transition::Forward); });
      for (const std::string& locale : services::locales()) {
        auto& row = screen->rows().emplace<ui::ListRow>(locale);
        row.setTrailing(locale == request_.locale ? ui::Trailing::Check : ui::Trailing::None);
        row.setOnClick([this, locale] {
          request_.locale = locale;
          go(Step::Region, ui::Transition::Forward);
        });
      }
      return screen;
    }
    case Step::Region: {
      auto screen = frame("Time zone", [this] { go(Step::Language, ui::Transition::Back); });
      text(screen->top(), "Where you are, for the clock.", ui::ColorRole::TextSecondary);
      action(screen->top(), "Continue with " + request_.timezone,
             [this] { go(Step::Network, ui::Transition::Forward); });
      for (const std::string& zone : services::timezones()) {
        auto& row = screen->rows().emplace<ui::ListRow>(zone);
        row.setTrailing(zone == request_.timezone ? ui::Trailing::Check : ui::Trailing::None);
        row.setOnClick([this, zone] {
          request_.timezone = zone;
          go(Step::Network, ui::Transition::Forward);
        });
      }
      return screen;
    }
    case Step::Network: {
      auto screen = frame("Wi-Fi", [this] { go(Step::Region, ui::Transition::Back); });
      text(screen->top(), "Connect to a network, or skip and set up offline.",
           ui::ColorRole::TextSecondary);
      action(screen->top(), "Continue", [this] { go(Step::Account, ui::Transition::Forward); });
      context_.network.scan({});
      screen->rows().emplace<NetworkList>(context_, NetworkList::Actions{});
      return screen;
    }
    case Step::Account: {
      auto screen =
          frame("Create your account", [this] { go(Step::Network, ui::Transition::Back); });
      ui::Linear& rows = screen->rows();
      if (!error_.empty()) {
        text(rows, error_, ui::ColorRole::Accent);
      }
      auto& fields =
          rows.emplace<ui::Linear>(ui::Axis::Vertical, 10.0F, ui::Insets::symmetric(16, 4));
      auto& name = fields.emplace<ui::TextField>("Your name");
      name.setText(request_.fullName);
      name.setOnChange([this](const std::string& value) { request_.fullName = value; });
      auto& user = fields.emplace<ui::TextField>("User name (lowercase)");
      user.setText(request_.username);
      user.setOnChange([this](const std::string& value) { request_.username = value; });
      auto& password = fields.emplace<ui::TextField>("Password", ui::TextFieldKind::Password);
      auto& repeated =
          fields.emplace<ui::TextField>("Repeat password", ui::TextFieldKind::Password);
      auto& create = fields.emplace<ui::Button>("Finish setup", ui::ButtonStyle::Filled);
      create.setOnClick([this, &password, &repeated] { apply(password.text(), repeated.text()); });
      return screen;
    }
    case Step::Applying: {
      auto screen = frame("Setting up", {});
      screen->top().emplace<ui::ProgressBar>();
      text(screen->rows(),
           "Creating your account and preparing the language. This can take a minute.",
           ui::ColorRole::TextSecondary);
      return screen;
    }
  }
  return frame("Setup", {});
}

void SetupAssistant::apply(const std::string& password, const std::string& repeated) {
  if (busy_) {
    return;
  }
  error_ = setup::checkUsername(request_.username);
  if (error_.empty()) {
    error_ = setup::checkFullName(request_.fullName);
  }
  if (error_.empty()) {
    error_ = setup::checkPassword(password);
  }
  if (error_.empty() && password != repeated) {
    error_ = "The passwords differ";
  }
  auth::Secret secret;
  if (error_.empty() && !secret.append(password)) {
    error_ = "The password is too long";
  }
  if (!error_.empty()) {
    // Shown at the top of the account screen; the passwords are typed again.
    go(Step::Account, ui::Transition::None);
    return;
  }
  busy_ = true;
  // The fields go with the screen, which wipes them.
  go(Step::Applying, ui::Transition::Forward);
  worker_ = std::jthread([this, request = request_, secret = std::move(secret),
                          loop = &context_.loop, alive = std::weak_ptr<bool>(alive_)]() mutable {
    const std::string failure = setup::apply(request, secret);
    auto shared = std::make_shared<auth::Secret>(std::move(secret));
    loop->post([this, alive = std::move(alive), failure, shared] {
      if (alive.expired()) {
        return;
      }
      busy_ = false;
      if (!failure.empty()) {
        error_ = failure;
        go(Step::Account, ui::Transition::Back);
        return;
      }
      const auto finished = finished_;
      finished(request_.username, std::move(*shared));
    });
  });
}

}  // namespace veyrune::screens
