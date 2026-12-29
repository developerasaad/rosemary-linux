// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <glib.h>

#include <chrono>
#include <functional>

#include "Foundation/Handle.h"

namespace veyrune::foundation {

// Removes a source from its context and drops the reference to it.
void destroySource(GSource* source);

// A source on a main context. Destroying the handle stops its callbacks.
using Source = Handle<GSource, destroySource>;

// The event loop, on the GLib main context that is current for the constructing
// thread. GIO and the client libraries deliver their callbacks on that context.
class MainLoop {
 public:
  // Callbacks must not throw, because GLib calls them from C.
  using Callback = std::function<void()>;

  MainLoop();

  void run();
  void quit();

  // Runs callback once on the loop's thread. Safe to call from any thread.
  void post(Callback callback);

  // Runs callback once after delay, unless the returned source is destroyed first.
  [[nodiscard]] Source after(std::chrono::milliseconds delay, Callback callback);

  // For attaching the sources of other libraries.
  GMainContext* context() const { return context_.get(); }

 private:
  Handle<GMainContext, g_main_context_unref> context_;
  Handle<GMainLoop, g_main_loop_unref> loop_;
};

}  // namespace veyrune::foundation
