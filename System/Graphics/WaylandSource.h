// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Internal to Graphics: the Wayland connection on a GLib main context.
#pragma once

#include <glib.h>
#include <wayland-client.h>

#include "Foundation/MainLoop.h"

namespace veyrune::graphics {

class WaylandSource {
 public:
  // onError runs when the connection breaks; the source then stops.
  WaylandSource(wl_display* display, GMainContext* context, void (*onError)(void*), void* data);
  WaylandSource(const WaylandSource&) = delete;
  WaylandSource& operator=(const WaylandSource&) = delete;
  ~WaylandSource();

  // Gives up a pending read. Call before anything that reads the connection
  // itself, such as a roundtrip or an EGL swap.
  void releaseRead();

 private:
  foundation::Source source_;
};

}  // namespace veyrune::graphics
