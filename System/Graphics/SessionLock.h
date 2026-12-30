// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

#include "Graphics/Surface.h"

struct ext_session_lock_v1;
struct wl_output;

namespace veyrune::graphics {

struct LockCallbacks {
  // The compositor shows nothing but the lock surfaces.
  std::function<void()> locked = {};
  // The compositor refused the lock or ended it. May destroy the SessionLock.
  std::function<void()> finished = {};
};

// An ext-session-lock-v1 lock, with one surface on each output. Only unlock()
// ends it: destroying this object or losing the process leaves the session
// locked.
class SessionLock {
 public:
  SessionLock(const SessionLock&) = delete;
  SessionLock& operator=(const SessionLock&) = delete;
  ~SessionLock();

  bool locked() const { return locked_; }
  // Ends the lock and waits until the compositor did so. Ignored before the
  // compositor confirmed the lock.
  void unlock();

 private:
  friend class Display;
  SessionLock(Display& display, SurfaceDelegate& delegate, LockCallbacks callbacks);
  void addOutput(std::uint32_t name, wl_output* output);
  void removeOutput(std::uint32_t name);

  Display& display_;
  SurfaceDelegate& delegate_;
  LockCallbacks callbacks_;
  ext_session_lock_v1* lock_ = nullptr;
  std::vector<std::pair<std::uint32_t, std::unique_ptr<Surface>>> surfaces_;
  bool locked_ = false;
  bool finished_ = false;
};

}  // namespace veyrune::graphics
