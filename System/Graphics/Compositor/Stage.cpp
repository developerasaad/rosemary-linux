// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Graphics/Compositor/Stage.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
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
// As an item grows from the size of the icon towards the display, the icon gives
// way to the surface over this part of the way.
constexpr float kIconLeaves = 0.15F;
constexpr float kIconGone = 0.65F;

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
  return {pose.rect.left(), pose.rect.top(), pose.rect.right(), pose.rect.bottom(), pose.radius,
          pose.alpha,       pose.splash,     pose.chip,         pose.window,        pose.wait};
}

Pose Stage::read(const Item& item) {
  const auto at = [&item](Value value) { return item.values[value].value(); };
  return {.rect = SkRect::MakeLTRB(at(Left), at(Top), at(Right), at(Bottom)),
          .radius = at(Radius),
          .alpha = std::clamp(at(Alpha), 0.0F, 1.0F),
          .splash = std::clamp(at(Splash), 0.0F, 1.0F),
          .chip = std::clamp(at(Chip), 0.0F, 1.0F),
          .window = std::clamp(at(Window), 0.0F, 1.0F),
          .wait = std::clamp(at(Wait), 0.0F, 1.0F)};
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
  target.handover = 0;
  target.fading = false;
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
  found->second.handover = 0;
  found->second.fading = false;
  if (layer_) {
    layer_->requestFrame();
  }
}

void Stage::uncover(std::uint64_t id, const foundation::Curve& curve) {
  const auto found = items_.find(id);
  if (found == items_.end()) {
    return;
  }
  found->second.values[Splash].to(0, curve);
  found->second.values[Wait].to(0, curve);
  if (layer_) {
    layer_->requestFrame();
  }
}

void Stage::awaitWindow(std::uint64_t id, const foundation::Curve& curve) {
  const auto found = items_.find(id);
  if (found == items_.end()) {
    return;
  }
  found->second.values[Wait].to(1, curve);
  if (layer_) {
    layer_->requestFrame();
  }
}

float Stage::iconOpacity(float shorter, float display, float splash, float wait) {
  const float side = std::min(shorter, kSplashIcon);
  const float grown = std::clamp((shorter - side) / std::max(display - side, 1.0F), 0.0F, 1.0F);
  const float leaving = std::clamp((grown - kIconLeaves) / (kIconGone - kIconLeaves), 0.0F, 1.0F);
  // Smoothly in and out, so that the icon neither pops nor lingers.
  const float there = 1 - leaving * leaving * (3 - 2 * leaving);
  return splash * std::max(there, wait);
}

void Stage::fade(std::uint64_t id, const foundation::Curve& curve, std::function<void()> done) {
  const auto found = items_.find(id);
  if (found == items_.end()) {
    return;
  }
  found->second.values[Alpha].to(0, curve);
  found->second.done = std::move(done);
  found->second.fading = true;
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

void Stage::rename(std::uint64_t from, std::uint64_t to) {
  if (!items_.contains(from) || from == to) {
    return;
  }
  remove(to);
  auto node = items_.extract(from);
  node.key() = to;
  node.mapped().handover = 0;
  node.mapped().done = nullptr;
  items_.insert(std::move(node));
  std::replace(order_.begin(), order_.end(), from, to);
  changed();
}

void Stage::remove(std::uint64_t id) {
  const auto found = items_.find(id);
  if (found == items_.end()) {
    return;
  }
  link(found->second, {});
  items_.erase(found);
  std::erase(order_, id);
  changed();
}

void Stage::clear() {
  for (auto& [id, each] : items_) {
    link(each, {});
  }
  items_.clear();
  order_.clear();
  back_.reset();
  changed();
}

bool Stage::linked(const std::string& icon) const {
  return std::any_of(items_.begin(), items_.end(),
                     [&icon](const auto& each) { return each.second.icon == icon; });
}

std::uint32_t Stage::link(Item& item, const std::string& icon) {
  item.handover = 0;
  if (item.icon == icon) {
    return 0;
  }
  const std::string before = std::exchange(item.icon, {});
  std::uint32_t shown = 0;
  // Another item may still stand for the icon that this one leaves.
  if (!before.empty() && !linked(before)) {
    shown = source_.hideIcon(before, false);
  }
  if (!icon.empty()) {
    if (!linked(icon)) {
      source_.hideIcon(icon, true);
    }
    item.icon = icon;
  }
  return shown;
}

void Stage::linkIcon(std::uint64_t id, const std::string& icon) {
  if (const auto found = items_.find(id); found != items_.end()) {
    link(found->second, icon);
  }
}

std::string Stage::linkedIcon(std::uint64_t id) const {
  const auto found = items_.find(id);
  return found == items_.end() ? std::string() : found->second.icon;
}

bool Stage::handOver(std::uint64_t id) {
  const auto found = items_.find(id);
  if (found == items_.end()) {
    return false;
  }
  const std::uint32_t serial = link(found->second, {});
  if (serial == 0) {
    remove(id);
    return false;
  }
  found->second.handover = serial;
  found->second.done = nullptr;
  return true;
}

void Stage::handedOver(std::uint32_t serial) {
  std::vector<std::uint64_t> gone;
  for (const auto& [id, each] : items_) {
    if (each.handover != 0 && each.handover <= serial) {
      gone.push_back(id);
    }
  }
  for (const std::uint64_t id : gone) {
    remove(id);
  }
}

void Stage::announceIcons() {
  // A new interface draws every icon: nothing is left to wait for.
  handedOver(std::numeric_limits<std::uint32_t>::max());
  std::set<std::string> hidden;
  for (const auto& [id, each] : items_) {
    if (!each.icon.empty()) {
      hidden.insert(each.icon);
    }
  }
  for (const std::string& icon : hidden) {
    source_.hideIcon(icon, true);
  }
}

void Stage::redirect(const std::string& icon, const SkRect& from, const SkRect& to,
                     const foundation::Curve& curve) {
  const std::array<float, 4> before = {from.left(), from.top(), from.right(), from.bottom()};
  const std::array<float, 4> after = {to.left(), to.top(), to.right(), to.bottom()};
  for (auto& [id, each] : items_) {
    if (each.icon != icon || !std::equal(before.begin(), before.end(), each.values.begin(),
                                         [](float wanted, const foundation::Animator& value) {
                                           return value.target() == wanted;
                                         })) {
      continue;
    }
    for (std::size_t i = 0; i < after.size(); ++i) {
      each.values[i].to(after[i], curve);
    }
    if (layer_) {
      layer_->requestFrame();
    }
  }
}

std::vector<std::uint64_t> Stage::ids() const {
  std::vector<std::uint64_t> found;
  for (const std::uint64_t id : order_) {
    const auto item = items_.find(id);
    if (item != items_.end() && item->second.handover == 0 && !item->second.fading) {
      found.push_back(id);
    }
  }
  return found;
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
  ++generation_;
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
  const float radius = size_.width() > 0
                           ? pose.radius * pose.rect.width() / static_cast<float>(size_.width())
                           : pose.radius;
  SkRRect clip;
  clip.setRectXY(pose.rect, radius, radius);
  // The window has gone before the item is down to an icon.
  const float content = pose.alpha * std::clamp((pose.window - 0.15F) / 0.85F, 0.0F, 1.0F);
  const float shorter = std::min(pose.rect.width(), pose.rect.height());
  const float side = std::min(shorter, kSplashIcon);
  canvas.save();
  canvas.clipRRect(clip, true);
  if (content <= 0) {
    // Nothing of the window is left.
  } else if (shown.frozen) {
    SkPaint paint;
    paint.setAlphaf(content);
    // Scaled to the width; the height is cropped, as for a live window.
    const float scale = pose.rect.width() / static_cast<float>(shown.frozen->width());
    canvas.drawImageRect(shown.frozen,
                         SkRect::MakeXYWH(pose.rect.left(), pose.rect.top(), pose.rect.width(),
                                          static_cast<float>(shown.frozen->height()) * scale),
                         SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone), &paint);
  } else if (id != kSplash && pose.splash < 1) {
    source_.window(canvas, id, pose.rect, content);
  }
  if (pose.splash > 0) {
    // The background comes in as the item grows past the icon, so that at the
    // size of an icon on home only the icon is there.
    const float grown = std::clamp((shorter - side) / side, 0.0F, 1.0F);
    SkPaint paint;
    paint.setColor(splashColor_);
    paint.setAlphaf(pose.alpha * pose.splash * grown);
    canvas.drawRect(pose.rect, paint);
  }
  canvas.restore();
  // Outside the clip: at the size of its tile the icon is drawn as home draws it,
  // with its own shape.
  if (const float strength =
          iconOpacity(shorter, static_cast<float>(size_.width()), pose.splash, pose.wait);
      strength > 0) {
    drawIcon(canvas, icon, pose.rect.centerX(), pose.rect.centerY(), side, pose.alpha * strength);
  }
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
