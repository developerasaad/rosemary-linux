// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/Scrolling.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace veyrune::toolkit {
namespace {

// How much of a drag past the end the content follows.
constexpr float kOverscroll = 0.35F;
// A swipe dismisses past this share of the view, or faster than this.
constexpr float kDismissShare = 0.35F;
constexpr float kDismissVelocity = 700;
// A drag this near an end of a list scrolls it, faster the nearer it is.
constexpr float kScrollEdge = 56;
constexpr float kEdgeSpeed = 560;
// A drag this near a side of the screens for this long turns to the next.
constexpr float kTurnEdge = 28;
constexpr std::chrono::milliseconds kTurnWait{600};
// A wheel's step scrolls this much for each unit of its value.
constexpr float kWheelStep = 4;

float resist(float value, float low, float high) {
  if (value < low) {
    return low + (value - low) * kOverscroll;
  }
  return value > high ? high + (value - high) * kOverscroll : value;
}

}  // namespace

void DragView::press(const TouchEvent& event) {
  // A second finger leaves a running drag to the first.
  if (dragging_ && !drag_.follows(event.id)) {
    return;
  }
  drag_.reset();
  drag_.handle(event);
  dragging_ = false;
  // A finger catches moving content where it is.
  if (position_.running()) {
    dragging_ = true;
    position_.set(position_.value());
    dragStarted();
  }
}

void DragView::follow() {
  if (!dragging_) {
    dragging_ = true;
    dragStarted();
  }
  dragged(drag_.translation());
  apply();
}

void DragView::finish(bool flung) {
  const float velocity = flung ? drag_.velocity() : 0;
  drag_.reset();
  if (dragging_) {
    dragging_ = false;
    // Last, because a callback of the subclass may destroy the view.
    released(velocity);
  }
}

bool DragView::intercept(const TouchEvent& event) {
  if (!canDrag()) {
    return false;
  }
  if (event.phase == TouchPhase::Down) {
    press(event);
    return dragging_ && drag_.follows(event.id);
  }
  if (!drag_.follows(event.id)) {
    return false;
  }
  const DragRecognizer::State state = drag_.handle(event);
  if (event.phase == TouchPhase::Motion && state == DragRecognizer::State::Dragging) {
    follow();
    return true;
  }
  if (event.phase != TouchPhase::Motion) {
    finish(false);
  }
  return false;
}

EventResult DragView::handle(const TouchEvent& event) {
  if (!canDrag()) {
    return EventResult::Ignored;
  }
  if (event.phase == TouchPhase::Down) {
    press(event);
    return dragging_ ? EventResult::Captured : EventResult::Handled;
  }
  if (!drag_.follows(event.id)) {
    return EventResult::Handled;
  }
  const DragRecognizer::State state = drag_.handle(event);
  if (event.phase == TouchPhase::Motion) {
    // A caught view follows at once, without the slop of a new drag.
    if (state == DragRecognizer::State::Dragging) {
      follow();
    }
    return dragging_ ? EventResult::Captured : EventResult::Handled;
  }
  finish(state == DragRecognizer::State::Finished);
  return EventResult::Handled;
}

void DragView::release(float target, float velocity, const Curve& curve) {
  position_.release(target, velocity, curve);
  if (position_.running()) {
    animate();
  } else {
    apply();
    arrived();
  }
}

void DragView::travel(float target, const Curve& curve) {
  release(target, position_.velocity(), curve);
}

bool DragView::onFrame(Time now) {
  if (dragging_ || !position_.running()) {
    return false;
  }
  const bool more = position_.advance(now);
  apply();
  if (!more) {
    arrived();
  }
  return more;
}

SkSize ScrollView::onMeasure(const Constraints& constraints, const Appearance& appearance) {
  Constraints offered = constraints;
  (axis() == Axis::Vertical ? offered.maxHeight : offered.maxWidth) = Constraints::kUnbounded;
  return View::onMeasure(offered, appearance);
}

void ScrollView::layoutChildren(const Appearance& appearance) {
  const bool vertical = axis() == Axis::Vertical;
  float extent = length();
  for (const auto& child : children()) {
    Constraints offered = {size().width(), size().height()};
    (vertical ? offered.maxHeight : offered.maxWidth) = Constraints::kUnbounded;
    const SkSize wanted = child->measure(offered, appearance);
    extent = std::max(extent, vertical ? wanted.height() : wanted.width());
  }
  for (const auto& child : children()) {
    child->arrange(
        vertical ? SkRect::MakeWH(size().width(), extent) : SkRect::MakeWH(extent, size().height()),
        appearance);
  }
  max_ = extent - length();
  if (!dragging() && !position_.running()) {
    position_.set(std::clamp(position_.value(), 0.0F, max_));
  }
  apply();
}

void ScrollView::scrollTo(float offset, bool animated) {
  const float target = std::clamp(offset, 0.0F, max_);
  if (animated) {
    travel(target, appearance().motion.standard);
  } else {
    position_.set(target);
    apply();
  }
}

void ScrollView::dragWithin(const Drag&, SkPoint point) {
  const float at = axis() == Axis::Vertical ? point.y() : point.x();
  const float edge = std::min(kScrollEdge, length() / 4);
  float speed = 0;
  if (max_ > 0 && edge > 0) {
    if (at < edge) {
      speed = -kEdgeSpeed * std::min((edge - at) / edge, 1.0F);
    } else if (at > length() - edge) {
      speed = kEdgeSpeed * std::min((at - (length() - edge)) / edge, 1.0F);
    }
  }
  // Nothing is drawn for an end already reached.
  if ((speed < 0 && position_.value() <= 0) || (speed > 0 && position_.value() >= max_)) {
    speed = 0;
  }
  edgeSpeed_ = speed;
  if (speed == 0) {
    edgeAt_.reset();
  } else {
    animate();
  }
}

void ScrollView::dragLeft() {
  edgeSpeed_ = 0;
  edgeAt_.reset();
}

bool ScrollView::scrolled(float dx, float dy) {
  if (max_ <= 0) {
    return false;
  }
  const float delta = (axis() == Axis::Vertical ? dy : dx) * kWheelStep;
  position_.set(std::clamp(position_.value() + delta, 0.0F, max_));
  apply();
  return true;
}

bool ScrollView::onFrame(Time now) {
  const bool moving = DragView::onFrame(now);
  const bool atEnd =
      edgeSpeed_ < 0 ? position_.value() <= 0 : edgeSpeed_ > 0 && position_.value() >= max_;
  if (edgeSpeed_ == 0 || atEnd) {
    edgeAt_.reset();
    return moving;
  }
  if (edgeAt_) {
    // A late frame moves no further than a regular one would.
    const float seconds = std::min(std::chrono::duration<float>(now - *edgeAt_).count(), 0.05F);
    position_.set(std::clamp(position_.value() + edgeSpeed_ * seconds, 0.0F, max_));
    apply();
  }
  edgeAt_ = now;
  return true;
}

void ScrollView::dragged(float translation) {
  position_.set(resist(start_ - translation, 0, max_));
}

void ScrollView::released(float velocity) {
  const Motion& motion = appearance().motion;
  const float projected = position_.value() - velocity * motion.flingSeconds;
  const float target = std::clamp(projected, 0.0F, max_);
  // Past the end it springs back briskly; otherwise it coasts.
  const bool outside = position_.value() < 0 || position_.value() > max_;
  release(target, -velocity, outside ? motion.standard : motion.scroll);
}

void ScrollView::apply() {
  for (const auto& child : children()) {
    child->setOffset(along(-position_.value()));
  }
}

SkSize Carousel::onMeasure(const Constraints& constraints, const Appearance& appearance) {
  const SkSize content = View::onMeasure(constraints, appearance);
  return {std::isfinite(constraints.maxWidth) ? constraints.maxWidth : content.width(),
          std::isfinite(constraints.maxHeight) ? constraints.maxHeight : content.height()};
}

void Carousel::layoutChildren(const Appearance& appearance) {
  for (std::size_t i = 0; i < children().size(); ++i) {
    children()[i]->arrange(SkRect::MakeXYWH(static_cast<float>(i) * size().width(), 0,
                                            size().width(), size().height()),
                           appearance);
  }
  screen_ = std::clamp(screen_, 0, std::max(screenCount() - 1, 0));
  if (!dragging() && !position_.running()) {
    position_.set(static_cast<float>(screen_) * size().width());
  }
  apply();
}

int Carousel::nearest(float offset) const {
  const float width = std::max(size().width(), 1.0F);
  return std::clamp(static_cast<int>(std::lround(offset / width)), 0,
                    std::max(screenCount() - 1, 0));
}

void Carousel::setScreen(int screen, bool animated) {
  const int chosen = std::clamp(screen, 0, std::max(screenCount() - 1, 0));
  const float target = static_cast<float>(chosen) * size().width();
  if (animated) {
    travel(target, appearance().motion.standard);
  } else {
    position_.set(target);
    apply();
  }
  choose(chosen);
}

void Carousel::dragWithin(const Drag&, SkPoint point) {
  const int side = point.x() < kTurnEdge ? -1 : point.x() > size().width() - kTurnEdge ? 1 : 0;
  if (side == turning_) {
    return;
  }
  turning_ = side;
  turnTimer_.reset();
  if (side != 0) {
    turnTimer_ = after(kTurnWait, [this] {
      turnTimer_.reset();
      setScreen(screen_ + turning_, true);
      // Again only once the drag has left the side and come back.
    });
  }
}

void Carousel::dragLeft() {
  turning_ = 0;
  turnTimer_.reset();
}

void Carousel::choose(int screen) {
  if (screen == screen_) {
    return;
  }
  screen_ = screen;
  if (const auto callback = changed_) {
    callback(screen);
  }
}

void Carousel::dragStarted() {
  start_ = position_.value();
  startScreen_ = nearest(start_);
}

void Carousel::dragged(float translation) {
  const float last = static_cast<float>(std::max(screenCount() - 1, 0)) * size().width();
  position_.set(resist(start_ - translation, 0, last));
}

void Carousel::released(float velocity) {
  const Motion& motion = appearance().motion;
  // One screen at most for each swipe.
  const int chosen = std::clamp(nearest(position_.value() - velocity * motion.flingSeconds),
                                startScreen_ - 1, startScreen_ + 1);
  release(static_cast<float>(chosen) * size().width(), -velocity, motion.standard);
  choose(chosen);
}

void Carousel::apply() {
  for (const auto& child : children()) {
    child->setOffset(along(-position_.value()));
  }
}

void Swipeable::dragged(float translation) {
  float value = start_ + translation;
  // Against the dismissing direction the content only gives a little.
  if (value * static_cast<float>(direction_) < 0) {
    value *= kOverscroll;
  }
  position_.set(value);
}

void Swipeable::released(float velocity) {
  const auto direction = static_cast<float>(direction_);
  const bool far = position_.value() * direction > length() * kDismissShare;
  const bool fast = velocity * direction > kDismissVelocity;
  dismissing_ = far || fast;
  release(dismissing_ ? direction * length() : 0, velocity, appearance().motion.standard);
}

void Swipeable::apply() {
  for (const auto& child : children()) {
    child->setOffset(along(position_.value()));
  }
}

void Swipeable::arrived() {
  if (!dismissing_) {
    return;
  }
  dismissing_ = false;
  if (dismiss_) {
    // Outside the walk over the views, so that the callback may remove this one.
    dismissTask_ = after(std::chrono::milliseconds(0), dismiss_);
  }
}

}  // namespace veyrune::toolkit
