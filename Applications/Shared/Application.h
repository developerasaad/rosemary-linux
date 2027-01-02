// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// What Veyrune's own applications share: a root view with the shared dialogs,
// menus and short messages, one instance for each application that is asked to
// present destinations, and a window that follows the system, shows nothing
// until what it was asked for is ready, and minimizes when Back has nowhere left
// to go.
#pragma once
#include <gio/gio.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "Foundation/Handle.h"
#include "Foundation/MainLoop.h"
#include "Foundation/Result.h"
#include "Foundation/Signal.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/Overlays.h"
#include "Interface/Components/Panel.h"
#include "Interface/Toolkit/Icons/Images.h"
#include "Interface/Toolkit/Theme/Appearance.h"
#include "Interface/Toolkit/Transient.h"
#include "Interface/Toolkit/View.h"
#include "Interface/Toolkit/Window.h"
#include "Services/Configuration/Theme.h"
#include "include/core/SkColor.h"

namespace veyrune::apps {

// The content of an application's window, with its overlays and messages above
// it. What is not edge to edge is placed clear of what the system covers.
class Root final : public toolkit::View {
 public:
  explicit Root(foundation::MainLoop& loop);

  template <typename T>
  T& setContent(std::unique_ptr<T> content) {
    return static_cast<T&>(content_->add(std::move(content)));
  }
  toolkit::Dialogs& dialogs() { return overlays_->dialogs(); }
  toolkit::Menus& menus() { return overlays_->menus(); }
  toolkit::NameEditor& names() { return overlays_->names(); }
  // For content whose screens keep clear of the system themselves, so that their
  // backgrounds reach behind the system bars and move with them.
  void setEdgeToEdge() {
    edgeToEdge_ = true;
    requestLayout();
  }
  // What of the window the system covers. The content keeps clear of it; the
  // background reaches behind it.
  void setInsets(const toolkit::Insets& insets);
  // The colour behind the content, when it is not the appearance's background.
  void setBackground(SkColor color) { background_ = color; }
  void showMessage(const std::string& message);

  // Called when Back finds nothing to close or to go back to.
  void setOnBackExhausted(std::function<void()> callback) { backExhausted_ = std::move(callback); }
  // Escape and the back gesture close what floats first, then go back in the
  // content.
  bool handleKey(const toolkit::KeyEvent& event) override;
  void paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const override;

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  foundation::MainLoop& loop_;
  toolkit::View* content_ = nullptr;
  toolkit::Transient* message_ = nullptr;
  toolkit::Label* messageText_ = nullptr;
  toolkit::Overlays* overlays_ = nullptr;
  toolkit::Insets insets_;
  bool edgeToEdge_ = false;
  std::optional<SkColor> background_;
  std::function<void()> backExhausted_;
  foundation::Source timer_;
};

// One process for each application. A second start hands its destination and its
// activation token to the first and ends; the system asks the same of a running
// application itself.
class Instance {
 public:
  // present receives each request: the destination, empty to keep what is shown,
  // and the token that lets the window come to the front.
  using Present = std::function<void(const std::string& destination, const std::string& token)>;
  Instance(const std::string& id, Present present);

  // True when another process has the application, and now has the request.
  // Without the session bus there is no telling, and nothing may start.
  foundation::Result<bool> forward(const std::string& destination);

 private:
  Present present_;
  foundation::GObjectPtr<GApplication> application_;
};

// An application's window in step with the system: the theme and the scale of its
// display, each shown whole once its images are decoded; nothing drawn until
// what was asked for is ready; and minimized, not closed, when Back is spent.
class WindowPresenter {
 public:
  // Calls done once the content is ready to be shown. It is called once the
  // window has its size and the content is laid out in it.
  using Ready = std::function<void(std::function<void()> done)>;

  // images may be null for content without any.
  WindowPresenter(foundation::MainLoop& loop, toolkit::Window& window, Root& root,
                  interface::Images* images, services::SystemTheme& theme);
  WindowPresenter(const WindowPresenter&) = delete;
  WindowPresenter& operator=(const WindowPresenter&) = delete;

  // Draws the window as it now is, once ready calls done and its images are
  // there or after a deadline, and then comes to the front with token. Until then
  // a new window is not shown, so that the launch's splash stays in its place,
  // and a window on show keeps showing what it showed.
  void present(const Ready& ready, std::string token);

 private:
  void showTheme();
  void prepare(unsigned request, const Ready& ready);
  void finish(unsigned request);

  foundation::MainLoop& loop_;
  toolkit::Window& window_;
  interface::Images* images_;
  services::SystemTheme& theme_;
  std::string token_;
  unsigned request_ = 0;  // of the latest presentation
  bool presenting_ = false;
  bool shown_ = false;  // a presentation has finished
  foundation::Source themeDeadline_;
  foundation::Source presentDeadline_;
  std::shared_ptr<const bool> alive_ = std::make_shared<const bool>(true);
  services::Subscription themed_;
};

toolkit::Appearance appearanceFor(bool dark);

}  // namespace veyrune::apps
