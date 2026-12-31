// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <string>
#include <utility>

#include "Interface/Toolkit/View.h"
#include "include/core/SkImage.h"
#include "include/core/SkRefCnt.h"

class SkCanvas;

namespace veyrune::toolkit {

// An image at a given size.
class Icon : public View {
 public:
  explicit Icon(float side, std::string label = {}) : side_(side), label_(std::move(label)) {}

  void setImage(sk_sp<SkImage> image);
  // What the image tells, for a standalone indicator.
  void setLabel(std::string label) { label_ = std::move(label); }

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  Semantics semantics() const override;

 protected:
  SkSize onMeasure(const Constraints&, const Appearance&) override { return {side_, side_}; }

 private:
  float side_;
  std::string label_;
  sk_sp<SkImage> image_;
};

// Paints an image scaled to fit the box, keeping its shape.
void drawImage(SkCanvas& canvas, const sk_sp<SkImage>& image, const SkRect& box);

}  // namespace veyrune::toolkit
