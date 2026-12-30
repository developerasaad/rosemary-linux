// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Internal to Graphics: the protocol objects of the connection and of a surface.
#pragma once

#include <wayland-client.h>

#include <cstdint>
#include <memory>
#include <vector>

#include "Foundation/Handle.h"
#include "ext-idle-notify-v1-client-protocol.h"
#include "ext-session-lock-v1-client-protocol.h"
#include "fractional-scale-v1-client-protocol.h"
#include "text-input-unstable-v3-client-protocol.h"
#include "viewporter-client-protocol.h"
#include "wlr-foreign-toplevel-management-unstable-v1-client-protocol.h"
#include "wlr-output-power-management-unstable-v1-client-protocol.h"
// The layer-shell protocol names an argument "namespace".
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wkeyword-macro"
#define namespace namespace_
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#undef namespace
#pragma clang diagnostic pop

namespace veyrune::graphics {

using foundation::Handle;

struct Output {
  std::uint32_t name = 0;  // the registry name of the global
  Handle<wl_output, wl_output_release> output;
};

// The globals of the compositor. Members are destroyed in reverse order, so the
// display outlives every object created on it.
struct Connection {
  Handle<wl_display, wl_display_disconnect> display;
  Handle<wl_registry, wl_registry_destroy> registry;
  Handle<wl_compositor, wl_compositor_destroy> compositor;
  Handle<wl_shm, wl_shm_destroy> shm;
  Handle<wp_viewporter, wp_viewporter_destroy> viewporter;
  Handle<wp_fractional_scale_manager_v1, wp_fractional_scale_manager_v1_destroy> fractionalScale;
  Handle<zwlr_layer_shell_v1, zwlr_layer_shell_v1_destroy> layerShell;
  Handle<ext_session_lock_manager_v1, ext_session_lock_manager_v1_destroy> lockManager;
  Handle<ext_idle_notifier_v1, ext_idle_notifier_v1_destroy> idleNotifier;
  Handle<zwlr_output_power_manager_v1, zwlr_output_power_manager_v1_destroy> outputPowerManager;
  Handle<wl_seat, wl_seat_destroy> seat;
  Handle<wl_touch, wl_touch_release> touch;
  Handle<wl_keyboard, wl_keyboard_release> keyboard;
  Handle<zwp_text_input_manager_v3, zwp_text_input_manager_v3_destroy> textInputManager;
  Handle<zwp_text_input_v3, zwp_text_input_v3_destroy> textInput;
  std::vector<std::unique_ptr<Output>> outputs;
  // Bound only by createToplevels(), which listens from the first event on.
  std::uint32_t toplevelName = 0;
  std::uint32_t toplevelVersion = 0;
};

// The protocol objects of one surface; the role objects are destroyed first.
struct SurfaceProxies {
  Handle<wl_surface, wl_surface_destroy> surface;
  Handle<wp_viewport, wp_viewport_destroy> viewport;
  Handle<wp_fractional_scale_v1, wp_fractional_scale_v1_destroy> fractionalScale;
  Handle<wl_callback, wl_callback_destroy> frame;
  Handle<zwlr_layer_surface_v1, zwlr_layer_surface_v1_destroy> layer;
  Handle<ext_session_lock_surface_v1, ext_session_lock_surface_v1_destroy> lock;
};

}  // namespace veyrune::graphics
