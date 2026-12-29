// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Copyright 2026 The rosemary port
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CUTEFISH_WAYLAND_PROTOCOLS_LAYER_SHELL_H_
#define CUTEFISH_WAYLAND_PROTOCOLS_LAYER_SHELL_H_

struct wl_display;
struct wl_global;

namespace cutefish::scene {
class Node;
}
namespace cutefish::wm {
class WindowManager;
}

namespace cutefish::wayland {

struct LayerShell {
    cutefish::wm::WindowManager *windowManager;
    cutefish::scene::Node *layer;
};

// zwlr_layer_shell_v1 version 1, enough for an on-screen keyboard: surfaces
// stack above every window, never take keyboard focus and may reserve an edge.
// Popups of a layer surface are dismissed. `shell` must outlive the display.
wl_global *createLayerShellGlobal(wl_display *display, LayerShell *shell);

} // namespace cutefish::wayland

#endif // CUTEFISH_WAYLAND_PROTOCOLS_LAYER_SHELL_H_
