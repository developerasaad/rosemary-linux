// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The windows as transitions and recents show them: scaled, cropped and with
// rounded corners, which the scene graph cannot do. While the stage holds a
// window, the window's own scene tree is hidden. Each item travels from its
// current pose to its next one, keeping its velocity, so that a transition can be
// interrupted or reversed at any frame. Internal to the compositor.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "Foundation/Animator.h"
#include "Graphics/Compositor/Compositor.h"
#include "Graphics/Content.h"
#include "include/core/SkImage.h"
#include "include/core/SkRect.h"
#include "include/core/SkRefCnt.h"

namespace veyrune::graphics {

class SceneLayer;

// Where and how an item is drawn, in logical output coordinates.
struct Pose {
  SkRect rect = SkRect::MakeEmpty();
  float radius = 0;
  float alpha = 1;
  float splash = 0;  // how much of the launch splash covers the window
  float chip = 0;    // the icon above a recents card
};

class Stage final : public Content {
 public:
  // The item of a launch that has no window yet.
  static constexpr std::uint64_t kSplash = ~std::uint64_t{0};

  struct Source {
    // Draws a window into rect, cropping its height to it.
    std::function<void(SkCanvas&, std::uint64_t window, const SkRect& rect, float alpha)> window;
    // The icon of the application of an item, or null.
    std::function<sk_sp<SkImage>(const std::string& appId)> icon;
    // Its name, at the output's scale, or null.
    std::function<sk_sp<SkImage>(const std::string& appId)> label;
    // Draws into an image of this size that lives on the graphics device.
    std::function<sk_sp<SkImage>(SkISize, const std::function<void(SkCanvas&)>&)> snapshot;
  };

  explicit Stage(Source source) : source_(std::move(source)) {}

  void attach(SceneLayer& layer) { layer_ = &layer; }
  void setSplashColor(std::uint32_t argb) { splashColor_ = argb; }
  void setOutputScale(float scale) { scale_ = scale; }

  // Places an item at once, creating it on top of the others if it is new.
  void set(std::uint64_t id, const std::string& appId, const Pose& pose);
  // Sends an item towards a pose; done is called once it has arrived, unless the
  // item is sent elsewhere or removed first. What already heads there keeps its
  // course. release is the velocity of a finger that let go of the item, in
  // logical pixels a second.
  void animate(std::uint64_t id, const Pose& pose, const foundation::Curve& curve,
               std::function<void()> done = {}, std::optional<SkPoint> release = std::nullopt);
  // Fades an item out where it is heading, and then calls done.
  void fade(std::uint64_t id, const foundation::Curve& curve, std::function<void()> done);
  // Keeps drawing the window's present contents once the window has gone.
  void freeze(std::uint64_t id, SkISize size);
  // Their pixels were on a GPU that was reset.
  void forgetSnapshots();
  // Makes the splash item that of its window, at the same pose.
  void adopt(std::uint64_t window);
  void remove(std::uint64_t id);
  void clear();
  void raise(std::uint64_t id);
  bool has(std::uint64_t id) const { return items_.contains(id); }
  // The application of an item, empty for none.
  std::string application(std::uint64_t id) const;
  std::optional<Pose> pose(std::uint64_t id) const;
  bool empty() const { return items_.empty() && !back_; }
  std::vector<std::uint64_t> ids() const { return order_; }
  // The arrow of the back gesture at a side edge; nullopt to remove it.
  struct Back {
    bool fromLeft = true;
    float y = 0;
    float travel = 0;
    bool armed = false;
  };
  void setBack(std::optional<Back> back);
  // Damages the whole layer, as when a window in an item committed.
  void repaint();

  void resize(SkISize size) override { size_ = size; }
  void frame(std::chrono::steady_clock::time_point now) override;
  void paint(SkCanvas& canvas) override;

 private:
  enum Value { Left, Top, Right, Bottom, Radius, Alpha, Splash, Chip, kValues };
  struct Item {
    std::string appId;
    std::array<foundation::Animator, kValues> values;
    std::function<void()> done;
    sk_sp<SkImage> frozen;
  };
  static Pose read(const Item& item);
  static std::array<float, kValues> write(const Pose& pose);
  Item& item(std::uint64_t id, const std::string& appId, const Pose& pose);
  void paintItem(SkCanvas& canvas, std::uint64_t id, const Item& item) const;
  void paintChip(SkCanvas& canvas, const std::string& appId, const sk_sp<SkImage>& icon,
                 const Pose& pose) const;
  void changed();

  Source source_;
  SceneLayer* layer_ = nullptr;
  SkISize size_ = SkISize::MakeEmpty();
  float scale_ = 1;
  std::uint32_t splashColor_ = 0xFF202124;
  std::map<std::uint64_t, Item> items_;
  std::vector<std::uint64_t> order_;  // bottom first
  std::optional<Back> back_;
};

}  // namespace veyrune::graphics
