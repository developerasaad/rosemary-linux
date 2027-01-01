// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Theme/Appearance.h"

namespace veyrune::toolkit {

SkColor Appearance::color(ColorRole role) const {
  switch (role) {
    case ColorRole::Background:
      return colors.background;
    case ColorRole::Surface:
      return colors.surface;
    case ColorRole::SurfaceRaised:
      return colors.surfaceRaised;
    case ColorRole::Material:
      return colors.material;
    case ColorRole::TextPrimary:
      return colors.textPrimary;
    case ColorRole::TextSecondary:
      return colors.textSecondary;
    case ColorRole::Accent:
      return colors.accent;
    case ColorRole::OnAccent:
      return colors.onAccent;
    case ColorRole::Separator:
      return colors.separator;
    case ColorRole::Scrim:
      return colors.scrim;
    case ColorRole::Key:
      return colors.key;
    case ColorRole::KeySpecial:
      return colors.keySpecial;
    case ColorRole::Error:
      return colors.error;
  }
  return colors.textPrimary;
}

SkColor Appearance::barForeground(BarTone tone) const {
  switch (tone) {
    case BarTone::Appearance:
      break;
    case BarTone::DarkContent:
      return darkGraphite().colors.textPrimary;
    case BarTone::LightContent:
      return light().colors.textPrimary;
  }
  return colors.textPrimary;
}

const TextFormat& Appearance::format(TextRole role) const {
  switch (role) {
    case TextRole::Display:
      return text.display;
    case TextRole::Title:
      return text.title;
    case TextRole::Headline:
      return text.headline;
    case TextRole::Body:
      return text.body;
    case TextRole::Label:
      return text.label;
    case TextRole::Caption:
      return text.caption;
    case TextRole::Key:
      return text.key;
  }
  return text.body;
}

// Warm off-white paper with graphite ink and a burnt ember accent.
Appearance Appearance::light() {
  return {.dark = false,
          .colors = {.background = SkColorSetRGB(0xF4, 0xF1, 0xEB),
                     .surface = SkColorSetRGB(0xFC, 0xFA, 0xF6),
                     .surfaceRaised = SkColorSetRGB(0xE9, 0xE5, 0xDD),
                     .material = SkColorSetARGB(0xCC, 0xFC, 0xFA, 0xF6),
                     .textPrimary = SkColorSetRGB(0x1E, 0x1F, 0x22),
                     .textSecondary = SkColorSetRGB(0x66, 0x64, 0x60),
                     .accent = SkColorSetRGB(0xB4, 0x4D, 0x24),
                     .onAccent = SkColorSetRGB(0xFF, 0xF8, 0xF2),
                     .separator = SkColorSetRGB(0xDC, 0xD7, 0xCD),
                     .scrim = SkColorSetARGB(0x42, 0x14, 0x15, 0x17),
                     .key = SkColorSetRGB(0xFF, 0xFE, 0xFB),
                     .keySpecial = SkColorSetRGB(0xD9, 0xD4, 0xCA),
                     .error = SkColorSetRGB(0xA8, 0x1C, 0x1C)}};
}

// Graphite with warm off-white text and a lighter ember accent.
Appearance Appearance::darkGraphite() {
  return {.dark = true,
          .colors = {.background = SkColorSetRGB(0x15, 0x16, 0x19),
                     .surface = SkColorSetRGB(0x20, 0x22, 0x26),
                     .surfaceRaised = SkColorSetRGB(0x2D, 0x30, 0x35),
                     .material = SkColorSetARGB(0xD1, 0x20, 0x22, 0x26),
                     .textPrimary = SkColorSetRGB(0xF2, 0xEF, 0xE9),
                     .textSecondary = SkColorSetRGB(0xA6, 0xA3, 0x9D),
                     .accent = SkColorSetRGB(0xF0, 0x93, 0x66),
                     .onAccent = SkColorSetRGB(0x1C, 0x12, 0x0D),
                     .separator = SkColorSetRGB(0x36, 0x39, 0x3F),
                     .scrim = SkColorSetARGB(0x66, 0x08, 0x09, 0x0A),
                     .key = SkColorSetRGB(0x42, 0x45, 0x4C),
                     .keySpecial = SkColorSetRGB(0x2D, 0x30, 0x35),
                     .error = SkColorSetRGB(0xFF, 0x8A, 0x80)}};
}

}  // namespace veyrune::toolkit
