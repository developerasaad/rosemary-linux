// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Scene.h"

#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <utility>

#include "include/core/SkCanvas.h"

namespace veyrune::toolkit {
namespace {

// The event in the coordinates of view.
TouchEvent local(const View& view, TouchEvent event) {
  event.position = view.toLocal(event.position);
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
  // Views built before had no appearance to make anything for.
  root_->announceAppearance();
}

Scene::~Scene() { root_->setHost(nullptr); }

void Scene::setAppearance(const Appearance& appearance) {
  appearance_ = appearance;
  root_->announceAppearance();
  requestLayout();
  damage(SkIRect::MakeSize(size_));
}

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

void Scene::paint(SkCanvas& canvas) {
  layout();
  root_->paintTree(canvas, appearance_);
}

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
    if (child.hits(at.position)) {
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
    taken(**it, event);
    return true;
  }
  return false;
}

void Scene::taken(View& taker, const TouchEvent& event) {
  for (View* view = taker.parent(); view; view = view->parent()) {
    view->intercept(local(*view, cancelled(event)));
  }
}

void Scene::down(const TouchEvent& event) {
  // A finger needs no mark to show where it is.
  if (std::exchange(focusByKeys_, false) && focus_) {
    focus_->invalidate();
  }
  std::erase_if(touches_, [&event](const Touch& entry) { return entry.id == event.id; });
  View* const target = dispatchDown(*root_, event);
  if (target && !intercept(event)) {
    if (const Touch* touch = find(event.id); touch && touch->captured) {
      taken(*target, event);
    }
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
        if (!std::exchange(after->captured, true)) {
          taken(*target, event);
        }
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
    // Asked for again, as by a tap: the input method hears it once more.
    sendTextInput();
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
  if (event.pressed && (event.keysym == XKB_KEY_Tab || event.keysym == XKB_KEY_ISO_Left_Tab)) {
    traverse(event.shift || event.keysym == XKB_KEY_ISO_Left_Tab);
  }
}

void Scene::traverse(bool backwards) {
  // The scope is the last view, and so the topmost, that keeps the focus.
  View* scope = root_.get();
  std::vector<View*> found;
  const auto visit = [](View& view, const auto& each, const auto& self) -> void {
    if (!view.visible() || !view.enabled()) {
      return;
    }
    each(view);
    for (const auto& child : view.children()) {
      self(*child, each, self);
    }
  };
  visit(*root_, [&scope](View& view) { scope = view.trapsFocus() ? &view : scope; }, visit);
  visit(
      *scope,
      [&found](View& view) {
        if (view.focusable()) {
          found.push_back(&view);
        }
      },
      visit);
  if (found.empty()) {
    return;
  }
  const auto at = std::find(found.begin(), found.end(), focus_);
  std::size_t next = backwards ? found.size() - 1 : 0;
  if (at != found.end()) {
    const auto index = static_cast<std::size_t>(at - found.begin());
    next = (index + (backwards ? found.size() - 1 : 1)) % found.size();
  }
  focusByKeys_ = true;
  focus(found[next]);
  found[next]->invalidate();
}

void Scene::context(SkPoint point) {
  View* found = root_.get();
  // The topmost child that takes the point, as far down as there is one.
  for (bool deeper = true; deeper;) {
    deeper = false;
    const auto& children = found->children();
    for (std::size_t i = children.size(); i-- > 0;) {
      View& child = *children[i];
      if (child.visible() && child.enabled() && child.hits(child.toLocal(point))) {
        found = &child;
        deeper = true;
        break;
      }
    }
  }
  for (View* view = found; view; view = view->parent()) {
    if (view->contextRequested(view->toLocal(point))) {
      return;
    }
  }
}

void Scene::copy(const std::string& text) {
  if (output_) {
    output_->copy(text);
  }
}

void Scene::paste(std::function<void(std::string)> done) {
  if (output_) {
    output_->paste(std::move(done));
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
}

void Scene::textInputChanged(View& view) {
  if (&view == focus_) {
    sendTextInput();
  }
}

void Scene::cancelTouches(const View& view) {
  std::vector<int> held;
  for (const Touch& entry : touches_) {
    for (const View* each = entry.target; each; each = each->parent()) {
      if (each == &view) {
        held.push_back(entry.id);
        break;
      }
    }
  }
  for (const int id : held) {
    touch({TouchPhase::Cancel, id, {0, 0}, {}});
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
}

void Scene::requestLayout() {
  layoutNeeded_ = true;
  requestFrame();
}

void Scene::requestFrame() {
  if (output_) {
    output_->requestFrame();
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

}  // namespace veyrune::toolkit
