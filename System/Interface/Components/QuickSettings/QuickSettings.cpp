// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/QuickSettings/QuickSettings.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "Interface/Components/Button.h"
#include "Interface/Components/Indicators.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/Panel.h"
#include "Interface/Components/QuickSettings/NetworkContent.h"
#include "Interface/Components/QuickSettings/Tile.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Components/Slider.h"
#include "Interface/Components/StatusBar.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Services/Mapping.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRRect.h"

namespace veyrune::interface {
namespace {

// The drawer's corners lie above the top edge of the display, out of sight.
constexpr float kCorner = 24;
constexpr float kSideInset = 12;
constexpr float kParallax = 32;
// Between the controls of the shade.
constexpr float kSpacing = 10;
// The part of the display the drawer covers: the controls, and the notifications below
// them. The rest dismisses it on a tap.
constexpr float kCoverage = 0.9F;
// A release faster than this moves a stage on, in logical pixels a second.
constexpr float kFling = 500;

}  // namespace

// Shows the top part of its one child: as much of it as the shade is expanded to
// reveal. It keeps its full size while it shows any of it, so that expanding
// lays nothing out again.
class Reveal final : public toolkit::View {
 public:
  void setFraction(float fraction) {
    setVisible(fraction > 0);
    setOpacity(fraction);
    if (fraction != fraction_) {
      fraction_ = fraction;
      invalidate();
    }
  }
  bool clipsChildren() const override { return true; }
  void clip(SkCanvas& canvas) const override {
    canvas.clipRect(SkRect::MakeWH(size().width(), size().height() * fraction_));
  }
  bool hits(SkPoint point) const override {
    return View::hits(point) && point.y() < size().height() * fraction_;
  }

 private:
  float fraction_ = 0;
};

// The sheet of the shade, shown from the top down to its edge, with its lower
// corners rounded there. What it holds stays where it is.
class Drawer final : public toolkit::View {
 public:
  void setEdge(float edge) {
    if (edge != edge_) {
      edge_ = edge;
      invalidate();
    }
  }
  float edge() const { return edge_; }
  bool clipsChildren() const override { return true; }
  void clip(SkCanvas& canvas) const override {
    canvas.clipRRect(
        SkRRect::MakeRectXY(SkRect::MakeLTRB(0, -kCorner, size().width(), edge_), kCorner, kCorner),
        true);
  }
  bool hits(SkPoint point) const override { return View::hits(point) && point.y() < edge_; }

 protected:
  void layoutChildren(const toolkit::Appearance&) override {}

 private:
  float edge_ = 0;
};

QuickSettings::QuickSettings(Context& context, services::Flashlight& flashlight, Actions actions,
                             std::unique_ptr<toolkit::View> notifications)
    : context_(context), flashlight_(flashlight), actions_(std::move(actions)) {
  drawer_ = &emplace<Drawer>();
  sheet_ = &drawer_->emplace<toolkit::Panel>(
      toolkit::ColorRole::Surface, kCorner,
      toolkit::Insets{kSideInset, kCorner + StatusBar::kHeight, kSideInset, kSideInset});
  auto& column = sheet_->emplace<toolkit::Linear>(toolkit::Axis::Vertical, 8.0F);

  auto& header =
      column.emplace<toolkit::Linear>(toolkit::Axis::Horizontal, 4.0F, toolkit::Insets{8, 0, 0, 0});
  date_ = &header.emplace<toolkit::Label>("", toolkit::TextRole::Headline);
  date_->setFlex(1);
  date_->setAlign(toolkit::Align::Stretch, toolkit::Align::Center);
  settingsButton_ = &header.emplace<toolkit::GlyphButton>(toolkit::Glyph::Settings, "Settings");
  settingsButton_->setOnClick([this] {
    const auto open = actions_.settings;
    open("");
  });
  lockButton_ = &header.emplace<toolkit::GlyphButton>(toolkit::Glyph::Lock, "Lock");
  lockButton_->setOnClick([this] {
    const auto lock = actions_.lock;
    lock();
  });
  header.emplace<toolkit::GlyphButton>(toolkit::Glyph::Power, "Power menu").setOnClick([this] {
    const auto power = actions_.power;
    power();
  });

  auto& scroll = column.emplace<toolkit::ScrollView>();
  scroll.setFlex(1);
  auto& content =
      scroll.setContent(std::make_unique<toolkit::Linear>(toolkit::Axis::Vertical, kSpacing));

  auto& tiles = content.emplace<toolkit::Grid>(2, toolkit::Metrics{}.tileHeight, 8.0F);
  tiles_ = &tiles;
  wifi_ = &tiles.emplace<toolkit::ToggleTile>("Wi-Fi");
  wifi_->setOnToggle(
      [this](bool on) { context_.network.setWifiEnabled(on, context_.report("Wi-Fi")); });
  wifi_->setOnDetails([this] { showDetail(Detail::Wifi); });
  bluetooth_ = &tiles.emplace<toolkit::ToggleTile>("Bluetooth");
  bluetooth_->setOnToggle(
      [this](bool on) { context_.bluetooth.setPowered(on, context_.report("Bluetooth")); });
  bluetooth_->setOnDetails([this] { showDetail(Detail::Bluetooth); });
  torch_ = &tiles.emplace<toolkit::ToggleTile>("Flashlight");
  torch_->setOnToggle([this](bool) { flashlight_.toggle(context_.report("Flashlight")); });
  silent_ = &tiles.emplace<toolkit::ToggleTile>("Mute");
  silent_->setOnToggle([this](bool on) { context_.audio.setMuted(on, context_.report("Sound")); });
  dark_ = &tiles.emplace<toolkit::ToggleTile>("Dark theme");
  dark_->setOnToggle([this](bool on) {
    services::PreferenceState state = context_.preferences.state();
    state.dark = on;
    context_.preferences.set(state);
  });

  reveal_ = &content.emplace<Reveal>();
  sliders_ = &reveal_->emplace<toolkit::Linear>(toolkit::Axis::Vertical, 10.0F);
  brightness_ = &sliders_->emplace<toolkit::Slider>("Brightness");
  brightness_->setOnChange([this](float value) {
    const int percent =
        std::max(services::kMinimumBrightnessPercent, static_cast<int>(std::lround(value * 100)));
    context_.backlight.setBrightness(percent, context_.report("Brightness"));
  });
  brightness_->setOnRelease([this] { refresh(); });
  volume_ = &sliders_->emplace<toolkit::Slider>("Volume");
  volume_->setOnChange([this](float value) {
    context_.audio.setVolume(static_cast<double>(value), context_.report("Volume"));
  });
  volume_->setOnRelease([this] { refresh(); });

  notifications_ = notifications.get();
  content.add(std::move(notifications));

  const auto changed = [this] { refresh(); };
  subscriptions_.push_back(context_.network.changed().connect(changed));
  subscriptions_.push_back(context_.bluetooth.changed().connect(changed));
  subscriptions_.push_back(context_.audio.changed().connect(changed));
  subscriptions_.push_back(context_.backlight.changed().connect(changed));
  subscriptions_.push_back(context_.preferences.changed().connect(changed));
  subscriptions_.push_back(flashlight_.changed().connect(changed));
  setVisible(false);
}

void QuickSettings::setStatus(std::unique_ptr<toolkit::View> status) {
  status_ = &add(std::move(status));
  requestLayout();
}

void QuickSettings::setLocked(bool locked) {
  restricted_ = locked;
  settingsButton_->setVisible(!locked);
  lockButton_->setVisible(!locked);
  notifications_->setVisible(!locked);
  refresh();
}

void QuickSettings::settle(float stage, bool animated, float velocity) {
  const bool wasOpen = open();
  // Whatever a finger pulled, the shade now goes where it is told.
  pulled_.reset();
  drag_.reset();
  if (stage > kClosed) {
    appear();
  }
  if (animated) {
    // Critically damped: the shade stops where it goes. Without a finger's
    // velocity it keeps the one it has.
    const toolkit::Curve curve = toolkit::Curve::spring(0.35F, 1.0F);
    if (velocity != 0) {
      progress_.release(stage, velocity, curve);
    } else {
      progress_.to(stage, curve);
    }
    if (progress_.running()) {
      animate();
    }
  } else {
    progress_.set(stage);
  }
  apply();
  vanishIfClosed();
  if (open() != wasOpen) {
    notify();
  }
}

void QuickSettings::follow(const toolkit::TouchEvent& event) {
  // Another finger does not take over a pull.
  if (drag_.state() != toolkit::DragRecognizer::State::Dragging) {
    drag_.reset();
    drag_.handle(event);
  }
}

void QuickSettings::beginPull() {
  pullStart_ = progress_.value();
  progress_.set(pullStart_);
  appear();
}

void QuickSettings::appear() {
  if (visible()) {
    return;
  }
  setVisible(true);
  flashlight_.refresh();
  refresh();
  apply();
  notify();
}

void QuickSettings::vanishIfClosed() {
  if (visible() && !progress_.running() && progress_.value() <= kClosed) {
    setVisible(false);
    notify();
  }
}

void QuickSettings::notify() {
  if (changed_) {
    const auto changed = changed_;
    changed();
  }
}

void QuickSettings::pull(float translation) {
  pulled_ = translation;
  // A sheet that just appeared has no size yet: applied once it has one.
  if (!size().isEmpty()) {
    progress_.set(valueFor(translation));
    apply();
  }
}

float QuickSettings::valueFor(float translation) const {
  // Both stages follow the finger one to one: the edge first, then what the
  // second stage reveals.
  const float first = std::max(size().height() * kCoverage, 1.0F);
  const float second = std::max(slidersHeight_, 1.0F);
  const float position =
      (pullStart_ <= kShade ? pullStart_ * first : first + (pullStart_ - kShade) * second) +
      translation;
  const float value = position <= first ? position / first : kShade + (position - first) / second;
  return std::clamp(value, kClosed, kExpanded);
}

void QuickSettings::endPull(float velocity) {
  pulled_.reset();
  const float value = progress_.value();
  // The finger's speed in the units of the stage it moves through.
  const float height = value < kShade ? size().height() * kCoverage : slidersHeight_;
  const float speed = velocity / std::max(height, 1.0F);
  if (velocity > kFling) {
    settle(value < kShade ? kShade : kExpanded, true, speed);
  } else if (velocity < -kFling) {
    settle(kClosed, true, speed);
  } else {
    settle(std::round(std::clamp(value, kClosed, kExpanded)), true, speed);
  }
}

bool QuickSettings::onFrame(toolkit::Time now) {
  if (!progress_.running()) {
    return false;
  }
  const bool running = progress_.advance(now);
  apply();
  vanishIfClosed();
  return running;
}

void QuickSettings::apply() {
  const float value = progress_.value();
  const float expanded = std::clamp(value - kShade, 0.0F, 1.0F);
  reveal_->setFraction(expanded);
  // What comes after the sliders sits right below what they show of themselves.
  notifications_->setOffset({0, expanded > 0 ? -(1 - expanded) * (slidersHeight_ + kSpacing) : 0});
  const float shown = std::clamp(value, 0.0F, 1.0F);
  drawer_->setEdge(shown * size().height() * kCoverage);
  // The controls follow the edge a little way, so that they move as it does.
  sheet_->setOffset({0, -(1 - shown) * kParallax});
  if (status_) {
    // It stays where it is, as the display's own status bar.
    status_->setOpacity(std::min(shown * 4, 1.0F));
  }
  // The scrim follows the progress.
  invalidate();
}

void QuickSettings::setDate(std::string date) { date_->setText(std::move(date)); }

void QuickSettings::showDetail(Detail detail) {
  if (restricted_) {
    return;
  }
  const bool wifi = detail == Detail::Wifi;
  context_.dialogs.show(
      {.title = wifi ? "Wi-Fi" : "Bluetooth",
       .content = [&context = context_,
                   wifi] { return wifi ? wifiContent(context) : bluetoothContent(context); },
       .accept = "Settings",
       .reject = "Done",
       .accepted = [open = actions_.settings,
                    wifi](const auto&) { open(wifi ? "wifi" : "bluetooth"); },
       .key = wifi ? "wifi" : "bluetooth",
       // Out of the tile, and back into it while the shade shows it.
       .origin = [this, wifi]() -> std::optional<toolkit::DialogOrigin> {
         const toolkit::ToggleTile* tile = wifi ? wifi_ : bluetooth_;
         if (!visible() || !open() || !tile->visible()) {
           return std::nullopt;
         }
         const SkPoint at = tile->originInSurface();
         return toolkit::DialogOrigin{
             .bounds =
                 SkRect::MakeXYWH(at.x(), at.y(), tile->size().width(), tile->size().height()),
             .radius = appearance().metrics.radiusMedium,
             .color = appearance().color(tile->checked() ? toolkit::ColorRole::Accent
                                                         : toolkit::ColorRole::SurfaceRaised)};
       },
       // Networks and devices arrive after it has opened.
       .fill = true});
}

void QuickSettings::refresh() {
  const auto& appearance = this->appearance();
  const auto tint = [&appearance](bool on) {
    return appearance.color(on ? toolkit::ColorRole::OnAccent : toolkit::ColorRole::TextPrimary);
  };
  const auto& network = context_.network.state();
  wifi_->setVisible(!network || network->wifiPresent);
  wifi_->setEnabled(network && network->wifiHardwareEnabled);
  wifi_->setChecked(network && network->wifiEnabled);
  std::string connected;
  int strength = 0;
  if (network) {
    for (const auto& each : network->networks) {
      if (each.active) {
        connected = each.name;
        strength = each.strength;
      }
    }
  }
  wifi_->setSubtitle(!network                ? "Unavailable"
                     : !network->wifiEnabled ? "Off"
                     : connected.empty()     ? "Not connected"
                                             : connected);
  context_.images.symbol(wifiIcon_, "status/wifi", signalState(connected.empty() ? 100 : strength),
                         24, tint(wifi_->checked()),
                         [this](sk_sp<SkImage> image) { wifi_->setIcon(std::move(image)); });

  const auto& bluetooth = context_.bluetooth.state();
  bluetooth_->setVisible(bluetooth && bluetooth->adapter);
  if (bluetooth && bluetooth->adapter) {
    bluetooth_->setChecked(bluetooth->powered);
    const auto found = std::find_if(bluetooth->devices.begin(), bluetooth->devices.end(),
                                    [](const auto& device) { return device.connected; });
    bluetooth_->setSubtitle(!bluetooth->powered                 ? "Off"
                            : found != bluetooth->devices.end() ? found->name
                                                                : "On");
    if (const auto indicator = bluetoothIndicator(bluetooth)) {
      context_.images.symbol(
          bluetoothIcon_, indicator->symbol, indicator->state, 24, tint(bluetooth->powered),
          [this](sk_sp<SkImage> image) { bluetooth_->setIcon(std::move(image)); });
    }
  }

  const auto& torch = flashlight_.state();
  torch_->setVisible(torch.has_value());
  torch_->setChecked(torch && torch->on);
  torch_->setSubtitle(torch && torch->on ? "On" : "Off");
  if (torch) {
    context_.images.symbol(torchIcon_, "status/flashlight", "", 24, tint(torch->on),
                           [this](sk_sp<SkImage> image) { torch_->setIcon(std::move(image)); });
  }

  const auto& volume = context_.audio.state();
  silent_->setVisible(volume.has_value());
  volume_->setVisible(volume.has_value());
  if (volume) {
    silent_->setChecked(volume->muted);
    volume_->setValue(static_cast<float>(volume->level));
    context_.images.symbol(silentIcon_, "status/volume", "muted", 24, tint(volume->muted),
                           [this](sk_sp<SkImage> image) { silent_->setIcon(std::move(image)); });
    context_.images.symbol(volumeIcon_, "status/volume", volumeState(volume), 24, tint(false),
                           [this](sk_sp<SkImage> image) { volume_->setIcon(std::move(image)); });
  }
  dark_->setChecked(context_.preferences.state().dark);

  const auto& brightness = context_.backlight.state();
  brightness_->setVisible(brightness.has_value());
  if (brightness) {
    brightness_->setValue(static_cast<float>(brightness->percent) / 100);
    context_.images.symbol(
        brightnessIcon_, "status/brightness", brightnessState(brightness->percent), 24, tint(false),
        [this](sk_sp<SkImage> image) { brightness_->setIcon(std::move(image)); });
  }
}

void QuickSettings::paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const {
  SkPaint paint;
  paint.setColor(appearance.color(toolkit::ColorRole::Scrim));
  paint.setAlphaf(paint.getAlphaf() * std::clamp(progress_.value(), 0.0F, 1.0F));
  canvas.drawRect(localBounds(), paint);
}

toolkit::EventResult QuickSettings::handle(const toolkit::TouchEvent& event) {
  const bool tap = tap_.handle(event);
  if (tap && event.position.y() >= drawer_->edge()) {
    settle(kClosed);
    return toolkit::EventResult::Handled;
  }
  // A drag on the sheet's empty parts or on the scrim moves the shade.
  if (event.phase == toolkit::TouchPhase::Down) {
    follow(event);
    return toolkit::EventResult::Handled;
  }
  if (!drag_.follows(event.id)) {
    return toolkit::EventResult::Handled;
  }
  const bool dragging = drag_.state() == toolkit::DragRecognizer::State::Dragging;
  const toolkit::DragRecognizer::State state = drag_.handle(event);
  if (state == toolkit::DragRecognizer::State::Dragging) {
    if (!dragging) {
      beginPull();
    }
    pull(drag_.translation());
    return toolkit::EventResult::Captured;
  }
  if (state == toolkit::DragRecognizer::State::Finished) {
    endPull(drag_.velocity());
  } else if (event.phase == toolkit::TouchPhase::Cancel && pulled_) {
    endPull(0);
  }
  return toolkit::EventResult::Handled;
}

bool QuickSettings::intercept(const toolkit::TouchEvent& event) {
  if (event.phase == toolkit::TouchPhase::Down) {
    follow(event);
    return false;
  }
  // Drags that start on the tiles or above move the shade; those lower down
  // scroll the notifications.
  const float tilesEnd =
      tiles_->originInSurface().y() + tiles_->size().height() - originInSurface().y();
  if (!drag_.follows(event.id) || event.position.y() > tilesEnd) {
    return false;
  }
  if (drag_.handle(event) != toolkit::DragRecognizer::State::Dragging) {
    return false;
  }
  beginPull();
  pull(drag_.translation());
  return true;
}

void QuickSettings::layoutChildren(const toolkit::Appearance& appearance) {
  // The drawer spans the display's width and hangs from its top edge.
  const float width = size().width();
  const float height = size().height() * kCoverage;
  slidersHeight_ = sliders_->measure({width - 2 * kSideInset}, appearance).height();
  drawer_->arrange(localBounds(), appearance);
  sheet_->measure({width, height + kCorner}, appearance);
  sheet_->arrange(SkRect::MakeXYWH(0, -kCorner, width, height + kCorner), appearance);
  if (status_) {
    status_->arrange(SkRect::MakeWH(width, StatusBar::kHeight), appearance);
  }
  if (pulled_) {
    progress_.set(valueFor(*pulled_));
  }
  apply();
}

}  // namespace veyrune::interface
