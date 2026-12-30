// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// A small Wayland client for the compositor tests. Test code only: it is not
// packaged. One object is one connection, so one client to the compositor.

#pragma once

#include <ext-session-lock-v1-client-protocol.h>
#include <input-method-unstable-v2-client-protocol.h>
#include <text-input-unstable-v3-client-protocol.h>
#include <virtual-keyboard-unstable-v1-client-protocol.h>
#include <wayland-client.h>
#include <wlr-foreign-toplevel-management-unstable-v1-client-protocol.h>
#include <wlr-output-power-management-unstable-v1-client-protocol.h>
#include <wlr-screencopy-unstable-v1-client-protocol.h>
#include <wlr-virtual-pointer-unstable-v1-client-protocol.h>
#include <xdg-shell-client-protocol.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

// wlr-layer-shell names a parameter `namespace`, a C++ keyword.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wkeyword-macro"
#define namespace namespace_
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#undef namespace
#pragma clang diagnostic pop
// After the wlr headers above, whose interfaces it refers to.
#include "phosh-private-client-protocol.h"

namespace veyrune::test {

constexpr std::uint32_t kRed = 0x00ff0000;
constexpr std::uint32_t kGreen = 0x0000ff00;
constexpr std::uint32_t kBlue = 0x000000ff;
constexpr std::uint32_t kYellow = 0x00ffff00;

// What the compositor delivered to a client.
struct Input {
  wl_surface* pointerFocus = nullptr;
  wl_surface* keyboardFocus = nullptr;
  int buttons = 0;
  int keys = 0;
  int textEnters = 0;

  // Forgets the events counted so far. The focus stays as it is.
  void resetCounts() { buttons = keys = 0; }
};

// Pixels of an output by colour. Grey pixels, such as the cursor, count as none.
struct Picture {
  std::size_t red = 0;
  std::size_t green = 0;
  std::size_t blue = 0;
  std::size_t yellow = 0;
  // Black pixels in the last two columns and rows, which no surface drew.
  std::size_t uncovered = 0;

  // Whether anything in an application's colours is visible.
  [[nodiscard]] bool showsApplications() const { return red + green + yellow > 0; }
};

// Calls `step` until it returns true or ten seconds pass.
[[nodiscard]] bool waitFor(const std::function<bool()>& step);

class Client {
 public:
  Client();
  ~Client();
  Client(const Client&) = delete;
  Client& operator=(const Client&) = delete;

  // False after a protocol error or a lost connection.
  bool roundtrip();
  [[nodiscard]] bool hasGlobal(const std::string& interface) const;

  // Captures the first output.
  [[nodiscard]] Picture capture();
  // Whether the compositor hands out the content of a toplevel.
  [[nodiscard]] bool thumbnail(zwlr_foreign_toplevel_handle_v1* handle);

  wl_buffer* buffer(int width, int height, std::uint32_t colour);

  wl_display* display = nullptr;
  wl_compositor* compositor = nullptr;
  wl_shm* shm = nullptr;
  wl_seat* seat = nullptr;
  wl_output* output = nullptr;
  xdg_wm_base* wmBase = nullptr;
  zwlr_layer_shell_v1* layerShell = nullptr;
  zwlr_screencopy_manager_v1* screencopy = nullptr;
  zwlr_foreign_toplevel_manager_v1* toplevels = nullptr;
  zwlr_output_power_manager_v1* outputPower = nullptr;
  ext_session_lock_manager_v1* lockManager = nullptr;
  zwp_virtual_keyboard_manager_v1* keyboardManager = nullptr;
  zwlr_virtual_pointer_manager_v1* pointerManager = nullptr;
  zwp_input_method_manager_v2* inputMethods = nullptr;
  zwp_text_input_manager_v3* textInputs = nullptr;
  // Only one client may bind phosh-private, so thumbnail() binds it on first use.
  wl_registry* registry = nullptr;
  std::uint32_t phoshName = 0;
  phosh_private* phosh = nullptr;

  Input input;
  std::vector<zwlr_foreign_toplevel_handle_v1*> toplevelHandles;

  std::map<std::string, std::uint32_t> globals;  // interface to version
  wl_pointer* pointer = nullptr;
  wl_keyboard* keyboard = nullptr;
};

// An xdg toplevel filled with one colour.
class Toplevel {
 public:
  Toplevel(Client& client, std::uint32_t colour);

  wl_surface* surface = nullptr;
  xdg_surface* xdg = nullptr;
  xdg_toplevel* toplevel = nullptr;
  int width = 0;
  int height = 0;

 private:
  Client& client_;
  std::uint32_t colour_;
};

// A popup of a toplevel that asks for a grab, as a menu does.
class Popup {
 public:
  Popup(Client& client, Toplevel& parent, std::uint32_t colour);

  wl_surface* surface = nullptr;
  bool dismissed = false;

 private:
  Client& client_;
  std::uint32_t colour_;
};

class LayerSurface {
 public:
  // A bar at the bottom edge with an exclusive zone of its height.
  LayerSurface(Client& client, std::uint32_t layer, std::uint32_t colour, int height,
               bool keyboardInteractive);

  wl_surface* surface = nullptr;

 private:
  Client& client_;
  std::uint32_t colour_;
};

class Lock {
 public:
  explicit Lock(Client& client);
  // Unlocks. Destroying the Client instead leaves the session locked.
  void unlock();

  wl_surface* surface = nullptr;
  bool locked = false;
  bool finished = false;
  int width = 0;
  int height = 0;

 private:
  Client& client_;
  ext_session_lock_v1* lock_ = nullptr;
};

// Virtual keyboard and pointer of one client.
class Injector {
 public:
  Injector(Client& client, int width, int height);

  // Press and release of the A key.
  void key();
  void click(int x, int y);

 private:
  Client& client_;
  zwp_virtual_keyboard_v1* keyboard_ = nullptr;
  zwlr_virtual_pointer_v1* pointer_ = nullptr;
  std::uint32_t time_ = 0;
  int width_;
  int height_;
};

}  // namespace veyrune::test
