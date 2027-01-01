// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Interface/Components/DragPreview.h"

#include <algorithm>
#include <utility>

#include "Interface/Components/Icon.h"
#include "Interface/Toolkit/Shapes.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "include/core/SkCanvas.h"

namespace veyrune::toolkit {
namespace {

constexpr float kIcon = 56;
constexpr float kItemSide = 72;
constexpr float kBadge = 22;
constexpr float kTextWidth = 200;
constexpr float kTextHeight = 36;
constexpr float kTextInset = 12;
constexpr float kPreviewAlpha = 0.92F;

}  // namespace

void setItemPreview(DragContent& content, sk_sp<SkImage> icon, std::size_t count,
                    const Appearance& appearance) {
  content.size = {kItemSide, kItemSide};
  content.paint = [icon = std::move(icon), count, appearance](SkCanvas& canvas) {
    const float inset = (kItemSide - kIcon) / 2;
    const SkRect box = SkRect::MakeXYWH(inset, inset, kIcon, kIcon);
    canvas.saveLayerAlphaf(nullptr, kPreviewAlpha);
    drawImage(canvas, icon, box);
    canvas.restore();
    if (count > 1) {
      const SkRect badge = SkRect::MakeXYWH(kItemSide - kBadge - 2, 2, kBadge, kBadge);
      fillRect(canvas, badge, kBadge / 2, appearance.color(ColorRole::Accent));
      TextStyle style = textStyle(appearance, TextRole::Caption, ColorRole::OnAccent);
      style.alignment = TextAlignment::Center;
      TextBlock number;
      number.set(count > 99 ? std::string("99+") : std::to_string(count), style);
      number.paint(canvas, badge);
    }
  };
}

void setTextPreview(DragContent& content, const std::string& text, const Appearance& appearance) {
  content.size = {kTextWidth, kTextHeight};
  content.paint = [line = text.substr(0, text.find_first_of("\r\n")),
                   appearance](SkCanvas& canvas) {
    const SkRect card = SkRect::MakeWH(kTextWidth, kTextHeight);
    fillRect(canvas, card, appearance.metrics.radiusSmall,
             appearance.color(ColorRole::SurfaceRaised));
    TextBlock block;
    block.set(line, textStyle(appearance, TextRole::Label, ColorRole::TextPrimary));
    block.paint(canvas, card.makeInset(kTextInset, 0));
  };
}

}  // namespace veyrune::toolkit
