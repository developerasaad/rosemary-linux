// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include "include/core/SkColor.h"
#include "include/core/SkPath.h"
#include "include/core/SkRect.h"

class SkCanvas;

namespace veyrune::toolkit {

// A rectangle whose corners ease into the sides instead of meeting them as
// circular arcs. A radius of half the shorter side or more gives a capsule.
SkPath continuousRect(const SkRect& rect, float radius);

void fillRect(SkCanvas& canvas, const SkRect& rect, float radius, SkColor color);
void strokeRect(SkCanvas& canvas, const SkRect& rect, float radius, SkColor color, float width);

// colour with its opacity multiplied by alpha.
SkColor withAlpha(SkColor color, float alpha);

// The colour this far, from 0 to 1, from one to another, each channel and alpha.
SkColor mixColors(SkColor from, SkColor to, float part);

}  // namespace veyrune::toolkit
