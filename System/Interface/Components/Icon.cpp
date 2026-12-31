// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/Icon.h"

#include <algorithm>
#include <utility>

#include "include/core/SkCanvas.h"
#include "include/core/SkImage.h"
#include "include/core/SkRefCnt.h"
#include "include/core/SkSamplingOptions.h"

namespace veyrune::toolkit {
void Icon::setImage(sk_sp<SkImage> image) {
  if (image != image_) {
    image_ = std::move(image);
    invalidate();
  }
}

void Icon::paint(SkCanvas& canvas, const Appearance&) const {
  const float side = std::min({side_, size().width(), size().height()});
  drawImage(
      canvas, image_,
      SkRect::MakeXYWH((size().width() - side) / 2, (size().height() - side) / 2, side, side));
}

Semantics Icon::semantics() const {
  return {.role = label_.empty() ? Role::None : Role::Image, .label = label_};
}

void drawImage(SkCanvas& canvas, const sk_sp<SkImage>& image, const SkRect& box) {
  if (!image || box.isEmpty()) {
    return;
  }
  const auto width = static_cast<float>(image->width());
  const auto height = static_cast<float>(image->height());
  const float scale = std::min(box.width() / width, box.height() / height);
  const SkRect fitted =
      SkRect::MakeXYWH(box.centerX() - width * scale / 2, box.centerY() - height * scale / 2,
                       width * scale, height * scale);
  canvas.drawImageRect(image, fitted,
                       SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone));
}

}  // namespace veyrune::toolkit
