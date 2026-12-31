// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// An application window, of Wayland or of X11. Internal to the compositor.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "Foundation/MainLoop.h"
#include "Graphics/Compositor/Listener.h"
#include "Graphics/Compositor/Wlroots.h"
#include "include/core/SkColor.h"

namespace veyrune::graphics {

struct Toplevel {
  std::uint32_t id = 0;
  // Exactly one of the two is set.
  wlr_xdg_toplevel* handle = nullptr;
  wlr_xwayland_surface* x11 = nullptr;
  wlr_scene_tree* tree = nullptr;  // of an X11 window, only while it is mapped
  wlr_xdg_toplevel_decoration_v1* decoration = nullptr;
  // Set for a window that draws behind the system bars.
  wl_resource* safeArea = nullptr;
  bool replace = false;  // placed again on its next commit
  // The colours of its top and bottom edges, and the strips that continue them
  // above and below it.
  std::optional<SkColor> topColor;
  std::optional<SkColor> bottomColor;
  std::array<wlr_scene_rect*, 2> strips{};
  bool mapped = false;
  // Its first frame at its size is ready, so that it may be shown.
  bool revealed = false;
  bool minimized = false;
  // Asked to close; its card leaves recents until it goes or refuses.
  bool closing = false;
  foundation::Source revealTimer;
  foundation::Source closeTimer;

  Listener map;
  Listener unmap;
  Listener commit;
  Listener destroy;
  Listener setTitle;
  Listener setAppId;
  Listener requestMaximize;
  Listener requestFullscreen;
  Listener requestMinimize;
  Listener requestConfigure;
  Listener requestActivate;
  Listener associate;
  Listener dissociate;
  Listener setGeometry;
  Listener decorationMode;
  Listener decorationDestroy;

  wlr_surface* surface() const { return x11 ? x11->surface : handle->base->surface; }
  std::string title() const {
    const char* value = x11 ? x11->title : handle->title;
    return value ? value : "";
  }
  std::string appId() const {
    const char* value = x11 ? x11->class_ : handle->app_id;
    return value ? value : "";
  }
  wl_client* client() const {
    wlr_surface* shown = surface();
    return shown ? wl_resource_get_client(shown->resource) : nullptr;
  }
  Toplevel* parentIn(const auto& windows) const {
    for (const auto& each : windows) {
      if (x11 ? (each->x11 && x11->parent == each->x11)
              : (each->handle && handle->parent == each->handle)) {
        return each.get();
      }
    }
    return nullptr;
  }
  // Whether this window is a dialog or other child of the other one.
  bool childOf(const Toplevel& other) const {
    if (x11) {
      for (const wlr_xwayland_surface* parent = x11->parent; parent; parent = parent->parent) {
        if (parent == other.x11) {
          return true;
        }
      }
      return false;
    }
    for (const wlr_xdg_toplevel* parent = handle->parent; parent; parent = parent->parent) {
      if (parent == other.handle) {
        return true;
      }
    }
    return false;
  }
  bool isChild() const { return x11 ? x11->parent != nullptr : handle->parent != nullptr; }
  // A menu or tooltip of an X11 client, which places itself and takes no focus.
  bool unmanaged() const { return x11 && x11->override_redirect; }
};

struct Popup {
  wlr_xdg_popup* handle = nullptr;
  Listener commit;
  Listener destroy;
};

}  // namespace veyrune::graphics
