// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// What the system knows of the device's display, from the files that the device
// package installs. Both the compositor and the interface read it.
#pragma once

namespace veyrune::foundation {

struct DisplayConfig {
  // Buffer pixels for each logical pixel.
  float scale = 1;
  // The opening of the display, such as a camera, in panel pixels; no width when
  // the display has none or it is not measured.
  int openingX = 0;
  int openingY = 0;
  int openingWidth = 0;
  int openingHeight = 0;
  // The radius of the display's rounded corners, in panel pixels; 0 for square
  // corners or when it is not known.
  int cornerRadius = 0;
};

// /etc/veyrune/device.ini and display.ini. VEYRUNE_SCALE, VEYRUNE_CUTOUT and
// VEYRUNE_CORNER_RADIUS override them, for tests.
DisplayConfig loadDisplayConfig();

}  // namespace veyrune::foundation
