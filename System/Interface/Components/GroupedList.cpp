// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/GroupedList.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "Interface/Components/ListRow.h"
#include "Interface/Toolkit/Shapes.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"

namespace veyrune::toolkit {
namespace {

// The room a caption, a note and a gap take, and their text's inset.
constexpr float kGap = 16;
constexpr float kCaptionHeight = 36;
constexpr float kNotePadding = 6;
constexpr float kTitleHeight = 56;
constexpr float kInset = 16;
constexpr int kNoteLines = 5;

bool isBreak(const View& view) { return dynamic_cast<const GroupBreak*>(&view) != nullptr; }

}  // namespace

GroupBreak::GroupBreak(Kind kind, std::string text) : kind_(kind), text_(std::move(text)) {}

TextStyle GroupBreak::style(const Appearance& appearance) const {
  if (kind_ == Kind::Title) {
    return textStyle(appearance, TextRole::Title, ColorRole::TextPrimary);
  }
  TextStyle style = textStyle(appearance, TextRole::Label, ColorRole::TextSecondary);
  if (kind_ == Kind::Note) {
    style.maxLines = kNoteLines;
  }
  return style;
}

SkSize GroupBreak::onMeasure(const Constraints& constraints, const Appearance& appearance) {
  const float width = std::isfinite(constraints.maxWidth) ? constraints.maxWidth : 320;
  switch (kind_) {
    case Kind::Gap:
      return {width, kGap};
    case Kind::Caption:
      return {width, kCaptionHeight};
    case Kind::Title:
      return {width, kTitleHeight};
    case Kind::Note: {
      block_.set(text_, style(appearance));
      const float height = block_.measure(std::max(width - 2 * kInset, 0.0F)).height();
      return {width, std::ceil(height) + 2 * kNotePadding};
    }
    case Kind::Plain:
      break;
  }
  return Overlay::onMeasure(constraints, appearance);
}

void GroupBreak::paint(SkCanvas& canvas, const Appearance& appearance) const {
  if (text_.empty()) {
    return;
  }
  block_.set(text_, style(appearance));
  SkRect box = localBounds().makeInset(kInset, 0);
  if (kind_ == Kind::Caption) {
    box.fTop = box.fBottom - 24;  // next to the group it names
  }
  block_.paint(canvas, box);
}

Semantics GroupBreak::semantics() const {
  return text_.empty() ? Semantics() : Semantics{.role = Role::Text, .label = text_};
}

void GroupedList::paint(SkCanvas& canvas, const Appearance& appearance) const {
  std::vector<const View*> group;
  const auto draw = [&] {
    if (group.empty()) {
      return;
    }
    SkRect card = group.front()->bounds();
    card.join(group.back()->bounds());
    // A long list draws only what is in sight.
    if (!canvas.quickReject(card)) {
      if (cards_) {
        fillRect(canvas, card, appearance.metrics.radiusSmall,
                 appearance.color(ColorRole::Surface));
      }
      SkPaint line;
      line.setColor(appearance.color(ColorRole::Separator));
      for (std::size_t i = 1; i < group.size(); ++i) {
        // From where the text of the row below starts, as far as the end.
        const auto* row = dynamic_cast<const ListRow*>(group[i]);
        const float inset = row ? row->textInset() : kInset;
        const float top = group[i]->bounds().top();
        canvas.drawRect(SkRect::MakeLTRB(card.left() + inset, top, card.right(), top + 0.75F),
                        line);
      }
    }
    group.clear();
  };
  for (const auto& child : children()) {
    if (!child->visible()) {
      continue;
    }
    if (isBreak(*child)) {
      draw();
    } else {
      group.push_back(child.get());
    }
  }
  draw();
}

}  // namespace veyrune::toolkit
