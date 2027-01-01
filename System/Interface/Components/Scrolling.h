// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Views whose content follows a finger: scrolling, paging and swiping away. Each
// takes a drag over from its content, continues with the release velocity and can
// be caught again while it moves.
#pragma once

#include <functional>
#include <memory>
#include <optional>

#include "Foundation/Animator.h"
#include "Interface/Toolkit/Input.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::toolkit {

// The shared touch handling of the three.
class DragView : public View {
 public:
  bool clipsChildren() const override { return true; }
  EventResult handle(const TouchEvent& event) override;
  bool intercept(const TouchEvent& event) override;
  bool onFrame(Time now) override;
  bool dragging() const { return dragging_; }

 protected:
  explicit DragView(Axis axis, int direction = 0) : drag_(axis, 8, direction), axis_(axis) {}

  Axis axis() const { return axis_; }
  float length() const { return axis_ == Axis::Horizontal ? size().width() : size().height(); }
  SkPoint along(float value) const {
    return axis_ == Axis::Horizontal ? SkPoint::Make(value, 0) : SkPoint::Make(0, value);
  }
  // Moves the content and, for a new drag, remembers where it started.
  virtual bool canDrag() const { return true; }
  virtual void dragStarted() {}
  virtual void dragged(float translation) = 0;
  // Chooses where to travel; the velocity is along the axis.
  virtual void released(float velocity) = 0;
  virtual void apply() = 0;
  virtual void arrived() {}
  // Travels with a released finger's velocity, or continuing its own.
  void release(float target, float velocity, const Curve& curve);
  void travel(float target, const Curve& curve);

  Animator position_;

 private:
  void press(const TouchEvent& event);
  void follow();
  void finish(bool flung);

  DragRecognizer drag_;
  Axis axis_;
  bool dragging_ = false;
};

// Content longer than the view along one axis.
class ScrollView : public DragView {
 public:
  explicit ScrollView(Axis axis = Axis::Vertical) : DragView(axis) {}

  template <typename T>
  T& setContent(std::unique_ptr<T> content) {
    clearChildren();
    return add(std::move(content));
  }

  float scrollOffset() const { return position_.value(); }
  float maxScrollOffset() const { return max_; }
  void scrollTo(float offset, bool animated);

  // A drag held near an end scrolls towards it.
  void dragWithin(const Drag& drag, SkPoint point) override;
  void dragLeft() override;
  bool scrolled(float dx, float dy) override;
  bool onFrame(Time now) override;

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;
  void layoutChildren(const Appearance& appearance) override;
  bool canDrag() const override { return max_ > 0; }
  void dragStarted() override { start_ = position_.value(); }
  void dragged(float translation) override;
  void released(float velocity) override;
  void apply() override;

 private:
  float max_ = 0;
  float start_ = 0;
  float edgeSpeed_ = 0;         // of a drag near an end, in logical pixels a second
  std::optional<Time> edgeAt_;  // of the last frame that it scrolled
};

// Screens side by side, one shown at a time.
class Carousel : public DragView {
 public:
  Carousel() : DragView(Axis::Horizontal) {}

  template <typename T>
  T& addScreen(std::unique_ptr<T> screen) {
    return add(std::move(screen));
  }

  int screenCount() const { return static_cast<int>(children().size()); }
  int screen() const { return screen_; }
  void setScreen(int screen, bool animated);
  // Called when a swipe or setScreen changes the screen.
  void setOnScreenChanged(std::function<void(int)> callback) { changed_ = std::move(callback); }

  // A drag held at a side turns to the screen beyond it.
  void dragWithin(const Drag& drag, SkPoint point) override;
  void dragLeft() override;

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;
  void layoutChildren(const Appearance& appearance) override;
  bool canDrag() const override { return screenCount() > 1; }
  void dragStarted() override;
  void dragged(float translation) override;
  void released(float velocity) override;
  void apply() override;

 private:
  int nearest(float offset) const;
  void choose(int screen);

  std::function<void(int)> changed_;
  int screen_ = 0;
  int startScreen_ = 0;
  float start_ = 0;
  int turning_ = 0;  // the side a drag waits at: -1, 1 or 0 for none
  foundation::Source turnTimer_;
};

// Content that can be swiped away in one direction, such as a banner or a card.
class Swipeable : public DragView {
 public:
  // direction -1 dismisses towards smaller coordinates, 1 towards larger ones.
  Swipeable(Axis axis, int direction) : DragView(axis), direction_(direction) {}

  template <typename T>
  T& setContent(std::unique_ptr<T> content) {
    clearChildren();
    return add(std::move(content));
  }

  // Called once the content has left the view; may destroy the view.
  void setOnDismiss(std::function<void()> callback) { dismiss_ = std::move(callback); }

  bool clipsChildren() const override { return false; }

 protected:
  void dragStarted() override { start_ = position_.value(); }
  void dragged(float translation) override;
  void released(float velocity) override;
  void apply() override;
  void arrived() override;

 private:
  int direction_;
  float start_ = 0;
  bool dismissing_ = false;
  std::function<void()> dismiss_;
  foundation::Source dismissTask_;
};

}  // namespace veyrune::toolkit
