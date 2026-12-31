// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Foundation/DisplayConfig.h"

#include <glib.h>

#include <algorithm>
#include <cstdio>
#include <string>

#include "Foundation/Handle.h"

namespace veyrune::foundation {

namespace {

constexpr const char* kDeviceConfig = "/etc/veyrune/device.ini";
constexpr const char* kDisplayConfig = "/etc/veyrune/display.ini";

float clampScale(double scale) { return std::clamp(static_cast<float>(scale), 1.0F, 4.0F); }

}  // namespace

DisplayConfig loadDisplayConfig() {
  DisplayConfig config;
  const Handle<GKeyFile, g_key_file_unref> device(g_key_file_new());
  if (const char* forced = g_getenv("VEYRUNE_SCALE")) {
    config.scale = clampScale(g_ascii_strtod(forced, nullptr));
  } else if (g_key_file_load_from_file(device.get(), kDeviceConfig, G_KEY_FILE_NONE, nullptr)) {
    const double scale = g_key_file_get_double(device.get(), "display", "scale", nullptr);
    config.scale = scale > 0 ? clampScale(scale) : 1.0F;
  }
  std::string opening;
  const Handle<GKeyFile, g_key_file_unref> display(g_key_file_new());
  if (const char* forced = g_getenv("VEYRUNE_CUTOUT")) {
    opening = forced;
  } else if (g_key_file_load_from_file(display.get(), kDisplayConfig, G_KEY_FILE_NONE, nullptr)) {
    const GCharPtr value(g_key_file_get_string(display.get(), "display", "cutout", nullptr));
    opening = value ? value.get() : "";
  }
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0;
  if (std::sscanf(opening.c_str(), "%d,%d,%d,%d", &x, &y, &width, &height) == 4 && width > 0 &&
      height > 0) {
    config.openingX = x;
    config.openingY = y;
    config.openingWidth = width;
    config.openingHeight = height;
  }
  return config;
}

}  // namespace veyrune::foundation
