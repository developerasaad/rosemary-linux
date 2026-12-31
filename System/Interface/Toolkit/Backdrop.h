// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include "include/core/SkRect.h"

class SkCanvas;

namespace veyrune::toolkit {

// Blurs what the canvas holds within bounds, as far as strength, from 0 to 1,
// says: what lies behind something that comes over it. Each frame draws it from
// what is below then, so it follows the content and needs no cache.
void blurBackdrop(SkCanvas& canvas, const SkRect& bounds, float strength);

}  // namespace veyrune::toolkit
