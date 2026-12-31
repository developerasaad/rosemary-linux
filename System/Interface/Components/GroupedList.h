// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Rows gathered in groups: consecutive children belong together, on one card,
// with a line between each two, until a break ends the group.
#pragma once

#include <string>
#include <utility>

#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "Interface/Toolkit/View.h"

class SkCanvas;

namespace veyrune::toolkit {

// Ends the group before it. Its own content, if any, stands on no card.
class GroupBreak final : public Overlay {
 public:
  enum class Kind {
    Gap,      // space before the next group
    Caption,  // names the group that follows
    Note,     // explains the group before
    Title,    // the large title of a list
    Plain,    // holds content of its own
  };
  explicit GroupBreak(Kind kind, std::string text = {});
  Kind kind() const { return kind_; }
  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  Semantics semantics() const override;

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;

 private:
  TextStyle style(const Appearance& appearance) const;

  Kind kind_;
  std::string text_;
  mutable TextBlock block_;
};

class GroupedList : public Linear {
 public:
  // Without cards only the lines are drawn, for a list that already lies on one.
  explicit GroupedList(bool cards = true, Insets padding = {})
      : Linear(Axis::Vertical, 0.0F, padding), cards_(cards) {}
  void paint(SkCanvas& canvas, const Appearance& appearance) const override;

 private:
  bool cards_;
};

}  // namespace veyrune::toolkit
