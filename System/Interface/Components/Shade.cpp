// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Interface/Components/Shade.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "Graphics/Backdrop.h"
#include "Interface/Components/StatusBar.h"
#include "Interface/Toolkit/Backdrop.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRRect.h"

namespace veyrune::interface {
namespace {

// The drawer's corners lie above the top edge of the display, out of sight.
constexpr float kCorner = 24;
constexpr float kSideInset = 12;
// How far the content moves with the drawer's edge: less than the room between
// the status bar and the heading, which it must not run into on the way.
constexpr float kParallax = 20;
// The part of the display the drawer covers. The rest dismisses it on a tap.
constexpr float kCoverage = 0.9F;
// A release faster than this opens or closes, in logical pixels a second, as
// Android's; a slower one goes to the nearer end.
constexpr float kFling = 250;
// The panel's material and its content are fully there once the shade is this
// far open; the content starts a little later.
constexpr float kMaterialShare = 0.1F;
constexpr float kContentFrom = 0.05F;
constexpr float kContentTo = 0.45F;

}  // namespace

// The sheet of the shade, shown from the top down to its edge, with its lower
// corners rounded there: the translucent material, and over it what it holds,
// which stays where it is.
class Drawer final : public toolkit::View {
 public:
  void setEdge(float edge) {
    if (edge != edge_) {
      edge_ = edge;
      invalidate();
    }
  }
  float edge() const { return edge_; }
  // How much of the material is there, from 0 to 1.
  void setMaterial(float material) {
    if (material != material_) {
      material_ = material;
      invalidate();
    }
  }
  void paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const override {
    SkPaint paint;
    paint.setColor(appearance.color(toolkit::ColorRole::Material));
    paint.setAlphaf(paint.getAlphaf() * material_);
    canvas.drawRect(SkRect::MakeLTRB(0, -kCorner, size().width(), edge_), paint);
  }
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
  float material_ = 0;
};

Shade::Shade(std::unique_ptr<QuickSettings> controls,
             std::unique_ptr<NotificationPanel> notifications) {
  drawer_ = &emplace<Drawer>();
  // The drawer paints the material, so that it fades apart from the content.
  sheet_ = &drawer_->emplace<toolkit::Panel>(
      std::nullopt, kCorner,
      toolkit::Insets{kSideInset, kCorner + StatusBar::kHeight, kSideInset, kSideInset});
  pages_ = &sheet_->emplace<toolkit::View>();
  controls_ = &pages_->add(std::move(controls));
  notifications_ = &pages_->add(std::move(notifications));
  // A dialog returns to a tile only while the shade shows it.
  controls_->setShownWhen([this] { return visible() && open() && panel_ == Panel::Controls; });
  setVisible(false);
}

void Shade::setStatus(std::unique_ptr<toolkit::View> status) {
  status_ = &add(std::move(status));
  requestLayout();
}

void Shade::setLocked(bool locked) {
  controls_->setLocked(locked);
  notifications_->setLocked(locked);
}

void Shade::setDate(const std::string& date) {
  controls_->setDate(date);
  notifications_->setDate(date);
}

float Shade::backdrop() const { return graphics::pulledBackdrop(progress_.value()); }
void Shade::paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const {
  toolkit::paintBackdrop(canvas, localBounds(), appearance, backdrop(), graphics::kShadeBlurSigma,
                         blursBelow_);
}

void Shade::show(Panel panel, bool animated) {
  appear();
  choose(panel, animated);
  settle(true, animated, 0);
}

void Shade::close(bool animated) { settle(false, animated, 0); }

void Shade::choose(Panel panel, bool animated) {
  if (panel == panel_) {
    return;
  }
  panel_ = panel;
  // From how much of the new one still shows, so that turning back continues.
  turned_.set(1 - turned_.value());
  if (animated && progress_.value() > 0) {
    turned_.to(1, appearance().motion.fade);
    animate();
  } else {
    turned_.set(1);
  }
  apply();
  notify();
}

void Shade::settle(bool open, bool animated, float velocity) {
  const bool was = this->open();
  // Whatever a finger pulled, the shade now goes where it is told.
  pulled_.reset();
  caught_.reset();
  drag_.reset();
  if (open) {
    appear();
  }
  const float target = open ? 1 : 0;
  if (animated) {
    // Critically damped: the shade stops where it goes. Without a finger's
    // velocity it keeps the one it has.
    const toolkit::Curve curve = toolkit::Curve::spring(0.35F, 1.0F);
    if (velocity != 0) {
      progress_.release(target, velocity, curve);
    } else {
      progress_.to(target, curve);
    }
    if (progress_.running()) {
      animate();
    }
  } else {
    progress_.set(target);
    turned_.set(1);
  }
  apply();
  vanishIfClosed();
  if (this->open() != was) {
    notify();
  }
}

void Shade::beginPull(Panel panel) {
  caught_.reset();
  appear();
  choose(panel, true);
  pullStart_ = progress_.value();
  progress_.set(pullStart_);
}

void Shade::pull(float translation) {
  pulled_ = translation;
  // A shade that just appeared has no size yet: applied once it has one.
  if (!size().isEmpty()) {
    progress_.set(valueFor(translation));
    apply();
  }
}

float Shade::travel() const { return std::max(size().height() * kCoverage, 1.0F); }

float Shade::valueFor(float translation) const {
  return std::clamp(pullStart_ + translation / travel(), 0.0F, 1.0F);
}

void Shade::endPull(float velocity) {
  pulled_.reset();
  const bool open = velocity > kFling    ? true
                    : velocity < -kFling ? false
                                         : progress_.value() > 0.5F;
  // Released before it ever had a size, there is no scale for the velocity.
  settle(open, true, size().isEmpty() ? 0 : velocity / travel());
}

void Shade::appear() {
  if (visible()) {
    return;
  }
  setVisible(true);
  turned_.set(1);
  controls_->appear();
  apply();
  notify();
}

void Shade::vanishIfClosed() {
  if (visible() && !progress_.running() && progress_.value() <= 0) {
    setVisible(false);
    notify();
  }
}

void Shade::notify() {
  if (changed_) {
    const auto changed = changed_;
    changed();
  }
}

bool Shade::onFrame(toolkit::Time now) {
  bool running = turned_.running() && turned_.advance(now);
  if (progress_.running()) {
    running = progress_.advance(now) || running;
  }
  apply();
  vanishIfClosed();
  return running;
}

void Shade::apply() {
  const float open = std::clamp(progress_.value(), 0.0F, 1.0F);
  drawer_->setEdge(open * travel());
  drawer_->setMaterial(std::min(open / kMaterialShare, 1.0F));
  // The content follows the edge a little way, so that it moves as it does, and
  // comes in once there is room for it.
  sheet_->setOffset({0, -(1 - open) * kParallax});
  pages_->setOpacity((open - kContentFrom) / (kContentTo - kContentFrom));
  if (status_) {
    // It stays where it is, as the display's own status bar.
    status_->setOpacity(std::min(open * 4, 1.0F));
  }
  const float turned = std::clamp(turned_.value(), 0.0F, 1.0F);
  const bool controls = panel_ == Panel::Controls;
  toolkit::View& front = controls ? static_cast<toolkit::View&>(*controls_) : *notifications_;
  toolkit::View& back = controls ? static_cast<toolkit::View&>(*notifications_) : *controls_;
  front.setVisible(true);
  front.setOpacity(turned);
  front.setEnabled(true);
  back.setVisible(turned < 1);
  back.setOpacity(1 - turned);
  back.setEnabled(false);
  invalidate();
}

void Shade::follow(const toolkit::TouchEvent& event) {
  // Another finger does not take over a pull, nor a shade that one holds.
  if (drag_.state() != toolkit::DragRecognizer::State::Dragging &&
      (!caught_ || caught_->touch == event.id)) {
    drag_.reset();
    drag_.handle(event);
    downAt_ = event.position.y();
  }
}
bool Shade::catchMoving(const toolkit::TouchEvent& event) {
  if (progress_.running()) {
    caught_ = Caught{.touch = event.id, .opening = open()};
    progress_.set(std::clamp(progress_.value(), 0.0F, 1.0F));
    apply();
  }
  return caught_ && caught_->touch == event.id;
}

void Shade::release(const toolkit::TouchEvent& event) {
  if (!caught_ || caught_->touch != event.id ||
      (event.phase != toolkit::TouchPhase::Up && event.phase != toolkit::TouchPhase::Cancel)) {
    return;
  }
  const bool opening = std::exchange(caught_, std::nullopt)->opening;
  settle(opening, true, 0);
}

bool Shade::listAtEnd() const {
  return panel_ == Panel::Controls ? controls_->listAtEnd() : notifications_->listAtEnd();
}

toolkit::EventResult Shade::handle(const toolkit::TouchEvent& event) {
  const bool tap = tap_.handle(event);
  if (tap && event.position.y() >= drawer_->edge()) {
    close();
    return toolkit::EventResult::Handled;
  }
  // A drag on the drawer's empty parts or below it moves the shade.
  if (event.phase == toolkit::TouchPhase::Down) {
    catchMoving(event);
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
      beginPull(panel_);
    }
    pull(drag_.translation());
    return toolkit::EventResult::Captured;
  }
  if (state == toolkit::DragRecognizer::State::Finished) {
    endPull(drag_.velocity());
  } else if (event.phase == toolkit::TouchPhase::Cancel && pulled_) {
    endPull(0);
  } else {
    release(event);
  }
  return toolkit::EventResult::Handled;
}

bool Shade::intercept(const toolkit::TouchEvent& event) {
  if (event.phase == toolkit::TouchPhase::Down) {
    // A finger on a moving shade holds it, whatever it lands on.
    const bool caught = catchMoving(event);
    follow(event);
    return caught;
  }
  if (!drag_.follows(event.id)) {
    return false;
  }
  // Drags that start on what does not scroll move the shade, as do drags upwards
  // on a list that is at its end; the rest scroll.
  const float limit = panel_ == Panel::Controls
                          ? controls_->dragLimit() + controls_->originInSurface().y()
                          : notifications_->dragLimit() + notifications_->originInSurface().y();
  const bool onList = downAt_ > limit - originInSurface().y();
  if (onList && !(event.position.y() < downAt_ && listAtEnd())) {
    return false;
  }
  if (drag_.handle(event) != toolkit::DragRecognizer::State::Dragging) {
    return false;
  }
  beginPull(panel_);
  pull(drag_.translation());
  return true;
}
void Shade::layoutChildren(const toolkit::Appearance& appearance) {
  // The drawer spans the display's width and hangs from its top edge.
  const float width = size().width();
  const float height = travel();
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
