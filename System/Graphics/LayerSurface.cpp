// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Graphics/LayerSurface.h"

#include <algorithm>
#include <limits>

#include "Graphics/Connection.h"
#include "Graphics/Display.h"

namespace veyrune::graphics {

LayerSurface::LayerSurface(Display& display, const LayerOptions& options, SurfaceDelegate& delegate)
    : Surface(display, delegate), requested_(options.size) {
  Connection& connection = *display.connection_;
  proxies_->layer.reset(zwlr_layer_shell_v1_get_layer_surface(
      connection.layerShell.get(), proxies_->surface.get(), nullptr,
      static_cast<std::uint32_t>(options.layer), options.name.c_str()));
  static const zwlr_layer_surface_v1_listener listener = {
      .configure =
          [](void* data, zwlr_layer_surface_v1* layer, std::uint32_t serial, std::uint32_t width,
             std::uint32_t height) {
            LayerSurface* self = static_cast<LayerSurface*>(data);
            zwlr_layer_surface_v1_ack_configure(layer, serial);
            // A zero dimension leaves the choice to the client.
            self->configure({width ? static_cast<int>(width) : self->requested_.width(),
                             height ? static_cast<int>(height) : self->requested_.height()});
          },
      .closed = [](void* data,
                   zwlr_layer_surface_v1*) { static_cast<LayerSurface*>(data)->closed(); }};
  zwlr_layer_surface_v1* layer = proxies_->layer.get();
  zwlr_layer_surface_v1_add_listener(layer, &listener, this);
  zwlr_layer_surface_v1_set_size(layer, static_cast<std::uint32_t>(options.size.width()),
                                 static_cast<std::uint32_t>(options.size.height()));
  zwlr_layer_surface_v1_set_anchor(layer, options.anchor);
  zwlr_layer_surface_v1_set_exclusive_zone(layer, options.exclusiveZone);
  // Before version 4 the value is a boolean, so on-demand focus is exclusive.
  const std::uint32_t exclusive = static_cast<std::uint32_t>(KeyboardInteractivity::Exclusive);
  const auto keyboard = static_cast<std::uint32_t>(options.keyboard);
  zwlr_layer_surface_v1_set_keyboard_interactivity(
      layer, zwlr_layer_surface_v1_get_version(layer) < 4 ? std::min(keyboard, exclusive)
                                                          : keyboard);
  if (options.opaque) {
    wl_region* region = wl_compositor_create_region(connection.compositor.get());
    constexpr auto everything = std::numeric_limits<std::int32_t>::max();
    wl_region_add(region, 0, 0, everything, everything);
    wl_surface_set_opaque_region(proxies_->surface.get(), region);
    wl_region_destroy(region);
  }
  // The compositor answers the first commit, without a buffer, with a configure.
  wl_surface_commit(proxies_->surface.get());
}

}  // namespace veyrune::graphics
