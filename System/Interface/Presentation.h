// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The root of the system's interface. It owns the services, the compositor and
// the layers; composes the screens and overlays; coordinates navigation, the
// on-screen keyboard, locking and power. Screens do not know each other.
#pragma once

#include <cstdint>
#include <ctime>
#include <filesystem>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "Foundation/MainLoop.h"
#include "Foundation/Result.h"
#include "Graphics/Compositor/Compositor.h"
#include "Interface/Toolkit/Animation/Animator.h"
#include "Interface/Toolkit/Icons/Loader.h"
#include "Interface/Presentation/Applications.h"
#include "Interface/Toolkit/LayerHost.h"
#include "Services/Applications/Applications.h"
#include "Services/Audio/Audio.h"
#include "Services/Authentication/Greetd.h"
#include "Services/Authentication/LockMachine.h"
#include "Services/Authentication/Pam.h"
#include "Services/Authentication/Password.h"
#include "Services/Authentication/Authorization.h"
#include "Services/Network/Bluetooth.h"
#include "Services/Display/Display.h"
#include "Services/Power/Login.h"
#include "Services/Network/Network.h"
#include "Services/Notifications/Notifications.h"
#include "Services/Power/Power.h"
#include "Services/Configuration/Preferences.h"
#include "Services/Configuration/SystemSettings.h"
#include "Interface/Presentation/Clock.h"
#include "Interface/Presentation/Context.h"
#include "Interface/Toolkit/Icons/Images.h"
#include "Interface/Presentation/Views.h"

namespace veyrune::screens {

class Home;
class LockScreen;
class QuickSettings;
class StatusBar;
class VolumePanel;

class Presentation final : public graphics::CompositorDelegate {
 public:
  struct Options {
    // The login screen that greetd runs, instead of a user's session.
    bool greeter = false;
    bool setup = false;  // the system has no account yet
    std::string greetdSocket = {};
    auth::SessionCommand session = {};
    float scale = 1;
    // The applications the root opens; the composition root provides them.
    Applications applications = {};
  };

  static foundation::Result<std::unique_ptr<Presentation>> create(foundation::MainLoop& loop,
                                                                  Options options);
  ~Presentation() override;

  foundation::Result<void> start();
  const std::string& socket() const { return compositor_->socket(); }
  std::string x11Display() const { return compositor_->x11Display(); }
  // One line of the test control: "tap X Y", "open NAME", "key NAME" and such.
  void control(const std::string& line);

  void outputChanged(SkISize size, float scale) override;
  bool key(const graphics::KeyEvent& event) override;
  bool userInput() override;
  void windowsChanged() override;
  void textInputChanged() override;

 private:
  enum class Front { Home, Settings, Terminal, Application, Setup, Nothing };

  Presentation(foundation::MainLoop& loop, Options options);
  foundation::Result<void> initialize();
  void createViews();
  void connectServices();

  // Navigation.
  void showHome(ui::Transition transition);
  void openSettings(const std::string& screen);
  void openTerminal();
  void launch(const std::string& id);
  void showApplication(bool opening);
  void closeFront();
  void animateWindow();

  // Layout of the layers, and the keyboard.
  void arrange();
  void updateKeyboard();
  void updateOverlay();
  void updateStatus();
  void type(const ui::KeyEvent& event);
  void hideKeyboard();

  // Overlays.
  void openQuickSettings();
  void closeQuickSettings();
  void showPowerMenu();
  void closeOverlays();
  void showVolume();
  void showMessage(const std::string& message);
  void refreshBanner();
  void refreshPrompts();
  void applyPreferences();
  void tell(const std::tm& time);

  // Locking and power.
  void runLock(const auth::LockMachine::Commands& commands);
  void showLock();
  void hideLock();
  void unlockRequested(auth::Secret password);
  void refreshLockNotifications();
  void setDisplayOn(bool on);
  void restartIdle();
  void powerPressed(bool pressed);

  foundation::MainLoop& loop_;
  Options options_;

  // The services, each the one source of truth for its capability.
  services::Applications applications_;
  services::Network network_;
  services::Audio audio_;
  services::Power power_;
  services::Display backlight_;
  services::Bluetooth bluetooth_;
  services::Login login_;
  services::Notifications notifications_;
  services::SystemSettings system_;
  services::Preferences preferences_;
  auth::PasswordChange password_;

  std::unique_ptr<graphics::Compositor> compositor_;
  std::unique_ptr<icons::Loader> loader_;
  std::unique_ptr<Images> images_;
  std::unique_ptr<Context> context_;

  std::unique_ptr<ui::LayerHost> screenLayer_;
  std::unique_ptr<ui::LayerHost> barsLayer_;
  std::unique_ptr<ui::LayerHost> overlayLayer_;
  std::unique_ptr<ui::LayerHost> keyboardLayer_;
  ScreenRoot* screenRoot_ = nullptr;
  OverlayRoot* overlay_ = nullptr;
  StatusBar* status_ = nullptr;
  StatusBar* lockStatus_ = nullptr;
  LockScreen* lock_ = nullptr;
  QuickSettings* quickSettings_ = nullptr;
  VolumePanel* volume_ = nullptr;
  Home* home_ = nullptr;  // while it is in front

  std::unique_ptr<Clock> clock_;
  Front front_ = Front::Nothing;
  SkISize size_ = SkISize::MakeEmpty();
  bool keyboardShown_ = false;
  bool keyboardManual_ = false;
  bool keyboardDismissed_ = false;
  std::set<std::uint64_t> knownWindows_;
  ui::Animator windowOpening_{1, 0.002F};
  foundation::Source windowTimer_;
  foundation::Source openingTimer_;
  foundation::Source sleepTimer_;
  foundation::Source promptTimer_;

  // Locking. The machine decides, the authenticator alone can unlock.
  auth::LockMachine machine_;
  std::unique_ptr<auth::Authenticator> authenticator_;
  auth::GreetdAuthenticator* greetd_ = nullptr;
  std::optional<auth::Secret> entered_;
  bool displayOn_ = true;
  foundation::Source idle_;
  std::int64_t idleArmed_ = 0;
  foundation::Source longPress_;
  bool longPressed_ = false;

  std::unique_ptr<services::Authorization> authorization_;
  std::string promptKey_;
  std::uint64_t prompt_ = 0;
  std::uint32_t bannerShown_ = 0;
  ImageSlot bannerIcon_;
  foundation::Source bannerTimer_;
  foundation::Source volumeTimer_;
  foundation::Source messageTimer_;
  std::vector<services::Subscription> subscriptions_;
  bool closing_ = false;
};

}  // namespace veyrune::screens
