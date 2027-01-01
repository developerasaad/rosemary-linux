// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// A client's connection to the compositor: its globals, the seat's input, routed
// to the surface it is meant for, the clipboard, and the EGL and Skia contexts
// that its surfaces share. Surfaces must not outlive their display.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "Foundation/MainLoop.h"
#include "Foundation/Result.h"
#include "include/core/SkRefCnt.h"

class SkImage;
struct ext_session_lock_manager_v1;
struct wl_buffer;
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

  // The image in a shared memory buffer, or null. The caller destroys it.
  wl_buffer* buffer(const sk_sp<SkImage>& image) const;

  void copy(std::string text);
  // Calls done with the clipboard's text; not called when it holds none.
  void paste(std::function<void(std::string)> done);
  // Offers the selection in several formats, by MIME type.
  void offer(std::map<std::string, std::string> formats);
  // The MIME types of the selection, as the client last saw it: while it has the
  // keyboard focus, the clipboard's.
  const std::vector<std::string>& selectionTypes() const;
  // Calls done with the selection in this type; not called when it has none.
  void read(const std::string& type, std::function<void(std::string)> done);
  void setOnSelection(std::function<void()> callback);

  struct Impl;

 private:
  friend class Surface;
  explicit Display(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::toolkit
