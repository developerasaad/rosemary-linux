// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Graphics/Compositor/Stage.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "Graphics/Compositor/Server.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRRect.h"
#include "include/core/SkSamplingOptions.h"

namespace veyrune::graphics {

namespace {

// The icon and name above a recents card.
constexpr float kChipSize = 32;
constexpr float kChipGap = 10;
constexpr float kChipSpace = 8;  // between the icon and the name
// The largest size of the icon in the launch splash.
constexpr float kSplashIcon = 72;

void drawIcon(SkCanvas& canvas, const sk_sp<SkImage>& icon, float centreX, float centreY,
              float side, float alpha) {
  if (!icon || side <= 0 || alpha <= 0) {
    return;
  }
  SkPaint paint;
  paint.setAlphaf(alpha);
  canvas.drawImageRect(icon, SkRect::MakeXYWH(centreX - side / 2, centreY - side / 2, side, side),
                       SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone), &paint);
}

}  // namespace

std::array<float, Stage::kValues> Stage::write(const Pose& pose) {
  return {pose.rect.left(), pose.rect.top(), pose.rect.right(), pose.rect.bottom(),
          pose.radius,      pose.alpha,      pose.splash,       pose.chip};
}

Pose Stage::read(const Item& item) {
  const auto at = [&item](Value value) { return item.values[value].value(); };
  return {.rect = SkRect::MakeLTRB(at(Left), at(Top), at(Right), at(Bottom)),
          .radius = at(Radius),
          .alpha = std::clamp(at(Alpha), 0.0F, 1.0F),
          .splash = std::clamp(at(Splash), 0.0F, 1.0F),
          .chip = std::clamp(at(Chip), 0.0F, 1.0F)};
}

Stage::Item& Stage::item(std::uint64_t id, const std::string& appId, const Pose& pose) {
  if (const auto found = items_.find(id); found != items_.end()) {
    return found->second;
  }
  Item made;
  made.appId = appId;
  const std::array<float, kValues> start = write(pose);
  for (std::size_t i = 0; i < kValues; ++i) {
    // Positions settle within half a pixel, the fractions within a hundredth.
    made.values[i] = foundation::Animator(start[i], i < Alpha ? 0.5F : 0.005F);
  }
  order_.push_back(id);
  return items_.emplace(id, std::move(made)).first->second;
}

void Stage::set(std::uint64_t id, const std::string& appId, const Pose& pose) {
  Item& target = item(id, appId, pose);
  // The splash is reused by the next launch.
  target.appId = appId;
  const std::array<float, kValues> values = write(pose);
  for (std::size_t i = 0; i < kValues; ++i) {
    target.values[i].set(values[i]);
  }
  target.done = nullptr;
  changed();
}

void Stage::animate(std::uint64_t id, const Pose& pose, const foundation::Curve& curve,
                    std::function<void()> done, std::optional<SkPoint> release) {
  const auto found = items_.find(id);
  if (found == items_.end()) {
    return;
  }
  const std::array<float, kValues> values = write(pose);
  for (std::size_t i = 0; i < kValues; ++i) {
    foundation::Animator& value = found->second.values[i];
    if (release && i <= Bottom) {
      value.release(values[i], i == Left || i == Right ? release->x() : release->y(), curve);
    } else if (value.target() != values[i]) {
      value.to(values[i], curve);
    }
  }
  found->second.done = std::move(done);
  if (layer_) {
    layer_->requestFrame();
  }
}

void Stage::fade(std::uint64_t id, const foundation::Curve& curve, std::function<void()> done) {
  const auto found = items_.find(id);
  if (found == items_.end()) {
    return;
  }
  found->second.values[Alpha].to(0, curve);
  found->second.done = std::move(done);
  if (layer_) {
    layer_->requestFrame();
  }
}

void Stage::freeze(std::uint64_t id, SkISize size) {
  const auto found = items_.find(id);
  if (found == items_.end() || found->second.frozen || size.isEmpty()) {
    return;
  }
  const SkISize pixels = {
      static_cast<int>(std::lround(static_cast<float>(size.width()) * scale_)),
      static_cast<int>(std::lround(static_cast<float>(size.height()) * scale_))};
  found->second.frozen = source_.snapshot(pixels, [&](SkCanvas& canvas) {
    source_.window(
        canvas, id,
        SkRect::MakeWH(static_cast<float>(pixels.width()), static_cast<float>(pixels.height())), 1);
  });
}

void Stage::forgetSnapshots() {
  for (auto& [id, each] : items_) {
    each.frozen.reset();
  }
  changed();
}

void Stage::adopt(std::uint64_t window) {
  const auto found = items_.find(kSplash);
  if (found == items_.end()) {
    return;
  }
  remove(window);
  auto node = items_.extract(kSplash);
  node.key() = window;
  node.mapped().done = nullptr;
  items_.insert(std::move(node));
  std::replace(order_.begin(), order_.end(), kSplash, window);
  changed();
}

void Stage::remove(std::uint64_t id) {
  if (items_.erase(id) > 0) {
    std::erase(order_, id);
    changed();
  }
}

void Stage::clear() {
  items_.clear();
  order_.clear();
  back_.reset();
  changed();
}

void Stage::raise(std::uint64_t id) {
  if (items_.contains(id)) {
    std::erase(order_, id);
    order_.push_back(id);
    changed();
  }
}

std::string Stage::application(std::uint64_t id) const {
  const auto found = items_.find(id);
  return found == items_.end() ? std::string() : found->second.appId;
}

std::optional<Pose> Stage::pose(std::uint64_t id) const {
  const auto found = items_.find(id);
  if (found == items_.end()) {
    return std::nullopt;
  }
  return read(found->second);
}

void Stage::setBack(std::optional<Back> back) {
  back_ = back;
  changed();
}

void Stage::repaint() { changed(); }

void Stage::changed() {
  if (!layer_) {
    return;
  }
  layer_->setVisible(!empty());
  if (!empty()) {
    layer_->damage(SkIRect::MakeSize(size_));
  }
}

void Stage::frame(std::chrono::steady_clock::time_point now) {
  bool running = false;
  std::vector<std::function<void()>> finished;
  for (auto& [id, target] : items_) {
    bool moving = false;
    for (foundation::Animator& value : target.values) {
      moving = value.advance(now) || moving;
    }
    if (moving) {
      running = true;
    } else if (target.done) {
      finished.push_back(std::exchange(target.done, nullptr));
    }
  }
  changed();
  if (running && layer_) {
    layer_->requestFrame();
  }
  // Last, as they may remove or retarget items.
  for (const std::function<void()>& done : finished) {
    done();
  }
}

void Stage::paintItem(SkCanvas& canvas, std::uint64_t id, const Item& shown) const {
  const Pose pose = read(shown);
  if (pose.rect.isEmpty() || pose.alpha <= 0) {
    return;
  }
  const sk_sp<SkImage> icon = source_.icon(shown.appId);
  SkRRect clip;
  clip.setRectXY(pose.rect, pose.radius, pose.radius);
  canvas.save();
  canvas.clipRRect(clip, true);
  if (shown.frozen) {
    SkPaint paint;
    paint.setAlphaf(pose.alpha);
    // Scaled to the width; the height is cropped, as for a live window.
    const float scale = pose.rect.width() / static_cast<float>(shown.frozen->width());
    canvas.drawImageRect(shown.frozen,
                         SkRect::MakeXYWH(pose.rect.left(), pose.rect.top(), pose.rect.width(),
                                          static_cast<float>(shown.frozen->height()) * scale),
                         SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone), &paint);
  } else if (id != kSplash && pose.splash < 1) {
    source_.window(canvas, id, pose.rect, pose.alpha);
  }
  if (pose.splash > 0) {
    const float shorter = std::min(pose.rect.width(), pose.rect.height());
    const float side = std::min(shorter, kSplashIcon);
    // The background comes in as the item grows past the icon, so that at the
    // size of an icon on home only the icon is there.
    const float grown = std::clamp((shorter - side) / side, 0.0F, 1.0F);
    SkPaint paint;
    paint.setColor(splashColor_);
    paint.setAlphaf(pose.alpha * pose.splash * grown);
    canvas.drawRect(pose.rect, paint);
    drawIcon(canvas, icon, pose.rect.centerX(), pose.rect.centerY(), side,
             pose.alpha * pose.splash);
  }
  canvas.restore();
  if (pose.chip > 0) {
    paintChip(canvas, shown.appId, icon, pose);
  }
}

void Stage::paintChip(SkCanvas& canvas, const std::string& appId, const sk_sp<SkImage>& icon,
                      const Pose& pose) const {
  const float alpha = pose.alpha * pose.chip;
  const float middle = pose.rect.top() - kChipGap - kChipSize / 2;
  const sk_sp<SkImage> label = source_.label(appId);
  if (!label) {
    drawIcon(canvas, icon, pose.rect.centerX(), middle, kChipSize, alpha);
    return;
  }
  const float width = static_cast<float>(label->width()) / scale_;
  const float height = static_cast<float>(label->height()) / scale_;
  const float left = pose.rect.centerX() - (kChipSize + kChipSpace + width) / 2;
  drawIcon(canvas, icon, left + kChipSize / 2, middle, kChipSize, alpha);
  SkPaint paint;
  paint.setAlphaf(alpha);
  canvas.drawImageRect(
      label, SkRect::MakeXYWH(left + kChipSize + kChipSpace, middle - height / 2, width, height),
      SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone), &paint);
}

void Stage::paint(SkCanvas& canvas) {
  for (const std::uint64_t id : order_) {
    const auto found = items_.find(id);
    if (found != items_.end()) {
      paintItem(canvas, id, found->second);
    }
  }
  if (back_ && back_->travel > 0) {
    // A dark half circle that grows out of the edge, with a chevron once armed.
    const float reach = std::min(back_->travel, 24.0F);
    const float x = back_->fromLeft ? reach - 24 : static_cast<float>(size_.width()) - reach + 24;
    SkPaint paint;
    paint.setAntiAlias(true);
    paint.setColor(back_->armed ? 0xE6303134 : 0x99303134);
    canvas.drawCircle(x, back_->y, 24, paint);
    paint.setColor(0xFFE9E6E0);
    paint.setStyle(SkPaint::kStroke_Style);
    paint.setStrokeWidth(2.5F);
    paint.setStrokeCap(SkPaint::kRound_Cap);
    paint.setAlphaf(back_->armed ? 1.0F : 0.5F);
    // A chevron pointing left, the direction of going back.
    canvas.drawLine(x + 3, back_->y - 7, x - 4, back_->y, paint);
    canvas.drawLine(x - 4, back_->y, x + 3, back_->y + 7, paint);
  }
}

}  // namespace veyrune::graphics
