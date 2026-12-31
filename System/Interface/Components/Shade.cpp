// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Interface/Components/Shade.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "Interface/Components/StatusBar.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkRRect.h"

namespace veyrune::interface {
namespace {

// The drawer's corners lie above the top edge of the display, out of sight.
constexpr float kCorner = 24;
constexpr float kSideInset = 12;
// How far the content moves with the drawer's edge.
constexpr float kParallax = 32;
// The part of the display the drawer covers. The rest dismisses it on a tap.
constexpr float kCoverage = 0.9F;
// A release faster than this opens or closes, in logical pixels a second.
constexpr float kFling = 500;

}  // namespace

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

Shade::Shade(std::unique_ptr<QuickSettings> controls,
             std::unique_ptr<NotificationPanel> notifications) {
  drawer_ = &emplace<Drawer>();
  sheet_ = &drawer_->emplace<toolkit::Panel>(
      toolkit::ColorRole::Surface, kCorner,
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

float Shade::backdrop() const { return std::clamp(progress_.value(), 0.0F, 1.0F); }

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
  if (animated && backdrop() > 0) {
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
  settle(open, true, velocity / travel());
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
  const float shown = backdrop();
  drawer_->setEdge(shown * travel());
  // The content follows the edge a little way, so that it moves as it does.
  sheet_->setOffset({0, -(1 - shown) * kParallax});
  if (status_) {
    // It stays where it is, as the display's own status bar.
    status_->setOpacity(std::min(shown * 4, 1.0F));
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
  // Another finger does not take over a pull.
  if (drag_.state() != toolkit::DragRecognizer::State::Dragging) {
    drag_.reset();
    drag_.handle(event);
  }
}

toolkit::EventResult Shade::handle(const toolkit::TouchEvent& event) {
  const bool tap = tap_.handle(event);
  if (tap && event.position.y() >= drawer_->edge()) {
    close();
    return toolkit::EventResult::Handled;
  }
  // A drag on the drawer's empty parts or below it moves the shade.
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
      beginPull(panel_);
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

bool Shade::intercept(const toolkit::TouchEvent& event) {
  if (event.phase == toolkit::TouchPhase::Down) {
    follow(event);
    return false;
  }
  // Drags that start on what does not scroll move the shade; the rest scroll.
  const float limit = panel_ == Panel::Controls
                          ? controls_->dragLimit() + controls_->originInSurface().y()
                          : notifications_->dragLimit() + notifications_->originInSurface().y();
  if (!drag_.follows(event.id) || event.position.y() > limit - originInSurface().y()) {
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
