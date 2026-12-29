// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Foundation/SignalConnection.h"

#include <utility>

namespace veyrune::foundation {

SignalConnection::SignalConnection(gpointer emitter, const char* signal, GCallback handler,
                                   gpointer data)
    : emitter_(static_cast<GObject*>(g_object_ref(emitter))),
      id_(g_signal_connect_data(emitter, signal, handler, data, nullptr, GConnectFlags{})) {}

SignalConnection& SignalConnection::operator=(SignalConnection&& other) noexcept {
  if (this != &other) {
    disconnect();
    emitter_ = std::move(other.emitter_);
    id_ = other.id_;
  }
  return *this;
}

SignalConnection::~SignalConnection() { disconnect(); }

void SignalConnection::disconnect() {
  // Disposing the emitter disconnects its handlers before this object does.
  if (emitter_ && g_signal_handler_is_connected(emitter_.get(), id_)) {
    g_signal_handler_disconnect(emitter_.get(), id_);
  }
}

}  // namespace veyrune::foundation
