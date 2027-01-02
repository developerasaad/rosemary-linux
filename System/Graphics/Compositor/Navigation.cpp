// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// What is in front, home, an application or recents, and the transitions between
// them: launching from a tile on home, going back to it, recents and switching
// between windows. Every transition starts from where the window is drawn now, so
// that it can be interrupted or reversed at any frame. Windows are only ever
// minimized here, as ordinary window management; nothing suspends or ends an
// application.
#include <glib.h>

#include <algorithm>
#include <cmath>
#include <utility>

#include "Graphics/Compositor/Server.h"
#include "Graphics/Compositor/Stage.h"

namespace veyrune::graphics {

namespace {

using foundation::Curve;

// Android's durations and springs: a launch follows the emphasized path, a window
// going home or into recents rides a spring.
constexpr float kLaunchSeconds = 0.5F;
constexpr float kResumeSeconds = 0.34F;
const Curve kHomeSpring = Curve::spring(0.44F, 0.8F);
const Curve kRecentsSpring = Curve::spring(0.38F, 0.86F);
const Curve kSettleSpring = Curve::spring(0.3F, 1.0F);
// The icon of a launch gives way to its window, which is there: quickly, as on
// Android. Where the window is still awaited once the splash has grown, the icon
// comes back gently, so that a window just after that shows no flicker of it.
const Curve kUncover = Curve::timed(0.15F);
const Curve kAwait = Curve::eased(0.5F, 0.6F, 0.0F, 1.0F, 1.0F);
// The corners of a window in a transition are the display's, so that it lifts off
// the screen in its shape; at least this, where the display's are square.
constexpr float kLeastWindowRadius = 24;
// The corners of an application's icon, for its size.
constexpr float kIconCorners = 0.25F;
constexpr float kSwitchGap = 16;
constexpr float kHoldShrink = 0.25F;
// Recents this far in hides home.
constexpr float kCovered = 0.99F;
// How the cards held from home follow the finger, and how far to the side they
// come from.
constexpr float kHeldFollow = 0.25F;
constexpr float kHeldEntry = 0.5F;
const Curve kFollowSpring = Curve::spring(0.15F, 1.0F);
// Android's launcher content: back behind a window that opens over it, and
// forward again, decelerating, as one leaves for home.
const Curve kRecede = Curve::eased(0.25F, 0.3F, 0.0F, 0.1F, 1.0F);
const Curve kReveal = Curve::eased(0.35F, 0.0F, 0.0F, 0.2F, 1.0F);

// A faster release than this moves a window no faster, in logical pixels a
// second, so that it does not overshoot off the display.
constexpr float kLargestRelease = 2500;
// A launch with no window by then has failed.
constexpr std::chrono::seconds kLaunchTimeout{10};
// A window still open this long after it was asked to close refuses, or asks.
constexpr std::chrono::milliseconds kCloseWait{700};

float lerp(float from, float to, float part) { return from + (to - from) * part; }

SkRect lerp(const SkRect& from, const SkRect& to, float part) {
  return SkRect::MakeLTRB(lerp(from.left(), to.left(), part), lerp(from.top(), to.top(), part),
                          lerp(from.right(), to.right(), part),
                          lerp(from.bottom(), to.bottom(), part));
}

}  // namespace

SkRect Compositor::Impl::windowRect() const { return SkRect::Make(screenRect()); }

float Compositor::Impl::windowRadius() const {
  return std::max(options.cornerRadius, kLeastWindowRadius);
}

Pose Compositor::Impl::fullPose() const { return {.rect = windowRect(), .radius = windowRadius()}; }

Pose Compositor::Impl::tilePose(const std::string& appId) const {
  const Application* known = application(appId);
  SkRect tile = known ? SkRect::Make(known->tile) : SkRect::MakeEmpty();
  if (tile.isEmpty()) {
    // Without a tile on home, towards the bottom centre.
    const SkRect area = SkRect::Make(usableArea);
    tile = SkRect::MakeXYWH(area.centerX() - 24, area.bottom() - 48, 48, 48);
  }
  // The corners of an icon's shape, as a window of the icon's width has them.
  const float corners = std::min(tile.width(), tile.height()) * kIconCorners;
  return {.rect = tile,
          .radius = corners * windowRect().width() / std::max(tile.width(), 1.0F),
          .splash = 1};
}

// Where a window goes home to: onto its tile, ending as its icon there, or
// fading away where home shows none.
Pose Compositor::Impl::homePose(const std::string& appId) const {
  Pose pose = tilePose(appId);
  const Application* known = application(appId);
  if (!known || known->tile.isEmpty()) {
    pose.alpha = 0;
  }
  // Only the icon is left of the window.
  pose.window = 0;
  return pose;
}

void Compositor::Impl::arriveHome(std::uint64_t id) {
  // Home takes the icon back at rest, where the window's came to rest.
  if (front == Front::Home && !launch) {
    setBehind(0);
  }
  // As long as home may take to draw a frame, well past it.
  constexpr std::chrono::milliseconds kIconWait{150};
  if (stage->handOver(id)) {
    iconDeadline = loop.after(kIconWait, [this] { stage->handedOver(iconSerial); });
  }
  updateVisibility();
}

// The velocity of a released finger in screen coordinates, bounded.
SkPoint Compositor::Impl::releaseVelocity() const {
  const SkPoint speed = navigation.velocity();  // to the right and upwards
  SkPoint velocity = {speed.x(), -speed.y()};
  const float length = velocity.length();
  if (length > kLargestRelease) {
    velocity.scale(kLargestRelease / length);
  }
  return velocity;
}

Toplevel& Compositor::Impl::dialogOf(Toplevel& window) const {
  // The most recently used of its dialogs, which blocks it until answered.
  for (auto it = toplevels.rbegin(); it != toplevels.rend(); ++it) {
    Toplevel& each = **it;
    if (&each != &window && each.mapped && each.revealed && !each.unmanaged() &&
        each.childOf(window)) {
      return each;
    }
  }
  return window;
}

std::vector<Toplevel*> Compositor::Impl::cardWindows() const {
  std::vector<Toplevel*> windows = recentWindows();
  std::erase_if(windows, [](const Toplevel* window) { return window->closing; });
  return windows;
}

RecentsLayout Compositor::Impl::recentsLayout() const {
  SkRect area = SkRect::Make(recentsArea);
  if (area.isEmpty()) {
    area = windowRect().makeInset(0, 48);
  }
  return {.window = logicalSize(), .area = area};
}

Pose Compositor::Impl::cardPose(int index) const {
  return {
      .rect = recentsLayout().cardAt(index, recentsScroll), .radius = windowRadius(), .chip = 1};
}

void Compositor::Impl::setFront(Front value) {
  if (value == front) {
    return;
  }
  const Front from = front;
  if (from == Front::Application) {
    dismissPopups();
  }
  front = value;
  recentsTouch.reset();
  // Home is behind whatever window is in front, and comes forward as the window
  // leaves. While recents covers it, it takes its new place unseen.
  if (value != Front::Recents) {
    const bool behind = value == Front::Application;
    if (from == Front::Recents && overview.shown.value() >= kCovered) {
      setBehind(behind ? 1.0F : 0.0F);
    } else {
      recedeHome(behind);
    }
  }
  animateOverview(0, value == Front::Recents ? 1.0F : 0.0F);
  if (value != Front::Recents) {
    // Cards leave with recents. The window coming to the front, or going home
    // from it, has a transition of its own.
    for (const std::uint64_t id : stage->ids()) {
      const bool moving =
          id == active && (value == Front::Application || from == Front::Application);
      if (id == Stage::kSplash || id == Stage::kLeaving || moving) {
        continue;
      }
      Pose gone = stage->pose(id).value_or(fullPose());
      gone.alpha = 0;
      gone.chip = 0;
      stage->animate(id, gone, Curve::timed(0.18F), [this, id] {
        stage->remove(id);
        updateVisibility();
      });
    }
  }
  channel->sendFront(static_cast<std::uint32_t>(value));
  updateVisibility();
  updateFocus();
  updateBarTones();
}

void Compositor::Impl::updateVisibility() {
  wlr_scene_node_set_enabled(&applications_->node, front == Front::Application && !locked);
  const Toplevel* current = find(active);
  for (const auto& window : toplevels) {
    if (!window->tree) {
      continue;
    }
    const bool visible =
        window->unmanaged() || (current && window->revealed && !stage->has(window->id) &&
                                (window.get() == current || current->childOf(*window)));
    wlr_scene_node_set_enabled(&window->tree->node, visible);
  }
  // Which window lies under the bars may have changed with it.
  updateBarTones();
  scheduleFrame();
}

void Compositor::Impl::updateFocus() {
  if (!seat) {
    return;
  }
  wlr_surface* target = nullptr;
  if (locked) {
    target = lockSurface();
  } else {
    // An overlay that needs the keyboard, then the interface surface that the user
    // touched, then the window in front.
    for (const auto& layer : layerSurfaces) {
      const wlr_layer_surface_v1* handle = layer->handle;
      if (handle->surface->mapped && handle->current.keyboard_interactive ==
                                         ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE) {
        target = handle->surface;
      }
    }
    if (!target && focusedLayer && focusedLayer->handle->surface->mapped) {
      target = focusedLayer->handle->surface;
    }
    const Toplevel* current = find(active);
    if (!target && front == Front::Application && current && current->mapped) {
      target = current->surface();
    }
  }
  if (target) {
    if (seat->keyboard_state.focused_surface != target) {
      wlr_keyboard* keyboard = wlr_seat_get_keyboard(seat);
      wlr_seat_keyboard_notify_enter(seat, target, keyboard ? keyboard->keycodes : nullptr,
                                     keyboard ? keyboard->num_keycodes : 0,
                                     keyboard ? &keyboard->modifiers : nullptr);
    }
  } else {
    wlr_seat_keyboard_clear_focus(seat);
    wlr_seat_pointer_notify_clear_focus(seat);
  }
  if (inputMethod) {
    // The interface types into its own fields itself.
    inputMethod->focusChanged(target && !locked && !layerOf(target) ? target : nullptr);
  }
}

void Compositor::Impl::activate(Toplevel& requested, bool animate, const std::string& launcher) {
  if (locked || !requested.mapped) {
    return;
  }
  Toplevel& window = dialogOf(requested);
  const Front from = front;
  const std::uint32_t previous = active;
  window.minimized = false;
  window.closing = false;
  focusedLayer = nullptr;
  if (!quickSwitch) {
    const auto found = std::find_if(toplevels.begin(), toplevels.end(),
                                    [&window](const auto& each) { return each.get() == &window; });
    if (found != toplevels.end()) {
      std::rotate(found, found + 1, toplevels.end());
    }
  }
  const auto setActivated = [](Toplevel& target, bool value) {
    if (target.x11) {
      wlr_xwayland_surface_activate(target.x11, value);
    } else if (target.handle->base->initialized) {
      wlr_xdg_toplevel_set_activated(target.handle, value);
    }
  };
  if (Toplevel* last = find(previous); last && last != &window && last->mapped) {
    setActivated(*last, false);
  }
  setActivated(window, true);
  if (previous != window.id) {
    dismissPopups();
  }
  if (window.tree) {
    wlr_scene_node_raise_to_top(&window.tree->node);
  }
  active = window.id;
  if (window.revealed) {
    requestSample(window);
    // From the colours it already has, at once.
    updateBarTones();
  }
  if (animate && window.revealed && !stage->has(window.id)) {
    if (from == Front::Home) {
      const std::string origin = launcher.empty() ? window.appId() : launcher;
      stage->set(window.id, origin, tilePose(origin));
      // The window is there: it takes the icon's place as the item grows.
      stage->uncover(window.id, kUncover);
    } else if (previous != window.id && !window.isChild()) {
      Pose start = fullPose();
      start.rect = start.rect.makeInset(start.rect.width() * 0.04F, start.rect.height() * 0.04F);
      start.alpha = 0;
      stage->set(window.id, window.appId(), start);
    }
  }
  if (from == Front::Home && stage->has(window.id)) {
    // By what the item draws: a launched window may go by another name.
    stage->linkIcon(window.id, iconOf(stage->application(window.id)));
  }
  setFront(Front::Application);
  if (stage->has(window.id)) {
    stage->raise(window.id);
    const std::uint32_t id = window.id;
    const Curve curve = Curve::emphasized(from == Front::Recents ? kResumeSeconds : kLaunchSeconds);
    stage->animate(id, fullPose(), curve, [this, id] {
      stage->remove(id);
      updateVisibility();
    });
  }
  windowsChanged();
}

void Compositor::Impl::goHome(bool animate, std::optional<SkPoint> release) {
  if (locked) {
    return;
  }
  commitSwitch();
  endLaunch(false);
  if (front == Front::Application) {
    if (Toplevel* window = find(active); window && window->mapped) {
      window->minimized = true;
      if (animate) {
        if (!stage->has(window->id)) {
          stage->set(window->id, window->appId(), fullPose());
        }
        const std::uint32_t id = window->id;
        stage->raise(id);
        stage->linkIcon(id, iconOf(window->appId()));
        stage->animate(
            id, homePose(window->appId()), kHomeSpring, [this, id] { arriveHome(id); }, release);
      }
    }
  }
  setFront(Front::Home);
  windowsChanged();
}

void Compositor::Impl::showRecents(std::optional<SkPoint> release) {
  if (locked || options.mode != SessionMode::Session || front == Front::Recents) {
    return;
  }
  commitSwitch();
  endLaunch(false);
  heldCards.clear();
  const std::vector<Toplevel*> windows = cardWindows();
  const Toplevel* current = front == Front::Application ? find(active) : nullptr;
  recentsScroll = 0;
  setFront(Front::Recents);
  for (std::size_t i = 0; i < windows.size(); ++i) {
    Toplevel& window = *windows[i];
    const Pose card = cardPose(static_cast<int>(i));
    if (!stage->has(window.id)) {
      // The window in front shrinks into its card; the others fade in.
      Pose start = &window == current ? fullPose() : card;
      if (&window != current) {
        start.alpha = 0;
        start.chip = 0;
      }
      stage->set(window.id, window.appId(), start);
    }
    stage->unlinkIcon(window.id);
    stage->animate(window.id, card, kRecentsSpring, {},
                   &window == current ? release : std::nullopt);
  }
  if (current) {
    stage->raise(current->id);
  }
  updateVisibility();
  windowsChanged();
}

void Compositor::Impl::layoutRecents(const Curve& curve) {
  int index = 0;
  for (Toplevel* window : cardWindows()) {
    const Pose card = cardPose(index++);
    if (!stage->has(window->id)) {
      Pose start = card;
      start.alpha = 0;
      stage->set(window->id, window->appId(), start);
    }
    stage->animate(window->id, card, curve);
  }
}

void Compositor::Impl::closeAnimated(Toplevel& window) {
  stage->set(window.id, window.appId(), fullPose());
  stage->freeze(window.id, logicalSize());
  Pose gone = fullPose();
  gone.rect = gone.rect.makeInset(gone.rect.width() * 0.08F, gone.rect.height() * 0.08F);
  gone.alpha = 0;
  const std::uint32_t id = window.id;
  stage->animate(id, gone, Curve::timed(0.2F), [this, id] { stage->remove(id); });
}

void Compositor::Impl::requestClose(Toplevel& window) {
  window.closing = true;
  if (window.x11) {
    wlr_xwayland_surface_close(window.x11);
  } else {
    wlr_xdg_toplevel_send_close(window.handle);
  }
  const std::uint32_t id = window.id;
  window.closeTimer = loop.after(kCloseWait, [this, id] {
    Toplevel* refused = find(id);
    if (!refused) {
      return;
    }
    refused->closeTimer.reset();
    if (!refused->mapped || !refused->closing) {
      return;
    }
    // It asks the user something, or refuses: show it, so that the user can answer.
    refused->closing = false;
    if (front == Front::Recents) {
      activate(*refused, true);
    }
  });
}

// Launching.

std::string Compositor::Impl::beginLaunch(const std::string& appId, const std::string& startupClass,
                                          const std::string& launcher) {
  wlr_xdg_activation_token_v1* token = wlr_xdg_activation_token_v1_create(activation);
  const std::string name = token ? wlr_xdg_activation_token_v1_get_name(token) : "";
  // Those that were used or expired are gone from wlroots; forget them too.
  std::erase_if(tokens, [this](const auto& each) {
    return !wlr_xdg_activation_v1_find_token(activation, each.first.c_str());
  });
  if (!name.empty()) {
    tokens[name] = launcher;
  }
  // Without an application this is only a token, as for a notification's action.
  if (locked || appId.empty()) {
    return name;
  }
  // A running application comes from the launcher's tile when it asks to be
  // brought up; no splash stands for it.
  const auto running = [&appId, &startupClass](const auto& window) {
    const std::string id = window->appId();
    return window->mapped &&
           (g_ascii_strcasecmp(id.c_str(), appId.c_str()) == 0 ||
            (!startupClass.empty() && g_ascii_strcasecmp(id.c_str(), startupClass.c_str()) == 0));
  };
  if (!launcher.empty() && std::any_of(toplevels.begin(), toplevels.end(), running)) {
    return name;
  }
  // Asked for again while it is on its way, it goes on as it is.
  if (launch && launch->app == appId) {
    return name;
  }
  endLaunch(false);
  // Asked for again after it was left, it is wanted after all.
  std::erase_if(dismissed, [&appId](const Launch& left) { return left.app == appId; });
  Launch started;
  started.app = appId;
  started.startupClass = startupClass;
  started.source = launcher.empty() ? appId : launcher;
  started.token = name;
  for (const auto& window : toplevels) {
    if (window->mapped) {
      started.known.insert(window->client());
    }
  }
  started.timeout = loop.after(kLaunchTimeout, [this] { endLaunch(true); });
  const std::string launchedFrom = started.source;
  launch = std::move(started);
  // The splash grows from the tile at once, before the program has started; one
  // of the same entry that was on its way back turns round where it is.
  if (front != Front::Application) {
    // Another application's splash, still on its way home, goes on there.
    if (const std::string leaving = stage->application(Stage::kSplash);
        !leaving.empty() && leaving != launchedFrom) {
      stage->rename(Stage::kSplash, Stage::kLeaving);
      stage->animate(Stage::kLeaving, homePose(leaving), kHomeSpring,
                     [this] { arriveHome(Stage::kLeaving); });
    }
    const Pose start = stage->application(Stage::kSplash) == launchedFrom
                           ? stage->pose(Stage::kSplash).value_or(tilePose(launchedFrom))
                           : tilePose(launchedFrom);
    stage->set(Stage::kSplash, launchedFrom, start);
    stage->linkIcon(Stage::kSplash, iconOf(launchedFrom));
    Pose full = fullPose();
    full.splash = 1;
    stage->animate(Stage::kSplash, full, Curve::emphasized(kLaunchSeconds),
                   [this] { stage->awaitWindow(Stage::kSplash, kAwait); });
    if (front == Front::Home) {
      recedeHome(true);
    }
  }
  return name;
}

bool named(const Launch& launch, const Toplevel& window) {
  const std::string appId = window.appId();
  const auto matches = [&appId](const std::string& wanted) {
    return !wanted.empty() && g_ascii_strcasecmp(appId.c_str(), wanted.c_str()) == 0;
  };
  return matches(launch.app) || matches(launch.startupClass) || window.surface() == launch.surface;
}

bool Compositor::Impl::belongsToLaunch(const Toplevel& window) const {
  return launch && (named(*launch, window) ||
                    (!window.isChild() && !launch->known.contains(window.client())));
}

void Compositor::Impl::finishLaunch(Toplevel& window) {
  launch.reset();
  // The splash becomes the window where it is. Launched from a window, without a
  // splash, it comes to the front as any other window does.
  const std::uint32_t shown = dialogOf(window).id;
  stage->adopt(shown);
  stage->uncover(shown, kUncover);
  activate(window, true);
}

void Compositor::Impl::endLaunch(bool failed) {
  if (!launch) {
    return;
  }
  const std::string app = launch->app;
  const std::string launchedFrom = launch->source;
  if (!failed) {
    // Its token would still bring its window up.
    tokens.erase(launch->token);
    launch->timeout.reset();
    launch->until = std::chrono::steady_clock::now() + kLaunchTimeout;
    dismissed.push_back(std::move(*launch));
  }
  launch.reset();
  if (stage->has(Stage::kSplash)) {
    stage->linkIcon(Stage::kSplash, iconOf(launchedFrom));
    stage->animate(Stage::kSplash, homePose(launchedFrom), kHomeSpring,
                   [this] { arriveHome(Stage::kSplash); });
    if (front == Front::Home) {
      recedeHome(false);
    }
  }
  if (failed) {
    channel->sendLaunchFailed(app);
  }
}

bool Compositor::Impl::splashShown() const { return launch && stage->has(Stage::kSplash); }

void Compositor::Impl::abandonLaunch(const std::string& appId) {
  if (launch && launch->app == appId) {
    endLaunch(false);
  }
}

// The navigation gesture.

void Compositor::Impl::showHeldCards() {
  if (!heldCards.empty()) {
    return;
  }
  recentsScroll = 0;
  const bool home = front == Front::Home;
  const std::vector<Toplevel*> windows = cardWindows();
  for (std::size_t i = 0; i < windows.size(); ++i) {
    if (!home && windows[i]->id == active) {
      continue;
    }
    Pose card = cardPose(static_cast<int>(i));
    // Over an application they stand behind its window, without their icons.
    card.chip = home ? 1.0F : 0.0F;
    if (!stage->has(windows[i]->id)) {
      Pose start = card;
      start.alpha = 0;
      if (home) {
        // Recents lies to the left of home: the cards come from there.
        start.rect.offset(-kHeldEntry * static_cast<float>(logicalSize().width()), 0);
        start.chip = 0;
      }
      stage->set(windows[i]->id, windows[i]->appId(), start);
    }
    stage->unlinkIcon(windows[i]->id);
    stage->animate(windows[i]->id, card, Curve::spring(0.3F, 1.0F));
    heldCards.push_back(windows[i]->id);
  }
}

void Compositor::Impl::hideHeldCards() {
  for (const std::uint64_t id : std::exchange(heldCards, {})) {
    const auto gone = [this, id] {
      stage->remove(id);
      updateVisibility();
    };
    const std::optional<Pose> now = stage->pose(id);
    if (front == Front::Home && now) {
      // Back to where recents lies.
      Pose away = *now;
      away.rect.offset(-kHeldEntry * static_cast<float>(logicalSize().width()), 0);
      away.alpha = 0;
      away.chip = 0;
      stage->animate(id, away, kSettleSpring, gone);
    } else {
      stage->fade(id, Curve::timed(0.15F), gone);
    }
  }
}

float Compositor::Impl::cardDistance() const {
  const float card = recentsLayout().cardAt(0, 0).bottom();
  return std::max(windowRect().bottom() - card, 1.0F);
}

// Home shrinks as the finger rises. Held there, recents comes over it with the
// cards, which follow the finger a little; moving off again takes it all back.
void Compositor::Impl::followFromHome() {
  if (navigation.direction() != NavigationGesture::Direction::Up) {
    return;
  }
  const SkPoint travel = navigation.travel();
  const float up = std::max(travel.y() - NavigationGesture::kSlop, 0.0F);
  overview.hint.set(std::clamp(up / cardDistance(), 0.0F, 1.0F));
  sendOverview();
  if (!navigation.held()) {
    if (homeHold) {
      homeHold.reset();
      hideHeldCards();
      animateOverview(overview.hint.value(), 0);
    }
    return;
  }
  if (!homeHold) {
    homeHold = travel;
    showHeldCards();
    animateOverview(overview.hint.value(), 1);
    return;
  }
  const SkPoint by = {(travel.x() - homeHold->x()) * kHeldFollow,
                      (homeHold->y() - travel.y()) * kHeldFollow};
  const std::vector<Toplevel*> windows = cardWindows();
  for (std::size_t i = 0; i < windows.size(); ++i) {
    Pose card = cardPose(static_cast<int>(i));
    card.rect.offset(by);
    stage->animate(windows[i]->id, card, kFollowSpring);
  }
}

void Compositor::Impl::animateOverview(float hint, float shown) {
  if (overview.hint.target() != hint) {
    overview.hint.to(hint, kSettleSpring);
  }
  if (overview.shown.target() != shown) {
    overview.shown.to(shown, kSettleSpring);
  }
  if (overview.hint.running() || overview.shown.running()) {
    scheduleFrame();
  }
}

void Compositor::Impl::setOverview(float hint, float shown) {
  overview.hint.set(hint);
  overview.shown.set(shown);
  sendOverview();
}

void Compositor::Impl::recedeHome(bool behind) {
  const float target = behind ? 1.0F : 0.0F;
  if (overview.behind.target() != target) {
    overview.behind.to(target, behind ? kRecede : kReveal);
  }
  if (overview.behind.running()) {
    scheduleFrame();
  }
}

void Compositor::Impl::setBehind(float behind) {
  overview.behind.set(behind);
  sendOverview();
}

bool Compositor::Impl::advanceOverview(foundation::Time time) {
  if (!overview.hint.running() && !overview.shown.running() && !overview.behind.running()) {
    return false;
  }
  const bool hint = overview.hint.advance(time);
  const bool shown = overview.shown.advance(time);
  const bool behind = overview.behind.advance(time);
  sendOverview();
  return hint || shown || behind;
}

void Compositor::Impl::sendOverview() {
  const std::pair<float, float> now = {std::clamp(overview.hint.value(), 0.0F, 1.0F),
                                       std::clamp(overview.shown.value(), 0.0F, 1.0F)};
  if (now != overview.sent) {
    overview.sent = now;
    channel->sendOverview(now.first, now.second);
  }
  if (const float behind = std::clamp(overview.behind.value(), 0.0F, 1.0F);
      behind != overview.sentBehind) {
    overview.sentBehind = behind;
    channel->sendBehind(behind);
  }
}

void Compositor::Impl::followNavigation() {
  if (front == Front::Home) {
    followFromHome();
    return;
  }
  if (front != Front::Application) {
    return;
  }
  Toplevel* window = find(active);
  if (!window || !window->mapped) {
    return;
  }
  const SkPoint travel = navigation.travel();
  if (navigation.direction() == NavigationGesture::Direction::Sideways) {
    followSwitch(travel.x());
    return;
  }
  if (navigation.direction() != NavigationGesture::Direction::Up) {
    return;
  }
  // The windows that a sideways start brought in beside it leave again.
  if (std::exchange(switching, false)) {
    for (const std::uint64_t id : stage->ids()) {
      if (id != window->id && id != Stage::kSplash && id != Stage::kLeaving) {
        stage->fade(id, Curve::timed(0.15F), [this, id] {
          stage->remove(id);
          updateVisibility();
        });
      }
    }
  }
  const Pose full = fullPose();
  const float scroll = std::exchange(recentsScroll, 0.0F);
  const Pose card = cardPose(0);
  // The window's bottom follows the finger down to where its card would be.
  const float distance = cardDistance();
  recentsScroll = scroll;
  const float up = std::max(travel.y() - NavigationGesture::kSlop, 0.0F);
  const float part = std::clamp(up / distance, 0.0F, 1.0F);
  if (!gesturePose) {
    gesturePose = stage->pose(window->id).value_or(full);
  }
  const Pose& base = *gesturePose;
  SkRect rect = lerp(base.rect, card.rect, part);
  if (up > distance) {
    // Further up it resists, shrinking less and less.
    const float extra = std::min((up - distance) / (2 * distance), 1.0F);
    const float shrink = 1 - kHoldShrink * extra;
    rect = SkRect::MakeXYWH(rect.centerX() - rect.width() * shrink / 2,
                            rect.bottom() - rect.height() * shrink - (up - distance) * 0.25F,
                            rect.width() * shrink, rect.height() * shrink);
  }
  rect.offset(travel.x() * part, 0);
  stage->set(window->id, window->appId(),
             {.rect = rect,
              .radius = lerp(base.radius, card.radius, part),
              .splash = base.splash * (1 - part)});
  // Under a finger it is the window again, not the icon.
  stage->unlinkIcon(window->id);
  // The other cards show around it while the finger rests, and recents' screen
  // takes home's place behind them.
  if (navigation.held()) {
    showHeldCards();
    animateOverview(0, 1);
  } else {
    hideHeldCards();
    animateOverview(0, 0);
  }
  stage->raise(window->id);
  updateVisibility();
}

void Compositor::Impl::followSwitch(float travel) {
  if (!quickSwitch) {
    Switch started;
    for (const Toplevel* each : recentWindows()) {
      started.order.push_back(each->id);
    }
    const auto found = std::find(started.order.begin(), started.order.end(), active);
    if (found == started.order.end()) {
      return;
    }
    started.index = static_cast<int>(found - started.order.begin());
    quickSwitch = std::move(started);
  }
  switching = true;
  const float width = static_cast<float>(logicalSize().width()) + kSwitchGap;
  const int count = static_cast<int>(quickSwitch->order.size());
  const auto place = [this, count](int index, float offset) {
    if (index < 0 || index >= count) {
      return;
    }
    const Toplevel* shown = find(quickSwitch->order[static_cast<std::size_t>(index)]);
    if (!shown) {
      return;
    }
    Pose pose = fullPose();
    pose.rect.offset(offset, 0);
    stage->set(shown->id, shown->appId(), pose);
    stage->unlinkIcon(shown->id);
  };
  // Older windows lie to the left, newer ones to the right.
  place(quickSwitch->index, travel);
  place(quickSwitch->index + 1, travel - width);
  place(quickSwitch->index - 1, travel + width);
  updateVisibility();
}

void Compositor::Impl::switchTo(int index, bool animate) {
  if (!quickSwitch || index < 0 || index >= static_cast<int>(quickSwitch->order.size())) {
    return;
  }
  Toplevel* target = find(quickSwitch->order[static_cast<std::size_t>(index)]);
  if (!target || !target->mapped) {
    return;
  }
  const bool older = index > quickSwitch->index;
  const std::uint32_t leaving = quickSwitch->order[static_cast<std::size_t>(quickSwitch->index)];
  quickSwitch->index = index;
  const float width = static_cast<float>(logicalSize().width()) + kSwitchGap;
  if (animate && !stage->has(target->id)) {
    Pose start = fullPose();
    start.rect.offset(older ? -width : width, 0);
    stage->set(target->id, target->appId(), start);
  }
  // Keeps the order, so that further swipes walk along it.
  activate(*target, false);
  if (stage->has(leaving) && leaving != target->id) {
    Pose out = fullPose();
    out.rect.offset(older ? width : -width, 0);
    stage->animate(leaving, out, kSettleSpring, [this, leaving] {
      stage->remove(leaving);
      updateVisibility();
    });
  }
  if (stage->has(target->id)) {
    const std::uint32_t id = target->id;
    stage->animate(id, fullPose(), kSettleSpring, [this, id] {
      stage->remove(id);
      updateVisibility();
    });
  }
}

void Compositor::Impl::commitSwitch() {
  if (!quickSwitch) {
    return;
  }
  quickSwitch.reset();
  if (Toplevel* current = find(active)) {
    const auto found = std::find_if(toplevels.begin(), toplevels.end(),
                                    [current](const auto& each) { return each.get() == current; });
    if (found != toplevels.end()) {
      std::rotate(found, found + 1, toplevels.end());
    }
    windowsChanged();
  }
}

void Compositor::Impl::finishNavigation(NavigationGesture::Outcome outcome) {
  using Outcome = NavigationGesture::Outcome;
  holdTimer.reset();
  homeHold.reset();
  switching = false;
  if (outcome != Outcome::Recents) {
    hideHeldCards();
    if (front != Front::Recents) {
      animateOverview(0, 0);
    }
  }
  if (front == Front::Recents) {
    if (outcome == Outcome::Home) {
      goHome(true);
    }
    return;
  }
  if (outcome == Outcome::Recents) {
    showRecents(releaseVelocity());
    return;
  }
  if (front == Front::Home) {
    if (outcome == Outcome::Home && splashShown()) {
      goHome(true, releaseVelocity());
      return;
    }
    const std::vector<Toplevel*> windows = recentWindows();
    if (outcome == Outcome::Previous && !windows.empty()) {
      activate(*windows.front(), true);
    }
    return;
  }
  if (outcome == Outcome::Home) {
    goHome(true, releaseVelocity());
    return;
  }
  if (outcome == Outcome::Previous || outcome == Outcome::Next) {
    if (quickSwitch) {
      const int index = quickSwitch->index + (outcome == Outcome::Previous ? 1 : -1);
      if (index >= 0 && index < static_cast<int>(quickSwitch->order.size())) {
        switchTo(index, true);
        return;
      }
    }
  }
  // Back to where it was.
  for (const std::uint64_t id : stage->ids()) {
    if (id == Stage::kSplash || id == Stage::kLeaving) {
      continue;
    }
    Pose target = fullPose();
    if (id != active) {
      const std::optional<Pose> now = stage->pose(id);
      const float width = static_cast<float>(logicalSize().width()) + kSwitchGap;
      target.rect.offset(now && now->rect.centerX() < target.rect.centerX() ? -width : width, 0);
    }
    stage->animate(id, target, kSettleSpring, [this, id] {
      stage->remove(id);
      updateVisibility();
    });
  }
}

// The interface's requests about windows.

void Compositor::Impl::activateWindow(std::uint32_t id) {
  if (Toplevel* window = find(id)) {
    commitSwitch();
    activate(*window, true);
  }
}

void Compositor::Impl::closeWindow(std::uint32_t id) {
  if (Toplevel* window = find(id); window && window->mapped) {
    requestClose(*window);
  }
}

void Compositor::Impl::closeAllWindows() {
  for (Toplevel* window : recentWindows()) {
    if (front == Front::Recents && stage->has(window->id)) {
      Pose gone = stage->pose(window->id).value_or(fullPose());
      gone.rect.offset(0, -gone.rect.bottom());
      gone.alpha = 0;
      stage->animate(window->id, gone, kSettleSpring);
    }
    requestClose(*window);
    // Refused ones come back to their cards rather than to the front.
    const std::uint32_t id = window->id;
    window->closeTimer = loop.after(kCloseWait, [this, id] {
      Toplevel* refused = find(id);
      if (refused && refused->mapped) {
        refused->closeTimer.reset();
        refused->closing = false;
        if (front == Front::Recents) {
          layoutRecents(kRecentsSpring);
        }
      }
    });
  }
}

}  // namespace veyrune::graphics
