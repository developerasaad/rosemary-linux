// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The integrated compositor: outputs, input, application windows and the layers
// that the built-in interface paints, on wlroots. It knows nothing about what the
// layers show.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Foundation/MainLoop.h"
#include "Foundation/Result.h"
#include "Graphics/Content.h"
#include "Graphics/Input.h"
#include "include/core/SkRect.h"
#include "include/core/SkSize.h"

namespace veyrune::graphics {

// The stacking order of the layers, from the bottom. Application windows are
// between Screen and Bars.
enum class Band { Screen, Bars, Overlay, Keyboard };

// A rectangle of the output that a Content paints. It starts hidden.
class Layer {
 public:
  virtual ~Layer() = default;

  virtual void setBounds(const SkIRect& bounds) = 0;  // logical output coordinates
  virtual SkIRect bounds() const = 0;
  virtual void setVisible(bool visible) = 0;
  virtual bool visible() const = 0;
  virtual void damage(const SkIRect& local) = 0;
  virtual void requestFrame() = 0;
};

struct Window {
  std::uint64_t id = 0;
  std::string title;
  std::string appId;
  bool active = false;

  bool operator==(const Window&) const = default;
};

// What the owner of the compositor decides.
class CompositorDelegate {
 public:
  virtual ~CompositorDelegate() = default;

  // The output appeared or changed.
  virtual void outputChanged(SkISize size, float scale) = 0;
  // A hardware key. True when the system or a built-in view took it; otherwise it
  // goes to the focused application.
  virtual bool key(const KeyEvent& event) = 0;
  // The user touched the screen or pressed a key. False to drop the input, as
  // while the display is off.
  virtual bool userInput() = 0;
  virtual void windowsChanged() = 0;
  // Whether a focused application asks for text input.
  virtual void textInputChanged() = 0;
};

class Compositor {
 public:
  struct Options {
    float scale = 1;   // buffer pixels for each logical pixel
    bool x11 = false;  // also run X11 applications, through Xwayland
  };

  // Creates the backend and the renderer and opens the Wayland socket. The
  // delegate and the loop must outlive the compositor.
  static foundation::Result<std::unique_ptr<Compositor>> create(foundation::MainLoop& loop,
                                                                CompositorDelegate& delegate,
                                                                Options options);
  ~Compositor();
  Compositor(const Compositor&) = delete;
  Compositor& operator=(const Compositor&) = delete;

  // Starts the backend, which reports the output to the delegate.
  foundation::Result<void> start();
  const std::string& socket() const;
  // The X11 display for applications; empty without Xwayland.
  std::string x11Display() const;

  // content must outlive the layer, and the layer the compositor.
  std::unique_ptr<Layer> createLayer(Band band, Content& content);

  void setDisplayOn(bool on);
  bool displayOn() const;

  // While locked, applications are neither shown nor given any input.
  void setLocked(bool locked);
  // Where application windows are shown.
  void setWindowArea(const SkIRect& area);
  // Hidden windows have no focus, as while a built-in screen is in front.
  void setWindowsVisible(bool visible);
  // For the opening transition of a window: its distance below its place and its
  // opacity.
  void setWindowTransition(float offset, float opacity);
  std::vector<Window> windows() const;
  void activate(std::uint64_t id);
  // Asks the application to close the window.
  void close(std::uint64_t id);

  bool textInputWanted() const;
  // A key of the on-screen keyboard, for the focused application.
  void type(const KeyEvent& event);

  void setClipboard(std::string text);
  // Calls done with the text of the selection, or with an empty string.
  void readClipboard(std::function<void(std::string)> done);

  // An application keeps the display awake, as a video player does.
  bool idleInhibited() const;

  // Delivers a touch to the layers and windows as the touchscreen would, for the
  // test control of VEYRUNE_CONTROL.
  void injectTouch(const TouchEvent& event);

  struct Impl;

 private:
  explicit Compositor(std::unique_ptr<Impl> impl);

  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::graphics
