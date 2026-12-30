// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstdint>
#include <string>

#include "Graphics/Surface.h"
#include "include/core/SkSize.h"

namespace veyrune::graphics {

// The values of zwlr_layer_shell_v1.
enum class Layer : std::uint32_t { Background = 0, Bottom = 1, Top = 2, Overlay = 3 };
// OnDemand needs layer-shell 4; before it, as on phoc, it is Exclusive.
enum class KeyboardInteractivity : std::uint32_t { None = 0, Exclusive = 1, OnDemand = 2 };

// Edges a layer surface is anchored to, combined with |.
namespace anchor {
inline constexpr std::uint32_t kTop = 1;
inline constexpr std::uint32_t kBottom = 2;
inline constexpr std::uint32_t kLeft = 4;
inline constexpr std::uint32_t kRight = 8;
inline constexpr std::uint32_t kAll = kTop | kBottom | kLeft | kRight;
}  // namespace anchor

struct LayerOptions {
  std::string name = {};  // the layer-shell namespace
  Layer layer = Layer::Top;
  std::uint32_t anchor = 0;
  // Logical; 0 spans the space between two opposite anchors.
  SkISize size = {0, 0};
  // Pixels reserved at the anchored edge, -1 to ignore other exclusive zones.
  std::int32_t exclusiveZone = 0;
  KeyboardInteractivity keyboard = KeyboardInteractivity::None;
  // The whole surface is opaque, so the compositor need not draw what is below.
  bool opaque = false;
};

// A surface of the shell on one of the layers of the compositor's output.
class LayerSurface : public Surface {
 private:
  friend class Display;
  LayerSurface(Display& display, const LayerOptions& options, SurfaceDelegate& delegate);

  SkISize requested_;
};

}  // namespace veyrune::graphics
