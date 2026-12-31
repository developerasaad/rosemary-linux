// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Veyrune's wallpapers, drawn rather than stored: soft fields of the palette that
// cost nothing to load and fit any display.
#pragma once

#include <array>

#include "include/core/SkRect.h"

class SkCanvas;

namespace veyrune::toolkit {

inline constexpr std::array<const char*, 4> kWallpaperNames = {"Ember", "Dune", "Tide", "Graphite"};

// Fills bounds with the wallpaper of this index, in its dark or light form.
void paintWallpaper(SkCanvas& canvas, const SkRect& bounds, int wallpaper, bool dark);

}  // namespace veyrune::toolkit
