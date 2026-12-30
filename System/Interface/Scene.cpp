// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Scene.h"

#include <algorithm>
#include <utility>

#include "include/core/SkCanvas.h"

namespace veyrune::ui {
namespace {

// The event in the coordinates of view.
TouchEvent local(const View& view, TouchEvent event) {
  event.position -= view.originInSurface();
  return event;
}

TouchEvent cancelled(TouchEvent event) {
  event.phase = TouchPhase::Cancel;
  return event;
}

}  // namespace

Scene::Scene(foundation::MainLoop& loop, const Appearance& appearance, std::unique_ptr<View> root)
    : loop_(loop), appearance_(appearance), root_(std::move(root)) {
  root_->setHost(this);
}

Scene::~Scene() { root_->setHost(nullptr); }

void Scene::setAppearance(const Appearance& appearance) {
  appearance_ = appearance;
  requestLayout();
  damage(SkIRect::MakeSize(size_));
}

void Scene::add(graphics::Surface& surface) {
  if (std::find(surfaces_.begin(), surfaces_.end(), &surface) == surfaces_.end()) {
    surfaces_.push_back(&surface);
    surface.setTextInput(focus_ ? focus_->textInput() : std::nullopt);
  }
}

void Scene::onResize(graphics::Surface& surface) {
  add(surface);
  resize(surface.size());
}

void Scene::onFrame(graphics::Surface& surface, Time now) {
  add(surface);
  frame(now);
}

void Scene::onPaint(graphics::Surface&, SkCanvas& canvas) { paint(canvas); }

void Scene::onTouch(graphics::Surface&, const TouchEvent& event) { touch(event); }

void Scene::onKey(graphics::Surface&, const KeyEvent& event) { key(event); }

void Scene::onTextInput(graphics::Surface&, const TextInputEvent& event) { textInput(event); }

void Scene::onClosed(graphics::Surface& surface) { onDestroy(surface); }

void Scene::onDestroy(graphics::Surface& surface) { std::erase(surfaces_, &surface); }

void Scene::resize(SkISize size) {
  size_ = size;
  layoutNeeded_ = true;
  layout();
}

void Scene::layout() {
  if (!layoutNeeded_ || size_.isEmpty()) {
    return;
  }
  layoutNeeded_ = false;
  const auto width = static_cast<float>(size_.width());
  const auto height = static_cast<float>(size_.height());
  root_->measure({width, height}, appearance_);
  root_->arrange(SkRect::MakeWH(width, height), appearance_);
  // The cursor of a focused text field may have moved.
  sendTextInput();
}

void Scene::frame(Time now) {
  layout();
  if (root_->advanceTree(now)) {
    requestFrame();
  }
  layout();
}

void Scene::paint(SkCanvas& canvas) const { root_->paintTree(canvas, appearance_); }

Scene::Touch* Scene::find(int id) {
  const auto found = std::find_if(touches_.begin(), touches_.end(),
                                  [id](const Touch& entry) { return entry.id == id; });
  return found == touches_.end() ? nullptr : &*found;
}

View* Scene::dispatchDown(View& view, const TouchEvent& event) {
  if (!view.visible() || !view.enabled()) {
    return nullptr;
  }
  const auto& children = view.children();
  // By index from the top, because a handler may change the tree.
  for (std::size_t i = children.size(); i-- > 0;) {
    if (i >= children.size()) {
      continue;
    }
    View& child = *children[i];
    const TouchEvent at = local(child, event);
    if (child.localBounds().contains(at.position.x(), at.position.y())) {
      if (View* target = dispatchDown(child, event)) {
        return target;
      }
    }
  }
  // Recorded before the call, so that forget() drops it if the view removes
  // itself.
  touches_.push_back({event.id, &view, false});
  const EventResult result = view.handle(local(view, event));
  Touch* const touch = find(event.id);
  if (result == EventResult::Ignored) {
    std::erase_if(touches_, [&event](const Touch& entry) { return entry.id == event.id; });
    return nullptr;
  }
  if (touch) {
    touch->captured = result == EventResult::Captured;
  }
  return &view;
}

bool Scene::intercept(const TouchEvent& event) {
  const Touch* current = find(event.id);
  if (!current || current->captured) {
    return false;
  }
  View* const target = current->target;
  std::vector<View*> ancestors;
  for (View* view = target->parent(); view; view = view->parent()) {
    ancestors.push_back(view);
  }
  for (auto it = ancestors.rbegin(); it != ancestors.rend(); ++it) {
    if (!(*it)->intercept(local(**it, event))) {
      continue;
    }
    if (Touch* touch = find(event.id)) {
      touch->target = *it;
      touch->captured = true;
      target->handle(local(*target, cancelled(event)));
    }
    return true;
  }
  return false;
}

void Scene::down(const TouchEvent& event) {
  std::erase_if(touches_, [&event](const Touch& entry) { return entry.id == event.id; });
  View* const target = dispatchDown(*root_, event);
  if (target) {
    intercept(event);
  }
}

void Scene::touch(const TouchEvent& event) {
  if (event.phase == TouchPhase::Down) {
    down(event);
    return;
  }
  Touch* current = find(event.id);
  if (!current) {
    return;
  }
  View* const target = current->target;
  if (event.phase == TouchPhase::Motion) {
    const EventResult result = target->handle(local(*target, event));
    // The handler may have removed views, so the touch is looked up again.
    if (Touch* after = find(event.id); after && after->target == target) {
      if (result == EventResult::Captured) {
        after->captured = true;
      } else {
        intercept(event);
      }
    }
    return;
  }
  // Lifted or cancelled: ancestors that watched the touch drop it.
  std::vector<View*> ancestors;
  for (View* view = target->parent(); view; view = view->parent()) {
    ancestors.push_back(view);
  }
  if (!current->captured) {
    for (View* view : ancestors) {
      view->intercept(local(*view, event));
    }
  }
  std::erase_if(touches_, [&event](const Touch& entry) { return entry.id == event.id; });
  // Last, because a click may destroy the tree around its target.
  target->handle(local(*target, event));
}

void Scene::focus(View* view) {
  if (view == focus_) {
    return;
  }
  View* const previous = std::exchange(focus_, view);
  if (previous) {
    previous->focusChanged();
  }
  if (view) {
    view->focusChanged();
  }
  sendTextInput();
}

void Scene::key(const KeyEvent& event) {
  for (View* view = focus_ ? focus_ : root_.get(); view; view = view->parent()) {
    if (view->handleKey(event)) {
      return;
    }
  }
}

void Scene::textInput(const TextInputEvent& event) {
  if (focus_) {
    focus_->handleTextInput(event);
  }
}

void Scene::sendTextInput() {
  const std::optional<TextInputState> state = focus_ ? focus_->textInput() : std::nullopt;
  if (output_) {
    output_->setTextInput(state);
  }
  for (graphics::Surface* surface : surfaces_) {
    surface->setTextInput(state);
  }
}

void Scene::textInputChanged(View& view) {
  if (&view == focus_) {
    sendTextInput();
  }
}

void Scene::forget(View& view) {
  std::erase_if(touches_, [&view](const Touch& entry) { return entry.target == &view; });
  if (focus_ == &view) {
    focus_ = nullptr;
    sendTextInput();
  }
}

void Scene::damage(const SkIRect& rect) {
  if (output_) {
    output_->damage(rect);
  }
  for (graphics::Surface* surface : surfaces_) {
    surface->invalidate(rect);
  }
}

void Scene::requestLayout() {
  layoutNeeded_ = true;
  requestFrame();
}

void Scene::requestFrame() {
  if (output_) {
    output_->requestFrame();
  }
  for (graphics::Surface* surface : surfaces_) {
    surface->requestFrame();
  }
}

foundation::Source Scene::after(std::chrono::milliseconds delay, std::function<void()> callback) {
  return loop_.after(delay, std::move(callback));
}

std::vector<SemanticNode> Scene::semantics() const {
  std::vector<SemanticNode> nodes;
  root_->collectSemantics(nodes, {0, 0});
  return nodes;
}

}  // namespace veyrune::ui
