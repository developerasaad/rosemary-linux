// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Shell/Switcher.h"

#include <algorithm>
#include <memory>

#include "Interface/Layouts.h"
#include "Interface/Shapes.h"
#include "include/core/SkCanvas.h"

namespace veyrune::shell {
namespace {

constexpr float kSpacing = 16;
constexpr float kPadding = 24;

}  // namespace

void TaskCard::setTitle(std::string title) {
  if (title != title_) {
    title_ = std::move(title);
    invalidate();
  }
}

void TaskCard::setIcon(sk_sp<SkImage> icon) {
  icon_ = std::move(icon);
  invalidate();
}

void TaskCard::paint(SkCanvas& canvas, const ui::Appearance& appearance) const {
  const ui::Metrics& metrics = appearance.metrics;
  const SkRect bounds = localBounds();
  const int saved = canvas.save();
  const float scale = 1 - (1 - appearance.motion.pressedScale) * pressDepth();
  canvas.translate(bounds.centerX(), bounds.centerY());
  canvas.scale(scale, scale);
  canvas.translate(-bounds.centerX(), -bounds.centerY());
  ui::fillRect(canvas, bounds, metrics.radiusLarge, appearance.color(ui::ColorRole::SurfaceRaised));
  const float middle = bounds.centerY() - metrics.grid * 2;
  ui::drawImage(canvas, icon_,
                SkRect::MakeXYWH(bounds.centerX() - kIconSize / 2, middle - kIconSize / 2,
                                 kIconSize, kIconSize));
  ui::TextStyle style =
      ui::textStyle(appearance, ui::TextRole::Headline, ui::ColorRole::TextPrimary);
  style.alignment = ui::TextAlignment::Center;
  style.maxLines = 2;
  block_.set(title_, style);
  const float top = middle + kIconSize / 2 + metrics.grid;
  block_.paint(canvas, SkRect::MakeLTRB(metrics.grid * 2, top, bounds.width() - metrics.grid * 2,
                                        top + metrics.grid * 7));
  canvas.restoreToCount(saved);
}

Switcher::Switcher() : ui::Panel(ui::ColorRole::Scrim) {
  scroll_ = &emplace<ui::ScrollView>(ui::Axis::Horizontal);
  scroll_->setAlign(ui::Align::Stretch, ui::Align::Center);
  scroll_->setPreferredSize({0, TaskCard::kHeight});
  row_ = &scroll_->setContent(std::make_unique<ui::Linear>(ui::Axis::Horizontal, kSpacing,
                                                           ui::Insets::symmetric(kPadding, 0)));
  empty_ = &emplace<ui::Label>("No open applications", ui::TextRole::Headline,
                               ui::ColorRole::TextPrimary);
  empty_->setAlignment(ui::TextAlignment::Center);
  empty_->setAlign(ui::Align::Stretch, ui::Align::Center);
  setOnTap([this] {
    if (leave_) {
      leave_();
    }
  });
}

void Switcher::setTasks(std::vector<Task> tasks) {
  const bool same = std::equal(tasks.begin(), tasks.end(), tasks_.begin(), tasks_.end(),
                               [](const Task& a, const Task& b) { return a.id == b.id; });
  tasks_ = std::move(tasks);
  empty_->setVisible(tasks_.empty());
  if (!same) {
    rebuild();
    return;
  }
  for (const Task& task : tasks_) {
    if (TaskCard* found = card(task.id)) {
      found->setTitle(task.title);
    }
  }
}

void Switcher::setIcon(std::uint64_t id, sk_sp<SkImage> icon) {
  if (TaskCard* found = card(id)) {
    found->setIcon(icon);
  }
  icons_[id] = std::move(icon);
}

void Switcher::clear() {
  tasks_.clear();
  cards_.clear();
  row_->clearChildren();
  empty_->setVisible(true);
  scroll_->scrollTo(0, false);
}

TaskCard* Switcher::card(std::uint64_t id) const {
  const auto found = cards_.find(id);
  return found == cards_.end() ? nullptr : found->second;
}

void Switcher::rebuild() {
  cards_.clear();
  row_->clearChildren();
  for (const Task& task : tasks_) {
    auto& swipe = row_->emplace<ui::Swipeable>(ui::Axis::Vertical, -1);
    TaskCard& added = swipe.setContent(std::make_unique<TaskCard>());
    added.setTitle(task.title);
    if (const auto icon = icons_.find(task.id); icon != icons_.end()) {
      added.setIcon(icon->second);
    }
    added.setOnClick([this, id = task.id] {
      if (select_) {
        select_(id);
      }
    });
    swipe.setOnDismiss([this, id = task.id] {
      if (close_) {
        close_(id);
      }
    });
    cards_[task.id] = &added;
  }
}

}  // namespace veyrune::shell
