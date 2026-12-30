// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <chrono>
#include <memory>
#include <optional>

#include "Foundation/MainLoop.h"
#include "Graphics/Damage.h"
#include "Graphics/FrameScheduler.h"
#include "Graphics/Input.h"
#include "include/core/SkRect.h"
#include "include/core/SkSize.h"

class SkCanvas;

namespace veyrune::graphics {

class Display;
class RenderTarget;
class Surface;
struct SurfaceProxies;

// What a surface shows and receives. onTouch, onKey, onTextInput and onClosed may
// destroy the surface; the other calls must not.
class SurfaceDelegate {
 public:
  virtual ~SurfaceDelegate() = default;
  // The surface has a new size, and is repainted entirely.
  virtual void onResize(Surface&) {}
  // A frame is due. Animations advance here, from the frame time.
  virtual void onFrame(Surface&, std::chrono::steady_clock::time_point) {}
  // Paints the surface in logical coordinates. Only damaged pixels change.
  virtual void onPaint(Surface&, SkCanvas&) = 0;
  virtual void onTouch(Surface&, const TouchEvent&) {}
  virtual void onKey(Surface&, const KeyEvent&) {}
  // The input method changed the text of a surface with text input enabled.
  virtual void onTextInput(Surface&, const TextInputEvent&) {}
  // The compositor removed the surface, or its output was unplugged.
  virtual void onClosed(Surface&) {}
  // The surface is being destroyed. Only its address may still be used.
  virtual void onDestroy(Surface&) {}
};

// A Wayland surface that Skia paints. It draws only when it is damaged or an
// animation asked for a frame, at most once for each frame callback. It must not
// outlive its Display or its delegate.
class Surface {
 public:
  Surface(const Surface&) = delete;
  Surface& operator=(const Surface&) = delete;
  virtual ~Surface();

  // The logical size, empty until the compositor configured the surface.
  SkISize size() const { return size_; }
  // Buffer pixels for each logical pixel, in 120ths.
  int scale120() const { return scale120_; }
  void invalidate() { invalidate(SkIRect::MakeSize(size_)); }
  void invalidate(const SkIRect& rect);
  // Asks for another frame, for a running animation.
  void requestFrame();
  // Asks for text input, which raises the on-screen keyboard, while the surface
  // has the keyboard focus; nullopt when no text field is focused.
  void setTextInput(std::optional<TextInputState> state);

 protected:
  Surface(Display& display, SurfaceDelegate& delegate);
  // The compositor set the size; subclasses acknowledge it first.
  void configure(SkISize size);
  void closed();

  Display& display_;
  std::unique_ptr<SurfaceProxies> proxies_;

 private:
  friend class Display;

  void setScale(int scale120);
  void applySize();
  void schedule();
  void draw();
  void awaitFrame();

  SurfaceDelegate& delegate_;
  // Declared after the protocol objects, so that it is destroyed before them.
  std::unique_ptr<RenderTarget> target_;
  FrameScheduler scheduler_;
  DamageHistory history_;
  SkISize size_ = SkISize::MakeEmpty();
  SkISize pixels_ = SkISize::MakeEmpty();
  int scale120_ = 120;
  foundation::Source drawTask_;
  std::optional<TextInputState> textInput_;
};

}  // namespace veyrune::graphics
