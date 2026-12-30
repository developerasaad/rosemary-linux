// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Shell/Shell.h"

#include <glib.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <ctime>
#include <set>
#include <utility>

#include "Services/Mapping.h"
#include "Services/Text.h"
#include "Shell/Indicators.h"

namespace veyrune::shell {
namespace {

constexpr std::chrono::seconds kMessageTime{6};
// The system has confirmed a slider's value by then.
constexpr std::chrono::milliseconds kSliderSettle{500};
constexpr std::size_t kTitleBytes = 256;
// The brightness slider spans from the floor of the Display service to 100 %.
constexpr int kDimmest = services::kMinimumBrightnessPercent;
// Above this share a slider's fill reaches under its icon.
constexpr float kFilled = 0.12F;

// The size of a surface along the edge it is anchored to.
graphics::LayerOptions bar(const char* name, std::uint32_t edge, float height) {
  return {.name = name,
          .layer = graphics::Layer::Top,
          .anchor = edge | graphics::anchor::kLeft | graphics::anchor::kRight,
          .size = {0, static_cast<int>(height)},
          .exclusiveZone = static_cast<int>(height),
          .opaque = true};
}

// A surface over the area between the bars, and above the on-screen keyboard.
graphics::LayerOptions screen(const char* name, bool opaque,
                              graphics::KeyboardInteractivity keyboard =
                                  graphics::KeyboardInteractivity::None) {
  return {.name = name,
          .layer = graphics::Layer::Top,
          .anchor = graphics::anchor::kAll,
          .keyboard = keyboard,
          .opaque = opaque};
}

std::string subtitle(const services::WifiNetwork& network,
                     services::Connectivity connectivity) {
  if (network.active) {
    return connectivity == services::Connectivity::Limited ? "Connected, limited" : "Connected";
  }
  if (network.connecting) {
    return "Connecting\u2026";
  }
  if (network.known) {
    return "Saved";
  }
  if (network.security == services::WifiSecurity::Enterprise) {
    return "Enterprise";
  }
  return network.security == services::WifiSecurity::Open ? "Open" : "Secured";
}

}  // namespace

foundation::Result<std::unique_ptr<Shell>> Shell::create(foundation::MainLoop& loop,
                                                         graphics::Display& display,
                                                         icons::Loader& loader,
                                                         ShellServices services) {
  std::unique_ptr<Shell> shell(new Shell(loop, display, loader, services));
  auto toplevels = display.createToplevels([raw = shell.get()] {
    if (raw->toplevels_) {
      raw->navigation_.update(raw->toplevels_->list());
      raw->schedule();
    }
  });
  if (!toplevels) {
    return toplevels.error();
  }
  shell->toplevels_ = std::move(toplevels).value();
  // The windows that are open already, so that the home screen does not cover
  // them after a restart.
  if (auto done = display.roundtrip(); !done) {
    return done.error();
  }
  shell->apply();
  return shell;
}

Shell::Shell(foundation::MainLoop& loop, graphics::Display& display, icons::Loader& loader,
             ShellServices services)
    : loop_(loop), display_(display), loader_(loader), services_(services), images_(loader) {
  createWindows();
  connectViews();
  connectServices();
}

void Shell::createWindows() {
  auto status = std::make_unique<StatusBar>();
  statusView_ = status.get();
  // Its surface stays, so it tells the scale of the output.
  status_ = std::make_unique<Window>(
      loop_, std::move(status),
      bar("veyrune-status-bar", graphics::anchor::kTop, StatusBar::kHeight),
      [this](float scale) { setScale(scale); });
  auto gesture = std::make_unique<GestureBar>();
  gesture->setOnHome([this] { goHome(); });
  gesture->setOnSwitcher([this] { openSwitcher(); });
  gesture_ = std::make_unique<Window>(
      loop_, std::move(gesture),
      bar("veyrune-gesture-bar", graphics::anchor::kBottom, GestureBar::kHeight), nullptr);
  auto home = std::make_unique<HomeScreen>();
  homeView_ = home.get();
  home_ = std::make_unique<Window>(loop_, std::move(home), screen("veyrune-home", true), nullptr);
  auto switcher = std::make_unique<Switcher>();
  switcherView_ = switcher.get();
  switcher_ = std::make_unique<Window>(loop_, std::move(switcher),
                                       screen("veyrune-switcher", false), nullptr);
  auto shade = std::make_unique<ControlCenter>();
  shadeView_ = shade.get();
  shade_ = std::make_unique<Window>(loop_, std::move(shade),
                                    screen("veyrune-control-center", false), nullptr);
  auto banner = std::make_unique<Banner>();
  bannerView_ = banner.get();
  banner_ = std::make_unique<Window>(
      loop_, std::move(banner),
      graphics::LayerOptions{.name = "veyrune-banner",
                             .layer = graphics::Layer::Overlay,
                             .anchor = graphics::anchor::kTop | graphics::anchor::kLeft |
                                       graphics::anchor::kRight,
                             .size = {0, 1}},
      nullptr);

  status_->show(display_);
  gesture_->show(display_);
  clock_ = std::make_unique<Clock>(loop_, [this](const std::tm& time) {
    std::array<char, 16> text{};
    const std::size_t length = std::strftime(text.data(), text.size(), "%H:%M", &time);
    statusView_->setTime(std::string(text.data(), length));
  });
}

void Shell::connectViews() {
  statusView_->setOnPull([this](float edge) { pull(edge); });
  statusView_->setOnRelease([this](float velocity) {
    if (shadeOpen_) {
      shadeView_->settle(velocity);
    }
  });
  homeView_->setOnLaunch([this](const std::string& id) { launch(id); });
  switcherView_->setOnSelect([this](std::uint64_t id) { select(id); });
  switcherView_->setOnClose([this](std::uint64_t id) { toplevels_->close(id); });
  switcherView_->setOnLeave([this] {
    navigation_.closeSwitcher();
    schedule();
  });
  shadeView_->setOnClosed([this] {
    shadeOpen_ = false;
    schedule();
  });
  shadeView_->setOnToggle(
      [this](ControlCenter::ToggleId id, bool on) { toggle(id, on); });
  shadeView_->setOnSlide(
      [this](ControlCenter::SliderId id, float value) { slide(id, value); });
  shadeView_->setOnSlideEnd(
      [this] { sliderTimer_ = loop_.after(kSliderSettle, [this] { schedule(); }); });
  shadeView_->setOnNetwork([this](const std::string& ssid) {
    const auto& network = services_.network.state();
    if (!network) {
      return;
    }
    const auto found = std::find_if(network->networks.begin(), network->networks.end(),
                                    [&ssid](const auto& entry) { return entry.ssid == ssid; });
    if (found != network->networks.end() && !found->active) {
      shadeView_->showMessage({});
      services_.network.connect(ssid, report("Could not connect to " + found->name));
    }
  });
  shadeView_->setOnAction([this](ControlCenter::ActionId id) { act(id); });
  // The service changes within these calls; the banner follows later.
  bannerView_->setOnOpen([this] {
    if (notification_) {
      const auto& actions = notification_->actions;
      const bool hasDefault =
          std::any_of(actions.begin(), actions.end(),
                      [](const auto& action) { return action.key == Banner::kDefaultAction; });
      if (hasDefault) {
        services_.notifications.invoke(notification_->id, Banner::kDefaultAction);
      } else {
        services_.notifications.dismiss(notification_->id);
      }
    }
  });
  bannerView_->setOnDismiss([this] {
    if (notification_) {
      services_.notifications.dismiss(notification_->id);
    }
  });
  bannerView_->setOnAction([this](const std::string& key) {
    if (notification_) {
      services_.notifications.invoke(notification_->id, key);
    }
  });
}

void Shell::connectServices() {
  const auto follow = [this](services::Signal& signal) {
    subscriptions_.push_back(signal.connect([this] { schedule(); }));
  };
  follow(services_.network.changed());
  follow(services_.audio.changed());
  follow(services_.power.changed());
  follow(services_.backlight.changed());
  follow(services_.bluetooth.changed());
  follow(services_.login.changed());
  follow(services_.notifications.changed());
  follow(services_.keyboard.changed());
  subscriptions_.push_back(services_.applications.changed().connect([this] {
    // Icons may have been installed, replaced or removed.
    loader_.clear();
    applicationImages_.clear();
    taskImages_.clear();
    schedule();
  }));
}

void Shell::schedule() {
  if (!scheduled_) {
    scheduled_ = true;
    applyTask_ = loop_.after(std::chrono::milliseconds(0), [this] { apply(); });
  }
}

// Views only change here and in their own events, so that no view is rebuilt
// while it handles a touch.
void Shell::apply() {
  scheduled_ = false;
  const auto& login = services_.login.state();
  if (!authorization_ && login && !login->session.empty()) {
    authorization_ = std::make_unique<services::Authorization>(loop_, login->session);
    subscriptions_.push_back(authorization_->changed().connect([this] { schedule(); }));
  }
  refreshStatus();
  refreshHome();
  refreshPrompt();
  showSurfaces();
  refreshSwitcher();
  refreshShade();
  refreshBanner();
}

SkColor Shell::tint(bool filled) const {
  return appearance_.color(filled ? ui::ColorRole::OnAccent : ui::ColorRole::TextPrimary);
}

void Shell::refreshStatus() {
  const std::array<std::optional<Indicator>, 3> indicators = {
      wifiIndicator(services_.network.state()), bluetoothIndicator(services_.bluetooth.state()),
      batteryIndicator(services_.power.state())};
  for (std::size_t i = 0; i < indicators.size(); ++i) {
    const auto slot = static_cast<StatusBar::Slot>(i);
    statusView_->setIndicator(slot, indicators[i]);
    if (indicators[i]) {
      images_.symbol(statusImages_[i], indicators[i]->symbol, indicators[i]->state,
                     StatusBar::kIconSize, appearance_.color(ui::ColorRole::TextPrimary),
                     [this, slot](sk_sp<SkImage> image) {
                       statusView_->setImage(slot, std::move(image));
                     });
    }
  }
}

void Shell::refreshHome() {
  const auto& entries = services_.applications.entries();
  if (!entries) {
    return;
  }
  homeView_->setApplications(*entries);
  for (const services::ApplicationEntry& entry : *entries) {
    images_.application(applicationImages_[entry.id], entry.iconName,
                        appearance_.metrics.iconApplication, appearance_.dark,
                        [this, id = entry.id](sk_sp<SkImage> image) {
                          homeView_->setIcon(id, std::move(image));
                        });
  }
}

void Shell::refreshSwitcher() {
  if (navigation_.screen() != Screen::Switcher) {
    return;
  }
  const auto& entries = services_.applications.entries();
  std::vector<Task> tasks;
  std::map<std::uint64_t, std::string> icons;
  for (const graphics::Toplevel& toplevel : navigation_.running()) {
    const services::ApplicationEntry* entry =
        entries ? findApplication(*entries, toplevel.appId) : nullptr;
    const std::string appId = services::displayText(toplevel.appId, kTitleBytes);
    std::string title = services::displayText(toplevel.title, kTitleBytes);
    if (title.empty()) {
      title = entry ? entry->name : appId;
    }
    tasks.push_back({toplevel.id, std::move(title)});
    icons[toplevel.id] = entry ? entry->iconName : appId;
  }
  switcherView_->setTasks(std::move(tasks));
  std::erase_if(taskImages_, [&icons](const auto& slot) { return !icons.contains(slot.first); });
  for (const auto& [id, name] : icons) {
    images_.application(taskImages_[id], name, TaskCard::kIconSize, appearance_.dark,
                        [this, window = id](sk_sp<SkImage> image) {
                          switcherView_->setIcon(window, std::move(image));
                        });
  }
}

void Shell::refreshShade() {
  const auto& network = services_.network.state();
  std::optional<Toggle> wifi = Toggle{.on = false, .subtitle = "Unavailable", .enabled = false};
  if (network) {
    if (!network->wifiPresent) {
      wifi = std::nullopt;
    } else {
      std::string state = network->wifiEnabled ? "Not connected" : "Off";
      for (const services::WifiNetwork& each : network->networks) {
        if (each.active) {
          state = each.name;
        }
      }
      wifi = Toggle{.on = network->wifiEnabled,
                    .subtitle = std::move(state),
                    .enabled = network->wifiHardwareEnabled};
    }
  }
  shadeView_->setToggle(ControlCenter::kWifi, wifi);

  const auto& bluetooth = services_.bluetooth.state();
  std::optional<Toggle> radio = Toggle{.on = false, .subtitle = "Unavailable", .enabled = false};
  if (bluetooth) {
    radio = bluetooth->adapter ? std::optional<Toggle>(Toggle{
                                     .on = bluetooth->powered,
                                     .subtitle = bluetooth->powered ? "On" : "Off"})
                               : std::nullopt;
  }
  shadeView_->setToggle(ControlCenter::kBluetooth, radio);

  const auto& keyboard = services_.keyboard.state();
  Toggle typing = {.on = false, .subtitle = "Unavailable", .enabled = false};
  if (keyboard) {
    typing = {.on = keyboard->visible, .subtitle = keyboard->visible ? "Shown" : "Hidden"};
  }
  shadeView_->setToggle(ControlCenter::kKeyboard, typing);

  const bool wifiOn = wifi && wifi->on;
  const bool bluetoothOn = radio && radio->on;
  images_.symbol(shadeImages_["wifi"], "status/wifi", wifiOn ? "full" : "off",
                 appearance_.metrics.iconSmall, tint(wifiOn), [this](sk_sp<SkImage> image) {
                   shadeView_->setToggleIcon(ControlCenter::kWifi, std::move(image));
                 });
  images_.symbol(shadeImages_["bluetooth"], "status/bluetooth", bluetoothOn ? "on" : "off",
                 appearance_.metrics.iconSmall, tint(bluetoothOn), [this](sk_sp<SkImage> image) {
                   shadeView_->setToggleIcon(ControlCenter::kBluetooth, std::move(image));
                 });

  const auto& backlight = services_.backlight.state();
  std::optional<float> brightness;
  if (backlight) {
    brightness = std::clamp(static_cast<float>(backlight->percent - kDimmest) /
                                static_cast<float>(100 - kDimmest),
                            0.0F, 1.0F);
    images_.symbol(shadeImages_["brightness"], "status/brightness",
                   brightnessState(backlight->percent), appearance_.metrics.iconSmall,
                   tint(*brightness > kFilled), [this](sk_sp<SkImage> image) {
                     shadeView_->setSliderIcon(ControlCenter::kBrightness, std::move(image));
                   });
  }
  shadeView_->setSlider(ControlCenter::kBrightness, brightness, true);

  const auto& volume = services_.audio.state();
  const float level = volume ? static_cast<float>(volume->level) : 0.0F;
  shadeView_->setSlider(ControlCenter::kVolume, level, volume.has_value());
  images_.symbol(shadeImages_["volume"], "status/volume", volumeState(volume),
                 appearance_.metrics.iconSmall, tint(level > kFilled),
                 [this](sk_sp<SkImage> image) {
                   shadeView_->setSliderIcon(ControlCenter::kVolume, std::move(image));
                 });

  const auto& login = services_.login.state();
  shadeView_->setActionEnabled(ControlCenter::kLock, login.has_value());
  shadeView_->setActionEnabled(ControlCenter::kRestart, login && login->canRestart);
  shadeView_->setActionEnabled(ControlCenter::kPowerOff, login && login->canPowerOff);
  const std::array<const char*, 3> actions = {"action/lock", "action/restart", "action/power"};
  for (std::size_t i = 0; i < actions.size(); ++i) {
    const auto id = static_cast<ControlCenter::ActionId>(i);
    images_.symbol(shadeImages_[actions[i]], actions[i], "", appearance_.metrics.iconSmall,
                   tint(false), [this, id](sk_sp<SkImage> image) {
                     shadeView_->setActionIcon(id, std::move(image));
                   });
  }
  refreshNetworks();
}

void Shell::refreshNetworks() {
  const auto& network = services_.network.state();
  std::vector<NetworkRow> rows;
  std::string note;
  if (!network) {
    note = "Network unavailable";
  } else if (!network->wifiEnabled) {
    note = "Wi-Fi is off";
  } else {
    for (const services::WifiNetwork& each : network->networks) {
      rows.push_back({.ssid = each.ssid,
                      .name = each.name,
                      .subtitle = subtitle(each, network->connectivity),
                      .signal = signalState(each.strength),
                      .secured = each.security != services::WifiSecurity::Open,
                      .active = each.active});
    }
    if (rows.empty()) {
      note = "Searching for networks\u2026";
    }
  }
  shadeView_->setNetworks(std::move(rows), note, !network || network->wifiPresent);

  const auto set = [this](const char* slot, const char* symbol, const char* state,
                          ui::ColorRole color, sk_sp<SkImage> ControlCenter::NetworkIcons::*icon) {
    images_.symbol(shadeImages_[slot], symbol, state, appearance_.metrics.iconSmall,
                   appearance_.color(color), [this, icon](sk_sp<SkImage> image) {
                     networkIcons_.*icon = std::move(image);
                     shadeView_->setNetworkIcons(networkIcons_);
                   });
  };
  using Icons = ControlCenter::NetworkIcons;
  set("low", "status/wifi", "low", ui::ColorRole::TextPrimary, &Icons::low);
  set("medium", "status/wifi", "medium", ui::ColorRole::TextPrimary, &Icons::medium);
  set("full", "status/wifi", "full", ui::ColorRole::TextPrimary, &Icons::full);
  set("secured", "action/lock", "", ui::ColorRole::TextSecondary, &Icons::secured);
}

void Shell::refreshBanner() {
  const auto& list = services_.notifications.list();
  if (!list || list->empty()) {
    notification_.reset();
    banner_->hide();
    return;
  }
  const services::Notification& newest = list->front();
  if (notification_ != newest) {
    notification_ = newest;
    bannerView_->setNotification(newest);
    bannerImage_ = {};
    std::string icon = !newest.appIcon.empty()      ? newest.appIcon
                       : !newest.desktopEntry.empty() ? newest.desktopEntry
                                                      : newest.appName;
    if (icon.starts_with("file://")) {
      icon.erase(0, std::strlen("file://"));
    }
    images_.application(bannerImage_, icon, Banner::kIconSize, appearance_.dark,
                        [this](sk_sp<SkImage> image) { bannerView_->setIcon(std::move(image)); });
    banner_->resize(display_, {0, static_cast<int>(bannerView_->height())});
  }
  banner_->show(display_);
}

void Shell::refreshPrompt() {
  std::optional<PromptKey> key;
  const auto* polkit = authorization_ && authorization_->state() &&
                               authorization_->state()->request
                           ? &*authorization_->state()->request
                           : nullptr;
  const auto& network = services_.network.state();
  if (polkit) {
    key = PromptKey{.polkit = true, .id = polkit->id, .secret = !polkit->echo};
  } else if (network && network->secretRequest) {
    key = PromptKey{.polkit = false, .id = network->secretRequest->id};
  }
  if (key != promptKey_) {
    promptView_ = nullptr;
    prompt_.reset();
    request_.reset();
    promptKey_ = key;
    if (key) {
      showPrompt(*key);
    }
  }
  if (promptView_ && polkit && request_ != *polkit) {
    request_ = *polkit;
    promptView_->setBusy(!polkit->awaitingResponse);
    promptView_->showError(polkit->error);
  }
}

void Shell::showPrompt(const PromptKey& key) {
  PromptContent content;
  if (key.polkit) {
    const services::AuthenticationRequest& request = *authorization_->state()->request;
    content = PromptContent{.title = "Authentication required",
                            .message = request.message,
                            .field = request.user.empty() ? "Password"
                                                          : "Password for " + request.user,
                            .confirm = "Authenticate",
                            .secret = key.secret};
    if (!key.secret && !request.prompt.empty()) {
      content.field = request.prompt;
    }
  } else {
    const services::SecretRequest& request = *services_.network.state()->secretRequest;
    content = PromptContent{.title = "Join \u201c" + request.networkName + "\u201d",
                            .message = request.retry
                                           ? "The password was not accepted. Enter it again."
                                           : "Enter the network\u2019s password.",
                            .field = "Password",
                            .confirm = "Join"};
  }
  auto view = std::make_unique<Prompt>(std::move(content));
  promptView_ = view.get();
  view->setOnSubmit([this] { submitPrompt(); });
  view->setOnCancel([this] { cancelPrompt(); });
  prompt_ = std::make_unique<Window>(
      loop_, std::move(view),
      screen("veyrune-prompt", false, graphics::KeyboardInteractivity::Exclusive), nullptr);
  // Its scene holds the view now; focusing the field asks for the keyboard.
  promptView_->field().focus();
}

void Shell::submitPrompt() {
  if (!promptKey_ || !promptView_) {
    return;
  }
  if (promptKey_->polkit) {
    promptView_->setBusy(true);
    promptView_->showError({});
    authorization_->respond(promptKey_->id, promptView_->takeInput());
    return;
  }
  std::string password = promptView_->takeInput();
  const foundation::Result<void> accepted =
      services_.network.providePassword(promptKey_->id, password);
  explicit_bzero(password.data(), password.size());
  promptView_->showError(accepted ? std::string() : accepted.error().message);
  schedule();
}

void Shell::cancelPrompt() {
  if (promptKey_) {
    if (promptKey_->polkit) {
      authorization_->cancel(promptKey_->id);
    } else {
      services_.network.cancelPassword(promptKey_->id);
    }
  }
  schedule();
}

// Surfaces on the same layer are stacked in the order they were created, so the
// ones above a newly created one are created again.
void Shell::showSurfaces() {
  const Screen current = navigation_.screen();
  if (current != shownScreen_) {
    // Leaving an application, its on-screen keyboard goes with it.
    const auto& keyboard = services_.keyboard.state();
    if (shownScreen_ == Screen::Application && !prompt_ && keyboard && keyboard->visible) {
      services_.keyboard.setVisible(false, nullptr);
    }
    if (current == Screen::Application) {
      shadeOpen_ = false;
    } else if (current == Screen::Switcher) {
      // Cards that were swiped away return if their windows did not close.
      switcherView_->clear();
    }
    shownScreen_ = current;
  }
  if (!shadeOpen_) {
    shadeView_->reset();
  }
  const std::array<std::pair<Window*, bool>, 4> stack = {
      {{home_.get(), current == Screen::Home},
       {switcher_.get(), current == Screen::Switcher},
       {shade_.get(), shadeOpen_},
       {prompt_.get(), prompt_ != nullptr}}};
  bool raise = false;
  for (const auto& [window, wanted] : stack) {
    if (!window) {
      continue;
    }
    if (!wanted) {
      window->hide();
    } else if (!window->shown()) {
      window->show(display_);
      raise = true;
    } else if (raise) {
      window->hide();
      window->show(display_);
    }
  }
}

void Shell::setScale(float scale) {
  if (scale != images_.scale()) {
    images_.setScale(scale);
    schedule();
  }
}

void Shell::goHome() {
  shadeOpen_ = false;
  navigation_.goHome();
  schedule();
}

void Shell::openSwitcher() {
  shadeOpen_ = false;
  navigation_.openSwitcher();
  schedule();
}

void Shell::select(std::uint64_t id) {
  toplevels_->activate(id);
  navigation_.show(id);
  schedule();
}

void Shell::pull(float edge) {
  // Not over a prompt, which would cover it.
  if (prompt_) {
    return;
  }
  if (!shadeOpen_) {
    shadeOpen_ = true;
    services_.network.scan(nullptr);
    shadeView_->showMessage({});
    schedule();
  }
  shadeView_->pull(edge);
}

void Shell::launch(const std::string& id) {
  homeView_->showMessage({});
  // The windows of the application that were open already.
  std::set<std::uint64_t> open;
  for (const graphics::Toplevel& toplevel : navigation_.running()) {
    open.insert(toplevel.id);
  }
  services_.applications.launch(
      id, guard([this, id, open = std::move(open)](const foundation::Result<void>& result) {
        if (!result) {
          g_warning("%s", result.error().describe().c_str());
          homeView_->showMessage(result.error().message);
          homeMessageTimer_ = loop_.after(kMessageTime, [this] { homeView_->showMessage({}); });
          return;
        }
        // An application that runs already may only be told to show itself, and
        // does not; its window is raised then, unless a new one appeared.
        const auto& entries = services_.applications.entries();
        if (!entries) {
          return;
        }
        std::optional<std::uint64_t> old;
        for (const graphics::Toplevel& toplevel : navigation_.running()) {
          const services::ApplicationEntry* entry = findApplication(*entries, toplevel.appId);
          if (!entry || entry->id != id) {
            continue;
          }
          if (!open.contains(toplevel.id)) {
            return;
          }
          old = old.value_or(toplevel.id);
        }
        if (old) {
          select(*old);
        }
      }));
}

void Shell::toggle(ControlCenter::ToggleId id, bool on) {
  shadeView_->showMessage({});
  switch (id) {
    case ControlCenter::kWifi:
      services_.network.setWifiEnabled(on, report("Could not change Wi-Fi"));
      break;
    case ControlCenter::kBluetooth:
      services_.bluetooth.setPowered(on, report("Could not change Bluetooth"));
      break;
    case ControlCenter::kKeyboard:
      // Closed, so that the keyboard types into the application.
      services_.keyboard.setVisible(on, report("Could not change the keyboard", on));
      break;
  }
}

void Shell::slide(ControlCenter::SliderId id, float value) {
  shadeView_->showMessage({});
  if (id == ControlCenter::kBrightness) {
    const int percent =
        kDimmest + static_cast<int>(std::lround(value * static_cast<float>(100 - kDimmest)));
    services_.backlight.setBrightness(percent, report("Could not change the brightness"));
    return;
  }
  services_.audio.setVolume(static_cast<double>(value), report("Could not change the volume"));
  const auto& volume = services_.audio.state();
  if (volume && volume->muted && value > 0) {
    services_.audio.setMuted(false, report("Could not unmute"));
  }
}

void Shell::act(ControlCenter::ActionId id) {
  shadeView_->showMessage({});
  switch (id) {
    case ControlCenter::kLock:
      services_.login.lock(report("Could not lock the screen", true));
      break;
    case ControlCenter::kRestart:
      services_.login.restart(report("Could not restart"));
      break;
    case ControlCenter::kPowerOff:
      services_.login.powerOff(report("Could not power off"));
      break;
  }
}

services::Completion Shell::report(std::string what, bool closeAfter) {
  return guard([this, what = std::move(what), closeAfter](const foundation::Result<void>& result) {
    if (!result) {
      g_warning("%s: %s", what.c_str(), result.error().describe().c_str());
      shadeView_->showMessage(what);
      shadeMessageTimer_ = loop_.after(kMessageTime, [this] { shadeView_->showMessage({}); });
      // The controls show the actual state again.
      schedule();
    } else if (closeAfter && shadeOpen_) {
      shadeView_->close();
    }
  });
}

services::Completion Shell::guard(services::Completion completion) {
  return [alive = std::weak_ptr<bool>(alive_),
          completion = std::move(completion)](const foundation::Result<void>& result) {
    if (alive.lock()) {
      completion(result);
    }
  };
}

}  // namespace veyrune::shell
