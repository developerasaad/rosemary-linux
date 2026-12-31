// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// First-run setup: language, region, Wi-Fi (optional) and the account. It is a
// screen of the system, not an environment of its own. Nothing is changed until
// the last step, which the privileged setup service carries out as a whole.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <thread>

#include "Interface/Components/Context.h"
#include "Interface/Components/ScreenHeader.h"
#include "Interface/Toolkit/ScreenStack.h"
#include "Interface/Toolkit/View.h"
#include "Services/Authentication/Secret.h"
#include "Services/Configuration/Setup/Setup.h"

namespace veyrune::interface {

class SetupAssistant final : public toolkit::View {
 public:
  using Finished = std::function<void(std::string user, auth::Secret password)>;

  SetupAssistant(Context& context, float topInset, Finished finished);
  ~SetupAssistant() override;

  // Goes to the previous step; false on the first one and while setting up.
  bool back();

 private:
  enum class Step { Language, Region, Network, Account, Applying };

  void go(Step step, toolkit::Transition transition);
  std::unique_ptr<toolkit::View> make(Step step);
  std::unique_ptr<toolkit::ListScreen> frame(const std::string& title, std::function<void()> back);
  void apply(const std::string& password, const std::string& repeated);

  Context& context_;
  float topInset_;
  Step step_ = Step::Language;
  Finished finished_;
  toolkit::ScreenStack* stack_ = nullptr;
  setup::Request request_{.locale = "en_US.UTF-8", .timezone = "Etc/UTC"};
  std::string error_;
  bool busy_ = false;
  std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
  std::jthread worker_;
};

}  // namespace veyrune::interface
