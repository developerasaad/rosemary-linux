// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <memory>
#include <string>
#include <utility>

#include "Foundation/Animator.h"
#include "Interface/Components/Pressable.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "include/core/SkImage.h"
#include "include/core/SkRefCnt.h"

class SkCanvas;

namespace veyrune::toolkit {

// What a list row shows at its end.
enum class Trailing { None, Chevron, SwitchOff, SwitchOn, Check };

// One line of a list: an icon, a title, a subtitle and a trailing mark or image.
class ListRow : public Pressable {
 public:
  explicit ListRow(std::string title) : title_(std::move(title)) {}

  const std::string& title() const { return title_; }
  void setTitle(std::string title);
  void setSubtitle(std::string subtitle);
  void setIcon(sk_sp<SkImage> icon);
  // A larger leading image, such as an application's or a setting's tile. Its
  // room is kept while the image loads.
  void setTile(sk_sp<SkImage> tile);
  // Where the title starts, from the start of the row.
  float textInset() const;
  void setAccessory(sk_sp<SkImage> accessory);
  void setTrailing(Trailing trailing);
  Trailing trailing() const { return trailing_; }
  // Short text before the trailing mark, such as the value of a setting.
  void setValue(std::string value);
  // Marks the row that is in use, such as the connected network.
  void setSelected(bool selected);
  // A row that does something, rather than showing a setting.
  void setAction(bool action);
  // Marks the row that a drag would drop into.
  void setDropTarget(bool target);

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  bool onFrame(Time now) override;
  Semantics semantics() const override;

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;

 private:
  std::string title_;
  std::string subtitle_;
  bool selected_ = false;
  bool action_ = false;
  bool dropTarget_ = false;
  bool tile_ = false;
  Trailing trailing_ = Trailing::None;
  Animator knob_{0, 0.002F};  // of a switch at the end
  std::string value_;
  mutable TextBlock valueBlock_;
  sk_sp<SkImage> icon_;
  sk_sp<SkImage> accessory_;
  mutable TextBlock titleBlock_;
  mutable TextBlock subtitleBlock_;
};

// Rows in a scrolling column. The scroll position stays when the rows change.
class List : public ScrollView {
 public:
  List();

  template <typename T>
  T& addRow(std::unique_ptr<T> row) {
    return rows_->add(std::move(row));
  }
  void clearRows() { rows_->clearChildren(); }

  Semantics semantics() const override { return {.role = Role::List}; }

 private:
  Linear* rows_;
};

}  // namespace veyrune::toolkit
