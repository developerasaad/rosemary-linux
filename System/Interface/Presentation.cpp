// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Presentation.h"

#include <glib.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <sstream>
#include <utility>

#include "Graphics/DisplayGeometry.h"
#include "Interface/Components/NavigationBar.h"
#include "Interface/Components/Notifications/Banner.h"
#include "Interface/Components/Notifications/NotificationList.h"
#include "Interface/Components/Notifications/NotificationPanel.h"
#include "Interface/Components/Notifications/TransferCard.h"
#include "Interface/Components/PowerMenu.h"
#include "Interface/Components/StatusBar.h"
#include "Interface/Components/VolumePanel.h"
#include "Interface/Screens/Home/Home.h"
#include "Interface/Screens/Recents/Recents.h"
#include "Interface/Screens/SetupAssistant/SetupAssistant.h"
#include "Interface/Toolkit/Theme/Appearance.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkSurface.h"

namespace veyrune::interface {
namespace {

using namespace std::chrono_literals;

constexpr auto kBannerTime = 5s;
constexpr auto kVolumeTime = 2500ms;
constexpr auto kMessageTime = 4s;
// The unlock transition has ended by then, whether or not frames were drawn.
constexpr auto kUnlockDeadline = 1s;
// Icons of home load one after another: what changed is sent together.
constexpr auto kApplicationsDelay = 50ms;
// A new theme shows by then, whether or not all of its images are decoded.
constexpr auto kThemeDeadline = 200ms;
constexpr double kVolumeStep = 0.05;
constexpr int kNavigationHeight = NavigationBar::kHeight;

// The layers and anchors of wlr-layer-shell.
constexpr std::uint32_t kLayerBottom = 1;
constexpr std::uint32_t kLayerTop = 2;
constexpr std::uint32_t kLayerOverlay = 3;
constexpr std::uint32_t kAnchorTop = 1;
constexpr std::uint32_t kAnchorBottom = 2;
constexpr std::uint32_t kAnchorSides = 4 | 8;
constexpr std::uint32_t kAnchorAll = kAnchorTop | kAnchorBottom | kAnchorSides;

toolkit::Appearance appearanceFor(bool dark) {
  return dark ? toolkit::Appearance::darkGraphite() : toolkit::Appearance::light();
}

// The widest name of a recents card, in logical pixels.
constexpr float kLabelWidth = 180;

std::string format(const std::tm& time, const char* pattern) {
  std::array<char, 64> text{};
  const std::size_t length = std::strftime(text.data(), text.size(), pattern, &time);
  return std::string(text.data(), length);
}

toolkit::LayerOptions overlayOptions(bool modal) {
  return {.layer = kLayerOverlay,
          .anchor = kAnchorAll,
          .exclusive = -1,
          .keyboard = modal,
          .name = "overlay"};
}

// The wallpaper, home and recents. Only a name being edited on home takes the
// keys from whatever is over it.
toolkit::LayerOptions screenOptions(bool naming) {
  return {.layer = kLayerBottom,
          .anchor = kAnchorAll,
          .exclusive = -1,
          .keyboard = naming,
          .onDemand = true,
          .name = "screen"};
}

// The keyboard reaches the bottom edge, behind the navigation indicator.
// reserve is false while it slides, over what stays as it is.
toolkit::LayerOptions keyboardOptions(bool reserve, int navigation) {
  const int height = static_cast<int>(KeyboardPanel::kHeight);
  return {.layer = kLayerTop,
          .anchor = kAnchorBottom | kAnchorSides,
          .height = height,
          .exclusive = reserve ? height : 0,
          .marginBottom = -navigation,
          .name = "keyboard"};
}

}  // namespace

foundation::Result<std::unique_ptr<Presentation>> Presentation::create(foundation::MainLoop& loop,
                                                                       toolkit::Display& display,
                                                                       CompositorLink& link,
                                                                       InputMethod& inputMethod,
                                                                       Options options) {
  std::unique_ptr<Presentation> presentation(
      new Presentation(loop, display, link, inputMethod, std::move(options)));
  if (auto ready = presentation->initialize(); !ready) {
    return ready.error();
  }
  return presentation;
}

Presentation::Presentation(foundation::MainLoop& loop, toolkit::Display& display,
                           CompositorLink& link, InputMethod& inputMethod, Options options)
    : loop_(loop),
      display_(display),
      link_(link),
      inputMethod_(inputMethod),
      options_(std::move(options)),
      network_(loop),
      audio_(loop),
      notifications_(loop),
      preferences_(services::Preferences::userFile()) {
  const foundation::DisplayConfig& config = options_.display;
  opening_ = graphics::logicalOpening(SkIRect::MakeXYWH(config.openingX, config.openingY,
                                                        config.openingWidth, config.openingHeight),
                                      config.scale);
  statusHeight_ =
      static_cast<float>(graphics::statusBarHeight(static_cast<int>(StatusBar::kHeight), opening_));
  preferences_.watch();
  theme_.watch();
  // Read before the first surface, so that the first frame has the theme.
  appearance_ = appearanceFor(theme_.dark());
}

Presentation::~Presentation() {
  link_.listen({});
  inputMethod_.setOnChanged({});
  subscriptions_.clear();
  clock_.reset();
}

foundation::Result<void> Presentation::initialize() {
  auto resolver = icons::Resolver::open(icons::IconPaths::system());
  if (!resolver) {
    return resolver.error();
  }
  loader_ = std::make_unique<icons::Loader>(loop_, std::move(resolver).value());
  images_ = std::make_unique<Images>(*loader_);
  images_->setScale(options_.display.scale);
  activation_ =
      std::make_unique<Activation>(loop_, link_, applications_, options_.settingsProgram,
                                   [this](const std::string& message) { showMessage(message); });
  // Started once the mode is known: the login screen has no files.
  operations_ = std::make_unique<services::FileOperations>(loop_, false);
  // Before the context, whose dialogs are the session overlay's.
  auto overlay = std::make_unique<OverlayRoot>();
  session_.root = overlay.get();
  session_.root->setOnBackdrop([this](float strength) { link_.setBackdrop(strength); });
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
              .theme = theme_,
              .password = password_,
              .dialogs = overlay->dialogs(),
              .menus = overlay->menus(),
              .images = *images_,
              .message = [this](const std::string& message) { showMessage(message); },
              .operations = operations_.get(),
              .resolveOperation = [this](std::uint64_t id) { resolveOperation(id); },
              .showTransfers = [this] { showTransfers(); }});
  commands_ = std::make_unique<FileCommands>(
      *operations_, applications_, overlay->dialogs(),
      FileCommands::Hooks{
          .message = [this](const std::string& message) { showMessage(message); },
          .openWith =
              [this](const std::string& entryId, const std::vector<std::string>& uris) {
                activation_->openFiles(entryId, uris);
              },
          .started = [this](std::uint64_t id) { homeOperations_.insert(id); },
          .asked = [this] { updateOverlay(); }});
  conflicts_ = std::make_unique<ConflictWatch>(
      *operations_, overlay->dialogs(), [this](const services::OperationInfo& operation) {
        return !locked_ && homeOperations_.contains(operation.id);
      });
  conflicts_->setOnAsk([this] { updateOverlay(); });
  fill(session_, false);
  if (auto surfaces = createSurfaces(); !surfaces) {
    return surfaces.error();
  }
  auto surface = toolkit::Surface::layer(display_, overlayOptions(false), appearance_,
                                         std::move(overlay), false);
  if (!surface) {
    return surface.error();
  }
  overlay_ = std::move(surface).value();
  overlay_->setOnTextChanged([this] { updateKeyboard(); });
  inputMethod_.setOnChanged([this] { updateKeyboard(); });
  connectServices();
  connectLink();
  clock_ = std::make_unique<Clock>(loop_, [this](const std::tm& time) { tell(time); });
  applyPreferences();
  sendThemeColors();
  return {};
}

foundation::Result<void> Presentation::createSurfaces() {
  const auto make = [this](toolkit::LayerOptions options, std::unique_ptr<toolkit::View> root,
                           std::unique_ptr<toolkit::Surface>& into) -> foundation::Result<void> {
    auto surface =
        toolkit::Surface::layer(display_, std::move(options), appearance_, std::move(root), false);
    if (!surface) {
      return surface.error();
    }
    into = std::move(surface).value();
    return {};
  };

  auto screenRoot = std::make_unique<ScreenRoot>();
  screenRoot_ = screenRoot.get();
  auto recents = std::make_unique<Recents>(static_cast<float>(kNavigationHeight),
                                           [this] { link_.closeAll(); });
  recents_ = recents.get();
  recents_->setEmpty(true);
  screenRoot_->setRecents(std::move(recents));
  screenRoot_->setOnResized([this](SkISize size) {
    // The overlay covers the same display: laid out before it is first pulled,
    // so that the shade knows how far it travels from the first touch.
    if (overlay_ && !overlay_->mapped()) {
      overlay_->scene().resize(size);
    }
    link_.setRecentsArea(
        Recents::cardArea(size, statusHeight_, static_cast<float>(kNavigationHeight)));
  });
  if (auto made = make(screenOptions(false), std::move(screenRoot), screen_); !made) {
    return made.error();
  }
  screen_->setOnTextChanged([this] { updateKeyboard(); });

  const int status = static_cast<int>(statusHeight_);
  if (auto made = make({.layer = kLayerTop,
                        .anchor = kAnchorTop | kAnchorSides,
                        .height = status,
                        .exclusive = status,
                        .name = "status"},
                       makePullableStatusBar(false), status_);
      !made) {
    return made.error();
  }

  auto navigation = std::make_unique<NavigationBar>();
  navigationBar_ = navigation.get();
  // The compositor recognizes the system gestures over the surface of this name.
  if (auto made = make({.layer = kLayerTop,
                        .anchor = kAnchorBottom | kAnchorSides,
                        .height = kNavigationHeight,
                        .exclusive = kNavigationHeight,
                        .name = "navigation"},
                       std::move(navigation), navigation_);
      !made) {
    return made.error();
  }

  auto keyboard =
      std::make_unique<KeyboardPanel>([this](const toolkit::KeyEvent& event) { type(event); });
  keyboardPanel_ = keyboard.get();
  keyboardPanel_->keyboard().setOnDismiss([this] { dismissKeyboard(); });
  keyboardPanel_->slide().setOnShown([this] {
    // In place: now what lies above makes room.
    keyboard_->update(keyboardOptions(true, navigationInset()));
    screenRoot_->setBottomInset(KeyboardPanel::kHeight);
  });
  keyboardPanel_->slide().setOnHidden([this] { keyboard_->setMapped(false); });
  return make(keyboardOptions(false, navigationInset()), std::move(keyboard), keyboard_);
}

void Presentation::fill(Panels& panels, bool restricted) {
  OverlayRoot& root = *panels.root;
  auto controls = std::make_unique<QuickSettings>(
      *context_, flashlight_,
      QuickSettings::Actions{.settings =
                                 [this, restricted](const std::string& screen) {
                                   closeShade(restricted);
                                   if (!restricted) {
                                     activation_->openSettings(screen);
                                   }
                                 },
                             .lock =
                                 [this, restricted] {
                                   closeShade(restricted);
                                   link_.lock();
                                 },
                             .power =
                                 [this, restricted] {
                                   closeShade(restricted);
                                   showPowerMenu();
                                 }});
  Shade& added = root.setShade(
      std::make_unique<Shade>(std::move(controls), std::make_unique<NotificationPanel>(*context_)));
  // Its status bar pulls too, which turns it into the other panel.
  auto status = makePullableStatusBar(restricted);
  panels.shadeStatus = status.get();
  added.setStatus(std::move(status));
  added.setLocked(restricted);
  added.setOnChanged([this] { updateOverlay(); });
  auto volume = std::make_unique<VolumePanel>(*context_);
  panels.volume = volume.get();
  volume->setOnUse([this] {
    volumeTimer_ = loop_.after(kVolumeTime, [this] { front().root->volume().hide(); });
  });
  root.volume().set(std::move(volume));
  for (toolkit::Transient* each : {&root.volume(), &root.banner(), &root.toast()}) {
    each->setOnHidden([this] { updateOverlay(); });
  }
  for (toolkit::Dialogs* each : {&root.dialogs(), &root.power()}) {
    each->setOnChanged([this] { updateOverlay(); });
  }
  root.menus().setImages(*images_);
  root.menus().setOnChanged([this] { updateOverlay(); });
  root.setTopInset(statusHeight_);
  root.setOnEscape([this] { closeTop(); });
  if (!restricted) {
    root.setOnArranged([this] {
      if (overlay_ && overlay_->mapped()) {
        overlay_->setInputArea(session_.root->inputArea());
      }
    });
  }
}

std::unique_ptr<StatusBar> Presentation::makeStatusBar() {
  auto status = std::make_unique<StatusBar>(*context_);
  status->setOpening(opening_);
  return status;
}

std::array<toolkit::Surface*, 6> Presentation::surfaces() const {
  return {screen_.get(),  status_.get(),   navigation_.get(),
          overlay_.get(), keyboard_.get(), lockSurface_.get()};
}

std::array<StatusBar*, 4> Presentation::statusBars() const {
  return {session_.status, session_.shadeStatus, lockPanels_.status, lockPanels_.shadeStatus};
}

std::unique_ptr<StatusBar> Presentation::makePullableStatusBar(bool restricted) {
  auto status = makeStatusBar();
  status->setOnPull({.begin = [this, restricted](bool left) { beginPull(restricted, left); },
                     .move =
                         [this, restricted](float translation) {
                           OverlayRoot* root = restricted ? lockPanels_.root : session_.root;
                           if (pulling_ && root) {
                             root->shade()->pull(translation);
                           }
                         },
                     .end =
                         [this, restricted](float velocity) {
                           OverlayRoot* root = restricted ? lockPanels_.root : session_.root;
                           if (std::exchange(pulling_, false) && root) {
                             root->shade()->endPull(velocity);
                             updateOverlay();
                           }
                         }});
  (restricted ? lockPanels_ : session_).status = status.get();
  return status;
}

void Presentation::connectLink() {
  link_.listen(
      {.mode =
           [this](graphics::SessionMode mode, const std::string& user) {
             mode_ = mode;
             user_ = user;
             if (ready_) {
               applyMode();
             }
           },
       .locked =
           [this](bool locked) {
             locked_ = locked;
             if (ready_) {
               locked ? showLock() : hideLock();
             }
           },
       .display = [this](bool on) { displayChanged(on); },
       .authentication =
           [this](bool busy, const std::string& message) {
             if (!lockRoot_) {
               return;
             }
             lockRoot_->screen().setBusy(busy);
             if (!busy) {
               lockRoot_->screen().showMessage(message);
             }
           },
       .windows = [this] { windowsChanged(); },
       .front = [this](Front front) { setFront(front); },
       .launchFailed = [this](const std::string& appId) { activation_->launchFailed(appId); },
       .volumeKey = [this](int direction) { changeVolume(direction); },
       .powerMenu = [this] { showPowerMenu(); },
       .back = [this] { closeTop(); },
       .message = [this](const std::string& message) { showMessage(message); },
       .control = [this](const std::string& line) { control(line); },
       .redraw =
           [this] {
             for (toolkit::Surface* surface : surfaces()) {
               if (surface) {
                 surface->redraw();
               }
             }
           },
       .ready =
           [this] {
             ready_ = true;
             applyMode();
             if (locked_) {
               showLock();
             } else {
               screen_->setOnDrawn([this] { sendDrawn(); });
             }
           },
       .tileIcon =
           [this](const std::string& appId, bool hidden, std::uint32_t serial) {
             if (home_) {
               home_->setIconHidden(appId, hidden);
             }
             // Before home is drawn again, so that its next buffer is the one.
             link_.acknowledgeIcons(serial);
           },
       .barTone =
           [this](toolkit::BarTone top, toolkit::BarTone bottom) {
             session_.status->setTone(top);
             navigationBar_->setTone(bottom);
           },
       .overview = [this](float hint, float shown) { screenRoot_->setOverview(hint, shown); },
       .behind = [this](float amount) { screenRoot_->setBehind(amount); },
       .filesClipboard =
           [this](std::uint32_t generation, const std::string& files) {
             clipboardGeneration_ = generation;
             clipboard_ = foundation::parseCopiedFiles(files);
             if (home_) {
               home_->clipboardChanged();
             }
           }});
}

void Presentation::connectServices() {
  subscriptions_.push_back(preferences_.changed().connect([this] { applyPreferences(); }));
  subscriptions_.push_back(theme_.changed().connect([this] { applyTheme(); }));
  subscriptions_.push_back(notifications_.changed().connect([this] {
    refreshBanner();
    refreshLockNotifications();
  }));
  subscriptions_.push_back(operations_->changed().connect([this] { followPastes(); }));
  subscriptions_.push_back(network_.changed().connect([this] { refreshPrompts(); }));
  subscriptions_.push_back(bluetooth_.changed().connect([this] { refreshPrompts(); }));
  subscriptions_.push_back(login_.changed().connect([this] { createAuthorization(); }));
  // A lit flashlight would drain the battery all through a sleep: it goes off
  // before logind lets the system sleep.
  login_.delaySleep();
  subscriptions_.push_back(login_.sleepRequested().connect([this] {
    flashlight_.set(false, [this](const foundation::Result<void>&) { login_.releaseSleepDelay(); });
  }));
  // The notification server raises the sender's window with a token of ours.
  notifications_.setActivationTokens([this](const std::function<void(const std::string&)>& done) {
    link_.getToken({}, {}, {}, [done](const std::string& token) { done(token); });
  });
}

// The compositor's state.

void Presentation::applyMode() {
  const bool session = mode_ == graphics::SessionMode::Session;
  const bool setup = mode_ == graphics::SessionMode::Setup;
  if (session && !home_) {
    operations_->activate();
    auto home = std::make_unique<Home>(
        *context_, statusHeight_, static_cast<float>(kNavigationHeight),
        [this](const std::string& id) { activation_->open(id); },
        Home::Files{
            .commands = commands_.get(),
            .clipboard = [this]() -> const std::optional<foundation::FileSelection>& {
              return clipboard_;
            },
            .setClipboard =
                [this](const foundation::FileSelection& selection) { putOnClipboard(selection); },
            .show =
                [this](const std::string& destination) {
                  activation_->present("org.veyrune.Files.desktop", destination);
                }});
    home_ = home.get();
    home_->setOnNaming([this](bool naming) { screen_->update(screenOptions(naming)); });
    home_->setOnSelecting([this] { sendTakesBack(); });
    home_->setOnTiles([this] {
      applicationsTimer_ = loop_.after(kApplicationsDelay, [this] { sendApplications(); });
    });
    assistant_ = nullptr;
    screenRoot_->stack().show(std::move(home), toolkit::Transition::None);
  } else if (setup && !assistant_) {
    if (home_) {
      home_->endNaming();
    }
    auto assistant = std::make_unique<SetupAssistant>(
        *context_, statusHeight_, [this](const std::string& user, const auth::Secret& password) {
          link_.completeSetup(user, password);
        });
    assistant_ = assistant.get();
    home_ = nullptr;
    screenRoot_->stack().show(std::move(assistant), toolkit::Transition::None);
  } else if (!session && !setup && (home_ || assistant_)) {
    if (home_) {
      home_->endNaming();
    }
    home_ = nullptr;
    assistant_ = nullptr;
    screenRoot_->stack().show(std::make_unique<toolkit::View>(), toolkit::Transition::None);
  }
  // The login screen shows the lock screen alone.
  screen_->setMapped(session || setup);
  status_->setMapped(session || setup);
  navigation_->setMapped(session);
  session_.root->setBottomInset(static_cast<float>(navigationInset()));
  session_.status->refresh();
  session_.shadeStatus->refresh();
  if (session) {
    createAuthorization();
  }
  updateOverlay();
}

void Presentation::setFront(Front front) {
  if (front != front_ && keyboardShown_) {
    // Modifiers latched for one window do not reach another.
    keyboardPanel_->keyboard().reset();
  }
  front_ = front;
  if (front != Front::Home) {
    if (home_) {
      home_->endNaming();
    }
    screen_->scene().focus(nullptr);
    session_.root->banner().hide();
    // What it belonged to on home is behind the window now.
    session_.root->menus().close(false);
  }
  sendTakesBack();
  updateKeyboard();
}

void Presentation::windowsChanged() {
  activation_->windowsChanged();
  recents_->setEmpty(link_.windows().empty());
}

void Presentation::showLock() {
  dismissSessionOverlays();
  screen_->scene().focus(nullptr);
  updateOverlay();
  if (lockRoot_) {
    // Locked again while the unlock transition ran.
    unlockTimer_.reset();
    lockRoot_->stay();
    return;
  }
  sessionLock_ = toolkit::SessionLock::acquire(display_, [this] { dropLock(); });
  if (!sessionLock_) {
    g_critical("the compositor offers no session lock");
    return;
  }
  auto screen = std::make_unique<LockScreen>(*images_);
  LockScreen& shown = *screen;
  auto root = std::make_unique<LockRoot>(std::move(screen));
  lockRoot_ = root.get();
  lockPanels_ = {.root = &lockRoot_->overlay()};
  fill(lockPanels_, true);
  shown.setStatus(makePullableStatusBar(true));
  shown.setUser(user_);
  shown.setWallpaper(preferences_.state().wallpaper);
  shown.setOnSubmit([this](const auth::Secret& password) {
    if (lockRoot_) {
      link_.submitPassword(lockRoot_->screen().userName(), password);
    }
  });
  refreshLockNotifications();
  auto surface =
      toolkit::Surface::lock(display_, sessionLock_->handle(), appearance_, std::move(root));
  if (!surface) {
    g_critical("%s", surface.error().describe().c_str());
    dropLock();
    return;
  }
  lockSurface_ = std::move(surface).value();
  if (!drawnSent_) {
    lockSurface_->setOnDrawn([this] { sendDrawn(); });
  }
  lockPanels_.status->refresh();
  lockPanels_.shadeStatus->refresh();
  const std::time_t now = std::time(nullptr);
  std::tm local{};
  if (localtime_r(&now, &local)) {
    tell(local);
  }
}

void Presentation::hideLock() {
  if (!lockRoot_) {
    return;
  }
  OverlayRoot& overlay = *lockPanels_.root;
  overlay.dialogs().reject();
  overlay.power().reject(false);
  overlay.volume().hide(false);
  overlay.shade()->close(false);
  unlockTimer_ = loop_.after(kUnlockDeadline, [this] { finishUnlock(); });
  // The surface goes outside the frame that ends the transition.
  lockRoot_->leave([this] { unlockTimer_ = loop_.after(0ms, [this] { finishUnlock(); }); });
}

void Presentation::finishUnlock() {
  if (sessionLock_) {
    sessionLock_->unlock();
  }
  dropLock();
  refreshPrompts();
  refreshBanner();
}

void Presentation::dropLock() {
  unlockTimer_.reset();
  lockRoot_ = nullptr;
  lockPanels_ = {};
  pulling_ = false;
  lockSurface_.reset();
  sessionLock_.reset();
  updateOverlay();
}

void Presentation::displayChanged(bool on) {
  if (on) {
    return;
  }
  // Nothing typed and nothing open stays while the display is off.
  for (OverlayRoot* root : {session_.root, lockPanels_.root}) {
    if (root) {
      root->power().reject(false);
      root->shade()->close(false);
    }
  }
  if (lockRoot_) {
    lockRoot_->screen().conceal();
  }
  updateOverlay();
}

void Presentation::sendDrawn() {
  if (!drawnSent_) {
    drawnSent_ = true;
    link_.drawn();
  }
}

// The keyboard and the overlay.

bool Presentation::sessionModal() const { return session_.root->modal(); }

void Presentation::updateKeyboard() {
  if (!keyboard_ || !overlay_) {
    return;
  }
  const bool modal = sessionModal();
  const bool overlayText = modal && overlay_->mapped() && overlay_->wantsText();
  const bool screenText =
      !modal && front_ != Front::Application && screen_->mapped() && screen_->wantsText();
  const bool applicationText = !modal && front_ == Front::Application && inputMethod_.active();
  // The lock screen has a keyboard of its own.
  const bool show = ready_ && !locked_ && (overlayText || screenText || applicationText);
  if (show) {
    const toolkit::KeyboardPurpose purpose = applicationText ? inputMethod_.purpose()
                                             : (overlayText ? overlay_ : screen_)->wantsPassword()
                                                 ? toolkit::KeyboardPurpose::Password
                                                 : toolkit::KeyboardPurpose::Text;
    if (!keyboardShown_ || purpose != keyboardPurpose_) {
      keyboardPurpose_ = purpose;
      keyboardPanel_->keyboard().setPurpose(purpose);
    }
  }
  if (show == keyboardShown_) {
    return;
  }
  keyboardShown_ = show;
  // The dialogs move with the keyboard; the screen and applications make room
  // once it is in place, and get it back before it leaves.
  session_.root->setBottomInset(show ? KeyboardPanel::kHeight
                                     : static_cast<float>(navigationInset()));
  if (show) {
    keyboard_->update(keyboardOptions(false, navigationInset()));
    keyboard_->setMapped(true);
    keyboardPanel_->slide().show();
  } else {
    keyboard_->update(keyboardOptions(false, navigationInset()));
    screenRoot_->setBottomInset(0);
    // No key or modifier stays held by a keyboard that is gone.
    keyboardPanel_->keyboard().reset();
    inputMethod_.releaseKeys();
    keyboardPanel_->slide().hide();
  }
}

int Presentation::navigationInset() const {
  return mode_ == graphics::SessionMode::Session ? kNavigationHeight : 0;
}

// The compositor draws these itself: the splash behind an opening application and
// the back gesture.
void Presentation::sendThemeColors() {
  using Role = toolkit::ColorRole;
  link_.setTheme(appearance_.color(Role::Background));
  link_.setGestureColors(appearance_.color(Role::SurfaceRaised),
                         appearance_.color(Role::TextPrimary), appearance_.color(Role::Accent),
                         appearance_.color(Role::OnAccent));
}

void Presentation::dismissKeyboard() {
  if (!sessionModal() && front_ == Front::Application) {
    // The compositor hides it until the application's field is tapped again.
    link_.dismissKeyboard();
  } else {
    (sessionModal() ? overlay_ : screen_)->scene().focus(nullptr);
    updateKeyboard();
  }
}

void Presentation::updateOverlay() {
  if (!overlay_) {
    return;
  }
  OverlayRoot& root = *session_.root;
  sendTakesBack();
  if (!ready_ || locked_ || !root.anything()) {
    // No longer drawn, it reports no backdrop of its own.
    link_.setBackdrop(0);
    if (overlay_->mapped()) {
      overlay_->scene().focus(nullptr);
      overlay_->setMapped(false);
    }
  } else {
    if (const bool modal = root.modal(); modal != overlayModal_) {
      overlayModal_ = modal;
      overlay_->update(overlayOptions(modal));
    }
    overlay_->setInputArea(root.inputArea());
    overlay_->setMapped(true);
  }
  updateKeyboard();
}

void Presentation::type(const toolkit::KeyEvent& event) {
  // Only an application holds a key down: what takes presses in the interface
  // ignores releases.
  if (!event.pressed) {
    inputMethod_.type(event);
    return;
  }
  if (locked_) {
    if (lockSurface_) {
      lockSurface_->scene().key(event);
    }
  } else if (sessionModal()) {
    overlay_->scene().key(event);
  } else if (front_ != Front::Application) {
    screen_->scene().key(event);
  } else {
    inputMethod_.type(event);
  }
}

// Overlays.

Presentation::Panels& Presentation::front() {
  return locked_ && lockPanels_.root ? lockPanels_ : session_;
}

void Presentation::beginPull(bool restricted, bool left) {
  OverlayRoot* root = restricted ? lockPanels_.root : session_.root;
  if (!root || mode_ == graphics::SessionMode::Setup) {
    return;
  }
  pulling_ = true;
  root->banner().hide(false);
  root->shade()->setLocked(restricted);
  root->shade()->beginPull(left ? Shade::Panel::Notifications : Shade::Panel::Controls);
  updateOverlay();
}

void Presentation::closeShade(bool restricted) {
  if (OverlayRoot* root = restricted ? lockPanels_.root : session_.root) {
    root->shade()->close();
  }
  updateOverlay();
}

void Presentation::dismissSessionOverlays() {
  if (home_) {
    home_->endNaming();
  }
  OverlayRoot& root = *session_.root;
  // A password request stays open with its service and is asked again later.
  if (!promptKey_.empty()) {
    root.dialogs().close(prompt_, false);
    promptKey_.clear();
  }
  root.menus().close(false);
  root.dialogs().reject(false);
  root.power().reject(false);
  root.banner().hide(false);
  root.volume().hide(false);
  root.shade()->close(false);
  root.toast().hide(false);
}

// What Back ends in the interface while nothing of its takes the keyboard.
void Presentation::sendTakesBack() {
  const bool selection = front_ == Front::Home && home_ && home_->selecting();
  link_.setTakesBack(ready_ && !locked_ && (session_.root->volume().shown() || selection));
}

void Presentation::closeTop() {
  // First the keyboard, as on Android.
  if (!locked_ && keyboardShown_) {
    dismissKeyboard();
    return;
  }
  OverlayRoot& root = *front().root;
  if (root.closeFront()) {
    // A menu or a dialog was in front.
  } else if (root.volume().shown()) {
    root.volume().hide();
  } else if (root.shade()->open()) {
    root.shade()->close();
  } else if (!locked_ && front_ == Front::Home && home_ && home_->back()) {
    // A selection of files on home ended.
  } else if (locked_ && lockRoot_) {
    lockRoot_->screen().dismiss();
  } else if (assistant_) {
    assistant_->back();
  }
  updateOverlay();
}

void Presentation::resolveOperation(std::uint64_t id) {
  if (locked_ || !conflicts_) {
    return;
  }
  if (id == 0) {
    for (const services::OperationInfo& operation : operations_->list()) {
      if (operation.state == services::OperationState::AwaitingDecision) {
        id = operation.id;
        break;
      }
    }
  }
  session_.root->banner().hide();
  conflicts_->ask(id);
  updateOverlay();
}

void Presentation::showTransfers() {
  if (locked_) {
    return;
  }
  session_.root->banner().hide();
  closeShade(false);
  activation_->present("org.veyrune.Files.desktop", "transfers:");
}

void Presentation::putOnClipboard(const foundation::FileSelection& selection) {
  link_.setClipboard(foundation::copiedFilesText(selection));
}

void Presentation::followPastes() {
  for (const services::OperationInfo& operation : operations_->list()) {
    if (!operation.fromClipboard || operation.type != services::OperationType::Move ||
        !services::isFinished(operation.state) || followedPastes_.contains(operation.id)) {
      continue;
    }
    followedPastes_.insert(operation.id);
    // Only the clipboard that was pasted, not a later choice.
    if (!clipboard_ || !clipboard_->cut || clipboard_->uris.size() != operation.sourceCount ||
        operation.sources.empty() || clipboard_->uris.front() != operation.sources.front()) {
      continue;
    }
    if (operation.state == services::OperationState::Completed) {
      link_.clearClipboard(clipboardGeneration_);
    } else if (operation.state == services::OperationState::Failed && !operation.failed.empty() &&
               operation.failed.size() < clipboard_->uris.size()) {
      // What could not be moved stays cut.
      putOnClipboard({.cut = true, .uris = operation.failed});
    }
  }
}

void Presentation::showPowerMenu() {
  Panels& panels = front();
  const bool restricted = &panels == &lockPanels_;
  const bool locked = locked_ || mode_ == graphics::SessionMode::Setup;
  const auto& state = login_.state();
  const PowerMenu::Available available{
      .lock = !locked,
      .suspend = state && state->canSuspend,
      .restart = state && state->canRestart,
      .powerOff = state && state->canPowerOff,
      .logOut = !locked && mode_ == graphics::SessionMode::Session,
  };
  const auto dialogs = [this, restricted]() -> toolkit::Dialogs* {
    OverlayRoot* root = restricted ? lockPanels_.root : session_.root;
    return root ? &root->power() : nullptr;
  };
  // A confirmation replaces the menu over the same backdrop.
  const auto confirm = [dialogs](const std::string& title, const std::string& accept,
                                 std::function<void()> act) {
    if (toolkit::Dialogs* shown = dialogs()) {
      shown->show({.title = title,
                   .accept = accept,
                   .accepted = [act = std::move(act)](const auto&) { act(); },
                   .key = title});
    }
  };
  const auto close = [dialogs] {
    if (toolkit::Dialogs* shown = dialogs()) {
      shown->reject();
    }
  };
  const auto chosen = [this, confirm, close](PowerMenu::Action action) {
    switch (action) {
      case PowerMenu::Action::Lock:
        close();
        link_.lock();
        break;
      case PowerMenu::Action::Suspend:
        close();
        link_.suspend();
        break;
      case PowerMenu::Action::Restart:
        confirm("Restart the device?", "Restart", [this] { link_.restart(); });
        break;
      case PowerMenu::Action::PowerOff:
        confirm("Power off the device?", "Power off", [this] { link_.powerOff(); });
        break;
      case PowerMenu::Action::LogOut:
        confirm("Log out?", "Log out", [this] { link_.logOut(); });
        break;
    }
  };
  // Its backdrop goes as the menu's comes.
  panels.root->shade()->close();
  panels.root->power().show(
      {.content = [available, chosen] { return std::make_unique<PowerMenu>(available, chosen); },
       .reject = {},
       .key = "power",
       .dismissible = true});
  updateOverlay();
}

void Presentation::changeVolume(int direction) {
  const auto& volume = audio_.state();
  if (!volume) {
    return;
  }
  audio_.setVolume(std::clamp(volume->level + direction * kVolumeStep, 0.0, 1.0),
                   context_->report("Volume"));
  if (direction > 0 && volume->muted) {
    audio_.setMuted(false, {});
  }
  showVolume();
}

void Presentation::showVolume() {
  Panels& panels = front();
  panels.volume->refresh();
  panels.root->volume().show();
  updateOverlay();
  volumeTimer_ = loop_.after(kVolumeTime, [this] { front().root->volume().hide(); });
}

void Presentation::showMessage(const std::string& message) {
  front().root->setMessage(message);
  updateOverlay();
  messageTimer_ = loop_.after(kMessageTime, [this] {
    for (OverlayRoot* root : {session_.root, lockPanels_.root}) {
      if (root) {
        root->setMessage({});
      }
    }
    updateOverlay();
  });
}

void Presentation::refreshBanner() {
  const auto& list = notifications_.list();
  for (StatusBar* status : statusBars()) {
    if (status) {
      status->setNotifications(list && !list->empty());
    }
  }
  OverlayRoot& root = *session_.root;
  if (!list || list->empty()) {
    root.banner().hide();
    return;
  }
  const bool allowed = !locked_ && mode_ != graphics::SessionMode::Setup && !root.shade()->open();
  // Work under way makes no banner.
  const auto waiting = std::find_if(
      list->begin(), list->end(), [](const services::Notification& each) { return !each.ongoing; });
  if (waiting == list->end()) {
    root.banner().hide();
    return;
  }
  const services::Notification& newest = *waiting;
  if (!allowed || newest.id == bannerShown_) {
    return;
  }
  bannerShown_ = newest.id;
  auto banner = std::make_unique<Banner>();
  Banner* shown = banner.get();
  banner->setNotification(newest);
  // The service changes within these calls; the banner goes afterwards.
  banner->setOnOpen([this, id = newest.id, actions = newest.actions, kind = newest.kind] {
    session_.root->banner().hide();
    if (kind == kConflictKind) {
      resolveOperation(0);
      return;
    }
    if (kind == kTransferResultKind) {
      notifications_.dismiss(id);
      showTransfers();
      return;
    }
    for (const auto& action : actions) {
      if (action.key == kDefaultAction) {
        notifications_.invoke(id, kDefaultAction);
        return;
      }
    }
  });
  banner->setOnDismiss([this, id = newest.id] {
    session_.root->banner().hide();
    notifications_.dismiss(id);
  });
  banner->setOnAction([this, id = newest.id](const std::string& key) {
    session_.root->banner().hide();
    notifications_.invoke(id, key);
  });
  root.setBannerHeight(shown->height());
  // The slot forgets the previous banner before that one is destroyed.
  bannerIcon_ = {};
  banner_ = shown;
  bannerAppIcon_ = newest.appIcon;
  root.banner().set(std::move(banner));
  loadBannerIcon();
  root.banner().show();
  updateOverlay();
  if (newest.critical) {
    bannerTimer_.reset();
  } else {
    bannerTimer_ = loop_.after(kBannerTime, [this] { session_.root->banner().hide(); });
  }
}

void Presentation::loadBannerIcon() {
  if (banner_) {
    images_->application(
        bannerIcon_, bannerAppIcon_, Banner::kIconSize, appearance_.dark,
        [shown = banner_](sk_sp<SkImage> image) { shown->setIcon(std::move(image)); });
  }
}

// The password prompts of polkit, NetworkManager and Bluetooth pairing. One at a
// time, and never over the lock screen.
void Presentation::refreshPrompts() {
  if (locked_) {
    return;
  }
  std::string key;
  toolkit::DialogRequest dialog;
  // Answered, not dismissed by a stray tap.
  dialog.dismissible = false;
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
      if (authorization_) {
        authorization_->respond(id, values.front());
      }
    };
    dialog.rejected = [this, id = request.id] {
      promptKey_.clear();
      if (authorization_) {
        authorization_->cancel(id);
      }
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
    session_.root->dialogs().close(prompt_);
  }
  promptKey_ = key;
  if (!key.empty()) {
    prompt_ = session_.root->dialogs().show(std::move(dialog));
  }
}

void Presentation::refreshLockNotifications() {
  if (!lockRoot_) {
    return;
  }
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
  lockPanels_.root->shade()->notifications().setLockedLines(lines);
  lockRoot_->screen().setNotifications(std::move(lines));
}

// Settings of the system.

void Presentation::createAuthorization() {
  const auto& state = login_.state();
  if (mode_ != graphics::SessionMode::Session || authorization_ || !state ||
      state->session.empty()) {
    return;
  }
  // The polkit agent of the session, once logind names it.
  authorization_ = std::make_unique<services::Authorization>(loop_, state->session);
  subscriptions_.push_back(authorization_->changed().connect([this] { refreshPrompts(); }));
  refreshPrompts();
}

// Light text for the dimmed wallpaper behind recents.
sk_sp<SkImage> Presentation::labelImage(const std::string& name) const {
  toolkit::TextStyle style =
      toolkit::textStyle(appearance_, toolkit::TextRole::Label, toolkit::ColorRole::TextPrimary);
  style.color = SK_ColorWHITE;
  toolkit::TextBlock text;
  text.set(name, style);
  const SkSize size = text.measure(kLabelWidth);
  const float scale = options_.display.scale;
  const sk_sp<SkSurface> surface = SkSurfaces::Raster(
      SkImageInfo::MakeN32Premul(std::max(static_cast<int>(std::ceil(size.width() * scale)), 1),
                                 std::max(static_cast<int>(std::ceil(size.height() * scale)), 1)));
  if (!surface) {
    return nullptr;
  }
  SkCanvas& canvas = *surface->getCanvas();
  canvas.clear(SK_ColorTRANSPARENT);
  canvas.scale(scale, scale);
  text.paint(canvas, SkRect::MakeWH(std::ceil(size.width()), size.height()));
  return surface->makeImageSnapshot();
}

void Presentation::sendApplications() {
  if (!home_) {
    return;
  }
  for (const Home::Tile& tile : home_->tiles()) {
    const std::string appId =
        tile.id.ends_with(".desktop") ? tile.id.substr(0, tile.id.size() - 8) : tile.id;
    // Some windows are named after their startup class rather than their entry.
    for (const std::string& name : {appId, tile.startupClass}) {
      if (name.empty()) {
        continue;
      }
      const std::uint32_t icon = tile.icon ? tile.icon->uniqueID() : 0;
      Sent& last = sent_[name];
      if (last.icon != icon || last.area != tile.area) {
        last.icon = icon;
        last.area = tile.area;
        link_.setApplication(display_, name, tile.icon, tile.area);
      }
      // After the application, which the compositor then knows.
      if (last.label != tile.name) {
        last.label = tile.name;
        link_.setLabel(display_, name, labelImage(tile.name));
      }
    }
  }
}

void Presentation::applyPreferences() {
  const services::PreferenceState& state = preferences_.state();
  screenRoot_->setWallpaper(state.wallpaper);
  if (lockRoot_) {
    lockRoot_->screen().setWallpaper(state.wallpaper);
    refreshLockNotifications();
  }
  const std::time_t now = std::time(nullptr);
  std::tm local{};
  if (localtime_r(&now, &local)) {
    tell(local);
  }
}

void Presentation::applyTheme() {
  if (theme_.dark() == appearance_.dark) {
    return;
  }
  appearance_ = appearanceFor(theme_.dark());
  for (toolkit::Surface* surface : surfaces()) {
    if (surface) {
      // What it shows stays until everything of the new theme is ready.
      surface->hold(true);
      surface->scene().setAppearance(appearance_);
      surface->scene().layout();
    }
  }
  loadBannerIcon();
  sendThemeColors();
  themeTimer_ = loop_.after(kThemeDeadline, [this] { showTheme(); });
  images_->whenSettled([this] { showTheme(); });
}

void Presentation::showTheme() {
  themeTimer_.reset();
  for (toolkit::Surface* surface : surfaces()) {
    if (surface) {
      surface->hold(false);
    }
  }
}

void Presentation::tell(const std::tm& time) {
  const std::string clock = format(time, preferences_.state().hour24 ? "%H:%M" : "%-I:%M %p");
  for (StatusBar* status : statusBars()) {
    if (status) {
      status->setTime(clock);
    }
  }
  if (lockRoot_) {
    lockRoot_->screen().setTime(clock, format(time, "%A, %-e %B"));
  }
  for (OverlayRoot* root : {session_.root, lockPanels_.root}) {
    if (root) {
      root->shade()->setDate(format(time, "%a %-e %b"));
    }
  }
}

// Test control, only in test setups of the system.

void Presentation::control(const std::string& line) {
  std::istringstream words(line);
  std::string command;
  words >> command;
  if (command == "open") {
    std::string name;
    std::string detail;
    words >> name >> detail;
    if (name == "quick") {
      OverlayRoot& root = *front().root;
      root.shade()->setLocked(locked_);
      root.shade()->show(Shade::Panel::Controls);
      updateOverlay();
    } else if (name == "notifications") {
      OverlayRoot& root = *front().root;
      root.shade()->setLocked(locked_);
      root.shade()->show(Shade::Panel::Notifications);
      updateOverlay();
    } else if (name == "dialog") {
      // Over whatever is in front, as a system question comes.
      front().root->dialogs().show({.title = "Allow this?",
                                    .message = "What lies below stays in view, softened.",
                                    .accept = "Allow"});
      updateOverlay();
    } else if (name == "power") {
      showPowerMenu();
    } else if (name == "volume") {
      showVolume();
    } else if (name == "lock") {
      link_.lock();
    } else if (name == "unlock-entry") {
      if (lockRoot_) {
        lockRoot_->screen().reveal();
      }
    } else {
      dismissSessionOverlays();
      updateOverlay();
      if (name == "home") {
        link_.home();
      } else if (name == "settings") {
        activation_->openSettings(detail);
      } else if (name == "terminal") {
        activation_->open("org.veyrune.Terminal.desktop");
      } else if (name == "files" && !detail.empty()) {
        activation_->present("org.veyrune.Files.desktop", detail);
      } else if (name == "files") {
        activation_->open("org.veyrune.Files.desktop");
      }
    }
  } else if (command == "type") {
    std::string text;
    std::getline(words >> std::ws, text);
    for (const char c : text) {
      toolkit::KeyEvent event;
      event.pressed = true;
      event.text = std::string(1, c);
      type(event);
    }
  } else if (command == "return") {
    toolkit::KeyEvent event;
    event.pressed = true;
    event.keysym = XKB_KEY_Return;
    type(event);
    event.pressed = false;
    type(event);
  }
}

}  // namespace veyrune::interface
