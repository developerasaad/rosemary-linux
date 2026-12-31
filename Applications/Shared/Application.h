// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// What Veyrune's own applications share: a root view with the shared dialog and
// short messages, one instance for each application, and the icons.
#pragma once

#include <gio/gio.h>

#include <functional>
#include <memory>
#include <string>

#include "Foundation/Handle.h"
#include "Foundation/MainLoop.h"
#include "Interface/Components/Dialog.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/Panel.h"
#include "Interface/Toolkit/Theme/Appearance.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::apps {

// The content of an application's window, with its dialogs and messages above it.
class Root final : public toolkit::View {
 public:
  explicit Root(foundation::MainLoop& loop);

  template <typename T>
  T& setContent(std::unique_ptr<T> content) {
    return static_cast<T&>(content_->add(std::move(content)));
  }
  toolkit::Dialogs& dialogs() { return *dialogs_; }
  void showMessage(const std::string& message);

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  foundation::MainLoop& loop_;
  toolkit::View* content_ = nullptr;
  toolkit::Panel* message_ = nullptr;
  toolkit::Label* messageText_ = nullptr;
  toolkit::Dialogs* dialogs_ = nullptr;
  foundation::Source timer_;
};

// One process for each application. A second start hands its argument to the
// first and ends.
class Instance {
 public:
  Instance(const std::string& id, std::function<void(const std::string&)> open);
  // True when another process has the application, and now has the argument.
  bool forward(const std::string& argument);

 private:
  std::function<void(const std::string&)> open_;
  foundation::GObjectPtr<GApplication> application_;
};

toolkit::Appearance appearanceFor(bool dark);

}  // namespace veyrune::apps
