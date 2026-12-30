// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Presentation.h"

#include <glib.h>
#include <string.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <ctime>
#include <sstream>
#include <utility>

#include "Interface/Toolkit/Theme/Appearance.h"
#include "Services/Mapping.h"
#include "Services/Configuration/Setup/Setup.h"
#include "Interface/Screens/Home/Home.h"
#include "Interface/Screens/LockScreen/LockScreen.h"
#include "Interface/Components/Notifications/NotificationList.h"
#include "Interface/Components/Notifications/Banner.h"
#include "Interface/Components/PowerMenu.h"
#include "Interface/Components/QuickSettings/QuickSettings.h"
#include "Interface/Screens/SetupAssistant/SetupAssistant.h"
#include "Interface/Components/StatusBar.h"
#include "Interface/Components/VolumePanel.h"

namespace veyrune::screens {
namespace {

using namespace std::chrono_literals;

constexpr float kStatusHeight = StatusBar::kHeight;
constexpr auto kLongPress = 600ms;
constexpr auto kBannerTime = 5s;
constexpr auto kVolumeTime = 2500ms;
constexpr auto kMessageTime = 4s;
constexpr auto kLaunchTime = 15s;
constexpr auto kFrame = 16ms;
constexpr double kVolumeStep = 0.05;

ui::Appearance appearanceFor(bool dark) {
  return dark ? ui::Appearance::darkGraphite() : ui::Appearance::light();
}

std::string format(const std::tm& time, const char* pattern) {
  std::array<char, 64> text{};
  const std::size_t length = std::strftime(text.data(), text.size(), pattern, &time);
  return std::string(text.data(), length);
}

std::string lowercase(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](char c) { return static_cast<char>(g_ascii_tolower(c)); });
  return text;
}

}  // namespace

foundation::Result<std::unique_ptr<Presentation>> Presentation::create(foundation::MainLoop& loop,
                                                                       Options options) {
  std::unique_ptr<Presentation> presentation(new Presentation(loop, std::move(options)));
  if (auto ready = presentation->initialize(); !ready) {
    return ready.error();
  }
  return presentation;
}

Presentation::Presentation(foundation::MainLoop& loop, Options options)
    : loop_(loop),
      options_(std::move(options)),
      network_(loop),
      audio_(loop),
      notifications_(loop),
      preferences_(services::Preferences::userFile()) {}

Presentation::~Presentation() {
  // The compositor still reports closing windows as it goes.
  closing_ = true;
  subscriptions_.clear();
  clock_.reset();
  // The layers go before the compositor, and their views before the services.
  home_ = nullptr;
  keyboardLayer_.reset();
  overlayLayer_.reset();
  barsLayer_.reset();
  screenLayer_.reset();
}

foundation::Result<void> Presentation::initialize() {
  auto compositor = graphics::Compositor::create(
      loop_, *this, {.scale = options_.scale, .x11 = !options_.greeter});
  if (!compositor) {
    return compositor.error();
  }
  compositor_ = std::move(compositor).value();

  auto resolver = icons::Resolver::open(icons::IconPaths::system());
  if (!resolver) {
    return resolver.error();
  }
  loader_ = std::make_unique<icons::Loader>(loop_, std::move(resolver).value());
  images_ = std::make_unique<Images>(*loader_);
  images_->setScale(options_.scale);

  if (options_.greeter) {
    auto greetd =
        std::make_unique<auth::GreetdAuthenticator>(loop_, options_.greetdSocket, options_.session);
    greetd_ = greetd.get();
    authenticator_ = std::move(greetd);
  } else {
    authenticator_ =
        std::make_unique<auth::PamAuthenticator>(loop_, auth::kPamService, auth::currentUser());
  }

  createViews();
  connectServices();
  return {};
}

foundation::Result<void> Presentation::start() {
  if (auto started = compositor_->start(); !started) {
    return started.error();
  }
  clock_ = std::make_unique<Clock>(loop_, [this](const std::tm& time) { tell(time); });
  applyPreferences();
  if (options_.setup) {
    auto assistant = std::make_unique<SetupAssistant>(
        *context_, kStatusHeight, [this](std::string user, auth::Secret password) {
          greetd_->setUser(std::move(user));
          authenticator_->authenticate(std::move(password), [this](auth::Verdict verdict) {
            if (verdict == auth::Verdict::Success) {
              loop_.quit();
            } else {
              // The account exists now, so the lock screen takes over.
              runLock(machine_.start(true));
              showMessage("Sign in to continue");
            }
          });
        });
    screenRoot_->stack().show(std::move(assistant), ui::Transition::None);
    front_ = Front::Setup;
  } else if (options_.greeter) {
    runLock(machine_.start(true));
  } else {
    showHome(ui::Transition::None);
    // Unlocking continues into the session: the lock screen leaves over Home.
    overlay_->lock().show(false);
    updateOverlay();
    overlay_->lock().hide(true);
  }
  updateStatus();
  updateOverlay();
  restartIdle();
  return {};
}

void Presentation::createViews() {
  const ui::Appearance appearance = appearanceFor(preferences_.state().dark);

  auto screenRoot = std::make_unique<ScreenRoot>();
  screenRoot_ = screenRoot.get();
  screenRoot_->setOnEscape([this] { closeFront(); });
  screenLayer_ =
      std::make_unique<ui::LayerHost>(loop_, *compositor_, graphics::Band::Screen, appearance,
                                      std::move(screenRoot), [this] { updateKeyboard(); });

  auto overlayRoot = std::make_unique<OverlayRoot>();
  overlay_ = overlayRoot.get();
  overlay_->setOnEscape([this] { closeOverlays(); });

  context_ = std::make_unique<Context>(
      Context{.loop = loop_,
              .applications = applications_,
              .network = network_,
              .audio = audio_,
              .power = power_,
              .backlight = backlight_,
              .bluetooth = bluetooth_,
              .login = login_,
              .notifications = notifications_,
              .system = system_,
              .preferences = preferences_,
              .password = password_,
              .dialogs = overlay_->dialogs(),
              .images = *images_,
              .message = [this](std::string message) { showMessage(message); }});

  auto status = std::make_unique<StatusBar>(*context_);
  status_ = status.get();
  status_->setOnOpen([this] { openQuickSettings(); });
  status_->setOnClose([this] { closeFront(); });
  status_->setOnKeyboard([this] {
    keyboardManual_ = !keyboardShown_;
    keyboardDismissed_ = keyboardShown_;
    updateKeyboard();
  });
  barsLayer_ = std::make_unique<ui::LayerHost>(loop_, *compositor_, graphics::Band::Bars,
                                               appearance, std::move(status));

  // Overlays.
  auto lock = std::make_unique<LockScreen>();
  lock_ = lock.get();
  auto lockStatus = std::make_unique<StatusBar>(*context_);
  lockStatus_ = lockStatus.get();
  lock_->setStatus(std::move(lockStatus));
  lock_->setOnSubmit([this](auth::Secret secret) { unlockRequested(std::move(secret)); });
  lock_->setOnRevealed([this] { updateKeyboard(); });
  if (options_.greeter) {
    lock_->setUser(setup::firstRegularUser(), false);
  } else {
    lock_->setUser(auth::currentUser(), false);
  }
  overlay_->lock().set(std::move(lock));

  auto notifications = std::make_unique<NotificationList>(*context_);
  auto quickSettings = std::make_unique<QuickSettings>(
      *context_,
      QuickSettings::Actions{.close = [this] { closeQuickSettings(); },
                             .settings =
                                 [this](const std::string& screen) {
                                   closeQuickSettings();
                                   openSettings(screen);
                                 },
                             .lock =
                                 [this] {
                                   closeQuickSettings();
                                   runLock(machine_.lockSignal());
                                 },
                             .power =
                                 [this] {
                                   closeQuickSettings();
                                   showPowerMenu();
                                 }},
      std::move(notifications));
  quickSettings_ = quickSettings.get();
  overlay_->quickSettings().set(std::move(quickSettings));

  auto volume = std::make_unique<VolumePanel>(*context_);
  volume_ = volume.get();
  volume_->setOnUse(
      [this] { volumeTimer_ = loop_.after(kVolumeTime, [this] { overlay_->volume().hide(); }); });
  overlay_->volume().set(std::move(volume));

  overlay_->quickSettings().setOnHidden([this] { updateOverlay(); });
  overlay_->lock().setOnHidden([this] { updateOverlay(); });
  overlay_->volume().setOnHidden([this] { updateOverlay(); });
  overlay_->banner().setOnHidden([this] { updateOverlay(); });
  overlay_->power().setOnHidden([this] { updateOverlay(); });
  overlay_->dialogs().setOnChanged([this] {
    updateOverlay();
    updateKeyboard();
  });

  overlayLayer_ =
      std::make_unique<ui::LayerHost>(loop_, *compositor_, graphics::Band::Overlay, appearance,
                                      std::move(overlayRoot), [this] { updateKeyboard(); });

  keyboardLayer_ = std::make_unique<ui::LayerHost>(
      loop_, *compositor_, graphics::Band::Keyboard, appearance,
      std::make_unique<KeyboardPanel>([this](const ui::KeyEvent& event) { type(event); },
                                      [this] { hideKeyboard(); }));
}

void Presentation::connectServices() {
  subscriptions_.push_back(preferences_.changed().connect([this] { applyPreferences(); }));
  subscriptions_.push_back(notifications_.changed().connect([this] {
    refreshBanner();
    refreshLockNotifications();
  }));
  subscriptions_.push_back(network_.changed().connect([this] { refreshPrompts(); }));
  subscriptions_.push_back(bluetooth_.changed().connect([this] { refreshPrompts(); }));
  subscriptions_.push_back(login_.changed().connect([this] {
    const auto& state = login_.state();
    // The polkit agent of the session, once logind names it.
    if (!options_.greeter && !authorization_ && state && !state->session.empty()) {
      authorization_ = std::make_unique<services::Authorization>(loop_, state->session);
      subscriptions_.push_back(authorization_->changed().connect([this] { refreshPrompts(); }));
    }
  }));
  if (!options_.greeter) {
    login_.delaySleep();
    subscriptions_.push_back(login_.lockRequested().connect([this] {
      if (machine_.phase() == auth::LockPhase::Unlocked) {
        runLock(machine_.lockAndBlank());
      }
    }));
    subscriptions_.push_back(login_.sleepRequested().connect([this] {
      runLock(machine_.lockAndBlank());
      // The display is off, so nothing private shows as the system wakes.
      sleepTimer_ = loop_.after(100ms, [this] { login_.releaseSleepDelay(); });
    }));
  }
}

// Layout.

void Presentation::outputChanged(SkISize size, float scale) {
  if (closing_) {
    return;
  }
  size_ = size;
  images_->setScale(scale);
  screenLayer_->layer().setVisible(true);
  barsLayer_->layer().setVisible(true);
  arrange();
  updateStatus();
  updateOverlay();
}

void Presentation::arrange() {
  if (size_.isEmpty()) {
    return;
  }
  const int width = size_.width();
  const int height = size_.height();
  const int keyboard = keyboardShown_ ? static_cast<int>(KeyboardPanel::kHeight) : 0;
  const auto status = static_cast<int>(kStatusHeight);
  screenLayer_->layer().setBounds(SkIRect::MakeXYWH(0, 0, width, height - keyboard));
  barsLayer_->layer().setBounds(SkIRect::MakeXYWH(0, 0, width, status));
  overlayLayer_->layer().setBounds(SkIRect::MakeXYWH(0, 0, width, height - keyboard));
  keyboardLayer_->layer().setBounds(
      SkIRect::MakeXYWH(0, height - static_cast<int>(KeyboardPanel::kHeight), width,
                        static_cast<int>(KeyboardPanel::kHeight)));
  compositor_->setWindowArea(SkIRect::MakeXYWH(0, status, width, height - status - keyboard));
}

void Presentation::updateKeyboard() {
  if (!overlayLayer_ || !keyboardLayer_) {
    return;
  }
  const bool modal = overlay_->modal();
  const bool overlayText = overlayLayer_->wantsText() && overlayLayer_->layer().visible();
  const bool screenText = !modal && front_ != Front::Application && screenLayer_->wantsText();
  bool appText = false;
  if (!modal && front_ == Front::Application) {
    const bool wanted = compositor_->textInputWanted();
    if (!wanted) {
      keyboardDismissed_ = false;
    }
    appText = (wanted && !keyboardDismissed_) || keyboardManual_;
  }
  const bool show = displayOn_ && (overlayText || screenText || appText);
  if (show != keyboardShown_) {
    keyboardShown_ = show;
    keyboardLayer_->layer().setVisible(show);
    arrange();
  }
}

void Presentation::type(const ui::KeyEvent& event) {
  restartIdle();
  if (overlay_->modal()) {
    overlayLayer_->scene().key(event);
  } else if (front_ != Front::Application) {
    screenLayer_->scene().key(event);
  } else {
    compositor_->type(event);
  }
}

void Presentation::hideKeyboard() {
  keyboardManual_ = false;
  if (overlay_->modal()) {
    overlayLayer_->scene().focus(nullptr);
  } else if (front_ != Front::Application) {
    screenLayer_->scene().focus(nullptr);
  } else {
    keyboardDismissed_ = true;
  }
  updateKeyboard();
}

void Presentation::updateOverlay() {
  if (!overlayLayer_) {
    return;
  }
  const bool shown = overlay_->anything();
  if (shown != overlayLayer_->layer().visible()) {
    if (!shown) {
      overlayLayer_->scene().focus(nullptr);
    }
    overlayLayer_->layer().setVisible(shown);
  }
  updateKeyboard();
}

void Presentation::updateStatus() {
  std::string title;
  bool keyboard = false;
  if (front_ == Front::Settings) {
    title = "Settings";
  } else if (front_ == Front::Terminal) {
    title = "Terminal";
  } else if (front_ == Front::Application) {
    for (const graphics::Window& window : compositor_->windows()) {
      if (window.active) {
        title = !window.title.empty() ? window.title : window.appId;
      }
    }
    if (title.empty()) {
      title = "Application";
    }
    keyboard = true;
  }
  status_->setForeground(title, keyboard);
  status_->setSolid(front_ == Front::Application);
}

// Navigation.

void Presentation::showHome(ui::Transition transition) {
  compositor_->setWindowsVisible(false);
  if (front_ == Front::Home) {
    return;
  }
  auto home = std::make_unique<Home>(*context_, kStatusHeight,
                                     [this](const std::string& id) { launch(id); });
  home_ = home.get();
  front_ = Front::Home;
  keyboardManual_ = false;
  screenLayer_->scene().focus(nullptr);
  screenRoot_->stack().show(std::move(home), transition);
  updateStatus();
  updateKeyboard();
}

void Presentation::openSettings(const std::string& screen) {
  const bool already = front_ == Front::Settings;
  compositor_->setWindowsVisible(false);
  home_ = nullptr;
  front_ = Front::Settings;
  screenLayer_->scene().focus(nullptr);
  screenRoot_->stack().show(options_.applications.settings(*context_, kStatusHeight, screen),
                            already ? ui::Transition::None : ui::Transition::Open);
  updateStatus();
  updateKeyboard();
}

void Presentation::openTerminal() {
  if (front_ == Front::Terminal) {
    return;
  }
  std::unique_ptr<ui::View> terminal = options_.applications.terminal(ApplicationHost{
      .loop = loop_,
      .top = kStatusHeight,
      .copy = [this](std::string text) { compositor_->setClipboard(std::move(text)); },
      .paste =
          [this](std::function<void(std::string)> done) {
            compositor_->readClipboard(std::move(done));
          },
      .close =
          [this] {
            if (front_ == Front::Terminal) {
              showHome(ui::Transition::Close);
            }
          }});
  compositor_->setWindowsVisible(false);
  home_ = nullptr;
  front_ = Front::Terminal;
  screenRoot_->stack().show(std::move(terminal), ui::Transition::Open);
  updateStatus();
  updateKeyboard();
}

void Presentation::launch(const std::string& id) {
  if (id == Home::kSettings) {
    openSettings({});
    return;
  }
  if (id == Home::kTerminal) {
    openTerminal();
    return;
  }
  // A window of the application that is open already comes to the front.
  std::string base = id.ends_with(".desktop") ? id.substr(0, id.size() - 8) : id;
  for (const graphics::Window& window : compositor_->windows()) {
    if (lowercase(window.appId) == lowercase(base)) {
      compositor_->activate(window.id);
      showApplication(true);
      return;
    }
  }
  std::string name = base;
  if (const auto& entries = applications_.entries()) {
    for (const services::ApplicationEntry& entry : *entries) {
      if (entry.id == id) {
        name = entry.name;
      }
    }
  }
  if (home_) {
    home_->setOpening(name);
  }
  openingTimer_ = loop_.after(kLaunchTime, [this] {
    if (home_) {
      home_->setOpening({});
    }
  });
  applications_.launch(id, [this](const foundation::Result<void>& result) {
    if (!result) {
      showMessage(result.error().message);
      if (home_) {
        home_->setOpening({});
      }
    }
  });
}

void Presentation::showApplication(bool opening) {
  if (front_ != Front::Application) {
    keyboardManual_ = false;
    keyboardDismissed_ = false;
    screenLayer_->scene().focus(nullptr);
  }
  front_ = Front::Application;
  if (home_) {
    home_->setOpening({});
  }
  compositor_->setWindowsVisible(true);
  if (opening) {
    windowOpening_.set(0);
    windowOpening_.to(1, ui::Motion{}.standard);
    animateWindow();
  }
  updateStatus();
  updateKeyboard();
}

void Presentation::animateWindow() {
  const bool running = windowOpening_.advance(std::chrono::steady_clock::now());
  const float progress = std::clamp(windowOpening_.value(), 0.0F, 1.0F);
  compositor_->setWindowTransition(running ? 56 * (1 - progress) : 0, running ? progress : 1);
  if (running) {
    windowTimer_ = loop_.after(kFrame, [this] { animateWindow(); });
  }
}

void Presentation::closeFront() {
  switch (front_) {
    case Front::Application:
      for (const graphics::Window& window : compositor_->windows()) {
        if (window.active) {
          compositor_->close(window.id);
        }
      }
      break;
    case Front::Settings:
      showHome(ui::Transition::Close);
      break;
    case Front::Terminal:
      overlay_->dialogs().show(
          {.title = "Close Terminal?",
           .message = "Programs running in it stop.",
           .accept = "Close",
           .accepted = [this](const auto&) { showHome(ui::Transition::Close); }});
      break;
    case Front::Home:
    case Front::Setup:
    case Front::Nothing:
      break;
  }
}

void Presentation::windowsChanged() {
  if (closing_) {
    return;
  }
  std::set<std::uint64_t> current;
  bool added = false;
  for (const graphics::Window& window : compositor_->windows()) {
    current.insert(window.id);
    added = added || !knownWindows_.contains(window.id);
  }
  knownWindows_ = std::move(current);
  if (options_.greeter) {
    return;
  }
  if (added) {
    showApplication(true);
  } else if (knownWindows_.empty()) {
    if (front_ == Front::Application) {
      showHome(ui::Transition::Close);
    }
  } else {
    updateStatus();
  }
}

void Presentation::textInputChanged() {
  if (!closing_) {
    updateKeyboard();
  }
}

// Overlays.

void Presentation::openQuickSettings() {
  if (machine_.phase() != auth::LockPhase::Unlocked || front_ == Front::Setup) {
    return;
  }
  overlay_->banner().hide(false);
  quickSettings_->reset();
  overlay_->quickSettings().show();
  updateOverlay();
}

void Presentation::closeQuickSettings() {
  overlay_->quickSettings().hide();
  updateKeyboard();
}

void Presentation::showPowerMenu() {
  const bool locked = machine_.phase() != auth::LockPhase::Unlocked || front_ == Front::Setup;
  const auto& state = login_.state();
  PowerMenu::Available available{
      .lock = !locked,
      .suspend = state && state->canSuspend,
      .restart = state && state->canRestart,
      .powerOff = state && state->canPowerOff,
      .logOut = !locked && !options_.greeter,
  };
  const auto confirm = [this](const std::string& title, const std::string& accept,
                              std::function<void()> act) {
    overlay_->dialogs().show({.title = title,
                              .accept = accept,
                              .accepted = [act = std::move(act)](const auto&) { act(); }});
  };
  auto menu = std::make_unique<PowerMenu>(
      available,
      [this, confirm](PowerMenu::Action action) {
        overlay_->power().hide();
        switch (action) {
          case PowerMenu::Action::Lock:
            runLock(machine_.lockSignal());
            break;
          case PowerMenu::Action::Suspend:
            if (machine_.phase() == auth::LockPhase::Unlocked) {
              runLock(machine_.lockAndBlank());
            }
            login_.suspend(context_->report("Sleep"));
            break;
          case PowerMenu::Action::Restart:
            confirm("Restart the device?", "Restart",
                    [this] { login_.restart(context_->report("Restart")); });
            break;
          case PowerMenu::Action::PowerOff:
            confirm("Power off the device?", "Power off",
                    [this] { login_.powerOff(context_->report("Power off")); });
            break;
          case PowerMenu::Action::LogOut:
            // The session ends with this process, and greetd shows the lock screen.
            confirm("Log out?", "Log out", [this] { loop_.quit(); });
            break;
        }
      },
      [this] {
        overlay_->power().hide();
        updateKeyboard();
      });
  overlay_->quickSettings().hide(false);
  overlay_->power().set(std::move(menu));
  overlay_->power().show();
  updateOverlay();
}

void Presentation::closeOverlays() {
  overlay_->dialogs().reject();
  overlay_->power().hide();
  overlay_->quickSettings().hide();
  if (overlay_->lock().shown()) {
    lock_->conceal();
  }
  updateKeyboard();
}

void Presentation::showVolume() {
  volume_->refresh();
  overlay_->volume().show();
  updateOverlay();
  volumeTimer_ = loop_.after(kVolumeTime, [this] { overlay_->volume().hide(); });
}

void Presentation::showMessage(const std::string& message) {
  overlay_->setMessage(message);
  updateOverlay();
  messageTimer_ = loop_.after(kMessageTime, [this] {
    overlay_->setMessage({});
    updateOverlay();
  });
}

void Presentation::refreshBanner() {
  const auto& list = notifications_.list();
  const bool allowed = machine_.phase() == auth::LockPhase::Unlocked && front_ != Front::Setup &&
                       !overlay_->quickSettings().shown();
  if (!list || list->empty()) {
    overlay_->banner().hide();
    return;
  }
  const services::Notification& newest = list->front();
  if (!allowed || newest.id == bannerShown_) {
    return;
  }
  bannerShown_ = newest.id;
  auto banner = std::make_unique<Banner>();
  Banner* shown = banner.get();
  banner->setNotification(newest);
  // The service changes within these calls; the banner goes afterwards.
  banner->setOnOpen([this, id = newest.id, actions = newest.actions] {
    overlay_->banner().hide();
    for (const auto& action : actions) {
      if (action.key == kDefaultAction) {
        notifications_.invoke(id, kDefaultAction);
        return;
      }
    }
  });
  banner->setOnDismiss([this, id = newest.id] {
    overlay_->banner().hide();
    notifications_.dismiss(id);
  });
  banner->setOnAction([this, id = newest.id](const std::string& key) {
    overlay_->banner().hide();
    notifications_.invoke(id, key);
  });
  overlay_->setBannerHeight(shown->height());
  // The slot forgets the previous banner before that one is destroyed.
  overlay_->banner().set(std::move(banner));
  bannerIcon_ = {};
  images_->application(bannerIcon_, newest.appIcon, Banner::kIconSize, preferences_.state().dark,
                       [shown](sk_sp<SkImage> image) { shown->setIcon(std::move(image)); });
  overlay_->banner().show();
  updateOverlay();
  if (newest.critical) {
    bannerTimer_.reset();
  } else {
    bannerTimer_ = loop_.after(kBannerTime, [this] { overlay_->banner().hide(); });
  }
}

// The password prompts of polkit, NetworkManager and Bluetooth pairing. One at a
// time, and never over the lock screen.
void Presentation::refreshPrompts() {
  if (machine_.phase() != auth::LockPhase::Unlocked) {
    return;
  }
  std::string key;
  ui::DialogRequest dialog;
  const auto& authorization =
      authorization_ ? authorization_->state() : std::optional<services::AuthorizationState>();
  const auto& network = network_.state();
  const auto& bluetooth = bluetooth_.state();
  if (authorization && authorization->request && authorization->request->awaitingResponse) {
    const services::AuthenticationRequest& request = *authorization->request;
    key = "polkit" + std::to_string(request.id) + request.error;
    dialog.title = request.message;
    dialog.message = request.error.empty() ? "Password of " + request.user : request.error;
    dialog.fields = {{"Password", !request.echo}};
    dialog.accept = "Authorize";
    dialog.accepted = [this, id = request.id](const std::vector<std::string>& values) {
      promptKey_.clear();
      authorization_->respond(id, values.front());
    };
    dialog.rejected = [this, id = request.id] {
      promptKey_.clear();
      authorization_->cancel(id);
    };
  } else if (network && network->secretRequest) {
    const services::SecretRequest& request = *network->secretRequest;
    key = "network" + std::to_string(request.id);
    dialog.title = "Password for " + request.networkName;
    dialog.message = request.retry ? "The password was not accepted" : "";
    dialog.fields = {{"Wi-Fi password", true}};
    dialog.accept = "Connect";
    dialog.accepted = [this, id = request.id](const std::vector<std::string>& values) {
      promptKey_.clear();
      if (auto done = network_.providePassword(id, values.front()); !done) {
        showMessage(done.error().message);
        // Asked again, as the request is still open.
        promptTimer_ = loop_.after(10ms, [this] { refreshPrompts(); });
      }
    };
    dialog.rejected = [this, id = request.id] {
      promptKey_.clear();
      network_.cancelPassword(id);
    };
  } else if (bluetooth && bluetooth->pairing) {
    const services::PairingRequest& request = *bluetooth->pairing;
    key = "bluetooth" + std::to_string(request.id);
    dialog.title = "Pair with " + request.deviceName + "?";
    dialog.message =
        request.passkey.empty() ? std::string() : "Check that it shows " + request.passkey;
    dialog.accept = "Pair";
    dialog.accepted = [this, id = request.id](const auto&) {
      promptKey_.clear();
      bluetooth_.confirm(id, true);
    };
    dialog.rejected = [this, id = request.id] {
      promptKey_.clear();
      bluetooth_.confirm(id, false);
    };
  }
  if (key == promptKey_) {
    return;
  }
  // The request that the open dialog asked about is gone.
  if (!promptKey_.empty()) {
    overlay_->dialogs().close(prompt_);
  }
  promptKey_ = key;
  if (!key.empty()) {
    prompt_ = overlay_->dialogs().show(std::move(dialog));
  }
}

void Presentation::applyPreferences() {
  const services::PreferenceState& state = preferences_.state();
  const ui::Appearance appearance = appearanceFor(state.dark);
  const bool changed = screenLayer_->scene().appearance().dark != state.dark;
  screenRoot_->setWallpaper(state.wallpaper);
  lock_->setWallpaper(state.wallpaper);
  if (changed) {
    for (ui::LayerHost* layer :
         {screenLayer_.get(), barsLayer_.get(), overlayLayer_.get(), keyboardLayer_.get()}) {
      layer->scene().setAppearance(appearance);
    }
    if (home_) {
      home_->refresh();
    }
    status_->refresh();
    lockStatus_->refresh();
  }
  std::time_t now = std::time(nullptr);
  std::tm local{};
  if (localtime_r(&now, &local)) {
    tell(local);
  }
  restartIdle();
}

void Presentation::tell(const std::tm& time) {
  const bool hour24 = preferences_.state().hour24;
  const std::string clock = format(time, hour24 ? "%H:%M" : "%-I:%M %p");
  status_->setTime(clock);
  lockStatus_->setTime(clock);
  lock_->setTime(clock, format(time, "%A, %-e %B"));
  quickSettings_->setDate(format(time, "%a %-e %b"));
}

// Locking and power.

void Presentation::runLock(const auth::LockMachine::Commands& commands) {
  for (const auth::Command& command : commands) {
    switch (command.type) {
      case auth::CommandType::Mark:
      case auth::CommandType::Unmark:
      case auth::CommandType::RetryLater:
        // The compositor holds the lock itself: if it ends, so does the session,
        // and greetd asks for the password again.
        break;
      case auth::CommandType::Lock:
        showLock();
        runLock(machine_.lockConfirmed());
        break;
      case auth::CommandType::Unlock:
        if (options_.greeter) {
          // greetd starts the session once the login screen ends.
          loop_.quit();
        } else {
          hideLock();
        }
        break;
      case auth::CommandType::Blank:
        setDisplayOn(false);
        break;
      case auth::CommandType::Wake:
        setDisplayOn(true);
        break;
      case auth::CommandType::Authenticate: {
        if (!entered_) {
          break;
        }
        if (greetd_) {
          greetd_->setUser(lock_->userName());
        }
        auth::Secret secret = std::move(*entered_);
        entered_.reset();
        lock_->setBusy(true);
        authenticator_->authenticate(std::move(secret),
                                     [this, attempt = command.attempt](auth::Verdict verdict) {
                                       lock_->setBusy(false);
                                       // greetd accepted the session and starts it once this
                                       // process ends, even if the attempt was dropped meanwhile.
                                       if (greetd_ && verdict == auth::Verdict::Success) {
                                         loop_.quit();
                                         return;
                                       }
                                       runLock(machine_.authenticated(attempt, verdict));
                                     });
        break;
      }
      case auth::CommandType::ShowRejected:
        lock_->showMessage("Wrong password. Try again.");
        break;
      case auth::CommandType::ShowError:
        lock_->showMessage("Could not check the password");
        break;
    }
  }
}

void Presentation::showLock() {
  compositor_->setLocked(true);
  overlay_->dialogs().reject();
  promptKey_.clear();
  overlay_->quickSettings().hide(false);
  overlay_->power().hide(false);
  overlay_->banner().hide(false);
  overlay_->setMessage({});
  screenLayer_->scene().focus(nullptr);
  keyboardManual_ = false;
  lock_->conceal();
  lock_->setBusy(false);
  lock_->showMessage({});
  refreshLockNotifications();
  overlay_->lock().show(false);
  // Nothing private stays behind the lock screen.
  screenLayer_->layer().setVisible(options_.greeter);
  barsLayer_->layer().setVisible(false);
  updateOverlay();
}

void Presentation::hideLock() {
  compositor_->setLocked(false);
  screenLayer_->layer().setVisible(true);
  barsLayer_->layer().setVisible(true);
  overlayLayer_->scene().focus(nullptr);
  overlay_->lock().hide();
  updateKeyboard();
  refreshPrompts();
  restartIdle();
}

void Presentation::unlockRequested(auth::Secret password) {
  entered_ = std::move(password);
  runLock(machine_.submit());
  // Not asked for, as while the display is off.
  entered_.reset();
}

void Presentation::refreshLockNotifications() {
  std::vector<std::string> lines;
  const auto& list = notifications_.list();
  if (list && !list->empty()) {
    if (preferences_.state().lockNotifications) {
      for (std::size_t i = 0; i < std::min<std::size_t>(list->size(), 3); ++i) {
        const services::Notification& each = (*list)[i];
        lines.push_back(each.appName.empty() ? each.summary : each.appName + ": " + each.summary);
      }
    } else {
      lines.push_back(list->size() == 1 ? std::string("1 notification")
                                        : std::to_string(list->size()) + " notifications");
    }
  }
  lock_->setNotifications(std::move(lines));
}

void Presentation::setDisplayOn(bool on) {
  displayOn_ = on;
  machine_.displayChanged(on);
  if (!on) {
    lock_->conceal();
    idle_.reset();
  }
  compositor_->setDisplayOn(on);
  updateKeyboard();
  if (on) {
    restartIdle();
  }
}

void Presentation::restartIdle() {
  idleArmed_ = g_get_monotonic_time();
  if (!displayOn_) {
    idle_.reset();
    return;
  }
  idle_ = loop_.after(std::chrono::seconds(preferences_.state().lockSeconds), [this] {
    if (compositor_->idleInhibited() && machine_.phase() == auth::LockPhase::Unlocked) {
      restartIdle();
    } else if (front_ == Front::Setup) {
      setDisplayOn(false);
    } else {
      runLock(machine_.lockAndBlank());
    }
  });
}

bool Presentation::userInput() {
  // A touch does not wake the display; the power key does.
  if (!displayOn_) {
    return false;
  }
  if (g_get_monotonic_time() - idleArmed_ > 1000000) {
    restartIdle();
  }
  return true;
}

void Presentation::powerPressed(bool pressed) {
  if (pressed) {
    longPressed_ = false;
    longPress_ = loop_.after(kLongPress, [this] {
      longPressed_ = true;
      if (!displayOn_) {
        setDisplayOn(true);
      }
      showPowerMenu();
    });
    return;
  }
  longPress_.reset();
  if (longPressed_) {
    return;
  }
  if (front_ == Front::Setup) {
    setDisplayOn(!displayOn_);
  } else {
    runLock(machine_.lockSignal());
  }
}

bool Presentation::key(const graphics::KeyEvent& event) {
  if (event.keysym == XKB_KEY_XF86PowerOff) {
    if (!event.repeated) {
      powerPressed(event.pressed);
    }
    return true;
  }
  if (event.keysym == XKB_KEY_XF86AudioRaiseVolume ||
      event.keysym == XKB_KEY_XF86AudioLowerVolume) {
    if (event.pressed) {
      if (const auto& volume = audio_.state()) {
        const double step =
            event.keysym == XKB_KEY_XF86AudioRaiseVolume ? kVolumeStep : -kVolumeStep;
        audio_.setVolume(std::clamp(volume->level + step, 0.0, 1.0), context_->report("Volume"));
        if (step > 0 && volume->muted) {
          audio_.setMuted(false, {});
        }
        if (displayOn_) {
          showVolume();
        }
      }
    }
    return true;
  }
  if (!displayOn_) {
    return true;
  }
  if (event.pressed) {
    restartIdle();
  }
  if (overlay_->modal()) {
    overlayLayer_->scene().key(event);
    return true;
  }
  if (front_ != Front::Application) {
    screenLayer_->scene().key(event);
    return true;
  }
  return false;
}

// Test control.

void Presentation::control(const std::string& line) {
  std::istringstream words(line);
  std::string command;
  words >> command;
  if (command == "tap") {
    float x = 0;
    float y = 0;
    words >> x >> y;
    const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch());
    compositor_->injectTouch({graphics::TouchPhase::Down, 9, {x, y}, now});
    compositor_->injectTouch({graphics::TouchPhase::Up, 9, {x, y}, now});
  } else if (command == "swipe") {
    float x = 0;
    float y = 0;
    float endX = 0;
    float endY = 0;
    words >> x >> y >> endX >> endY;
    auto time = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch());
    compositor_->injectTouch({graphics::TouchPhase::Down, 9, {x, y}, time});
    for (int step = 1; step <= 8; ++step) {
      const float part = static_cast<float>(step) / 8;
      time += 16ms;
      compositor_->injectTouch(
          {graphics::TouchPhase::Motion, 9, {x + (endX - x) * part, y + (endY - y) * part}, time});
    }
    compositor_->injectTouch({graphics::TouchPhase::Up, 9, {endX, endY}, time});
  } else if (command == "open") {
    std::string name;
    std::string detail;
    words >> name >> detail;
    closeOverlays();
    if (name == "home") {
      showHome(ui::Transition::None);
    } else if (name == "settings") {
      openSettings(detail);
    } else if (name == "terminal") {
      openTerminal();
    } else if (name == "quick") {
      openQuickSettings();
    } else if (name == "power") {
      showPowerMenu();
    } else if (name == "volume") {
      showVolume();
    } else if (name == "lock") {
      runLock(machine_.lockSignal());
    } else if (name == "unlock-entry") {
      lock_->reveal();
    }
  } else if (command == "type") {
    std::string text;
    std::getline(words >> std::ws, text);
    for (const char c : text) {
      ui::KeyEvent event;
      event.pressed = true;
      event.text = std::string(1, c);
      type(event);
    }
  } else if (command == "return") {
    ui::KeyEvent event;
    event.pressed = true;
    event.keysym = XKB_KEY_Return;
    type(event);
  } else if (command == "state") {
    g_message("lock state: %s",
              machine_.phase() == auth::LockPhase::Unlocked ? "unlocked" : "locked");
  } else if (command == "quit") {
    loop_.quit();
  }
}

}  // namespace veyrune::screens
