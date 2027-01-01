// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The small marks of controls, drawn as strokes so that they take any colour and
// size. Pictorial icons come from the Icon_Resolver instead.
#pragma once

#include "Interface/Toolkit/Theme/Appearance.h"
#include "include/core/SkColor.h"
#include "include/core/SkRect.h"

class SkCanvas;

namespace veyrune::toolkit {

enum class Glyph { Close, Back, Chevron, Check, Lock, Keyboard, Plus, Refresh, Power, Settings };

inline constexpr float kSwitchWidth = 48;
inline constexpr float kSwitchHeight = 28;

// Draws the glyph centred in box.
void drawGlyph(SkCanvas& canvas, Glyph glyph, const SkRect& box, SkColor color);

// A switch filling box; on goes from 0, off, to 1, on, as the knob travels.
void drawSwitch(SkCanvas& canvas, const SkRect& box, float on, const Appearance& appearance);

}  // namespace veyrune::toolkit
