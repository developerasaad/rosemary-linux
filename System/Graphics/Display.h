// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstdint>
#include <functional>
#include <memory>

#include "Foundation/MainLoop.h"
#include "Foundation/Result.h"
#include "Graphics/Input.h"
#include "Graphics/Keyboard.h"
#include "Graphics/LayerSurface.h"
#include "Graphics/SessionLock.h"
#include "Graphics/Surface.h"

namespace veyrune::graphics {

class Renderer;
class WaylandSource;
struct Connection;

// The Wayland connection, its input devices and the renderer, on one main loop.
// Surfaces and locks created here must be destroyed before it.
class Display {
 public:
  // Called once when the connection or the GPU context is lost. Drawing cannot
  // continue, so the process should exit with an error.
  using FailureHandler = std::function<void(const foundation::Error&)>;

  // Connects to the compositor and creates the EGL context, or the software
  // renderer when VEYRUNE_RENDERER=software.
  static foundation::Result<std::unique_ptr<Display>> connect(foundation::MainLoop& loop,
                                                              FailureHandler onFailure);
  Display(const Display&) = delete;
  Display& operator=(const Display&) = delete;
  ~Display();

  std::unique_ptr<LayerSurface> createLayerSurface(const LayerOptions& options,
                                                   SurfaceDelegate& delegate);
  // Locks the session; the delegate paints the lock surface of every output.
  foundation::Result<std::unique_ptr<SessionLock>> lockSession(SurfaceDelegate& delegate,
                                                               LockCallbacks callbacks);
  // Sends what is queued and waits until the compositor handled it.
  foundation::Result<void> roundtrip();

 private:
  friend class Surface;
  friend class LayerSurface;
  friend class SessionLock;

  Display(foundation::MainLoop& loop, FailureHandler onFailure);
  foundation::Result<void> initialize();
  void bindGlobal(std::uint32_t name, const char* interface, std::uint32_t version);
  void removeGlobal(std::uint32_t name);
  void setSeatCapabilities(std::uint32_t capabilities);
  void listenToTouch();
  void listenToKeyboard();
  void cancelTouches();
  void releaseRead();
  void forget(const Surface& surface);
  void fail(const foundation::Error& error);

  foundation::MainLoop& loop_;
  FailureHandler onFailure_;
  bool failed_ = false;
  bool frameStats_ = false;
  std::unique_ptr<Connection> connection_;
  // Destroyed before the connection, which they use.
  std::unique_ptr<Renderer> renderer_;
  std::unique_ptr<WaylandSource> source_;
  TouchTracker<Surface> touches_;
  Keyboard keyboard_;
  Surface* keyboardFocus_ = nullptr;
  SessionLock* sessionLock_ = nullptr;
};

}  // namespace veyrune::graphics
