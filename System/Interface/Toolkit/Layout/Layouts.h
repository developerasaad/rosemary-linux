// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include "Interface/Toolkit/Input.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::toolkit {

// Children in a row or a column. Children with a flex share the length the others
// leave; each is aligned across the axis by its own hint.
class Linear : public View {
 public:
  explicit Linear(Axis axis, float spacing = 0, Insets padding = {})
      : axis_(axis), spacing_(spacing), padding_(padding) {}

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;
  void layoutChildren(const Appearance& appearance) override;

 private:
  // The length of each visible child along the axis, and the widest across it.
  std::vector<float> lengths(const Constraints& inner, const Appearance& appearance,
                             float& across) const;

  Axis axis_;
  float spacing_;
  Insets padding_;
};

// Children on top of each other, each placed within the padding by its hints.
class Overlay : public View {
 public:
  explicit Overlay(Insets padding = {}) : padding_(padding) {}

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;
  void layoutChildren(const Appearance& appearance) override;

 private:
  Insets padding_;
};

// Children in equal cells, row by row.
class Grid : public View {
 public:
  Grid(int columns, float rowHeight, float spacing = 0, Insets padding = {})
      : columns_(columns), rowHeight_(rowHeight), spacing_(spacing), padding_(padding) {}

  // How many cells fit in this size.
  int capacity(SkSize size) const;

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;
  void layoutChildren(const Appearance& appearance) override;

 private:
  int columns_;
  float rowHeight_;
  float spacing_;
  Insets padding_;
};

}  // namespace veyrune::toolkit
