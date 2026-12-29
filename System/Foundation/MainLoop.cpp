// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Foundation/MainLoop.h"

#include <algorithm>
#include <memory>
#include <utility>

namespace veyrune::foundation {
namespace {

gboolean invokeOnce(gpointer callback) noexcept {
  (*static_cast<MainLoop::Callback*>(callback))();
  return G_SOURCE_REMOVE;
}

void deleteCallback(gpointer callback) { delete static_cast<MainLoop::Callback*>(callback); }

// The source owns the callback, and the context keeps the source until it ran.
void attach(GMainContext* context, GSource* source, MainLoop::Callback callback) {
  auto owned = std::make_unique<MainLoop::Callback>(std::move(callback));
  g_source_set_callback(source, invokeOnce, owned.release(), deleteCallback);
  g_source_attach(source, context);
}

}  // namespace

void destroySource(GSource* source) {
  g_source_destroy(source);
  g_source_unref(source);
}

MainLoop::MainLoop()
    : context_(g_main_context_ref_thread_default()),
      loop_(g_main_loop_new(context_.get(), FALSE)) {}

void MainLoop::run() { g_main_loop_run(loop_.get()); }

void MainLoop::quit() { g_main_loop_quit(loop_.get()); }

void MainLoop::post(Callback callback) {
  const Handle<GSource, g_source_unref> source(g_idle_source_new());
  // Idle priority would let continuous rendering starve posted work.
  g_source_set_priority(source.get(), G_PRIORITY_DEFAULT);
  attach(context_.get(), source.get(), std::move(callback));
}

Source MainLoop::after(std::chrono::milliseconds delay, Callback callback) {
  // A negative delay would otherwise wrap around to weeks.
  const auto wait = std::clamp<std::chrono::milliseconds::rep>(delay.count(), 0, G_MAXUINT);
  Source source(g_timeout_source_new(static_cast<guint>(wait)));
  attach(context_.get(), source.get(), std::move(callback));
  return source;
}

}  // namespace veyrune::foundation
