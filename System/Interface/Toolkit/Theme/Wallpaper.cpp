// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Theme/Wallpaper.h"

#include <algorithm>

#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkPaint.h"
#include "include/core/SkShader.h"
#include "include/effects/SkGradient.h"

namespace veyrune::toolkit {
namespace {

struct Field {
  SkColor base;
  SkColor upper;
  SkColor lower;
};

constexpr std::array<Field, 4> kDark = {{
    {0xFF15161A, 0xFF5A2E20, 0xFF2A2340},
    {0xFF17150F, 0xFF4A3B22, 0xFF2C1D16},
    {0xFF0E1518, 0xFF15424A, 0xFF1B2440},
    {0xFF141518, 0xFF2C2F36, 0xFF1C1E23},
}};
constexpr std::array<Field, 4> kLight = {{
    {0xFFF4F1EB, 0xFFF2C3A6, 0xFFD9CFEA},
    {0xFFF5F0E2, 0xFFE8D2A0, 0xFFEBC7B4},
    {0xFFEDF3F2, 0xFFB5DCDA, 0xFFC4CFEC},
    {0xFFEFEDE8, 0xFFDAD7D0, 0xFFE4E1DA},
}};

void glow(SkCanvas& canvas, const SkRect& bounds, SkPoint centre, float radius, SkColor color) {
  const std::array<SkColor4f, 2> colors = {SkColor4f::FromColor(color),
                                           SkColor4f::FromColor(color & 0x00FFFFFF)};
  SkPaint paint;
  paint.setDither(true);
  paint.setShader(SkShaders::RadialGradient(
      centre, radius, SkGradient(SkGradient::Colors(colors, SkTileMode::kClamp), {})));
  canvas.drawRect(bounds, paint);
}

}  // namespace

void paintWallpaper(SkCanvas& canvas, const SkRect& bounds, int wallpaper, bool dark) {
  const auto index = static_cast<std::size_t>(std::clamp(wallpaper, 0, 3));
  const Field& field = dark ? kDark[index] : kLight[index];
  SkPaint paint;
  paint.setColor(field.base);
  canvas.drawRect(bounds, paint);
  const float reach = std::max(bounds.width(), bounds.height());
  glow(canvas, bounds,
       {bounds.left() + bounds.width() * 0.85F, bounds.top() + bounds.height() * 0.18F},
       reach * 0.62F, field.upper);
  glow(canvas, bounds,
       {bounds.left() + bounds.width() * 0.1F, bounds.top() + bounds.height() * 0.82F},
       reach * 0.55F, field.lower);
}

}  // namespace veyrune::toolkit
