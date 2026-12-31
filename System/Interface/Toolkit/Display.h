// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// A client's connection to the compositor: its globals, the seat's input, routed
// to the surface it is meant for, the clipboard, and the EGL and Skia contexts
// that its surfaces share. Surfaces must not outlive their display.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

#include "Foundation/MainLoop.h"
#include "Foundation/Result.h"

struct ext_session_lock_manager_v1;
struct wl_display;
struct wl_output;
struct wl_registry;
struct wl_seat;
struct wl_shm;

namespace veyrune::toolkit {

class Surface;

class Display {
 public:
  // Offered each global that the toolkit does not use itself.
  using Binder = std::function<void(wl_registry*, std::uint32_t name, std::string_view interface,
                                    std::uint32_t version)>;

  struct Options {
    // Text input for applications, through text-input-v3. The system's interface
    // is the input method instead and types into its own surfaces itself.
    bool textInput = true;
    Binder binder = {};
  };

  static foundation::Result<std::unique_ptr<Display>> connect(foundation::MainLoop& loop,
                                                              Options options);
  ~Display();
  Display(const Display&) = delete;
  Display& operator=(const Display&) = delete;

  foundation::MainLoop& loop() const;
  wl_display* connection() const;
  wl_seat* seat() const;
  wl_shm* shm() const;
  // Null without a session lock manager, as for applications.
  ext_session_lock_manager_v1* lockManager() const;
  wl_output* output() const;
  // Waits until the compositor has handled every request.
  void roundtrip();

  void copy(std::string text);
  // Calls done with the clipboard's text; not called when it holds none.
  void paste(std::function<void(std::string)> done);

  struct Impl;

 private:
  friend class Surface;
  explicit Display(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::toolkit
