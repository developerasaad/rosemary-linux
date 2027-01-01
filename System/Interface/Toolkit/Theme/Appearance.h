// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include "Foundation/Animator.h"
#include "include/core/SkColor.h"

namespace veyrune::toolkit {

using foundation::Animator;
using foundation::Curve;
using foundation::Time;

enum class ColorRole {
  Background,     // behind everything
  Surface,        // panels and lists
  SurfaceRaised,  // controls on a panel
  Material,       // a panel over a blurred backdrop, which shows through it
  TextPrimary,
  TextSecondary,
  Accent,  // the one accent colour
  OnAccent,
  Separator,
  Scrim,  // translucent, between layers
  Key,
  KeySpecial,  // keyboard keys that type nothing
  Error,       // what went wrong
};

struct Palette {
  SkColor background;
  SkColor surface;
  SkColor surfaceRaised;
  SkColor material;
  SkColor textPrimary;
  SkColor textSecondary;
  SkColor accent;
  SkColor onAccent;
  SkColor separator;
  SkColor scrim;
  SkColor key;
  SkColor keySpecial;
  SkColor error;
};

enum class TextRole { Display, Title, Headline, Body, Label, Caption, Key };

struct TextFormat {
  float size;          // logical pixels
  int weight;          // 100 to 900
  float tracking = 0;  // extra space between letters
};

struct Typography {
  const char* family = "Inter";
  TextFormat display{64, 300, -1.5F};
  TextFormat title{24, 600, -0.3F};
  TextFormat headline{17, 600, 0};
  TextFormat body{16, 400, 0};
  TextFormat label{14, 500, 0};
  TextFormat caption{12, 500, 0.1F};
  TextFormat key{22, 400, 0};  // on keyboard keys
};

// Lengths in logical pixels, on an 8-point grid.
// What lies behind a system bar that draws over content: the bar's foreground
// follows the appearance, or contrasts with content that does not.
enum class BarTone { Appearance, DarkContent, LightContent };

struct Metrics {
  float grid = 8;
  float radiusSmall = 12;
  float radiusMedium = 20;
  float radiusLarge = 24;
  float minTouch = 44;  // the smallest side of a touch target
  float controlHeight = 46;
  float rowHeight = 52;
  float tileHeight = 60;
  float iconSmall = 24;
  float iconMedium = 24;
  float iconApplication = 48;
  float keyHeight = 44;
};

struct Motion {
  Curve standard = Curve::spring(0.38F, 0.86F);  // surfaces and screens
  Curve snappy = Curve::spring(0.24F, 0.9F);     // controls
  Curve scroll = Curve::spring(0.7F, 1.0F);      // flung content
  Curve fade = Curve::timed(0.18F);
  // Dialogs and menus come with Android's emphasized deceleration and go
  // quicker, from where they are.
  Curve enter = Curve::eased(0.28F, 0.05F, 0.7F, 0.1F, 1.0F);
  Curve exit = Curve::timed(0.18F);
  float pressedScale = 0.96F;
  float flingSeconds = 0.22F;  // how far a release carries, per unit of velocity
};

// Every visual and motion value of the interface.
struct Appearance {
  bool dark = false;
  Palette colors;
  Typography text = {};
  Metrics metrics = {};
  Motion motion = {};

  SkColor color(ColorRole role) const;
  const TextFormat& format(TextRole role) const;

  SkColor barForeground(BarTone tone) const;

  static Appearance light();
  static Appearance darkGraphite();
};

}  // namespace veyrune::toolkit
