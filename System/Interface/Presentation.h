// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The root of the system's graphical interface, a client of the compositor. It
// owns the interface's surfaces and the system's services, composes the screens
// and overlays, and coordinates the on-screen keyboard. The compositor owns the
// windows, the gestures and the lock and reports their state; the core behind it
// decides about the system's lifecycle. This shows that state and asks for
// changes. The compositor may end this process and start it again at any time.
#pragma once

#include <array>
#include <cstdint>
#include <ctime>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "Foundation/DisplayConfig.h"
#include "Foundation/FileSelection.h"
#include "Foundation/MainLoop.h"
#include "Foundation/Result.h"
#include "Interface/Components/Context.h"
#include "Interface/Components/Transfers/ConflictWatch.h"
#include "Interface/Components/Transfers/FileCommands.h"
#include "Interface/Presentation/Activation.h"
#include "Interface/Presentation/Clock.h"
#include "Interface/Presentation/CompositorLink.h"
#include "Interface/Presentation/InputMethod.h"
#include "Interface/Presentation/Views.h"
#include "Interface/Toolkit/Icons/Loader.h"
#include "Interface/Toolkit/Surface.h"
#include "Services/Authentication/Authorization.h"
#include "Services/Configuration/Theme.h"
#include "Services/Flashlight/Flashlight.h"
#include "Services/Storage/FileOperations.h"

namespace veyrune::interface {

class Banner;
class Home;
class NavigationBar;
class Recents;
class SetupAssistant;
class StatusBar;
class VolumePanel;

class Presentation {
 public:
  struct Options {
    foundation::DisplayConfig display = {};
    // The program that shows Settings at a screen named by its argument.
    std::string settingsProgram = {};
  };

  // The loop, the display, the link and the input method must outlive the result.
  static foundation::Result<std::unique_ptr<Presentation>> create(foundation::MainLoop& loop,
                                                                  toolkit::Display& display,
                                                                  CompositorLink& link,
                                                                  InputMethod& inputMethod,
                                                                  Options options);
  ~Presentation();
  Presentation(const Presentation&) = delete;
  Presentation& operator=(const Presentation&) = delete;

 private:
  // The parts of one overlay that change together. The session has one, and the
  // lock screen one of its own, while it exists.
  struct Panels {
    OverlayRoot* root = nullptr;
    StatusBar* status = nullptr;
    StatusBar* shadeStatus = nullptr;  // at the top of the shade
    VolumePanel* volume = nullptr;
  };

  Presentation(foundation::MainLoop& loop, toolkit::Display& display, CompositorLink& link,
               InputMethod& inputMethod, Options options);
  foundation::Result<void> initialize();
  foundation::Result<void> createSurfaces();
  // Fills an overlay with its shade and panels; restricted for the lock screen.
  void fill(Panels& panels, bool restricted);
  std::unique_ptr<StatusBar> makeStatusBar();
  // The status bar that the shade is pulled from.
  std::unique_ptr<StatusBar> makePullableStatusBar(bool restricted);
  std::array<StatusBar*, 4> statusBars() const;
  // Those that exist, the others null.
  std::array<toolkit::Surface*, 6> surfaces() const;
  void connectLink();
  void connectServices();

  // The state that the compositor reports.
  void applyMode();
  void setFront(Front front);
  void windowsChanged();
  void showLock();
  void hideLock();
  void finishUnlock();
  void dropLock();
  void displayChanged(bool on);
  void sendDrawn();

  // The on-screen keyboard and the overlay surface.
  void updateKeyboard();
  // The room that the navigation indicator keeps at the bottom.
  int navigationInset() const;
  void dismissKeyboard();
  void updateOverlay();
  void type(const toolkit::KeyEvent& event);

  // Overlays.
  Panels& front();
  bool sessionModal() const;
  // left: from the side of the notifications, rather than the controls.
  void beginPull(bool restricted, bool left);
  void closeShade(bool restricted);
  void dismissSessionOverlays();
  // Closes what is on top, as the back gesture and Escape do.
  void closeTop();
  void sendTakesBack();
  void sendThemeColors();
  void showPowerMenu();
  // Asks the question of a file operation; 0 for the first that waits.
  void resolveOperation(std::uint64_t id);
  void showTransfers();
  // Files from home on the clipboard, and what becomes of a pasted cut.
  void putOnClipboard(const foundation::FileSelection& selection);
  void followPastes();
  void changeVolume(int direction);
  void showVolume();
  void showMessage(const std::string& message);
  void refreshBanner();
  // The icon of the banner shown, in the appearance shown.
  void loadBannerIcon();
  void refreshPrompts();
  void refreshLockNotifications();

  void createAuthorization();
  sk_sp<SkImage> labelImage(const std::string& name) const;
  void sendApplications();
  void applyPreferences();
  // Shows every surface in the device's theme at once, once its images are
  // there; showTheme() ends the wait for them.
  void applyTheme();
  void showTheme();
  void tell(const std::tm& time);
  const toolkit::Appearance& appearance() const { return appearance_; }
  // One line of the test control.
  void control(const std::string& line);

  foundation::MainLoop& loop_;
  toolkit::Display& display_;
  CompositorLink& link_;
  InputMethod& inputMethod_;
  Options options_;
  SkIRect opening_ = SkIRect::MakeEmpty();
  float statusHeight_ = 0;
  toolkit::Appearance appearance_;

  // The services of the system, one object for each capability. The views read
  // and change them through references, and keep no state of their own.
  services::Applications applications_;
  services::Network network_;
  services::Audio audio_;
  services::Power power_;
  services::Display backlight_;
  services::Flashlight flashlight_;
  services::Bluetooth bluetooth_;
  services::Login login_;
  services::Notifications notifications_;
  services::SystemSettings system_;
  services::Preferences preferences_;
  services::SystemTheme theme_;
  auth::PasswordChange password_;
  std::unique_ptr<services::Authorization> authorization_;

  // The files on the clipboard, as the compositor last told.
  std::optional<foundation::FileSelection> clipboard_;
  std::uint32_t clipboardGeneration_ = 0;
  // Operations started from home, whose questions are asked by themselves.
  std::set<std::uint64_t> homeOperations_;
  std::set<std::uint64_t> followedPastes_;
  std::unique_ptr<services::FileOperations> operations_;
  std::unique_ptr<icons::Loader> loader_;
  std::unique_ptr<Images> images_;
  std::unique_ptr<Context> context_;
  std::unique_ptr<Activation> activation_;
  std::unique_ptr<FileCommands> commands_;
  std::unique_ptr<ConflictWatch> conflicts_;

  // Views, borrowed from the surfaces that own them.
  ScreenRoot* screenRoot_ = nullptr;
  Home* home_ = nullptr;
  SetupAssistant* assistant_ = nullptr;
  Recents* recents_ = nullptr;
  NavigationBar* navigationBar_ = nullptr;
  Panels session_;
  LockRoot* lockRoot_ = nullptr;
  Panels lockPanels_;

  std::unique_ptr<toolkit::Surface> screen_;
  std::unique_ptr<toolkit::Surface> status_;
  std::unique_ptr<toolkit::Surface> navigation_;
  std::unique_ptr<toolkit::Surface> overlay_;
  std::unique_ptr<toolkit::Surface> keyboard_;
  KeyboardPanel* keyboardPanel_ = nullptr;
  bool keyboardShown_ = false;  // or sliding in
  toolkit::KeyboardPurpose keyboardPurpose_ = toolkit::KeyboardPurpose::Text;
  std::unique_ptr<toolkit::SessionLock> sessionLock_;
  std::unique_ptr<toolkit::Surface> lockSurface_;

  // What the compositor reported.
  bool ready_ = false;
  graphics::SessionMode mode_ = graphics::SessionMode::Session;
  std::string user_;
  bool locked_ = false;
  Front front_ = Front::Home;

  bool drawnSent_ = false;
  bool overlayModal_ = false;
  bool pulling_ = false;
  struct Sent {
    std::string label;
    std::uint32_t icon = 0;
    SkIRect area = SkIRect::MakeEmpty();
  };
  std::map<std::string, Sent> sent_;  // what the compositor has of each application

  std::unique_ptr<Clock> clock_;
  std::string promptKey_;
  std::uint64_t prompt_ = 0;
  std::uint32_t bannerShown_ = 0;
  // The banner that the session overlay holds, and the icon it names.
  Banner* banner_ = nullptr;
  std::string bannerAppIcon_;
  ImageSlot bannerIcon_;
  foundation::Source applicationsTimer_;
  foundation::Source promptTimer_;
  foundation::Source bannerTimer_;
  foundation::Source volumeTimer_;
  foundation::Source messageTimer_;
  foundation::Source unlockTimer_;
  foundation::Source themeTimer_;
  std::vector<services::Subscription> subscriptions_;
};

}  // namespace veyrune::interface
