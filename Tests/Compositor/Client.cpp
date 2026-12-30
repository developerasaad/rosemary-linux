// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Client.h"

#include <linux/input-event-codes.h>
#include <sys/mman.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <thread>

namespace veyrune::test {
namespace {

void require(bool condition, const char* what) {
  if (!condition) throw std::runtime_error(what);
}

// An anonymous file of `size` bytes and its mapping.
struct SharedMemory {
  explicit SharedMemory(std::size_t bytes) : size(bytes), fd(memfd_create("test", MFD_CLOEXEC)) {
    require(fd >= 0 && ftruncate(fd, static_cast<off_t>(size)) == 0, "memfd");
    data = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    require(data != MAP_FAILED, "mmap");
  }
  ~SharedMemory() {
    munmap(data, size);
    close(fd);
  }
  SharedMemory(const SharedMemory&) = delete;
  SharedMemory& operator=(const SharedMemory&) = delete;

  std::size_t size;
  int fd;
  void* data = nullptr;
};

wl_buffer* createBuffer(wl_shm* shm, const SharedMemory& memory, int width, int height, int stride,
                        std::uint32_t format) {
  wl_shm_pool* pool = wl_shm_create_pool(shm, memory.fd, static_cast<std::int32_t>(memory.size));
  wl_buffer* buffer = wl_shm_pool_create_buffer(pool, 0, width, height, stride, format);
  wl_shm_pool_destroy(pool);
  return buffer;
}

const wl_pointer_listener* pointerListener() {
  static const wl_pointer_listener listener = [] {
    wl_pointer_listener l{};
    l.enter = [](void* data, wl_pointer*, std::uint32_t, wl_surface* surface, wl_fixed_t,
                 wl_fixed_t) { static_cast<Client*>(data)->input.pointerFocus = surface; };
    l.leave = [](void* data, wl_pointer*, std::uint32_t, wl_surface*) {
      static_cast<Client*>(data)->input.pointerFocus = nullptr;
    };
    l.motion = [](void*, wl_pointer*, std::uint32_t, wl_fixed_t, wl_fixed_t) {};
    l.button = [](void* data, wl_pointer*, std::uint32_t, std::uint32_t, std::uint32_t,
                  std::uint32_t) { ++static_cast<Client*>(data)->input.buttons; };
    l.axis = [](void*, wl_pointer*, std::uint32_t, std::uint32_t, wl_fixed_t) {};
    l.frame = [](void*, wl_pointer*) {};
    l.axis_source = [](void*, wl_pointer*, std::uint32_t) {};
    l.axis_stop = [](void*, wl_pointer*, std::uint32_t, std::uint32_t) {};
    l.axis_discrete = [](void*, wl_pointer*, std::uint32_t, std::int32_t) {};
    return l;
  }();
  return &listener;
}

const wl_keyboard_listener* keyboardListener() {
  static const wl_keyboard_listener listener = [] {
    wl_keyboard_listener l{};
    l.keymap = [](void*, wl_keyboard*, std::uint32_t, std::int32_t fd, std::uint32_t) {
      close(fd);
    };
    l.enter = [](void* data, wl_keyboard*, std::uint32_t, wl_surface* surface, wl_array*) {
      static_cast<Client*>(data)->input.keyboardFocus = surface;
    };
    l.leave = [](void* data, wl_keyboard*, std::uint32_t, wl_surface*) {
      static_cast<Client*>(data)->input.keyboardFocus = nullptr;
    };
    l.key = [](void* data, wl_keyboard*, std::uint32_t, std::uint32_t, std::uint32_t,
               std::uint32_t) { ++static_cast<Client*>(data)->input.keys; };
    l.modifiers = [](void*, wl_keyboard*, std::uint32_t, std::uint32_t, std::uint32_t,
                     std::uint32_t, std::uint32_t) {};
    l.repeat_info = [](void*, wl_keyboard*, std::int32_t, std::int32_t) {};
    return l;
  }();
  return &listener;
}

const wl_seat_listener* seatListener() {
  static const wl_seat_listener listener = [] {
    wl_seat_listener l{};
    l.capabilities = [](void* data, wl_seat* seat, std::uint32_t capabilities) {
      auto* client = static_cast<Client*>(data);
      if ((capabilities & WL_SEAT_CAPABILITY_POINTER) && !client->pointer) {
        client->pointer = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(client->pointer, pointerListener(), client);
      }
      if ((capabilities & WL_SEAT_CAPABILITY_KEYBOARD) && !client->keyboard) {
        client->keyboard = wl_seat_get_keyboard(seat);
        wl_keyboard_add_listener(client->keyboard, keyboardListener(), client);
      }
    };
    l.name = [](void*, wl_seat*, const char*) {};
    return l;
  }();
  return &listener;
}

const xdg_wm_base_listener* wmBaseListener() {
  static const xdg_wm_base_listener listener = [] {
    xdg_wm_base_listener l{};
    l.ping = [](void*, xdg_wm_base* base, std::uint32_t serial) { xdg_wm_base_pong(base, serial); };
    return l;
  }();
  return &listener;
}

const zwlr_foreign_toplevel_handle_v1_listener* handleListener() {
  static const zwlr_foreign_toplevel_handle_v1_listener listener = [] {
    zwlr_foreign_toplevel_handle_v1_listener l{};
    l.title = [](void*, zwlr_foreign_toplevel_handle_v1*, const char*) {};
    l.app_id = [](void*, zwlr_foreign_toplevel_handle_v1*, const char*) {};
    l.output_enter = [](void*, zwlr_foreign_toplevel_handle_v1*, wl_output*) {};
    l.output_leave = [](void*, zwlr_foreign_toplevel_handle_v1*, wl_output*) {};
    l.state = [](void*, zwlr_foreign_toplevel_handle_v1*, wl_array*) {};
    l.done = [](void*, zwlr_foreign_toplevel_handle_v1*) {};
    l.closed = [](void* data, zwlr_foreign_toplevel_handle_v1* handle) {
      std::erase(static_cast<Client*>(data)->toplevelHandles, handle);
    };
    return l;
  }();
  return &listener;
}

const zwlr_foreign_toplevel_manager_v1_listener* toplevelManagerListener() {
  static const zwlr_foreign_toplevel_manager_v1_listener listener = [] {
    zwlr_foreign_toplevel_manager_v1_listener l{};
    l.toplevel = [](void* data, zwlr_foreign_toplevel_manager_v1*,
                    zwlr_foreign_toplevel_handle_v1* handle) {
      static_cast<Client*>(data)->toplevelHandles.push_back(handle);
      zwlr_foreign_toplevel_handle_v1_add_listener(handle, handleListener(), data);
    };
    l.finished = [](void*, zwlr_foreign_toplevel_manager_v1*) {};
    return l;
  }();
  return &listener;
}

template <typename T>
T* bindGlobal(wl_registry* registry, std::uint32_t name, const wl_interface* interface,
              std::uint32_t version) {
  return static_cast<T*>(wl_registry_bind(registry, name, interface, version));
}

void handleGlobal(void* data, wl_registry* registry, std::uint32_t name, const char* interface,
                  std::uint32_t version) {
  auto* client = static_cast<Client*>(data);
  const std::string id = interface;
  client->globals[id] = version;

  if (id == wl_compositor_interface.name) {
    client->compositor = bindGlobal<wl_compositor>(registry, name, &wl_compositor_interface, 4);
  } else if (id == wl_shm_interface.name) {
    client->shm = bindGlobal<wl_shm>(registry, name, &wl_shm_interface, 1);
  } else if (id == wl_seat_interface.name) {
    client->seat = bindGlobal<wl_seat>(registry, name, &wl_seat_interface, 5);
    wl_seat_add_listener(client->seat, seatListener(), client);
  } else if (id == wl_output_interface.name && !client->output) {
    client->output = bindGlobal<wl_output>(registry, name, &wl_output_interface, 1);
  } else if (id == xdg_wm_base_interface.name) {
    client->wmBase = bindGlobal<xdg_wm_base>(registry, name, &xdg_wm_base_interface, 1);
    xdg_wm_base_add_listener(client->wmBase, wmBaseListener(), client);
  } else if (id == zwlr_layer_shell_v1_interface.name) {
    client->layerShell =
        bindGlobal<zwlr_layer_shell_v1>(registry, name, &zwlr_layer_shell_v1_interface, 1);
  } else if (id == zwlr_screencopy_manager_v1_interface.name) {
    client->screencopy = bindGlobal<zwlr_screencopy_manager_v1>(
        registry, name, &zwlr_screencopy_manager_v1_interface, 1);
  } else if (id == zwlr_foreign_toplevel_manager_v1_interface.name) {
    client->toplevels = bindGlobal<zwlr_foreign_toplevel_manager_v1>(
        registry, name, &zwlr_foreign_toplevel_manager_v1_interface, 1);
    zwlr_foreign_toplevel_manager_v1_add_listener(client->toplevels, toplevelManagerListener(),
                                                  client);
  } else if (id == zwlr_output_power_manager_v1_interface.name) {
    client->outputPower = bindGlobal<zwlr_output_power_manager_v1>(
        registry, name, &zwlr_output_power_manager_v1_interface, 1);
  } else if (id == ext_session_lock_manager_v1_interface.name) {
    client->lockManager = bindGlobal<ext_session_lock_manager_v1>(
        registry, name, &ext_session_lock_manager_v1_interface, 1);
  } else if (id == zwp_virtual_keyboard_manager_v1_interface.name) {
    client->keyboardManager = bindGlobal<zwp_virtual_keyboard_manager_v1>(
        registry, name, &zwp_virtual_keyboard_manager_v1_interface, 1);
  } else if (id == zwlr_virtual_pointer_manager_v1_interface.name) {
    client->pointerManager = bindGlobal<zwlr_virtual_pointer_manager_v1>(
        registry, name, &zwlr_virtual_pointer_manager_v1_interface, 1);
  } else if (id == zwp_input_method_manager_v2_interface.name) {
    client->inputMethods = bindGlobal<zwp_input_method_manager_v2>(
        registry, name, &zwp_input_method_manager_v2_interface, 1);
  } else if (id == zwp_text_input_manager_v3_interface.name) {
    client->textInputs = bindGlobal<zwp_text_input_manager_v3>(
        registry, name, &zwp_text_input_manager_v3_interface, 1);
  } else if (id == phosh_private_interface.name) {
    client->phoshName = name;
  }
}

const wl_registry_listener* registryListener() {
  static const wl_registry_listener listener = [] {
    wl_registry_listener l{};
    l.global = handleGlobal;
    l.global_remove = [](void*, wl_registry*, std::uint32_t) {};
    return l;
  }();
  return &listener;
}

// The state of one screencopy frame.
struct Frame {
  std::uint32_t format = 0;
  int width = 0;
  int height = 0;
  int stride = 0;
  bool announced = false;
  bool ready = false;
  bool failed = false;
};

const zwlr_screencopy_frame_v1_listener* frameListener() {
  static const zwlr_screencopy_frame_v1_listener listener = [] {
    zwlr_screencopy_frame_v1_listener l{};
    l.buffer = [](void* data, zwlr_screencopy_frame_v1*, std::uint32_t format, std::uint32_t width,
                  std::uint32_t height, std::uint32_t stride) {
      auto* frame = static_cast<Frame*>(data);
      frame->format = format;
      frame->width = static_cast<int>(width);
      frame->height = static_cast<int>(height);
      frame->stride = static_cast<int>(stride);
      frame->announced = true;
    };
    l.flags = [](void*, zwlr_screencopy_frame_v1*, std::uint32_t) {};
    l.ready = [](void* data, zwlr_screencopy_frame_v1*, std::uint32_t, std::uint32_t,
                 std::uint32_t) { static_cast<Frame*>(data)->ready = true; };
    l.failed = [](void* data, zwlr_screencopy_frame_v1*) {
      static_cast<Frame*>(data)->failed = true;
    };
    return l;
  }();
  return &listener;
}

}  // namespace

bool waitFor(const std::function<bool()>& step) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  while (std::chrono::steady_clock::now() < deadline) {
    if (step()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  return false;
}

Client::Client() : display(wl_display_connect(nullptr)) {
  require(display != nullptr, "cannot connect to the compositor");
  registry = wl_display_get_registry(display);
  wl_registry_add_listener(registry, registryListener(), this);
  // The globals, then the events that binding them causes.
  require(roundtrip() && roundtrip(), "no globals");
}

Client::~Client() { wl_display_disconnect(display); }

bool Client::roundtrip() { return wl_display_roundtrip(display) >= 0; }

bool Client::hasGlobal(const std::string& interface) const { return globals.contains(interface); }

wl_buffer* Client::buffer(int width, int height, std::uint32_t colour) {
  const int stride = width * 4;
  SharedMemory memory(static_cast<std::size_t>(stride) * static_cast<std::size_t>(height));
  auto* pixels = static_cast<std::uint32_t*>(memory.data);
  std::fill_n(pixels, memory.size / 4, colour);
  return createBuffer(shm, memory, width, height, stride, WL_SHM_FORMAT_XRGB8888);
}

Picture Client::capture() {
  Frame frame;
  zwlr_screencopy_frame_v1* copy = zwlr_screencopy_manager_v1_capture_output(screencopy, 0, output);
  zwlr_screencopy_frame_v1_add_listener(copy, frameListener(), &frame);
  require(
      waitFor([&] { return roundtrip() && (frame.announced || frame.failed); }) && frame.announced,
      "screencopy offered no buffer");
  const bool bgr = frame.format == WL_SHM_FORMAT_XBGR8888 || frame.format == WL_SHM_FORMAT_ABGR8888;
  require(bgr || frame.format == WL_SHM_FORMAT_XRGB8888 || frame.format == WL_SHM_FORMAT_ARGB8888,
          "unexpected screencopy format");
  SharedMemory memory(static_cast<std::size_t>(frame.stride) *
                      static_cast<std::size_t>(frame.height));
  wl_buffer* target =
      createBuffer(shm, memory, frame.width, frame.height, frame.stride, frame.format);
  zwlr_screencopy_frame_v1_copy(copy, target);
  require(waitFor([&] { return roundtrip() && (frame.ready || frame.failed); }) && frame.ready,
          "screencopy failed");

  Picture picture;
  const auto* bytes = static_cast<const std::uint8_t*>(memory.data);
  for (int y = 0; y < frame.height; ++y) {
    const std::uint8_t* row = bytes + static_cast<std::ptrdiff_t>(y) * frame.stride;
    for (int x = 0; x < frame.width; ++x) {
      const int red = row[4 * x + (bgr ? 0 : 2)];
      const int green = row[4 * x + 1];
      const int blue = row[4 * x + (bgr ? 2 : 0)];
      const int highest = std::max({red, green, blue});
      if (highest == 0 && (x >= frame.width - 2 || y >= frame.height - 2)) ++picture.uncovered;
      if (highest - std::min({red, green, blue}) <= 32) continue;  // black, grey or white
      if (red > 32 && green > 32 && 2 * blue < highest) {
        ++picture.yellow;
      } else if (red == highest && red > 32) {
        ++picture.red;
      } else if (green == highest && green > 32) {
        ++picture.green;
      } else if (blue == highest) {
        ++picture.blue;
      }
    }
  }
  zwlr_screencopy_frame_v1_destroy(copy);
  wl_buffer_destroy(target);
  return picture;
}

bool Client::thumbnail(zwlr_foreign_toplevel_handle_v1* handle) {
  if (!phosh) phosh = bindGlobal<phosh_private>(registry, phoshName, &phosh_private_interface, 7);
  Frame frame;
  zwlr_screencopy_frame_v1* copy = phosh_private_get_thumbnail(phosh, handle, 100, 100);
  zwlr_screencopy_frame_v1_add_listener(copy, frameListener(), &frame);
  require(waitFor([&] { return roundtrip() && (frame.announced || frame.failed); }),
          "no answer to the thumbnail request");
  if (frame.failed) return false;
  SharedMemory memory(static_cast<std::size_t>(frame.stride) *
                      static_cast<std::size_t>(frame.height));
  wl_buffer* target =
      createBuffer(shm, memory, frame.width, frame.height, frame.stride, frame.format);
  zwlr_screencopy_frame_v1_copy(copy, target);
  require(waitFor([&] { return roundtrip() && (frame.ready || frame.failed); }),
          "no thumbnail result");
  zwlr_screencopy_frame_v1_destroy(copy);
  wl_buffer_destroy(target);
  return frame.ready;
}

Toplevel::Toplevel(Client& client, std::uint32_t colour) : client_(client), colour_(colour) {
  static const xdg_surface_listener surfaceListener = [] {
    xdg_surface_listener l{};
    l.configure = [](void* data, xdg_surface* xdg, std::uint32_t serial) {
      auto* self = static_cast<Toplevel*>(data);
      xdg_surface_ack_configure(xdg, serial);
      const int width = self->width > 0 ? self->width : 100;
      const int height = self->height > 0 ? self->height : 100;
      wl_surface_attach(self->surface, self->client_.buffer(width, height, self->colour_), 0, 0);
      wl_surface_damage(self->surface, 0, 0, width, height);
      wl_surface_commit(self->surface);
    };
    return l;
  }();
  static const xdg_toplevel_listener toplevelListener = [] {
    xdg_toplevel_listener l{};
    l.configure = [](void* data, xdg_toplevel*, std::int32_t width, std::int32_t height,
                     wl_array*) {
      auto* self = static_cast<Toplevel*>(data);
      self->width = width;
      self->height = height;
    };
    l.close = [](void*, xdg_toplevel*) {};
    return l;
  }();
  surface = wl_compositor_create_surface(client.compositor);
  xdg = xdg_wm_base_get_xdg_surface(client.wmBase, surface);
  xdg_surface_add_listener(xdg, &surfaceListener, this);
  toplevel = xdg_surface_get_toplevel(xdg);
  xdg_toplevel_add_listener(toplevel, &toplevelListener, this);
  wl_surface_commit(surface);
}

Popup::Popup(Client& client, Toplevel& parent, std::uint32_t colour)
    : client_(client), colour_(colour) {
  static const xdg_surface_listener surfaceListener = [] {
    xdg_surface_listener l{};
    l.configure = [](void* data, xdg_surface* xdg, std::uint32_t serial) {
      auto* self = static_cast<Popup*>(data);
      xdg_surface_ack_configure(xdg, serial);
      if (self->dismissed) return;
      wl_surface_attach(self->surface, self->client_.buffer(200, 200, self->colour_), 0, 0);
      wl_surface_commit(self->surface);
    };
    return l;
  }();
  static const xdg_popup_listener popupListener = [] {
    xdg_popup_listener l{};
    l.configure = [](void*, xdg_popup*, std::int32_t, std::int32_t, std::int32_t, std::int32_t) {};
    l.popup_done = [](void* data, xdg_popup*) { static_cast<Popup*>(data)->dismissed = true; };
    return l;
  }();
  xdg_positioner* positioner = xdg_wm_base_create_positioner(client.wmBase);
  xdg_positioner_set_size(positioner, 200, 200);
  xdg_positioner_set_anchor_rect(positioner, 0, 0, 10, 10);
  surface = wl_compositor_create_surface(client.compositor);
  xdg_surface* xdg = xdg_wm_base_get_xdg_surface(client.wmBase, surface);
  xdg_surface_add_listener(xdg, &surfaceListener, this);
  xdg_popup* popup = xdg_surface_get_popup(xdg, parent.xdg, positioner);
  xdg_popup_add_listener(popup, &popupListener, this);
  xdg_popup_grab(popup, client.seat, 0);
  wl_surface_commit(surface);
  xdg_positioner_destroy(positioner);
}

LayerSurface::LayerSurface(Client& client, std::uint32_t layer, std::uint32_t colour, int height,
                           bool keyboardInteractive)
    : client_(client), colour_(colour) {
  static const zwlr_layer_surface_v1_listener listener = [] {
    zwlr_layer_surface_v1_listener l{};
    l.configure = [](void* data, zwlr_layer_surface_v1* layerSurface, std::uint32_t serial,
                     std::uint32_t width, std::uint32_t configuredHeight) {
      auto* self = static_cast<LayerSurface*>(data);
      zwlr_layer_surface_v1_ack_configure(layerSurface, serial);
      wl_surface_attach(self->surface,
                        self->client_.buffer(static_cast<int>(width),
                                             static_cast<int>(configuredHeight), self->colour_),
                        0, 0);
      wl_surface_commit(self->surface);
    };
    l.closed = [](void*, zwlr_layer_surface_v1*) {};
    return l;
  }();
  surface = wl_compositor_create_surface(client.compositor);
  zwlr_layer_surface_v1* layerSurface = zwlr_layer_shell_v1_get_layer_surface(
      client.layerShell, surface, client.output, layer, "test");
  zwlr_layer_surface_v1_add_listener(layerSurface, &listener, this);
  zwlr_layer_surface_v1_set_anchor(layerSurface, ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
                                                     ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT |
                                                     ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM);
  zwlr_layer_surface_v1_set_size(layerSurface, 0, static_cast<std::uint32_t>(height));
  zwlr_layer_surface_v1_set_exclusive_zone(layerSurface, height);
  zwlr_layer_surface_v1_set_keyboard_interactivity(layerSurface, keyboardInteractive ? 1 : 0);
  wl_surface_commit(surface);
}

Lock::Lock(Client& client) : client_(client) {
  static const ext_session_lock_v1_listener lockListener = [] {
    ext_session_lock_v1_listener l{};
    l.locked = [](void* data, ext_session_lock_v1*) { static_cast<Lock*>(data)->locked = true; };
    l.finished = [](void* data, ext_session_lock_v1*) {
      static_cast<Lock*>(data)->finished = true;
    };
    return l;
  }();
  static const ext_session_lock_surface_v1_listener surfaceListener = [] {
    ext_session_lock_surface_v1_listener l{};
    l.configure = [](void* data, ext_session_lock_surface_v1* lockSurface, std::uint32_t serial,
                     std::uint32_t width, std::uint32_t height) {
      auto* self = static_cast<Lock*>(data);
      self->width = static_cast<int>(width);
      self->height = static_cast<int>(height);
      ext_session_lock_surface_v1_ack_configure(lockSurface, serial);
      wl_surface_attach(self->surface, self->client_.buffer(self->width, self->height, kBlue), 0,
                        0);
      wl_surface_commit(self->surface);
    };
    return l;
  }();
  lock_ = ext_session_lock_manager_v1_lock(client.lockManager);
  ext_session_lock_v1_add_listener(lock_, &lockListener, this);
  surface = wl_compositor_create_surface(client.compositor);
  ext_session_lock_surface_v1* lockSurface =
      ext_session_lock_v1_get_lock_surface(lock_, surface, client.output);
  ext_session_lock_surface_v1_add_listener(lockSurface, &surfaceListener, this);
  wl_display_flush(client.display);
}

void Lock::unlock() {
  ext_session_lock_v1_unlock_and_destroy(lock_);
  lock_ = nullptr;
  client_.roundtrip();
}

Injector::Injector(Client& client, int width, int height)
    : client_(client), width_(width), height_(height) {
  keyboard_ =
      zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(client.keyboardManager, client.seat);
  xkb_context* context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
  xkb_keymap* keymap = xkb_keymap_new_from_names(context, nullptr, XKB_KEYMAP_COMPILE_NO_FLAGS);
  require(keymap != nullptr, "no keymap");
  char* text = xkb_keymap_get_as_string(keymap, XKB_KEYMAP_FORMAT_TEXT_V1);
  const std::size_t size = std::strlen(text) + 1;
  SharedMemory memory(size);
  std::memcpy(memory.data, text, size);
  zwp_virtual_keyboard_v1_keymap(keyboard_, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, memory.fd,
                                 static_cast<std::uint32_t>(size));
  std::free(text);
  xkb_keymap_unref(keymap);
  xkb_context_unref(context);
  pointer_ =
      zwlr_virtual_pointer_manager_v1_create_virtual_pointer(client.pointerManager, client.seat);
  client.roundtrip();
}

void Injector::key() {
  zwp_virtual_keyboard_v1_key(keyboard_, ++time_, KEY_A, WL_KEYBOARD_KEY_STATE_PRESSED);
  zwp_virtual_keyboard_v1_key(keyboard_, ++time_, KEY_A, WL_KEYBOARD_KEY_STATE_RELEASED);
  client_.roundtrip();
}

void Injector::click(int x, int y) {
  zwlr_virtual_pointer_v1_motion_absolute(
      pointer_, ++time_, static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y),
      static_cast<std::uint32_t>(width_), static_cast<std::uint32_t>(height_));
  zwlr_virtual_pointer_v1_frame(pointer_);
  zwlr_virtual_pointer_v1_button(pointer_, ++time_, BTN_LEFT, WL_POINTER_BUTTON_STATE_PRESSED);
  zwlr_virtual_pointer_v1_frame(pointer_);
  zwlr_virtual_pointer_v1_button(pointer_, ++time_, BTN_LEFT, WL_POINTER_BUTTON_STATE_RELEASED);
  zwlr_virtual_pointer_v1_frame(pointer_);
  client_.roundtrip();
}

}  // namespace veyrune::test
