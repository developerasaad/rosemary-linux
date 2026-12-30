// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Graphics/WaylandSource.h"

#include <cerrno>

namespace veyrune::graphics {
namespace {

// Allocated by g_source_new, so it holds only plain data.
struct State {
  GSource base;
  wl_display* display;
  gpointer tag;
  GIOCondition events;  // what the descriptor is polled for
  bool reading;
  void (*onError)(void*);
  void* data;
};

State* stateOf(GSource* source) { return reinterpret_cast<State*>(source); }

constexpr auto kInput = static_cast<GIOCondition>(G_IO_IN | G_IO_ERR | G_IO_HUP);

gboolean prepare(GSource* source, gint* timeout) noexcept {
  State* state = stateOf(source);
  *timeout = -1;
  if (!state->reading) {
    if (wl_display_prepare_read(state->display) != 0) {
      return TRUE;  // events are already queued
    }
    state->reading = true;
  }
  // A full socket buffer is flushed once it is writable.
  const bool blocked = wl_display_flush(state->display) < 0 && errno == EAGAIN;
  const GIOCondition wanted = blocked ? static_cast<GIOCondition>(kInput | G_IO_OUT) : kInput;
  // GLib wakes the context on every change of the events, even to the same ones,
  // so setting them each time would keep the loop from ever sleeping.
  if (wanted != state->events) {
    state->events = wanted;
    g_source_modify_unix_fd(source, state->tag, wanted);
  }
  return FALSE;
}

gboolean check(GSource* source) noexcept {
  State* state = stateOf(source);
  const GIOCondition events = g_source_query_unix_fd(source, state->tag);
  if (state->reading) {
    state->reading = false;
    if (events & G_IO_IN) {
      wl_display_read_events(state->display);
    } else {
      wl_display_cancel_read(state->display);
    }
  }
  return events != 0;
}

gboolean dispatch(GSource* source, GSourceFunc, gpointer) noexcept {
  State* state = stateOf(source);
  const GIOCondition events = g_source_query_unix_fd(source, state->tag);
  if ((events & (G_IO_ERR | G_IO_HUP)) || wl_display_dispatch_pending(state->display) < 0 ||
      wl_display_get_error(state->display) != 0) {
    state->onError(state->data);
    return G_SOURCE_REMOVE;
  }
  return G_SOURCE_CONTINUE;
}

GSourceFuncs functions = {prepare, check, dispatch, nullptr, nullptr, nullptr};

}  // namespace

WaylandSource::WaylandSource(wl_display* display, GMainContext* context, void (*onError)(void*),
                             void* data)
    : source_(g_source_new(&functions, sizeof(State))) {
  State* state = stateOf(source_.get());
  state->display = display;
  state->reading = false;
  state->onError = onError;
  state->data = data;
  state->events = kInput;
  state->tag = g_source_add_unix_fd(source_.get(), wl_display_get_fd(display), state->events);
  // Above default priority, so that a prepared read is always completed.
  g_source_set_priority(source_.get(), G_PRIORITY_HIGH);
  g_source_attach(source_.get(), context);
}

WaylandSource::~WaylandSource() { releaseRead(); }

void WaylandSource::releaseRead() {
  State* state = stateOf(source_.get());
  if (state->reading) {
    state->reading = false;
    wl_display_cancel_read(state->display);
  }
}

}  // namespace veyrune::graphics
