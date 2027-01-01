// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The marks that are part of a control, such as the chevron of a row that leads
// on and the tick of a chosen one, drawn as strokes. Icons of actions and of
// things come from Vetrio instead.
#pragma once

#include "Interface/Toolkit/Theme/Appearance.h"
#include "include/core/SkColor.h"
#include "include/core/SkRect.h"

class SkCanvas;

namespace veyrune::toolkit {

enum class Glyph { Chevron, Check };

inline constexpr float kSwitchWidth = 48;
inline constexpr float kSwitchHeight = 28;

// Draws the glyph centred in box.
void drawGlyph(SkCanvas& canvas, Glyph glyph, const SkRect& box, SkColor color);

// A switch filling box; on goes from 0, off, to 1, on, as the knob travels.
void drawSwitch(SkCanvas& canvas, const SkRect& box, float on, const Appearance& appearance);

}  // namespace veyrune::toolkit
