// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <utility>

#include "Foundation/MainLoop.h"
#include "Graphics/Compositor/Compositor.h"
#include "Interface/Toolkit/Scene.h"

namespace veyrune::toolkit {

// A view tree in a compositor layer of its own.
class LayerHost final : private SceneOutput {
 public:
  // textChanged is called as the focused view starts or stops taking text.
  LayerHost(foundation::MainLoop& loop, graphics::Compositor& compositor, graphics::Band band,
            const Appearance& appearance, std::unique_ptr<View> root,
            std::function<void()> textChanged = {})
      : scene_(loop, appearance, std::move(root)),
        layer_(compositor.createLayer(band, scene_)),
        textChanged_(std::move(textChanged)) {
    scene_.setOutput(this);
  }
  ~LayerHost() override { scene_.setOutput(nullptr); }

  LayerHost(const LayerHost&) = delete;
  LayerHost& operator=(const LayerHost&) = delete;

  Scene& scene() { return scene_; }
  graphics::Layer& layer() { return *layer_; }
  bool wantsText() const { return text_; }

 private:
  void damage(const SkIRect& rect) override { layer_->damage(rect); }
  void requestFrame() override { layer_->requestFrame(); }
  void setTextInput(const std::optional<TextInputState>& state) override {
    if (state.has_value() != text_) {
      text_ = state.has_value();
      if (textChanged_) {
        textChanged_();
      }
    }
  }

  Scene scene_;
  std::unique_ptr<graphics::Layer> layer_;
  std::function<void()> textChanged_;
  bool text_ = false;
};

}  // namespace veyrune::toolkit
