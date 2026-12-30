// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// An application window. Internal to the compositor.
#pragma once

#include <cstdint>

#include "Graphics/Compositor/Listener.h"
#include "Graphics/Compositor/Wlroots.h"

namespace veyrune::graphics {

struct Toplevel {
  std::uint64_t id = 0;
  wlr_xdg_toplevel* handle = nullptr;
  wlr_scene_tree* tree = nullptr;
  wlr_xdg_toplevel_decoration_v1* decoration = nullptr;
  bool mapped = false;
  Listener map;
  Listener unmap;
  Listener commit;
  Listener destroy;
  Listener setTitle;
  Listener setAppId;
  Listener requestMaximize;
  Listener requestFullscreen;
  Listener decorationMode;
  Listener decorationDestroy;
};

struct Popup {
  wlr_xdg_popup* handle = nullptr;
  Listener commit;
  Listener destroy;
};

}  // namespace veyrune::graphics
