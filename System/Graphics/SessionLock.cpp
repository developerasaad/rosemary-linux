// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Graphics/SessionLock.h"

#include <algorithm>

#include "Graphics/Connection.h"
#include "Graphics/Display.h"

namespace veyrune::graphics {
namespace {

class LockSurface final : public Surface {
 public:
  LockSurface(Display& display, SurfaceDelegate& delegate, ext_session_lock_v1* lock,
              wl_output* output)
      : Surface(display, delegate) {
    proxies_->lock.reset(
        ext_session_lock_v1_get_lock_surface(lock, proxies_->surface.get(), output));
    static const ext_session_lock_surface_v1_listener listener = {
        .configure = [](void* data, ext_session_lock_surface_v1* surface, std::uint32_t serial,
                        std::uint32_t width, std::uint32_t height) {
          ext_session_lock_surface_v1_ack_configure(surface, serial);
          static_cast<LockSurface*>(data)->configure(
              {static_cast<int>(width), static_cast<int>(height)});
        }};
    ext_session_lock_surface_v1_add_listener(proxies_->lock.get(), &listener, this);
  }

  void remove() { closed(); }
};

}  // namespace

SessionLock::SessionLock(Display& display, SurfaceDelegate& delegate, LockCallbacks callbacks)
    : display_(display), delegate_(delegate), callbacks_(std::move(callbacks)) {
  Connection& connection = *display.connection_;
  lock_ = ext_session_lock_manager_v1_lock(connection.lockManager.get());
  static const ext_session_lock_v1_listener listener = {
      .locked =
          [](void* data, ext_session_lock_v1*) {
            SessionLock* self = static_cast<SessionLock*>(data);
            self->locked_ = true;
            if (self->callbacks_.locked) {
              self->callbacks_.locked();
            }
          },
      .finished =
          [](void* data, ext_session_lock_v1*) {
            SessionLock* self = static_cast<SessionLock*>(data);
            self->finished_ = true;
            self->locked_ = false;
            self->surfaces_.clear();
            // Last, because it may destroy the lock.
            if (self->callbacks_.finished) {
              self->callbacks_.finished();
            }
          }};
  ext_session_lock_v1_add_listener(lock_, &listener, this);
  // Surfaces are created at once; the compositor may wait for them.
  for (const auto& output : connection.outputs) {
    addOutput(output->name, output->output.get());
  }
}

SessionLock::~SessionLock() {
  surfaces_.clear();
  if (lock_) {
    if (finished_) {
      ext_session_lock_v1_destroy(lock_);
    } else {
      // Sends nothing: only unlock() may end a lock.
      wl_proxy_destroy(reinterpret_cast<wl_proxy*>(lock_));
    }
  }
  display_.sessionLock_ = nullptr;
}

void SessionLock::unlock() {
  if (!locked_ || finished_ || !lock_) {
    return;
  }
  ext_session_lock_v1_unlock_and_destroy(lock_);
  lock_ = nullptr;
  locked_ = false;
  surfaces_.clear();
  // The protocol requires the unlock to be processed before the client may exit.
  if (auto done = display_.roundtrip(); !done) {
    display_.fail(done.error());
  }
}

void SessionLock::addOutput(std::uint32_t name, wl_output* output) {
  if (!lock_ || finished_) {
    return;
  }
  surfaces_.emplace_back(name, std::make_unique<LockSurface>(display_, delegate_, lock_, output));
}

void SessionLock::removeOutput(std::uint32_t name) {
  const auto found = std::find_if(surfaces_.begin(), surfaces_.end(),
                                  [name](const auto& entry) { return entry.first == name; });
  if (found == surfaces_.end()) {
    return;
  }
  const std::unique_ptr<Surface> surface = std::move(found->second);
  surfaces_.erase(found);
  static_cast<LockSurface&>(*surface).remove();
}

}  // namespace veyrune::graphics
