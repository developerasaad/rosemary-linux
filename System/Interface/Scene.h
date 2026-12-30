// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <memory>
#include <optional>
#include <vector>

#include "Foundation/MainLoop.h"
#include "Graphics/Surface.h"
#include "Interface/View.h"

namespace veyrune::ui {

// Where a scene that has no surface sends its requests, for offscreen use.
class SceneOutput {
 public:
  virtual ~SceneOutput() = default;
  virtual void damage(const SkIRect&) {}
  virtual void requestFrame() {}
  virtual void setTextInput(const std::optional<TextInputState>&) {}
};

// A view tree shown on a surface: it is the surface's delegate, routes touches,
// keys and input method changes, keeps the focus and runs animations from the
// surface's frames. It must outlive its surfaces.
class Scene final : public graphics::SurfaceDelegate, private ViewHost {
 public:
  Scene(foundation::MainLoop& loop, const Appearance& appearance, std::unique_ptr<View> root);
  ~Scene() override;

  View& root() { return *root_; }
  const Appearance& appearance() const override { return appearance_; }
  void setAppearance(const Appearance& appearance);
  View* focused() const override { return focus_; }
  void focus(View* view) override;
  void setOutput(SceneOutput* output) { output_ = output; }

  // What the surface calls, usable without one.
  void resize(SkISize size);
  void frame(Time now);
  void paint(SkCanvas& canvas) const;
  void touch(const TouchEvent& event);
  void key(const KeyEvent& event);
  void textInput(const TextInputEvent& event);

  std::vector<SemanticNode> semantics() const;

  void onResize(graphics::Surface& surface) override;
  void onFrame(graphics::Surface& surface, Time now) override;
  void onPaint(graphics::Surface& surface, SkCanvas& canvas) override;
  void onTouch(graphics::Surface& surface, const TouchEvent& event) override;
  void onKey(graphics::Surface& surface, const KeyEvent& event) override;
  void onTextInput(graphics::Surface& surface, const TextInputEvent& event) override;
  void onClosed(graphics::Surface& surface) override;
  void onDestroy(graphics::Surface& surface) override;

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
  void forget(View& view) override;
  foundation::Source after(std::chrono::milliseconds delay,
                           std::function<void()> callback) override;

  void layout();
  void sendTextInput();
  void add(graphics::Surface& surface);
  Touch* find(int id);
  void down(const TouchEvent& event);
  // The deepest view under the point that handles the touch.
  View* dispatchDown(View& view, const TouchEvent& event);
  // Offers the touch to the ancestors of its target, outermost first; true when
  // one of them took it over.
  bool intercept(const TouchEvent& event);

  foundation::MainLoop& loop_;
  Appearance appearance_;
  std::unique_ptr<View> root_;
  std::vector<graphics::Surface*> surfaces_;
  SceneOutput* output_ = nullptr;
  std::vector<Touch> touches_;
  View* focus_ = nullptr;
  SkISize size_ = SkISize::MakeEmpty();
  bool layoutNeeded_ = true;
};

}  // namespace veyrune::ui
