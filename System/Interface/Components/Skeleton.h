// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include "Interface/Toolkit/View.h"

class SkCanvas;

namespace veyrune::toolkit {

// Stands in for list rows whose content is still being read. It does not move,
// so that an idle screen is not repainted.
class Skeleton final : public View {
 public:
  explicit Skeleton(int rows) : rows_(rows) {}

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  Semantics semantics() const override { return {.role = Role::Text, .label = "Loading"}; }

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;

 private:
  int rows_;
};

}  // namespace veyrune::toolkit
