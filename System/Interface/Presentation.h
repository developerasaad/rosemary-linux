// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The root of the system's graphical presentation. It owns the compositor's
// layers, composes the screens and overlays, and coordinates navigation, the
// on-screen keyboard and the transitions. It decides nothing about the system:
// the core owns the services and the lifecycle, and reports the state to show.
#pragma once

#include <cstdint>
#include <ctime>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "Core/Core.h"
#include "Foundation/MainLoop.h"
#include "Foundation/Result.h"
#include "Graphics/Compositor/Compositor.h"
#include "Graphics/DisplayGeometry.h"
#include "Interface/Components/ApplicationHeader.h"
#include "Interface/Presentation/Applications.h"
#include "Interface/Presentation/Clock.h"
#include "Interface/Presentation/Context.h"
#include "Interface/Presentation/Views.h"
#include "Interface/Toolkit/Animation/Animator.h"
#include "Interface/Toolkit/Icons/Loader.h"
#include "Interface/Toolkit/LayerHost.h"

namespace veyrune::screens {

class Home;
class LockScreen;
class QuickSettings;
class StatusBar;
class VolumePanel;

class Presentation final : public graphics::CompositorDelegate, public core::Shell {
 public:
  struct Options {
    float scale = 1;
    // The applications the root opens; the composition root provides them.
    Applications applications = {};
    // The opening of the display, such as a camera, in panel pixels. Empty when the
    // display has none.
    SkIRect opening = SkIRect::MakeEmpty();
  };

  static foundation::Result<std::unique_ptr<Presentation>> create(foundation::MainLoop& loop,
                                                                  Options options,
                                                                  core::Core& core);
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

  // What the core asks the presentation to show.
  void showLock() override;
  void hideLock() override;
  void setLockBusy(bool busy) override;
  void showLockMessage(const std::string& message) override;
  void setDisplayOn(bool on) override;
  bool idleInhibited() const override;
  void showPowerMenu() override;
  void showMessage(const std::string& message) override;

 private:
  enum class Front { Home, Settings, Terminal, Application, Setup, Nothing };

  Presentation(foundation::MainLoop& loop, Options options, core::Core& core);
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
  graphics::DisplayGeometry geometry() const;
  void arrange();
  void updateKeyboard();
  void updateOverlay();
  void updateStatus();
  void type(const ui::KeyEvent& event);
  void hideKeyboard();

  // Overlays.
  void openQuickSettings();
  void closeQuickSettings();
  void closeOverlays();
  void showVolume();
  void refreshBanner();
  void refreshPrompts();
  void applyPreferences();
  void tell(const std::tm& time);

  // The lock screen, and the notices of the lock.
  void unlockRequested(auth::Secret password);
  void refreshLockNotifications();

  foundation::MainLoop& loop_;
  Options options_;
  core::Core& core_;

  // The services belong to the core. The presentation reads and changes them
  // through these references, and holds no state of its own about them.
  services::Applications& applications_;
  services::Network& network_;
  services::Audio& audio_;
  services::Power& power_;
  services::Display& backlight_;
  services::Bluetooth& bluetooth_;
  services::Login& login_;
  services::Notifications& notifications_;
  services::SystemSettings& system_;
  services::Preferences& preferences_;
  auth::PasswordChange& password_;

  std::unique_ptr<graphics::Compositor> compositor_;
  std::unique_ptr<icons::Loader> loader_;
  std::unique_ptr<Images> images_;
  std::unique_ptr<Context> context_;

  std::unique_ptr<ui::LayerHost> screenLayer_;
  std::unique_ptr<ui::LayerHost> barsLayer_;
  std::unique_ptr<ui::LayerHost> overlayLayer_;
  std::unique_ptr<ui::LayerHost> keyboardLayer_;
  std::unique_ptr<ui::LayerHost> headerLayer_;
  ScreenRoot* screenRoot_ = nullptr;
  ApplicationHeader* header_ = nullptr;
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
  foundation::Source promptTimer_;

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
