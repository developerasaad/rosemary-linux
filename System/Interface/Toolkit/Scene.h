// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Foundation/MainLoop.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::toolkit {

// Where a scene sends its requests: the layer that shows it, or a test.
class SceneOutput {
 public:
  virtual ~SceneOutput() = default;
  virtual void damage(const SkIRect&) {}
  virtual void requestFrame() {}
  virtual void setTextInput(const std::optional<TextInputState>&) {}
  // The clipboard of the seat, as text.
  virtual void copy(const std::string&) {}
  virtual void paste(std::function<void(std::string)>) {}
  // Starts a drag from this surface with that touch.
  virtual void startDrag(int, DragContent content) {
    if (content.ended) {
      content.ended();
    }
  }
  // What the view under a drag would do changed while it stayed still.
  virtual void dragAnswerChanged(DragAction) {}
};

// A view tree shown on a surface: it routes touches, keys and input method
// changes, keeps the focus and runs animations from the surface's frames.
class Scene final : private ViewHost {
 public:
  Scene(foundation::MainLoop& loop, const Appearance& appearance, std::unique_ptr<View> root);
  ~Scene() override;

  View& root() { return *root_; }
  const Appearance& appearance() const override { return appearance_; }
  void setAppearance(const Appearance& appearance);
  View* focused() const override { return focus_; }
  void focus(View* view) override;
  bool focusVisible() const override { return focusByKeys_; }
  void setOutput(SceneOutput* output) { output_ = output; }
  // Lays out what asked to be laid out anew, as frames and painting do; for a
  // change to be made ready before it is shown.
  void layout();

  // What the surface calls.
  void resize(SkISize size);
  void frame(Time now);
  void paint(SkCanvas& canvas);
  void touch(const TouchEvent& event);
  void key(const KeyEvent& event);
  void textInput(const TextInputEvent& event);
  // A right click or the like at a point: the deepest view there that has
  // more to offer gets it.
  void context(SkPoint point);
  // A wheel or touchpad scroll at a point.
  void scroll(SkPoint point, float dx, float dy);
  // A drag over the surface: what would be done with it at this point.
  DragAction dragMoved(SkPoint point, const Drag& drag);
  // The drag left the surface, or was cancelled.
  void dragEnded();
  // Dropped at this point; false when nothing there takes it.
  bool drop(SkPoint point, const Drag& drag);
  // What of the surface the system covers, now and as it changes.
  void setSafeInsets(const Insets& insets);
  Insets safeInsets() const override { return insets_; }

  std::vector<SemanticNode> semantics() const;

 private:
  struct Touch {
    int id = 0;
    View* target = nullptr;
    bool captured = false;
  };

  void damage(const SkIRect& rect) override;
  void requestLayout() override;
  void requestFrame() override;
  void textInputChanged(View& view) override;
  void copy(const std::string& text) override;
  void paste(std::function<void(std::string)> done) override;
  void forget(View& view) override;
  void cancelTouches(const View& view) override;
  void claimTouches(View& view) override;
  void startDrag(View& view, int touch, DragContent content) override;
  foundation::Source after(std::chrono::milliseconds delay,
                           std::function<void()> callback) override;

  void sendTextInput();
  Touch* find(int id);
  // The views under a point, the root first.
  std::vector<View*> pathTo(SkPoint point) const;
  // Asks the views under the drag again.
  DragAction route();
  // Moves the focus to the next view that takes it, or the one before.
  void traverse(bool backwards);
  void down(const TouchEvent& event);
  // The deepest view under the point that handles the touch.
  View* dispatchDown(View& view, const TouchEvent& event);
  // Offers the touch to the ancestors of its target, outermost first; true when
  // one of them took it over.
  bool intercept(const TouchEvent& event);
  // Tells those above the view that now holds the touch for itself that it is
  // no longer theirs to watch, so that they stop waiting for it.
  void taken(View& taker, const TouchEvent& event);

  foundation::MainLoop& loop_;
  Appearance appearance_;
  std::unique_ptr<View> root_;
  SceneOutput* output_ = nullptr;
  std::vector<Touch> touches_;
  View* focus_ = nullptr;
  bool focusByKeys_ = false;
  SkISize size_ = SkISize::MakeEmpty();
  bool layoutNeeded_ = true;
  Insets insets_;
  std::optional<Drag> drag_;
  SkPoint dragPoint_ = {0, 0};
  std::vector<View*> dragPath_;  // the views under the drag
  View* dragTarget_ = nullptr;   // that would take it
  DragAction dragAnswer_ = DragAction::None;
};

}  // namespace veyrune::toolkit
