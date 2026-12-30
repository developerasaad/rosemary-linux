// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "Interface/Controls.h"
#include "Interface/Scrolling.h"
#include "Interface/Text.h"

namespace veyrune::shell {

// An open window: its application's icon above its title.
class TaskCard final : public ui::Pressable {
 public:
  static constexpr float kWidth = 220;
  static constexpr float kHeight = 320;
  static constexpr float kIconSize = 64;

  void setTitle(std::string title);
  void setIcon(sk_sp<SkImage> icon);

  void paint(SkCanvas& canvas, const ui::Appearance& appearance) const override;
  ui::Semantics semantics() const override { return {.role = ui::Role::Button, .label = title_}; }

 protected:
  SkSize onMeasure(const ui::Constraints&, const ui::Appearance&) override {
    return {kWidth, kHeight};
  }

 private:
  std::string title_;
  sk_sp<SkImage> icon_;
  mutable ui::TextBlock block_;
};

struct Task {
  std::uint64_t id = 0;
  std::string title = {};
  bool operator==(const Task&) const = default;
};

// The open windows, side by side. A card is tapped to return to its window and
// swiped up to close it; a tap beside the cards leaves.
class Switcher final : public ui::Panel {
 public:
  Switcher();

  // Most recently used first.
  void setTasks(std::vector<Task> tasks);
  void setIcon(std::uint64_t id, sk_sp<SkImage> icon);
  // Forgets the cards, also those that were swiped away.
  void clear();

  void setOnSelect(std::function<void(std::uint64_t)> callback) { select_ = std::move(callback); }
  void setOnClose(std::function<void(std::uint64_t)> callback) { close_ = std::move(callback); }
  void setOnLeave(std::function<void()> callback) { leave_ = std::move(callback); }

  // The card of a window, or null.
  TaskCard* card(std::uint64_t id) const;
  const std::vector<Task>& tasks() const { return tasks_; }

 private:
  void rebuild();

  ui::ScrollView* scroll_ = nullptr;
  ui::View* row_ = nullptr;
  ui::Label* empty_ = nullptr;
  std::vector<Task> tasks_;
  std::map<std::uint64_t, sk_sp<SkImage>> icons_;
  std::map<std::uint64_t, TaskCard*> cards_;
  std::function<void(std::uint64_t)> select_;
  std::function<void(std::uint64_t)> close_;
  std::function<void()> leave_;
};

}  // namespace veyrune::shell
