// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Writes reference images of rendered screens for review.
#pragma once

#include <png.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "include/core/SkImageInfo.h"
#include "include/core/SkSurface.h"

namespace veyrune::testing_support {

inline bool writePng(const std::string& path, SkSurface& surface) {
  const int width = surface.width();
  const int height = surface.height();
  std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) *
                                   static_cast<std::size_t>(height) * 4);
  const auto info = SkImageInfo::Make(width, height, kRGBA_8888_SkColorType, kUnpremul_SkAlphaType);
  if (!surface.readPixels(info, pixels.data(), static_cast<std::size_t>(width) * 4, 0, 0)) {
    return false;
  }
  png_image image = {};
  image.version = PNG_IMAGE_VERSION;
  image.width = static_cast<png_uint_32>(width);
  image.height = static_cast<png_uint_32>(height);
  image.format = PNG_FORMAT_RGBA;
  return png_image_write_to_file(&image, path.c_str(), 0, pixels.data(), width * 4, nullptr) != 0;
}

}  // namespace veyrune::testing_support
