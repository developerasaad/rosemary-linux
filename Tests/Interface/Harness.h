// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// A scene without a surface: what it asks for is recorded, and touches and
// frames are played into it.
#pragma once

#include <gtest/gtest.h>

#include <chrono>
#include <memory>
#include <optional>
#include <vector>

#include "Foundation/MainLoop.h"
#include "Interface/Toolkit/Scene.h"
#include "include/core/SkRegion.h"

namespace veyrune::toolkit {

class Recorder : public SceneOutput {
 public:
  void damage(const SkIRect& rect) override { damaged.op(rect, SkRegion::kUnion_Op); }
  void requestFrame() override { ++frames; }
  void setTextInput(const std::optional<TextInputState>& state) override { textInput = state; }
  void startDrag(int touch, DragContent content) override {
    dragTouch = touch;
    dragged = std::move(content);
  }
  std::optional<int> dragTouch;
  DragContent dragged;

  SkRegion damaged;
  int frames = 0;
  std::optional<TextInputState> textInput;
};

class SceneTest : public testing::Test {
 protected:
  static constexpr int kWidth = 393;
  static constexpr int kHeight = 873;

  template <typename T>
  T& show(std::unique_ptr<T> root, SkISize size = {kWidth, kHeight}) {
    T& view = *root;
    scene = std::make_unique<Scene>(loop, Appearance::light(), std::move(root));
    scene->setOutput(&output);
    scene->resize(size);
    output.damaged.setEmpty();
    return view;
  }

  void touch(TouchPhase phase, float x, float y, int id = 0) {
    scene->touch({phase, id, {x, y}, clock});
  }

  void tap(float x, float y) {
    touch(TouchPhase::Down, x, y);
    clock += std::chrono::milliseconds(50);
    touch(TouchPhase::Up, x, y);
  }

  void tap(const View& view) {
    const SkPoint origin = view.originInSurface();
    tap(origin.x() + view.size().width() / 2, origin.y() + view.size().height() / 2);
  }

  // A finger that moves evenly from one point to another and is lifted.
  void swipe(SkPoint from, SkPoint to, int milliseconds = 120) {
    constexpr int kSteps = 6;
    touch(TouchPhase::Down, from.x(), from.y());
    for (int i = 1; i <= kSteps; ++i) {
      clock += std::chrono::milliseconds(milliseconds / kSteps);
      const float part = static_cast<float>(i) / kSteps;
      touch(TouchPhase::Motion, from.x() + (to.x() - from.x()) * part,
            from.y() + (to.y() - from.y()) * part);
    }
    touch(TouchPhase::Up, to.x(), to.y());
  }

  // Frames at 60 Hz, enough for any animation to end.
  void settle(int count = 120) {
    for (int i = 0; i < count; ++i) {
      frameTime += std::chrono::microseconds(16667);
      scene->frame(frameTime);
    }
  }

  // Runs timers and posted work for a while.
  void runFor(std::chrono::milliseconds duration) {
    bool done = false;
    const auto timer = loop.after(duration, [&done] { done = true; });
    while (!done) {
      g_main_context_iteration(loop.context(), TRUE);
    }
  }

  foundation::MainLoop loop;
  Recorder output;
  std::unique_ptr<Scene> scene;
  std::chrono::milliseconds clock{1000};
  Time frameTime{std::chrono::seconds(1)};
};

}  // namespace veyrune::toolkit
