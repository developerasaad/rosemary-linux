// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>

#include "Foundation/MainLoop.h"
#include "Foundation/Result.h"
#include "Graphics/IdleTimer.h"
#include "Graphics/Input.h"
#include "Graphics/Keyboard.h"
#include "Graphics/LayerSurface.h"
#include "Graphics/OutputPower.h"
#include "Graphics/SessionLock.h"
#include "Graphics/Surface.h"
#include "Graphics/Toplevels.h"

namespace veyrune::graphics {

class Renderer;
class WaylandSource;
struct Connection;

// Byte limits of Skia's caches in a process that uses a Display: rasterised
// glyphs, decoded images in memory, and on the GPU the glyph atlas and all
// resources together.
inline constexpr std::size_t kGlyphCacheBytes = 8 * 1024 * 1024;
inline constexpr std::size_t kImageCacheBytes = 32 * 1024 * 1024;
inline constexpr std::size_t kGlyphAtlasBytes = 8 * 1024 * 1024;
inline constexpr std::size_t kGpuCacheBytes = 64 * 1024 * 1024;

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
  // Reports when the user has been idle for timeout. Fails without
  // ext-idle-notify-v1 or a seat.
  foundation::Result<std::unique_ptr<IdleTimer>> createIdleTimer(std::chrono::milliseconds timeout,
                                                                 IdleTimer::Callbacks callbacks);
  // Switches the displays off and on. Fails without
  // wlr-output-power-management, and while another one exists.
  foundation::Result<std::unique_ptr<OutputPower>> createOutputPower(OutputPower::Changed changed);
  // Follows the windows of the applications; changed is called as they change.
  // Fails without wlr-foreign-toplevel-management or a seat.
  foundation::Result<std::unique_ptr<Toplevels>> createToplevels(std::function<void()> changed);

  // Sends what is queued and waits until the compositor handled it.
  foundation::Result<void> roundtrip();

 private:
  friend class Surface;
  friend class LayerSurface;
  friend class SessionLock;
  friend class OutputPower;

  Display(foundation::MainLoop& loop, FailureHandler onFailure);
  foundation::Result<void> initialize();
  void bindGlobal(std::uint32_t name, const char* interface, std::uint32_t version);
  void removeGlobal(std::uint32_t name);
  void setSeatCapabilities(std::uint32_t capabilities);
  void listenToTouch();
  void listenToKeyboard();
  void cancelTouches();
  void createTextInput();
  void updateTextInput(const Surface& surface);
  void sendTextInput();
  void repeatKey(std::uint32_t code, std::chrono::milliseconds delay);
  void stopRepeat();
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
  // wl_keyboard leaves key repeat to the client.
  std::int32_t repeatRate_ = 25;    // per second, 0 for none
  std::int32_t repeatDelay_ = 600;  // milliseconds
  std::uint32_t repeatCode_ = 0;
  foundation::Source repeatTimer_;
  // The surface that text input is for, and whether it was enabled there.
  Surface* textFocus_ = nullptr;
  bool textEnabled_ = false;
  TextInputUpdate textUpdate_;
  SessionLock* sessionLock_ = nullptr;
  OutputPower* outputPower_ = nullptr;
};

}  // namespace veyrune::graphics
