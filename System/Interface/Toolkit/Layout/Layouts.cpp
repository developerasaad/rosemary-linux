// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Layout/Layouts.h"

#include <algorithm>
#include <cmath>

namespace veyrune::toolkit {
namespace {

// The position and length of a child along one dimension of its cell.
struct Span {
  float position;
  float length;
};

Span place(Align align, float start, float available, float wanted) {
  if (align == Align::Stretch) {
    return {start, available};
  }
  const float length = std::min(wanted, available);
  if (align == Align::Start) {
    return {start, length};
  }
  const float spare = available - length;
  return {start + (align == Align::Center ? spare / 2 : spare), length};
}

void arrangeIn(View& child, const SkRect& cell, const Appearance& appearance) {
  const SkSize wanted = child.measure({cell.width(), cell.height()}, appearance);
  const Span x = place(child.alignX(), cell.x(), cell.width(), wanted.width());
  const Span y = place(child.alignY(), cell.y(), cell.height(), wanted.height());
  child.arrange(SkRect::MakeXYWH(x.position, y.position, x.length, y.length), appearance);
}

}  // namespace

std::vector<float> Linear::lengths(const Constraints& inner, const Appearance& appearance,
                                   float& across) const {
  const bool vertical = axis_ == Axis::Vertical;
  const float available = vertical ? inner.maxHeight : inner.maxWidth;
  const auto measureWithin = [&](View& child, float length) {
    Constraints offered = inner;
    (vertical ? offered.maxHeight : offered.maxWidth) = length;
    const SkSize size = child.measure(offered, appearance);
    across = std::max(across, vertical ? size.width() : size.height());
    return vertical ? size.height() : size.width();
  };

  std::vector<float> result(children().size(), 0);
  float used = 0;
  float flexTotal = 0;
  int count = 0;
  for (std::size_t i = 0; i < children().size(); ++i) {
    View& child = *children()[i];
    if (!child.visible()) {
      continue;
    }
    used += count++ > 0 ? spacing_ : 0;
    // A flexible child has no share of an unbounded length and takes its own.
    if (child.flex() > 0 && std::isfinite(available)) {
      flexTotal += child.flex();
      continue;
    }
    result[i] = measureWithin(child, std::max(available - used, 0.0F));
    used += result[i];
  }
  const float spare = flexTotal > 0 ? std::max(available - used, 0.0F) : 0;
  for (std::size_t i = 0; i < children().size() && flexTotal > 0; ++i) {
    View& child = *children()[i];
    if (child.visible() && child.flex() > 0) {
      result[i] = spare * child.flex() / flexTotal;
      measureWithin(child, result[i]);
    }
  }
  return result;
}

SkSize Linear::onMeasure(const Constraints& constraints, const Appearance& appearance) {
  const Constraints inner = constraints.shrink(padding_);
  float across = 0;
  const std::vector<float> sizes = lengths(inner, appearance, across);
  float along = 0;
  int count = 0;
  for (std::size_t i = 0; i < children().size(); ++i) {
    if (children()[i]->visible()) {
      along += sizes[i] + (count++ > 0 ? spacing_ : 0);
    }
  }
  if (axis_ == Axis::Vertical) {
    return {across + padding_.width(), along + padding_.height()};
  }
  return {along + padding_.width(), across + padding_.height()};
}

void Linear::layoutChildren(const Appearance& appearance) {
  const SkRect inside = padding_.inside(size());
  float across = 0;
  const std::vector<float> sizes = lengths({inside.width(), inside.height()}, appearance, across);
  const bool vertical = axis_ == Axis::Vertical;
  float position = vertical ? inside.y() : inside.x();
  for (std::size_t i = 0; i < children().size(); ++i) {
    View& child = *children()[i];
    if (!child.visible()) {
      continue;
    }
    Constraints offered = {inside.width(), inside.height()};
    (vertical ? offered.maxHeight : offered.maxWidth) = sizes[i];
    const SkSize wanted = child.measure(offered, appearance);
    if (vertical) {
      const Span x = place(child.alignX(), inside.x(), inside.width(), wanted.width());
      child.arrange(SkRect::MakeXYWH(x.position, position, x.length, sizes[i]), appearance);
    } else {
      const Span y = place(child.alignY(), inside.y(), inside.height(), wanted.height());
      child.arrange(SkRect::MakeXYWH(position, y.position, sizes[i], y.length), appearance);
    }
    position += sizes[i] + spacing_;
  }
}

SkSize Overlay::onMeasure(const Constraints& constraints, const Appearance& appearance) {
  const SkSize content = View::onMeasure(constraints.shrink(padding_), appearance);
  return {content.width() + padding_.width(), content.height() + padding_.height()};
}

void Overlay::layoutChildren(const Appearance& appearance) {
  const SkRect inside = padding_.inside(size());
  for (const auto& child : children()) {
    arrangeIn(*child, inside, appearance);
  }
}

int Grid::capacity(SkSize size) const {
  const float height = size.height() - padding_.height();
  const int rows = static_cast<int>((height + spacing_) / (rowHeight_ + spacing_));
  return std::max(rows, 0) * columns_;
}

SkSize Grid::onMeasure(const Constraints& constraints, const Appearance&) {
  const auto visible = static_cast<int>(std::count_if(
      children().begin(), children().end(), [](const auto& child) { return child->visible(); }));
  const int rows = (visible + columns_ - 1) / columns_;
  const float height = rows > 0 ? static_cast<float>(rows) * (rowHeight_ + spacing_) - spacing_ : 0;
  const float width = std::isfinite(constraints.maxWidth)
                          ? constraints.maxWidth
                          : static_cast<float>(columns_) * rowHeight_;
  return {width, height + padding_.height()};
}

void Grid::layoutChildren(const Appearance& appearance) {
  const SkRect inside = padding_.inside(size());
  const auto columns = static_cast<float>(columns_);
  const float width = (inside.width() - spacing_ * (columns - 1)) / columns;
  int cell = 0;
  for (const auto& child : children()) {
    if (!child->visible()) {
      continue;
    }
    const float x = inside.x() + static_cast<float>(cell % columns_) * (width + spacing_);
    const float y = inside.y() + static_cast<float>(cell / columns_) * (rowHeight_ + spacing_);
    arrangeIn(*child, SkRect::MakeXYWH(x, y, width, rowHeight_), appearance);
    ++cell;
  }
}

}  // namespace veyrune::toolkit
