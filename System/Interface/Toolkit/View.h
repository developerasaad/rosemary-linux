// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The view hierarchy. A parent owns its children; bounds are relative to the
// parent; a view reports what it changed, up to the surface.
#pragma once

#include <chrono>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Foundation/MainLoop.h"
#include "Graphics/Input.h"
#include "Interface/Toolkit/Drag.h"
#include "Interface/Toolkit/Semantics.h"
#include "Interface/Toolkit/Theme/Appearance.h"
#include "include/core/SkPoint.h"
#include "include/core/SkRect.h"
#include "include/core/SkSize.h"

class SkCanvas;

namespace veyrune::toolkit {

using graphics::KeyEvent;
using graphics::kPointerId;
using graphics::TextInputEvent;
using graphics::TextInputState;
using graphics::TouchEvent;
using graphics::TouchPhase;

struct Insets {
  float left = 0;
  float top = 0;
  float right = 0;
  float bottom = 0;

  static constexpr Insets all(float value) { return {value, value, value, value}; }
  static constexpr Insets symmetric(float horizontal, float vertical) {
    return {horizontal, vertical, horizontal, vertical};
  }
  float width() const { return left + right; }
  float height() const { return top + bottom; }
  SkRect inside(SkSize size) const;  // what is left of a rectangle of this size
};

// The space a parent offers; a view measures itself within it.
struct Constraints {
  static constexpr float kUnbounded = std::numeric_limits<float>::infinity();

  float maxWidth = kUnbounded;
  float maxHeight = kUnbounded;

  SkSize clamp(SkSize size) const;
  Constraints shrink(const Insets& insets) const;
};

// How a parent places a child that is smaller than its cell.
enum class Align { Stretch, Start, Center, End };

enum class EventResult {
  Ignored,   // offer the touch to the view below
  Handled,   // the touch is this view's, unless an ancestor drags it away
  Captured,  // no ancestor may take it any more
};

class View;

// What a view tree needs from whatever shows it.
class ViewHost {
 public:
  virtual ~ViewHost() = default;
  virtual void damage(const SkIRect& rect) = 0;  // surface coordinates
  virtual void requestLayout() = 0;
  virtual void requestFrame() = 0;
  virtual const Appearance& appearance() const = 0;
  virtual void focus(View* view) = 0;  // null to drop the focus
  virtual View* focused() const = 0;
  // Whether the focus was moved with a keyboard, so that it must be marked.
  virtual bool focusVisible() const = 0;
  virtual void textInputChanged(View& view) = 0;
  virtual void copy(const std::string& text) = 0;
  virtual void paste(std::function<void(std::string)> done) = 0;
  virtual void forget(View& view) = 0;  // the view is leaving the tree
  // Cancels the touches that the view or anything in it holds, as when it stops
  // being something to act on while it is still shown.
  virtual void cancelTouches(const View& view) = 0;
  // Takes the touches of the view and of what is in it for the view alone, which
  // its ancestors then leave to it, as once an item is held.
  virtual void claimTouches(View& view) = 0;
  // Drags content away with a touch of the view. The touch ends for the views:
  // the compositor follows the finger from here.
  virtual void startDrag(View& view, int touch, DragContent content) = 0;
  // What of the surface the system covers. The surface draws behind it.
  virtual Insets safeInsets() const = 0;
  virtual foundation::Source after(std::chrono::milliseconds delay,
                                   std::function<void()> callback) = 0;
};

class View {
 public:
  View() = default;
  View(const View&) = delete;
  View& operator=(const View&) = delete;
  virtual ~View() = default;

  // Children, painted in order, so that later ones are on top.
  template <typename T>
  T& add(std::unique_ptr<T> child) {
    T& added = *child;
    attach(std::move(child));
    return added;
  }
  template <typename T, typename... Arguments>
  T& emplace(Arguments&&... arguments) {
    return add(std::make_unique<T>(std::forward<Arguments>(arguments)...));
  }
  std::unique_ptr<View> remove(View& child);
  void clearChildren();
  const std::vector<std::unique_ptr<View>>& children() const { return children_; }
  View* parent() const { return parent_; }

  // In the parent's coordinates, without the offset.
  const SkRect& bounds() const { return bounds_; }
  SkSize size() const { return {bounds_.width(), bounds_.height()}; }
  SkRect localBounds() const { return SkRect::MakeWH(bounds_.width(), bounds_.height()); }
  // Moves the view and its children without a layout, for animations.
  SkPoint offset() const { return offset_; }
  void setOffset(SkPoint offset);
  // Scales them about the view's centre without a layout, as they appear or go.
  float scale() const { return scale_; }
  void setScale(float scale);
  float opacity() const { return opacity_; }
  void setOpacity(float opacity);
  bool visible() const { return visible_; }
  void setVisible(bool visible);  // an invisible view takes no space
  bool enabled() const { return enabled_; }
  void setEnabled(bool enabled);

  // Layout hints for the parent.
  Align alignX() const { return alignX_; }
  Align alignY() const { return alignY_; }
  void setAlign(Align x, Align y);
  float flex() const { return flex_; }
  void setFlex(float flex);  // the share of a linear layout's spare length
  // Replaces the measured width or height; 0 keeps the measured one.
  void setPreferredSize(SkSize size);

  SkSize measure(const Constraints& constraints, const Appearance& appearance);
  // Places the view in its parent and lays out its children.
  void arrange(const SkRect& bounds, const Appearance& appearance);

  // Paints this view and its children, in the parent's coordinates.
  void paintTree(SkCanvas& canvas, const Appearance& appearance) const;
  // Paints them in the view's own coordinates, as they are, wherever else they
  // are shown.
  void paintContents(SkCanvas& canvas, const Appearance& appearance) const;
  // While anything holds the result, the view keeps its place but is not painted
  // there: something else shows it, as a dialog that grows out of it. Its owner
  // redraws once it lets go.
  [[nodiscard]] std::shared_ptr<const void> ghost();
  bool ghosted() const { return !ghost_.expired(); }
  virtual void paint(SkCanvas&, const Appearance&) const {}
  virtual bool clipsChildren() const { return false; }
  // What a view that clips keeps of its painting; its bounds by default.
  virtual void clip(SkCanvas& canvas) const;
  // Whether a touch at this point, in the view's coordinates, is its own.
  virtual bool hits(SkPoint point) const { return localBounds().contains(point.x(), point.y()); }

  // A touch that this view or a descendant of it was offered first.
  virtual EventResult handle(const TouchEvent&) { return EventResult::Ignored; }
  // Sees the touches of its descendants, and takes one over by returning true. A
  // touch that a descendant takes for itself ends for its ancestors with a
  // Cancel.
  virtual bool intercept(const TouchEvent&) { return false; }
  // Keys and input method changes of the focused view; false passes a key up.
  virtual bool handleKey(const KeyEvent&) { return false; }
  virtual void handleTextInput(const TextInputEvent&) {}
  // What the input method is told while the view is focused.
  virtual std::optional<TextInputState> textInput() const { return std::nullopt; }
  virtual void focusChanged() {}
  // A right click or the like at a point in the view's coordinates; true when
  // the view offers something.
  virtual bool contextRequested(SkPoint) { return false; }
  // A drag over the surface. The deepest view under it, and then each ancestor,
  // is asked what it would do with it: nullopt passes the question up, None
  // refuses. These only note what to show; what they start happens later, on a
  // timer or a frame.
  virtual std::optional<DragAction> dragOver(const Drag&, SkPoint) { return std::nullopt; }
  // Every view under the drag, as for a list that scrolls at its edges.
  virtual void dragWithin(const Drag&, SkPoint) {}
  // The drag left the view, or ended.
  virtual void dragLeft() {}
  // Dropped here, after dragOver answered. It may change the tree.
  virtual void dropped(const Drag&, SkPoint) {}
  // A wheel or touchpad scroll, in logical pixels; true when taken.
  virtual bool scrolled(float, float) { return false; }
  // Whether Tab may bring the focus here, and whether Tab keeps the focus within
  // this view, as a dialog does.
  virtual bool focusable() const { return false; }
  virtual bool trapsFocus() const { return false; }
  // Advances animations to the frame; returns whether it needs more frames.
  virtual bool onFrame(Time) { return false; }
  bool advanceTree(Time now);
  // What the view made for an appearance, such as tinted or dark images, is
  // stale: the appearance changed, or the view joined a tree that shows one.
  virtual void appearanceChanged() {}
  // appearanceChanged() for the view and everything below it.
  void announceAppearance();

  virtual Semantics semantics() const { return {}; }
  // Appends this view and its descendants; origin is the parent's in the surface.
  virtual void collectSemantics(std::vector<SemanticNode>& nodes, SkPoint origin) const;

  // The position of the view in the surface.
  SkPoint originInSurface() const;
  // Its bounds in the surface, without any scale.
  SkRect boundsInSurface() const {
    const SkPoint origin = originInSurface();
    return SkRect::MakeXYWH(origin.x(), origin.y(), size().width(), size().height());
  }
  // A point of the surface in the view's coordinates, through any scale.
  SkPoint toLocal(SkPoint point) const;
  ViewHost* host() const;
  // What of the surface the system covers; nothing for a detached view.
  Insets safeInsets() const;
  // For the root of a tree only.
  void setHost(ViewHost* host);

  void invalidate() { invalidate(localBounds()); }
  void invalidate(const SkRect& local);
  void requestLayout();
  // Asks for onFrame calls until it returns false.
  void animate();

 protected:
  // The preferred size; the default fits the largest child.
  virtual SkSize onMeasure(const Constraints& constraints, const Appearance& appearance);
  // Places the children; the default gives each the whole view.
  virtual void layoutChildren(const Appearance& appearance);

  // The appearance of the host, the light one for a detached view.
  const Appearance& appearance() const;
  bool isFocused() const;
  // A timer of the host; empty, and so never due, for a detached view.
  [[nodiscard]] foundation::Source after(std::chrono::milliseconds delay,
                                         std::function<void()> callback);

 private:
  void attach(std::unique_ptr<View> child);
  void detach(View& child);
  void markAnimating();
  void invalidateInParent();

  View* parent_ = nullptr;
  ViewHost* host_ = nullptr;
  std::vector<std::unique_ptr<View>> children_;
  SkRect bounds_ = SkRect::MakeEmpty();
  SkPoint offset_ = {0, 0};
  SkSize preferred_ = {0, 0};
  float opacity_ = 1;
  float scale_ = 1;
  float flex_ = 0;
  Align alignX_ = Align::Stretch;
  Align alignY_ = Align::Stretch;
  bool visible_ = true;
  bool enabled_ = true;
  bool animating_ = false;
  bool childAnimating_ = false;
  std::weak_ptr<const void> ghost_;
};

}  // namespace veyrune::toolkit
