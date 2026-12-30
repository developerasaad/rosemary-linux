// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// shell_test_window APP_ID TITLE: a red application window of the size the
// compositor asks for, which closes when it is asked to. Test code only.
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xdg-shell-client-protocol.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {

struct Window {
  wl_compositor* compositor = nullptr;
  wl_shm* shm = nullptr;
  xdg_wm_base* wmBase = nullptr;
  wl_surface* surface = nullptr;
  int width = 0;
  int height = 0;
  bool closed = false;
};

// Attaches a red buffer of the window's size. Buffers are not freed; the process
// is short-lived.
bool draw(Window& window) {
  const int width = window.width > 0 ? window.width : 200;
  const int height = window.height > 0 ? window.height : 200;
  const auto size = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4;
  const int fd = memfd_create("window", MFD_CLOEXEC);
  if (fd < 0 || ftruncate(fd, static_cast<off_t>(size)) != 0) {
    return false;
  }
  void* data = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  if (data == reinterpret_cast<void*>(-1)) {  // MAP_FAILED, without its C cast
    close(fd);
    return false;
  }
  std::fill_n(static_cast<std::uint32_t*>(data), size / 4, 0xFFFF0000U);
  wl_shm_pool* pool = wl_shm_create_pool(window.shm, fd, static_cast<std::int32_t>(size));
  wl_buffer* buffer = wl_shm_pool_create_buffer(pool, 0, width, height, width * 4,
                                                WL_SHM_FORMAT_ARGB8888);
  wl_shm_pool_destroy(pool);
  close(fd);
  munmap(data, size);
  wl_surface_attach(window.surface, buffer, 0, 0);
  wl_surface_damage(window.surface, 0, 0, width, height);
  wl_surface_commit(window.surface);
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 3) {
    std::fprintf(stderr, "usage: %s app-id title\n", argv[0]);
    return 2;
  }
  wl_display* display = wl_display_connect(nullptr);
  if (!display) {
    std::fprintf(stderr, "no compositor\n");
    return 1;
  }
  static Window window;
  wl_registry* registry = wl_display_get_registry(display);
  static wl_registry_listener globals = {};
  globals.global = [](void* data, wl_registry* bound, std::uint32_t name, const char* interface,
                      std::uint32_t) {
    auto* self = static_cast<Window*>(data);
    if (std::strcmp(interface, wl_compositor_interface.name) == 0) {
      self->compositor = static_cast<wl_compositor*>(
          wl_registry_bind(bound, name, &wl_compositor_interface, 4));
    } else if (std::strcmp(interface, wl_shm_interface.name) == 0) {
      self->shm = static_cast<wl_shm*>(wl_registry_bind(bound, name, &wl_shm_interface, 1));
    } else if (std::strcmp(interface, xdg_wm_base_interface.name) == 0) {
      self->wmBase =
          static_cast<xdg_wm_base*>(wl_registry_bind(bound, name, &xdg_wm_base_interface, 1));
    }
  };
  globals.global_remove = [](void*, wl_registry*, std::uint32_t) {};
  wl_registry_add_listener(registry, &globals, &window);
  wl_display_roundtrip(display);
  if (!window.compositor || !window.shm || !window.wmBase) {
    std::fprintf(stderr, "the compositor lacks a global\n");
    return 1;
  }
  static xdg_wm_base_listener pings = {};
  pings.ping = [](void*, xdg_wm_base* base, std::uint32_t serial) {
    xdg_wm_base_pong(base, serial);
  };
  xdg_wm_base_add_listener(window.wmBase, &pings, nullptr);

  window.surface = wl_compositor_create_surface(window.compositor);
  xdg_surface* shell = xdg_wm_base_get_xdg_surface(window.wmBase, window.surface);
  static xdg_surface_listener configured = {};
  configured.configure = [](void* data, xdg_surface* acked, std::uint32_t serial) {
    xdg_surface_ack_configure(acked, serial);
    auto* self = static_cast<Window*>(data);
    if (!draw(*self)) {
      self->closed = true;
    }
  };
  xdg_surface_add_listener(shell, &configured, &window);
  xdg_toplevel* toplevel = xdg_surface_get_toplevel(shell);
  static xdg_toplevel_listener events = {};
  events.configure = [](void* data, xdg_toplevel*, std::int32_t width, std::int32_t height,
                        wl_array*) {
    auto* self = static_cast<Window*>(data);
    self->width = width;
    self->height = height;
  };
  events.close = [](void* data, xdg_toplevel*) { static_cast<Window*>(data)->closed = true; };
  xdg_toplevel_add_listener(toplevel, &events, &window);
  xdg_toplevel_set_app_id(toplevel, argv[1]);
  xdg_toplevel_set_title(toplevel, argv[2]);
  wl_surface_commit(window.surface);

  while (!window.closed && wl_display_dispatch(display) >= 0) {
  }
  // The compositor forgets the window with the connection.
  wl_display_disconnect(display);
  return 0;
}
