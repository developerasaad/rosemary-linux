// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The interface's layer surfaces: home behind the windows, the status and
// navigation bars and the keyboard above them, and the overlays over all. Their
// exclusive zones leave the area that application windows fill.
#include <algorithm>
#include <string_view>
#include <utility>

#include "Graphics/Compositor/Server.h"

namespace veyrune::graphics {

namespace {

// The namespace of the interface's navigation bar, whose area takes the system
// gestures.
constexpr std::string_view kNavigation = "navigation";
// The on-screen keyboard is above the overlays, so that their dialogs can type,
// and reaches the bottom edge, under the navigation indicator.
constexpr std::string_view kKeyboard = "keyboard";
// Home and recents.
constexpr std::string_view kScreen = "screen";
// The system's overlay, behind which the compositor blurs.
constexpr std::string_view kOverlay = "overlay";

}  // namespace

void Compositor::Impl::initializeLayers() {
  layerShell = wlr_layer_shell_v1_create(display, 4);
  listeners.newLayerSurface.connect(layerShell->events.new_surface, [this](void* data) {
    addLayerSurface(static_cast<wlr_layer_surface_v1*>(data));
  });
}

void Compositor::Impl::addLayerSurface(wlr_layer_surface_v1* handle) {
  if (!handle->output) {
    if (!output) {
      wlr_layer_surface_v1_destroy(handle);
      return;
    }
    handle->output = wlr_output_layout_get_center_output(outputLayout);
  }
  const bool keyboard = handle->namespace_ == kKeyboard;
  const bool indicator = handle->namespace_ == kNavigation;
  const auto treeOf = [this, keyboard, indicator](zwlr_layer_shell_v1_layer layer) {
    if (keyboard) {
      return keyboardTree;
    }
    if (indicator) {
      return navigationTree;
    }
    switch (layer) {
      case ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND:
        return backgroundTree;
      case ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM:
        return bottomTree;
      case ZWLR_LAYER_SHELL_V1_LAYER_TOP:
        return topTree;
      case ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY:
        break;
    }
    return overlayTree;
  };
  auto owned = std::make_unique<LayerSurface>();
  LayerSurface* surface = owned.get();
  surface->handle = handle;
  surface->scene = wlr_scene_layer_surface_v1_create(treeOf(handle->pending.layer), handle);
  if (!surface->scene) {
    wlr_layer_surface_v1_destroy(handle);
    return;
  }
  surface->commit.connect(handle->surface->events.commit, [this, surface, treeOf](void*) {
    wlr_layer_surface_v1* state = surface->handle;
    const bool drawn = (state->surface->current.committed & WLR_SURFACE_STATE_BUFFER) != 0;
    // Home's new buffer shows the icons, in the frame that stops drawing them here.
    if (drawn && iconsAcknowledged != 0 && state->namespace_ == kScreen) {
      stage->handedOver(std::exchange(iconsAcknowledged, 0));
    }
    // The overlay's buffer and the blur behind it change in one frame.
    if (drawn && state->namespace_ == kOverlay && backdropStrength != backdropAsked) {
      backdropStrength = locked ? 0 : backdropAsked;
      scheduleFrame();
    }
    if (state->current.committed & WLR_LAYER_SURFACE_V1_STATE_LAYER) {
      wlr_scene_node_reparent(&surface->scene->tree->node, treeOf(state->current.layer));
    }
    if (state->initial_commit || state->current.committed != 0) {
      arrangeLayers();
    }
    if (state->current.committed & WLR_LAYER_SURFACE_V1_STATE_KEYBOARD_INTERACTIVITY) {
      updateFocus();
    }
  });
  surface->map.connect(handle->surface->events.map, [this](void*) {
    arrangeLayers();
    updateFocus();
  });
  surface->unmap.connect(handle->surface->events.unmap, [this, surface](void*) {
    if (focusedLayer == surface) {
      focusedLayer = nullptr;
    }
    arrangeLayers();
    updateFocus();
  });
  surface->popup.connect(handle->events.new_popup, [this, surface](void* data) {
    addPopup(static_cast<wlr_xdg_popup*>(data), surface->scene->tree);
  });
  surface->destroy.connect(handle->events.destroy, [this, surface](void*) {
    if (focusedLayer == surface) {
      focusedLayer = nullptr;
    }
    if (surface->handle->namespace_ == kOverlay) {
      // The next overlay starts sharp and says with its first buffer.
      backdropAsked = 0;
      backdropStrength = 0;
    }
    std::erase_if(layerSurfaces, [surface](const auto& each) { return each.get() == surface; });
    arrangeLayers();
    updateFocus();
  });
  preferScale(handle->surface);
  layerSurfaces.push_back(std::move(owned));
}

void Compositor::Impl::arrangeLayers() {
  if (!output) {
    return;
  }
  const SkISize screen = logicalSize();
  const wlr_box full = {0, 0, screen.width(), screen.height()};
  wlr_box usable = full;
  // Exclusive zones first, from the layers on top, so that the others fit them.
  for (const bool exclusive : {true, false}) {
    for (const auto layer :
         {ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, ZWLR_LAYER_SHELL_V1_LAYER_TOP,
          ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM, ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND}) {
      for (const auto& surface : layerSurfaces) {
        const wlr_layer_surface_v1* handle = surface->handle;
        if (handle->initialized && handle->current.layer == layer &&
            (handle->current.exclusive_zone > 0) == exclusive) {
          wlr_scene_layer_surface_v1_configure(surface->scene, &full, &usable);
        }
      }
    }
  }
  const SkIRect area = SkIRect::MakeXYWH(usable.x, usable.y, usable.width, usable.height);
  if (area != usableArea) {
    usableArea = area;
    placeAll();
    updateBarTones();
  }
}

LayerSurface* Compositor::Impl::layerOf(wlr_surface* surface) const {
  wlr_surface* root = wlr_surface_get_root_surface(surface);
  for (const auto& each : layerSurfaces) {
    if (each->handle->surface == root) {
      return each.get();
    }
  }
  return nullptr;
}

int Compositor::Impl::navigationHeight() const {
  for (const auto& each : layerSurfaces) {
    const wlr_layer_surface_v1* handle = each->handle;
    if (handle->surface->mapped && handle->namespace_ == kNavigation) {
      return std::max(handle->current.exclusive_zone, 0);
    }
  }
  return 0;
}

}  // namespace veyrune::graphics
