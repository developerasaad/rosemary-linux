// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <glib-object.h>

#include "Foundation/Handle.h"

namespace veyrune::foundation {

// A GObject signal handler that is disconnected when this object is destroyed. It
// holds a reference to the emitter, so the emitter outlives the connection.
class SignalConnection {
 public:
  SignalConnection() = default;
  SignalConnection(gpointer emitter, const char* signal, GCallback handler, gpointer data);
  SignalConnection(SignalConnection&&) noexcept = default;
  SignalConnection& operator=(SignalConnection&& other) noexcept;
  ~SignalConnection();

 private:
  void disconnect();

  GObjectPtr<GObject> emitter_;
  gulong id_ = 0;
};

}  // namespace veyrune::foundation
