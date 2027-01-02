// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The session lock is the compositor's own state. While locked, everything but
// the lock surfaces is hidden behind an opaque backstop and gets no input,
// whatever becomes of the interface. Only setLocked(false), after the core
// authenticated the user, ends it: an unlock request of a lock client alone never
// does. The interface draws the lock screen over ext-session-lock-v1.
#include <algorithm>
#include <chrono>

#include "Graphics/Compositor/BackdropBlur.h"
#include "Graphics/Compositor/OutputState.h"
#include "Graphics/Compositor/Server.h"

namespace veyrune::graphics {

namespace {

// How long after an authentication the lock surfaces may stay, for the unlock
// transition, before they are removed.
constexpr std::chrono::milliseconds kUnlockTransition{1500};
// How far back home starts as the session unlocks onto it.
constexpr float kUnlockBehind = 0.6F;

}  // namespace

void Compositor::Impl::initializeLock() {
  lockManager = wlr_session_lock_manager_v1_create(display);
  listeners.newLock.connect(lockManager->events.new_lock, [this](void* data) {
    addLock(static_cast<wlr_session_lock_v1*>(data));
  });
}

void Compositor::Impl::addLock(wlr_session_lock_v1* handle) {
  // Only the interface sees the lock manager, and it locks only when told to.
  if (!locked || sessionLock) {
    wlr_session_lock_v1_destroy(handle);
    return;
  }
  sessionLock = std::make_unique<SessionLock>();
  sessionLock->handle = handle;
  sessionLock->newSurface.connect(handle->events.new_surface, [this](void* data) {
    addLockSurface(static_cast<wlr_session_lock_surface_v1*>(data));
  });
  sessionLock->unlock.connect(handle->events.unlock, [this](void*) {
    // After an authentication this ends the transition. While locked it is
    // ignored: the backstop stays and the client may lock again.
    removeLock();
  });
  sessionLock->destroy.connect(handle->events.destroy, [this](void*) { removeLock(); });
}

void Compositor::Impl::addLockSurface(wlr_session_lock_surface_v1* handle) {
  auto owned = std::make_unique<LockSurface>();
  LockSurface* surface = owned.get();
  surface->handle = handle;
  surface->tree = wlr_scene_subsurface_tree_create(lockTree, handle->surface);
  if (!surface->tree) {
    return;
  }
  surface->map.connect(handle->surface->events.map, [this](void*) {
    updateFocus();
    scheduleFrame();
  });
  surface->destroy.connect(handle->events.destroy, [this, surface](void*) {
    wlr_scene_node_destroy(&surface->tree->node);
    std::erase_if(sessionLock->surfaces,
                  [surface](const auto& each) { return each.get() == surface; });
    updateFocus();
  });
  // Before the first buffer, so that it is drawn at the display's scale at once.
  preferScale(handle->surface);
  const SkISize screen = logicalSize();
  wlr_session_lock_surface_v1_configure(handle, static_cast<std::uint32_t>(screen.width()),
                                        static_cast<std::uint32_t>(screen.height()));
  sessionLock->surfaces.push_back(std::move(owned));
}

// Takes the lock surfaces off the screen. The wlroots lock object may outlive
// this, inert, until its client destroys it.
void Compositor::Impl::removeLock() {
  if (!sessionLock) {
    return;
  }
  for (const auto& surface : sessionLock->surfaces) {
    wlr_scene_node_destroy(&surface->tree->node);
  }
  // Moved out first: destroying the listeners within their own signal is safe,
  // and nothing below may see a half removed lock.
  const std::unique_ptr<SessionLock> removed = std::move(sessionLock);
  unlockTimer.reset();
  updateFocus();
  scheduleFrame();
}

void Compositor::Impl::setLocked(bool value) {
  if (value == locked) {
    // Locked again, as after a session that could not start: the lock is shown.
    if (value && !lockPending) {
      loop.post([this] { delegate_.lockPresented(); });
    }
    return;
  }
  locked = value;
  cancelTouches();
  wlr_scene_node_set_enabled(&lockBackstop->node, value);
  for (wlr_scene_tree* tree : {backgroundTree, bottomTree, topTree, backdropTree, overlayTree,
                               keyboardTree, navigationTree}) {
    wlr_scene_node_set_enabled(&tree->node, !value);
  }
  updateBarTones();
  if (value) {
    unlockTimer.reset();
    // Nothing private remains on the stage or in a transition.
    stage->clear();
    homeHold.reset();
    setOverview(0, 0);
    backdropAsked = 0;
    backdropStrength = 0;
    backdrop->update(0, false);
    quickSwitch.reset();
    launch.reset();
    dismissed.reset();
    lockPending = true;
    lockSequence = output ? output->output->commit_seq : 0;
    if (!output || !displayOn) {
      // Nothing is shown, so nothing has to be waited for.
      lockPending = false;
      loop.post([this] { delegate_.lockPresented(); });
    }
  } else {
    lockPending = false;
    // A lock screen whose first frame is still on its way is told it is shown, so
    // that it can give the lock up as the protocol asks.
    if (sessionLock && !sessionLock->announced) {
      sessionLock->announced = true;
      wlr_session_lock_v1_send_locked(sessionLock->handle);
    }
    // The lock surfaces stay above for the transition into the session.
    unlockTimer = loop.after(kUnlockTransition, [this] {
      unlockTimer.reset();
      removeLock();
    });
    // Home comes forward as the lock leaves.
    if (front == Front::Home && options.mode == SessionMode::Session) {
      setBehind(kUnlockBehind);
      recedeHome(false);
    }
    // Locking took the cards off the screen.
    if (front == Front::Recents) {
      setOverview(0, 1);
      layoutRecents(foundation::Curve::spring(0.3F, 1.0F));
    }
  }
  channel->sendLocked(value);
  updateVisibility();
  updateFocus();
  scheduleFrame();
}

wlr_surface* Compositor::Impl::lockSurface() const {
  if (!sessionLock) {
    return nullptr;
  }
  for (const auto& surface : sessionLock->surfaces) {
    if (surface->handle->surface->mapped) {
      return surface->handle->surface;
    }
  }
  return nullptr;
}

}  // namespace veyrune::graphics
