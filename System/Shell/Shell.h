// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Foundation/MainLoop.h"
#include "Foundation/Result.h"
#include "Graphics/Display.h"
#include "Icons/Loader.h"
#include "Services/Applications.h"
#include "Services/Audio.h"
#include "Services/Authorization.h"
#include "Services/Bluetooth.h"
#include "Services/Display.h"
#include "Services/Login.h"
#include "Services/Network.h"
#include "Services/Notifications.h"
#include "Services/OnScreenKeyboard.h"
#include "Services/Power.h"
#include "Shell/Banner.h"
#include "Shell/Bars.h"
#include "Shell/Clock.h"
#include "Shell/ControlCenter.h"
#include "Shell/Home.h"
#include "Shell/Images.h"
#include "Shell/Navigation.h"
#include "Shell/Prompt.h"
#include "Shell/Switcher.h"
#include "Shell/Window.h"

namespace veyrune::shell {

// The services that the shell shows and controls. They must outlive it.
struct ShellServices {
  services::Applications& applications;
  services::Network& network;
  services::Audio& audio;
  services::Power& power;
  services::Display& backlight;
  services::Bluetooth& bluetooth;
  services::Login& login;
  services::Notifications& notifications;
  services::OnScreenKeyboard& keyboard;
};

// The surfaces of the shell: it keeps them in step with the services, the
// windows of the applications and what the user does. It is also the polkit
// agent of the session, once logind names it.
class Shell {
 public:
  // Fails without toplevel management. display and loader must outlive it.
  static foundation::Result<std::unique_ptr<Shell>> create(foundation::MainLoop& loop,
                                                           graphics::Display& display,
                                                           icons::Loader& loader,
                                                           ShellServices services);
  Shell(const Shell&) = delete;
  Shell& operator=(const Shell&) = delete;

  const Navigation& navigation() const { return navigation_; }

  // The surfaces and their views, also for tests that touch them.
  Window& statusWindow() { return *status_; }
  Window& gestureWindow() { return *gesture_; }
  Window& homeWindow() { return *home_; }
  Window& switcherWindow() { return *switcher_; }
  Window& shadeWindow() { return *shade_; }
  Window& bannerWindow() { return *banner_; }
  // Null while there is nothing to ask.
  Window* promptWindow() { return prompt_.get(); }
  HomeScreen& home() { return *homeView_; }
  Switcher& switcher() { return *switcherView_; }
  ControlCenter& controlCenter() { return *shadeView_; }

 private:
  struct PromptKey {
    bool polkit = false;
    std::uint64_t id = 0;
    bool secret = true;
    bool operator==(const PromptKey&) const = default;
  };

  Shell(foundation::MainLoop& loop, graphics::Display& display, icons::Loader& loader,
        ShellServices services);

  void createWindows();
  void connectViews();
  void connectServices();
  // Brings the views and surfaces up to date, soon.
  void schedule();
  void apply();
  void refreshStatus();
  void refreshHome();
  void refreshSwitcher();
  void refreshShade();
  void refreshNetworks();
  void refreshBanner();
  void refreshPrompt();
  void showPrompt(const PromptKey& key);
  void showSurfaces();

  void setScale(float scale);
  void goHome();
  void openSwitcher();
  void select(std::uint64_t id);
  void pull(float edge);
  void launch(const std::string& id);
  void toggle(ControlCenter::ToggleId id, bool on);
  void slide(ControlCenter::SliderId id, float value);
  void act(ControlCenter::ActionId id);
  void submitPrompt();
  void cancelPrompt();
  // Shows a failure of a control; closes the control center after a success
  // if closeAfter.
  services::Completion report(std::string what, bool closeAfter = false);
  // Ignores a late answer of a service once the shell is gone.
  services::Completion guard(services::Completion completion);
  // The colour of the symbols on a toggle or slider that is filled or not.
  SkColor tint(bool filled) const;

  foundation::MainLoop& loop_;
  graphics::Display& display_;
  icons::Loader& loader_;
  ShellServices services_;
  const ui::Appearance appearance_ = ui::Appearance::darkGraphite();
  Images images_;
  Navigation navigation_;
  Screen shownScreen_ = Screen::Home;
  bool shadeOpen_ = false;

  StatusBar* statusView_ = nullptr;
  HomeScreen* homeView_ = nullptr;
  Switcher* switcherView_ = nullptr;
  ControlCenter* shadeView_ = nullptr;
  Banner* bannerView_ = nullptr;
  Prompt* promptView_ = nullptr;
  std::unique_ptr<Window> status_;
  std::unique_ptr<Window> gesture_;
  std::unique_ptr<Window> home_;
  std::unique_ptr<Window> switcher_;
  std::unique_ptr<Window> shade_;
  std::unique_ptr<Window> banner_;
  std::unique_ptr<Window> prompt_;
  std::optional<services::Notification> notification_;  // in the banner
  std::optional<PromptKey> promptKey_;
  std::optional<services::AuthenticationRequest> request_;  // in the prompt

  ControlCenter::NetworkIcons networkIcons_;
  std::array<ImageSlot, 3> statusImages_;
  std::map<std::string, ImageSlot> applicationImages_;  // by id
  std::map<std::uint64_t, ImageSlot> taskImages_;
  std::map<std::string, ImageSlot> shadeImages_;  // by what they are on
  ImageSlot bannerImage_;

  std::unique_ptr<graphics::Toplevels> toplevels_;
  std::unique_ptr<services::Authorization> authorization_;
  std::vector<services::Subscription> subscriptions_;
  std::unique_ptr<Clock> clock_;
  bool scheduled_ = false;
  foundation::Source applyTask_;
  foundation::Source homeMessageTimer_;
  foundation::Source shadeMessageTimer_;
  foundation::Source sliderTimer_;
  std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

}  // namespace veyrune::shell
