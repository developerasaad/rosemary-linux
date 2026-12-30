// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// An application window, of Wayland or of X11. Internal to the compositor.
#pragma once

#include <cstdint>

#include "Graphics/Compositor/Listener.h"
#include "Graphics/Compositor/Wlroots.h"

namespace veyrune::graphics {

struct Toplevel {
  std::uint64_t id = 0;
  // Exactly one of the two is set.
  wlr_xdg_toplevel* handle = nullptr;
  wlr_xwayland_surface* x11 = nullptr;
  wlr_scene_tree* tree = nullptr;  // of an X11 window, only while it is mapped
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
  Listener requestConfigure;
  Listener requestActivate;
  Listener associate;
  Listener dissociate;
  Listener setGeometry;
  Listener decorationMode;
  Listener decorationDestroy;

  wlr_surface* surface() const { return x11 ? x11->surface : handle->base->surface; }
  const char* title() const { return x11 ? x11->title : handle->title; }
  const char* appId() const { return x11 ? x11->class_ : handle->app_id; }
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
  // A menu or tooltip of an X11 client, which places itself and takes no focus.
  bool unmanaged() const { return x11 && x11->override_redirect; }
};

struct Popup {
  wlr_xdg_popup* handle = nullptr;
  Listener commit;
  Listener destroy;
};

}  // namespace veyrune::graphics
