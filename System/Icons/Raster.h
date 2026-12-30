// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Icon files to images. A file of another package or of the user is untrusted:
// its size is limited and an SVG image can load nothing outside itself.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>

#include "Foundation/Result.h"
#include "include/core/SkColor.h"
#include "include/core/SkImage.h"
#include "include/core/SkRefCnt.h"

namespace veyrune::icons {

inline constexpr std::uintmax_t kFileBytes = 4 * 1024 * 1024;
inline constexpr int kSourceSide = 2048;  // of a PNG image
inline constexpr int kMaxPixels = 512;    // of the longer side of a decoded icon

// Decodes a .png or .svg file for pixels device pixels, which is clamped to 1 to
// kMaxPixels. An SVG image is drawn into a square of that side; a PNG image
// keeps its shape and is scaled down to it, never up. tint, whose alpha is
// ignored, is the currentColor of an SVG image; without one nothing is recoloured.
// Safe to call from any thread.
foundation::Result<sk_sp<SkImage>> decodeIcon(const std::filesystem::path& file, int pixels,
                                              std::optional<SkColor> tint = std::nullopt);

}  // namespace veyrune::icons
