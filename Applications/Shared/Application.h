// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// What Veyrune's own applications share: a root view with the shared dialog and
// short messages, one instance for each application, and the icons.
#pragma once

#include <gio/gio.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "Foundation/Handle.h"
#include "Foundation/MainLoop.h"
#include "Foundation/Result.h"
#include "Interface/Components/Dialog.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/Panel.h"
#include "Interface/Toolkit/Theme/Appearance.h"
#include "Interface/Toolkit/Transient.h"
#include "Interface/Toolkit/View.h"
#include "include/core/SkColor.h"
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
  // What of the window the system covers. The content keeps clear of it; the
  // background reaches behind it.
  void setInsets(const toolkit::Insets& insets);
  // The colour behind the content, when it is not the appearance's background.
  void setBackground(SkColor color) { background_ = color; }
  void showMessage(const std::string& message);

  // Escape and the back gesture close a dialog first, then go back in the content.
  bool handleKey(const toolkit::KeyEvent& event) override;
  void paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const override;

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  foundation::MainLoop& loop_;
  toolkit::View* content_ = nullptr;
  toolkit::Transient* message_ = nullptr;
  toolkit::Label* messageText_ = nullptr;
  toolkit::Dialogs* dialogs_ = nullptr;
  toolkit::Insets insets_;
  std::optional<SkColor> background_;
  foundation::Source timer_;
};

// One process for each application. A second start hands its argument and its
// activation token to the first and ends.
class Instance {
 public:
  // open receives a second start's argument; raise the token that lets the
  // window come to the front.
  Instance(const std::string& id, std::function<void(const std::string&)> open,
           std::function<void(const std::string& token)> raise);
  // True when another process has the application, and now has the request.
  // Without the session bus there is no telling, and nothing may start.
  foundation::Result<bool> forward(const std::string& argument);

 private:
  std::function<void(const std::string&)> open_;
  std::function<void(const std::string&)> raise_;
  foundation::GObjectPtr<GApplication> application_;
};

toolkit::Appearance appearanceFor(bool dark);

}  // namespace veyrune::apps
