// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/View.h"

#include <algorithm>

#include "include/core/SkCanvas.h"

namespace veyrune::toolkit {
namespace {

// Tells the host that a whole subtree is leaving it.
void forgetTree(ViewHost& host, View& view) {
  host.forget(view);
  for (const auto& child : view.children()) {
    forgetTree(host, *child);
  }
}

}  // namespace

SkRect Insets::inside(SkSize size) const {
  return SkRect::MakeXYWH(left, top, std::max(size.width() - width(), 0.0F),
                          std::max(size.height() - height(), 0.0F));
}

SkSize Constraints::clamp(SkSize size) const {
  return {std::clamp(size.width(), 0.0F, maxWidth), std::clamp(size.height(), 0.0F, maxHeight)};
}

Constraints Constraints::shrink(const Insets& insets) const {
  return {std::max(maxWidth - insets.width(), 0.0F), std::max(maxHeight - insets.height(), 0.0F)};
}

void View::attach(std::unique_ptr<View> child) {
  child->parent_ = this;
  View& added = *child;
  children_.push_back(std::move(child));
  if (added.animating_ || added.childAnimating_) {
    added.markAnimating();
  }
  requestLayout();
  added.invalidate();
  if (added.host()) {
    added.announceAppearance();
  }
}

void View::announceAppearance() {
  appearanceChanged();
  // By index, as a view may replace its children here.
  for (std::size_t i = 0; i < children_.size(); ++i) {
    children_[i]->announceAppearance();
  }
}

void View::detach(View& child) {
  child.invalidate();
  if (ViewHost* target = host()) {
    forgetTree(*target, child);
  }
  child.parent_ = nullptr;
}

std::unique_ptr<View> View::remove(View& child) {
  const auto found = std::find_if(children_.begin(), children_.end(),
                                  [&child](const auto& entry) { return entry.get() == &child; });
  if (found == children_.end()) {
    return nullptr;
  }
  detach(child);
  std::unique_ptr<View> removed = std::move(*found);
  children_.erase(found);
  requestLayout();
  return removed;
}

void View::clearChildren() {
  for (const auto& child : children_) {
    detach(*child);
  }
  children_.clear();
  requestLayout();
}

void View::setOffset(SkPoint offset) {
  if (offset == offset_) {
    return;
  }
  invalidate();
  offset_ = offset;
  invalidate();
}

void View::setScale(float scale) {
  if (scale != scale_) {
    invalidate();
    scale_ = scale;
    invalidate();
  }
}

void View::setOpacity(float opacity) {
  opacity = std::clamp(opacity, 0.0F, 1.0F);
  if (opacity != opacity_) {
    opacity_ = opacity;
    invalidate();
  }
}

void View::setVisible(bool visible) {
  if (visible == visible_) {
    return;
  }
  invalidate();  // while still visible, when hiding
  visible_ = visible;
  invalidate();
  requestLayout();
}

void View::setEnabled(bool enabled) {
  if (enabled != enabled_) {
    enabled_ = enabled;
    invalidate();
  }
}

void View::setAlign(Align x, Align y) {
  alignX_ = x;
  alignY_ = y;
  requestLayout();
}

void View::setFlex(float flex) {
  flex_ = flex;
  requestLayout();
}

void View::setPreferredSize(SkSize size) {
  preferred_ = size;
  requestLayout();
}

SkSize View::measure(const Constraints& constraints, const Appearance& appearance) {
  if (!visible_) {
    return {0, 0};
  }
  Constraints offered = constraints;
  if (preferred_.width() > 0) {
    offered.maxWidth = std::min(offered.maxWidth, preferred_.width());
  }
  if (preferred_.height() > 0) {
    offered.maxHeight = std::min(offered.maxHeight, preferred_.height());
  }
  SkSize measured = onMeasure(offered, appearance);
  if (preferred_.width() > 0) {
    measured.fWidth = preferred_.width();
  }
  if (preferred_.height() > 0) {
    measured.fHeight = preferred_.height();
  }
  return constraints.clamp(measured);
}

SkSize View::onMeasure(const Constraints& constraints, const Appearance& appearance) {
  SkSize largest = {0, 0};
  for (const auto& child : children_) {
    const SkSize size = child->measure(constraints, appearance);
    largest.fWidth = std::max(largest.width(), size.width());
    largest.fHeight = std::max(largest.height(), size.height());
  }
  return largest;
}

void View::arrange(const SkRect& bounds, const Appearance& appearance) {
  if (bounds != bounds_) {
    invalidate();
    bounds_ = bounds;
    invalidate();
  }
  layoutChildren(appearance);
}

void View::layoutChildren(const Appearance& appearance) {
  for (const auto& child : children_) {
    child->arrange(localBounds(), appearance);
  }
}

void View::paintTree(SkCanvas& canvas, const Appearance& appearance) const {
  if (!visible_ || opacity_ <= 0 || bounds_.isEmpty() || ghosted()) {
    return;
  }
  const int saved = canvas.save();
  canvas.translate(bounds_.x() + offset_.x(), bounds_.y() + offset_.y());
  if (scale_ != 1) {
    canvas.translate(bounds_.width() / 2, bounds_.height() / 2);
    canvas.scale(scale_, scale_);
    canvas.translate(-bounds_.width() / 2, -bounds_.height() / 2);
  }
  // A view that clips, or has no children, paints nothing outside its bounds.
  const bool contained = clipsChildren() || children_.empty();
  if (!contained || !canvas.quickReject(localBounds())) {
    if (clipsChildren()) {
      clip(canvas);
    }
    if (opacity_ < 1) {
      canvas.saveLayerAlphaf(nullptr, opacity_);
    }
    paintContents(canvas, appearance);
  }
  canvas.restoreToCount(saved);
}
void View::paintContents(SkCanvas& canvas, const Appearance& appearance) const {
  paint(canvas, appearance);
  for (const auto& child : children_) {
    child->paintTree(canvas, appearance);
  }
}
std::shared_ptr<const void> View::ghost() {
  std::shared_ptr<const void> held = ghost_.lock();
  if (!held) {
    held = std::make_shared<char>();
    ghost_ = held;
    invalidate();
  }
  return held;
}

void View::clip(SkCanvas& canvas) const { canvas.clipRect(localBounds()); }

SkPoint View::toLocal(SkPoint point) const {
  if (parent_) {
    point = parent_->toLocal(point);
  }
  point -= SkPoint::Make(bounds_.x(), bounds_.y()) + offset_;
  if (scale_ != 1 && scale_ > 0) {
    const SkPoint middle = {bounds_.width() / 2, bounds_.height() / 2};
    point = middle + (point - middle) * (1 / scale_);
  }
  return point;
}

SkPoint View::originInSurface() const {
  SkPoint origin = {0, 0};
  for (const View* view = this; view; view = view->parent_) {
    origin += SkPoint::Make(view->bounds_.x(), view->bounds_.y()) + view->offset_;
  }
  return origin;
}

Insets View::safeInsets() const {
  const ViewHost* target = host();
  return target ? target->safeInsets() : Insets{};
}

ViewHost* View::host() const {
  const View* root = this;
  while (root->parent_) {
    root = root->parent_;
  }
  return root->host_;
}

void View::setHost(ViewHost* host) { host_ = host; }

const Appearance& View::appearance() const {
  static const Appearance detached = Appearance::light();
  const ViewHost* target = host();
  return target ? target->appearance() : detached;
}

bool View::isFocused() const {
  const ViewHost* target = host();
  return target && target->focused() == this;
}

foundation::Source View::after(std::chrono::milliseconds delay, std::function<void()> callback) {
  ViewHost* target = host();
  return target ? target->after(delay, std::move(callback)) : foundation::Source();
}

void View::invalidate(const SkRect& local) {
  SkRect rect = local;
  for (View* view = this; view; view = view->parent_) {
    if (!view->visible_ || (view->clipsChildren() && !rect.intersect(view->localBounds()))) {
      return;
    }
    if (view->scale_ != 1) {
      const float x = view->bounds_.width() / 2;
      const float y = view->bounds_.height() / 2;
      const float s = view->scale_;
      rect = SkRect::MakeLTRB(x + (rect.left() - x) * s, y + (rect.top() - y) * s,
                              x + (rect.right() - x) * s, y + (rect.bottom() - y) * s);
    }
    rect.offset(view->bounds_.x() + view->offset_.x(), view->bounds_.y() + view->offset_.y());
    if (!view->parent_ && view->host_ && !rect.isEmpty()) {
      view->host_->damage(rect.roundOut());
    }
  }
}

void View::requestLayout() {
  if (ViewHost* target = host()) {
    target->requestLayout();
  }
}

void View::markAnimating() {
  for (View* view = parent_; view; view = view->parent_) {
    view->childAnimating_ = true;
  }
}

void View::animate() {
  animating_ = true;
  markAnimating();
  if (ViewHost* target = host()) {
    target->requestFrame();
  }
}

bool View::advanceTree(Time now) {
  if (animating_) {
    // Cleared first, so that onFrame may call animate() again.
    animating_ = false;
    if (onFrame(now)) {
      animating_ = true;
    }
  }
  bool more = animating_;
  if (childAnimating_) {
    childAnimating_ = false;
    // By index, because a child's frame may add views.
    for (std::size_t i = 0; i < children_.size(); ++i) {
      if (children_[i]->advanceTree(now)) {
        childAnimating_ = true;
      }
    }
    more = more || childAnimating_;
  }
  return more;
}

void View::collectSemantics(std::vector<SemanticNode>& nodes, SkPoint origin) const {
  if (!visible_) {
    return;
  }
  origin += SkPoint::Make(bounds_.x(), bounds_.y()) + offset_;
  Semantics own = semantics();
  if (own.role != Role::None) {
    own.enabled = own.enabled && enabled_;
    nodes.push_back({std::move(own),
                     SkRect::MakeXYWH(origin.x(), origin.y(), bounds_.width(), bounds_.height())});
  }
  for (const auto& child : children_) {
    child->collectSemantics(nodes, origin);
  }
}

}  // namespace veyrune::toolkit
