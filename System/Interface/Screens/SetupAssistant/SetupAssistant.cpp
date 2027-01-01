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

namespace veyrune::interface {
namespace {

// The setup assistant's steps follow one another, without depth between them.
constexpr toolkit::ScreenMotion kSteps{.parallax = 0.2F};

void text(toolkit::Linear& rows, const std::string& content, toolkit::ColorRole color) {
  auto& panel = rows.emplace<toolkit::Panel>(std::nullopt, 0.0F, toolkit::Insets::symmetric(16, 8));
  auto& label = panel.emplace<toolkit::Label>(content, toolkit::TextRole::Body, color);
  label.setMaxLines(5);
}

toolkit::Button& action(toolkit::Linear& rows, const std::string& title,
                        std::function<void()> click,
                        toolkit::ButtonStyle style = toolkit::ButtonStyle::Filled) {
  auto& panel = rows.emplace<toolkit::Panel>(std::nullopt, 0.0F, toolkit::Insets::symmetric(16, 6));
  toolkit::Button& button = panel.emplace<toolkit::Button>(title, style);
  button.setOnClick(std::move(click));
  return button;
}

}  // namespace

SetupAssistant::SetupAssistant(Context& context, float topInset, Finished finished)
    : context_(context), topInset_(topInset), finished_(std::move(finished)) {
  stack_ = &emplace<toolkit::ScreenStack>(kSteps);
  go(Step::Language, toolkit::Transition::None);
}

SetupAssistant::~SetupAssistant() = default;

void SetupAssistant::go(Step step, toolkit::Transition transition) {
  if (auto* target = host()) {
    target->focus(nullptr);
  }
  step_ = step;
  stack_->show(make(step), transition);
}

bool SetupAssistant::back() {
  switch (step_) {
    case Step::Region:
      go(Step::Language, toolkit::Transition::Back);
      return true;
    case Step::Network:
      go(Step::Region, toolkit::Transition::Back);
      return true;
    case Step::Account:
      go(Step::Network, toolkit::Transition::Back);
      return true;
    case Step::Language:
    case Step::Applying:
      break;
  }
  return false;
}

std::unique_ptr<toolkit::ListScreen> SetupAssistant::frame(const std::string& title,
                                                           std::function<void()> back) {
  return std::make_unique<toolkit::ListScreen>(context_.images, title, std::move(back), topInset_);
}

std::unique_ptr<toolkit::View> SetupAssistant::make(Step step) {
  switch (step) {
    case Step::Language: {
      auto screen = frame("Welcome to Veyrune", {});
      text(screen->top(), "Choose your language and region.", toolkit::ColorRole::TextSecondary);
      action(screen->top(), "Continue with " + request_.locale,
             [this] { go(Step::Region, toolkit::Transition::Forward); });
      for (const std::string& locale : services::locales()) {
        auto& row = screen->rows().emplace<toolkit::ListRow>(locale);
        row.setTrailing(locale == request_.locale ? toolkit::Trailing::Check
                                                  : toolkit::Trailing::None);
        row.setOnClick([this, locale] {
          request_.locale = locale;
          go(Step::Region, toolkit::Transition::Forward);
        });
      }
      return screen;
    }
    case Step::Region: {
      auto screen = frame("Time zone", [this] { go(Step::Language, toolkit::Transition::Back); });
      text(screen->top(), "Where you are, for the clock.", toolkit::ColorRole::TextSecondary);
      action(screen->top(), "Continue with " + request_.timezone,
             [this] { go(Step::Network, toolkit::Transition::Forward); });
      for (const std::string& zone : services::timezones()) {
        auto& row = screen->rows().emplace<toolkit::ListRow>(zone);
        row.setTrailing(zone == request_.timezone ? toolkit::Trailing::Check
                                                  : toolkit::Trailing::None);
        row.setOnClick([this, zone] {
          request_.timezone = zone;
          go(Step::Network, toolkit::Transition::Forward);
        });
      }
      return screen;
    }
    case Step::Network: {
      auto screen = frame("Wi-Fi", [this] { go(Step::Region, toolkit::Transition::Back); });
      text(screen->top(), "Connect to a network, or skip and set up offline.",
           toolkit::ColorRole::TextSecondary);
      action(screen->top(), "Continue",
             [this] { go(Step::Account, toolkit::Transition::Forward); });
      context_.network.scan({});
      screen->rows().emplace<NetworkList>(context_, NetworkList::Actions{});
      return screen;
    }
    case Step::Account: {
      auto screen =
          frame("Create your account", [this] { go(Step::Network, toolkit::Transition::Back); });
      toolkit::Linear& rows = screen->rows();
      if (!error_.empty()) {
        text(rows, error_, toolkit::ColorRole::Accent);
      }
      auto& fields = rows.emplace<toolkit::Linear>(toolkit::Axis::Vertical, 10.0F,
                                                   toolkit::Insets::symmetric(16, 4));
      auto& name = fields.emplace<toolkit::TextField>("Your name");
      name.setText(request_.fullName);
      name.setOnChange([this](const std::string& value) { request_.fullName = value; });
      auto& user = fields.emplace<toolkit::TextField>("User name (lowercase)");
      user.setText(request_.username);
      user.setOnChange([this](const std::string& value) { request_.username = value; });
      auto& password =
          fields.emplace<toolkit::TextField>("Password", toolkit::TextFieldKind::Password);
      auto& repeated =
          fields.emplace<toolkit::TextField>("Repeat password", toolkit::TextFieldKind::Password);
      auto& create = fields.emplace<toolkit::Button>("Finish setup", toolkit::ButtonStyle::Filled);
      create.setOnClick([this, &password, &repeated] { apply(password.text(), repeated.text()); });
      return screen;
    }
    case Step::Applying: {
      auto screen = frame("Setting up", {});
      screen->top().emplace<toolkit::ProgressBar>();
      text(screen->rows(),
           "Creating your account and preparing the language. This can take a minute.",
           toolkit::ColorRole::TextSecondary);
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
    go(Step::Account, toolkit::Transition::None);
    return;
  }
  busy_ = true;
  // The fields go with the screen, which wipes them.
  go(Step::Applying, toolkit::Transition::Forward);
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
        go(Step::Account, toolkit::Transition::Back);
        return;
      }
      const auto finished = finished_;
      finished(request_.username, std::move(*shared));
    });
  });
}

}  // namespace veyrune::interface
