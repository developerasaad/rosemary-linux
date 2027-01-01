// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Display.h"

#include <fcntl.h>
#include <glib-unix.h>
#include <linux/input-event-codes.h>
#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

#include "Foundation/UniqueFd.h"
#include "Interface/Toolkit/DisplayImpl.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkImage.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkSurface.h"

namespace veyrune::toolkit {

namespace {

constexpr const char* kTextMime = "text/plain;charset=utf-8";
constexpr std::size_t kClipboardLimit = 4 << 20;

std::chrono::milliseconds milliseconds(std::uint32_t time) {
  return std::chrono::milliseconds(time);
}

SkPoint point(wl_fixed_t x, wl_fixed_t y) {
  return {static_cast<float>(wl_fixed_to_double(x)), static_cast<float>(wl_fixed_to_double(y))};
}

Display::Impl* self(void* data) { return static_cast<Display::Impl*>(data); }

// The event source of the connection in the GLib loop.

gboolean prepare(GSource* base, gint* timeout) {
  auto* source = reinterpret_cast<Display::Impl::Source*>(base);
  wl_display* connection = source->impl->display;
  *timeout = -1;
  if (source->reading) {
    return FALSE;
  }
  if (wl_display_prepare_read(connection) != 0) {
    return TRUE;  // events wait to be dispatched
  }
  source->reading = true;
  wl_display_flush(connection);
  return FALSE;
}

gboolean check(GSource* base) {
  auto* source = reinterpret_cast<Display::Impl::Source*>(base);
  const bool readable = (g_source_query_unix_fd(base, source->tag) & G_IO_IN) != 0;
  if (source->reading) {
    source->reading = false;
    if (readable) {
      wl_display_read_events(source->impl->display);
    } else {
      wl_display_cancel_read(source->impl->display);
    }
  }
  return g_source_query_unix_fd(base, source->tag) != 0;
}

gboolean dispatch(GSource* base, GSourceFunc, gpointer) {
  Display::Impl* impl = reinterpret_cast<Display::Impl::Source*>(base)->impl;
  if (wl_display_dispatch_pending(impl->display) < 0 || wl_display_get_error(impl->display) != 0) {
    // Without the compositor there are no surfaces, and nobody to ask.
    impl->loop.quit();
    return G_SOURCE_REMOVE;
  }
  wl_display_flush(impl->display);
  return G_SOURCE_CONTINUE;
}

GSourceFuncs kSource = {prepare, check, dispatch, nullptr, nullptr, nullptr};

// Listeners.

const wl_registry_listener kRegistry = {
    .global = [](void* data, wl_registry*, std::uint32_t name, const char* interface,
                 std::uint32_t version) { self(data)->bindGlobal(name, interface, version); },
    .global_remove = [](void*, wl_registry*, std::uint32_t) {},
};

const xdg_wm_base_listener kShell = {
    .ping = [](void*, xdg_wm_base* base, std::uint32_t id) { xdg_wm_base_pong(base, id); },
};

const wl_touch_listener kTouch = {
    .down =
        [](void* data, wl_touch*, std::uint32_t serial, std::uint32_t time, wl_surface* surface,
           std::int32_t id, wl_fixed_t x, wl_fixed_t y) {
          Display::Impl* impl = self(data);
          impl->serial = serial;
          Surface::Impl* target = impl->find(surface);
          if (!target) {
            return;
          }
          impl->fingers.push_back({id, target, point(x, y), serial});
          impl->send(TouchPhase::Down, impl->fingers.back(), time);
        },
    .up =
        [](void* data, wl_touch*, std::uint32_t serial, std::uint32_t time, std::int32_t id) {
          Display::Impl* impl = self(data);
          impl->serial = serial;
          const auto found = std::find_if(impl->fingers.begin(), impl->fingers.end(),
                                          [id](const auto& each) { return each.id == id; });
          if (found != impl->fingers.end()) {
            const Display::Impl::Finger finger = *found;
            impl->fingers.erase(found);
            impl->send(TouchPhase::Up, finger, time);
          }
        },
    .motion =
        [](void* data, wl_touch*, std::uint32_t time, std::int32_t id, wl_fixed_t x, wl_fixed_t y) {
          Display::Impl* impl = self(data);
          const auto found = std::find_if(impl->fingers.begin(), impl->fingers.end(),
                                          [id](const auto& each) { return each.id == id; });
          if (found != impl->fingers.end()) {
            found->at = point(x, y);
            impl->send(TouchPhase::Motion, *found, time);
          }
        },
    .frame = [](void*, wl_touch*) {},
    .cancel =
        [](void* data, wl_touch*) {
          Display::Impl* impl = self(data);
          const auto held = std::exchange(impl->fingers, {});
          for (const Display::Impl::Finger& finger : held) {
            impl->send(TouchPhase::Cancel, finger, 0);
          }
        },
    .shape = [](void*, wl_touch*, std::int32_t, wl_fixed_t, wl_fixed_t) {},
    .orientation = [](void*, wl_touch*, std::int32_t, wl_fixed_t) {},
};

const wl_pointer_listener kPointer = {
    .enter =
        [](void* data, wl_pointer*, std::uint32_t, wl_surface* surface, wl_fixed_t x,
           wl_fixed_t y) {
          Display::Impl* impl = self(data);
          impl->pointerSurface = impl->find(surface);
          impl->pointerAt = point(x, y);
        },
    .leave = [](void*, wl_pointer*, std::uint32_t, wl_surface*) {},
    .motion =
        [](void* data, wl_pointer*, std::uint32_t time, wl_fixed_t x, wl_fixed_t y) {
          Display::Impl* impl = self(data);
          impl->pointerAt = point(x, y);
          if (impl->pressed) {
            impl->send(TouchPhase::Motion, {kPointerId, impl->pointerSurface, impl->pointerAt},
                       time);
          }
        },
    .button =
        [](void* data, wl_pointer*, std::uint32_t serial, std::uint32_t time, std::uint32_t button,
           std::uint32_t state) {
          Display::Impl* impl = self(data);
          impl->serial = serial;
          const bool down = state == WL_POINTER_BUTTON_STATE_PRESSED;
          if (button == BTN_RIGHT && !down && impl->pointerSurface && impl->pointerSurface->scene) {
            impl->pointerSurface->scene->context(impl->pointerAt);
            return;
          }
          if (button != BTN_LEFT || down == impl->pressed.has_value()) {
            return;
          }
          impl->pressed = down ? std::optional<SkPoint>(impl->pointerAt) : std::nullopt;
          if (down) {
            impl->pressSerial = serial;
          }
          impl->send(down ? TouchPhase::Down : TouchPhase::Up,
                     {kPointerId, impl->pointerSurface, impl->pointerAt}, time);
        },
    .axis =
        [](void* data, wl_pointer*, std::uint32_t, std::uint32_t axis, wl_fixed_t value) {
          Display::Impl* impl = self(data);
          if (impl->pointerSurface && impl->pointerSurface->scene) {
            const auto delta = static_cast<float>(wl_fixed_to_double(value));
            const bool horizontal = axis == WL_POINTER_AXIS_HORIZONTAL_SCROLL;
            impl->pointerSurface->scene->scroll(impl->pointerAt, horizontal ? delta : 0,
                                                horizontal ? 0 : delta);
          }
        },
    .frame = [](void*, wl_pointer*) {},
    .axis_source = [](void*, wl_pointer*, std::uint32_t) {},
    .axis_stop = [](void*, wl_pointer*, std::uint32_t, std::uint32_t) {},
    .axis_discrete = [](void*, wl_pointer*, std::uint32_t, std::int32_t) {},
    .axis_value120 = [](void*, wl_pointer*, std::uint32_t, std::int32_t) {},
    .axis_relative_direction = [](void*, wl_pointer*, std::uint32_t, std::uint32_t) {},
};

const wl_keyboard_listener kKeyboard = {
    .keymap =
        [](void* data, wl_keyboard*, std::uint32_t format, std::int32_t fd, std::uint32_t length) {
          Display::Impl* impl = self(data);
          if (format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 && length > 0) {
            void* mapped = mmap(nullptr, length, PROT_READ, MAP_PRIVATE, fd, 0);
            if (mapped != MAP_FAILED) {
              xkb_keymap* next = xkb_keymap_new_from_buffer(
                  impl->xkb, static_cast<const char*>(mapped),
                  strnlen(static_cast<const char*>(mapped), length), XKB_KEYMAP_FORMAT_TEXT_V1,
                  XKB_KEYMAP_COMPILE_NO_FLAGS);
              munmap(mapped, length);
              if (next) {
                xkb_state_unref(impl->keys);
                xkb_keymap_unref(impl->keymap);
                impl->keymap = next;
                impl->keys = xkb_state_new(next);
              }
            }
          }
          close(fd);
        },
    .enter =
        [](void* data, wl_keyboard*, std::uint32_t serial, wl_surface* surface, wl_array*) {
          Display::Impl* impl = self(data);
          impl->serial = serial;
          impl->keyboardSurface = impl->find(surface);
        },
    .leave =
        [](void* data, wl_keyboard*, std::uint32_t, wl_surface*) {
          Display::Impl* impl = self(data);
          impl->repeatTimer.reset();
          impl->keyboardSurface = nullptr;
        },
    .key =
        [](void* data, wl_keyboard*, std::uint32_t serial, std::uint32_t, std::uint32_t code,
           std::uint32_t state) {
          Display::Impl* impl = self(data);
          impl->serial = serial;
          const bool down = state == WL_KEYBOARD_KEY_STATE_PRESSED;
          if (!down && code == impl->repeatingKey) {
            impl->repeatTimer.reset();
          }
          impl->key(code, down, false);
          if (down && impl->keymap && impl->repeatRate > 0 &&
              xkb_keymap_key_repeats(impl->keymap, code + 8)) {
            impl->repeat(code, std::chrono::milliseconds(impl->repeatDelay));
          }
        },
    .modifiers =
        [](void* data, wl_keyboard*, std::uint32_t, std::uint32_t depressed, std::uint32_t latched,
           std::uint32_t locked, std::uint32_t group) {
          Display::Impl* impl = self(data);
          if (impl->keys) {
            xkb_state_update_mask(impl->keys, depressed, latched, locked, 0, 0, group);
          }
        },
    .repeat_info =
        [](void* data, wl_keyboard*, std::int32_t rate, std::int32_t delay) {
          self(data)->repeatRate = rate;
          self(data)->repeatDelay = delay;
        },
};

const wl_seat_listener kSeat = {
    .capabilities = [](void* data, wl_seat*,
                       std::uint32_t capabilities) { self(data)->addSeatDevices(capabilities); },
    .name = [](void*, wl_seat*, const char*) {},
};

const zwp_text_input_v3_listener kTextInput = {
    .enter =
        [](void* data, zwp_text_input_v3*, wl_surface* surface) {
          Display::Impl* impl = self(data);
          impl->textSurface = impl->find(surface);
          impl->sendTextState();
        },
    .leave =
        [](void* data, zwp_text_input_v3* input, wl_surface*) {
          Display::Impl* impl = self(data);
          impl->textSurface = nullptr;
          zwp_text_input_v3_disable(input);
          zwp_text_input_v3_commit(input);
        },
    .preedit_string = [](void* data, zwp_text_input_v3*, const char* text, std::int32_t,
                         std::int32_t) { self(data)->textUpdate.preedit(text ? text : ""); },
    .commit_string = [](void* data, zwp_text_input_v3*,
                        const char* text) { self(data)->textUpdate.commit(text ? text : ""); },
    .delete_surrounding_text =
        [](void* data, zwp_text_input_v3*, std::uint32_t before, std::uint32_t after) {
          self(data)->textUpdate.deleteSurrounding(before, after);
        },
    .done =
        [](void* data, zwp_text_input_v3*, std::uint32_t) {
          Display::Impl* impl = self(data);
          const auto update = impl->textUpdate.take();
          if (impl->textSurface) {
            impl->textSurface->scene->textInput(update);
          }
        },
};

const wl_data_offer_listener kDataOffer = {
    .offer = [](void* data, wl_data_offer* offered,
                const char* type) { self(data)->offers[offered].types.emplace_back(type); },
    .source_actions =
        [](void* data, wl_data_offer* offered, std::uint32_t actions) {
          self(data)->offers[offered].sourceActions = actions;
        },
    .action = [](void* data, wl_data_offer* offered,
                 std::uint32_t action) { self(data)->offers[offered].action = action; },
};

const wl_data_device_listener kDataDevice = {
    .data_offer =
        [](void* data, wl_data_device*, wl_data_offer* offered) {
          self(data)->offers[offered] = {};
          wl_data_offer_add_listener(offered, &kDataOffer, data);
        },
    .enter =
        [](void* data, wl_data_device*, std::uint32_t serial, wl_surface* surface, wl_fixed_t x,
           wl_fixed_t y, wl_data_offer* offered) {
          self(data)->dragEntered(serial, surface, point(x, y), offered);
        },
    .leave = [](void* data, wl_data_device*) { self(data)->dragLeft(); },
    .motion = [](void* data, wl_data_device*, std::uint32_t, wl_fixed_t x,
                 wl_fixed_t y) { self(data)->dragMoved(point(x, y)); },
    .drop = [](void* data, wl_data_device*) { self(data)->dragDropped(); },
    .selection =
        [](void* data, wl_data_device*, wl_data_offer* chosen) {
          Display::Impl* impl = self(data);
          if (impl->selection && impl->selection != chosen) {
            wl_data_offer_destroy(impl->selection);
          }
          impl->selection = chosen;
          impl->selectionTypes.clear();
          if (const auto found = impl->offers.find(chosen); found != impl->offers.end()) {
            impl->selectionTypes = std::move(found->second.types);
            impl->offers.erase(found);
          }
          if (const auto changed = impl->selectionChanged) {
            changed();
          }
        },
};

// Writes what fits now and the rest as the reader takes it, without blocking.
struct Writing {
  std::string text;
  std::size_t sent = 0;
  int fd = -1;
};

gboolean writeMore(int fd, GIOCondition condition, gpointer data) {
  auto* writing = static_cast<Writing*>(data);
  if (condition & (G_IO_ERR | G_IO_HUP)) {
    return G_SOURCE_REMOVE;
  }
  const ssize_t count =
      write(fd, writing->text.data() + writing->sent, writing->text.size() - writing->sent);
  if (count > 0) {
    writing->sent += static_cast<std::size_t>(count);
  }
  const bool again = count >= 0 || errno == EAGAIN;
  return again && writing->sent < writing->text.size() ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
}

// Writes the format of this type, or nothing, to the reader's pipe.
void writeFormat(const std::map<std::string, std::string>& formats, const char* type, int fd) {
  fcntl(fd, F_SETFL, O_NONBLOCK);
  const auto found = formats.find(type);
  auto* writing = new Writing{found != formats.end() ? found->second : std::string(), 0, fd};
  g_unix_fd_add_full(G_PRIORITY_DEFAULT, fd,
                     static_cast<GIOCondition>(G_IO_OUT | G_IO_ERR | G_IO_HUP), writeMore, writing,
                     [](gpointer done) {
                       auto* finished = static_cast<Writing*>(done);
                       close(finished->fd);
                       delete finished;
                     });
}

const wl_data_source_listener kDataSource = {
    .target = [](void*, wl_data_source*, const char*) {},
    .send = [](void* data, wl_data_source*, const char* type,
               std::int32_t fd) { writeFormat(self(data)->clipboard, type, fd); },
    .cancelled =
        [](void* data, wl_data_source* cancelled) {
          Display::Impl* impl = self(data);
          wl_data_source_destroy(cancelled);
          if (impl->dataSource == cancelled) {
            impl->dataSource = nullptr;
          }
        },
    .dnd_drop_performed = [](void*, wl_data_source*) {},
    .dnd_finished = [](void*, wl_data_source*) {},
    .action = [](void*, wl_data_source*, std::uint32_t) {},
};

// The source of a drag. Nothing is ever deleted as a move finishes: a
// destination that moves files moves them itself.
const wl_data_source_listener kDragSource = {
    .target = [](void*, wl_data_source*, const char*) {},
    .send =
        [](void* data, wl_data_source*, const char* type, std::int32_t fd) {
          Display::Impl* impl = self(data);
          static const std::map<std::string, std::string> kNothing;
          writeFormat(impl->outgoing ? impl->outgoing->formats : kNothing, type, fd);
        },
    .cancelled = [](void* data, wl_data_source*) { self(data)->endDrag(); },
    .dnd_drop_performed = [](void*, wl_data_source*) {},
    .dnd_finished = [](void* data, wl_data_source*) { self(data)->endDrag(); },
    .action = [](void*, wl_data_source*, std::uint32_t) {},
};

// The types that a destination reads, the most telling first.
constexpr const char* kDropTypes[] = {kHomeDragType, kFileDragType, kUriDragType,
                                      kTextDragType, "UTF8_STRING", kPlainDragType};

}  // namespace

wl_buffer* shmBuffer(wl_shm* shm, const sk_sp<SkImage>& image) {
  if (!image || !shm) {
    return nullptr;
  }
  const SkImageInfo info = SkImageInfo::Make(image->width(), image->height(),
                                             kBGRA_8888_SkColorType, kPremul_SkAlphaType);
  const std::size_t stride = info.minRowBytes();
  const std::size_t bytes = info.computeByteSize(stride);
  const foundation::UniqueFd memory(memfd_create("veyrune-image", MFD_CLOEXEC));
  void* mapped = MAP_FAILED;
  if (memory && ftruncate(memory.get(), static_cast<off_t>(bytes)) == 0) {
    mapped = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, memory.get(), 0);
  }
  if (mapped == MAP_FAILED) {
    return nullptr;
  }
  wl_buffer* buffer = nullptr;
  if (image->readPixels(nullptr, info, mapped, stride, 0, 0)) {
    wl_shm_pool* pool = wl_shm_create_pool(shm, memory.get(), static_cast<std::int32_t>(bytes));
    buffer = wl_shm_pool_create_buffer(pool, 0, info.width(), info.height(),
                                       static_cast<std::int32_t>(stride), WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
  }
  munmap(mapped, bytes);
  return buffer;
}

Transfer::~Transfer() {
  if (source != 0) {
    g_source_remove(source);
  }
  if (fd >= 0) {
    close(fd);
  }
}

Display::Impl::Impl(foundation::MainLoop& mainLoop, Display::Options given)
    : loop(mainLoop), options(std::move(given)) {}

Display::Impl::Outgoing::~Outgoing() {
  if (source) {
    wl_data_source_destroy(source);
  }
  if (viewport) {
    wp_viewport_destroy(viewport);
  }
  if (icon) {
    wl_surface_destroy(icon);
  }
  if (buffer) {
    wl_buffer_destroy(buffer);
  }
}

Display::Impl::~Impl() {
  transfer.reset();
  incoming.reset();
  dropping.reset();
  outgoing.reset();
  repeatTimer.reset();
  if (source) {
    g_source_destroy(source);
    g_source_unref(source);
  }
  // Skia releases its objects with the context current, or forgets them.
  if (skia && !makeCurrent(EGL_NO_SURFACE)) {
    skia->abandonContext();
  }
  skia.reset();
  if (egl != EGL_NO_DISPLAY) {
    eglMakeCurrent(egl, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (context != EGL_NO_CONTEXT) {
      eglDestroyContext(egl, context);
    }
    eglTerminate(egl);
  }
  xkb_state_unref(keys);
  xkb_keymap_unref(keymap);
  xkb_context_unref(xkb);
  // Disconnecting frees every object of the connection in the compositor.
  if (display) {
    wl_display_disconnect(display);
  }
}

foundation::Result<void> Display::Impl::initialize() {
  display = wl_display_connect(nullptr);
  if (!display) {
    return foundation::Error{"window", "cannot connect to the compositor"};
  }
  xkb = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
  registry = wl_display_get_registry(display);
  wl_registry_add_listener(registry, &kRegistry, this);
  wl_display_roundtrip(display);
  if (!compositor || (!shell && !layerShell)) {
    return foundation::Error{"window", "the compositor lacks a required protocol"};
  }
  if (shell) {
    xdg_wm_base_add_listener(shell, &kShell, this);
  }
  if (seat) {
    wl_seat_add_listener(seat, &kSeat, this);
    if (dataManager) {
      dataDevice = wl_data_device_manager_get_data_device(dataManager, seat);
      wl_data_device_add_listener(dataDevice, &kDataDevice, this);
    }
    if (textManager && options.textInput) {
      textInput = zwp_text_input_manager_v3_get_text_input(textManager, seat);
      zwp_text_input_v3_add_listener(textInput, &kTextInput, this);
    }
  }

  egl = eglGetPlatformDisplay(EGL_PLATFORM_WAYLAND_KHR, display, nullptr);
  if (egl == EGL_NO_DISPLAY || !eglInitialize(egl, nullptr, nullptr)) {
    return foundation::Error{"window", "cannot start EGL"};
  }
  const EGLint attributes[] = {EGL_SURFACE_TYPE,
                               EGL_WINDOW_BIT,
                               EGL_RENDERABLE_TYPE,
                               EGL_OPENGL_ES2_BIT,
                               EGL_RED_SIZE,
                               8,
                               EGL_GREEN_SIZE,
                               8,
                               EGL_BLUE_SIZE,
                               8,
                               EGL_ALPHA_SIZE,
                               8,
                               EGL_STENCIL_SIZE,
                               8,
                               EGL_NONE};
  EGLint found = 0;
  if (!eglBindAPI(EGL_OPENGL_ES_API) || !eglChooseConfig(egl, attributes, &config, 1, &found) ||
      found < 1) {
    return foundation::Error{"window", "no suitable EGL configuration"};
  }
  if (!createContext()) {
    return foundation::Error{"window", "cannot create an OpenGL ES context"};
  }
  attachSource();
  return {};
}

void Display::Impl::attachSource() {
  source = g_source_new(&kSource, sizeof(Source));
  auto* added = reinterpret_cast<Source*>(source);
  added->impl = this;
  added->reading = false;
  added->tag = g_source_add_unix_fd(source, wl_display_get_fd(display),
                                    static_cast<GIOCondition>(G_IO_IN | G_IO_ERR | G_IO_HUP));
  g_source_attach(source, loop.context());
}

void Display::Impl::bindGlobal(std::uint32_t name, std::string_view interface,
                               std::uint32_t version) {
  const auto is = [interface](const wl_interface& wanted) { return interface == wanted.name; };
  const auto bind = [this, name, version](const wl_interface& type, std::uint32_t wanted) {
    return wl_registry_bind(registry, name, &type, std::min(version, wanted));
  };
  if (is(wl_compositor_interface)) {
    compositor = static_cast<wl_compositor*>(bind(wl_compositor_interface, 4));
  } else if (is(wl_shm_interface)) {
    shm = static_cast<wl_shm*>(bind(wl_shm_interface, 1));
  } else if (is(wl_output_interface) && !output) {
    output = static_cast<wl_output*>(bind(wl_output_interface, 1));
  } else if (is(xdg_wm_base_interface)) {
    shell = static_cast<xdg_wm_base*>(bind(xdg_wm_base_interface, 2));
  } else if (is(veyrune_safe_area_manager_v1_interface)) {
    safeAreas =
        static_cast<veyrune_safe_area_manager_v1*>(bind(veyrune_safe_area_manager_v1_interface, 1));
  } else if (is(zwlr_layer_shell_v1_interface)) {
    layerShell = static_cast<zwlr_layer_shell_v1*>(bind(zwlr_layer_shell_v1_interface, 4));
  } else if (is(ext_session_lock_manager_v1_interface)) {
    lockManager =
        static_cast<ext_session_lock_manager_v1*>(bind(ext_session_lock_manager_v1_interface, 1));
  } else if (is(xdg_activation_v1_interface)) {
    activation = static_cast<xdg_activation_v1*>(bind(xdg_activation_v1_interface, 1));
  } else if (is(wl_seat_interface) && !seat) {
    seat = static_cast<wl_seat*>(bind(wl_seat_interface, 5));
  } else if (is(wl_data_device_manager_interface)) {
    // Version 3 negotiates what a drag does.
    dataManager = static_cast<wl_data_device_manager*>(bind(wl_data_device_manager_interface, 3));
  } else if (is(wp_viewporter_interface)) {
    viewporter = static_cast<wp_viewporter*>(bind(wp_viewporter_interface, 1));
  } else if (is(wp_fractional_scale_manager_v1_interface)) {
    scaleManager = static_cast<wp_fractional_scale_manager_v1*>(
        bind(wp_fractional_scale_manager_v1_interface, 1));
  } else if (is(zwp_text_input_manager_v3_interface)) {
    textManager =
        static_cast<zwp_text_input_manager_v3*>(bind(zwp_text_input_manager_v3_interface, 1));
  } else if (options.binder) {
    options.binder(registry, name, interface, version);
  }
}

void Display::Impl::addSeatDevices(std::uint32_t capabilities) {
  if ((capabilities & WL_SEAT_CAPABILITY_TOUCH) != 0 && !touch) {
    touch = wl_seat_get_touch(seat);
    wl_touch_add_listener(touch, &kTouch, this);
  }
  if ((capabilities & WL_SEAT_CAPABILITY_POINTER) != 0 && !pointer) {
    pointer = wl_seat_get_pointer(seat);
    wl_pointer_add_listener(pointer, &kPointer, this);
  }
  if ((capabilities & WL_SEAT_CAPABILITY_KEYBOARD) != 0 && !keyboard) {
    keyboard = wl_seat_get_keyboard(seat);
    wl_keyboard_add_listener(keyboard, &kKeyboard, this);
  }
}

Surface::Impl* Display::Impl::find(wl_surface* surface) const {
  for (Surface::Impl* each : surfaces) {
    if (each->surface == surface) {
      return each;
    }
  }
  return nullptr;
}

void Display::Impl::forget(Surface::Impl& surface) {
  std::erase_if(fingers, [&surface](const Finger& each) { return each.surface == &surface; });
  if (pointerSurface == &surface) {
    pointerSurface = nullptr;
    pressed.reset();
  }
  if (keyboardSurface == &surface) {
    keyboardSurface = nullptr;
    repeatTimer.reset();
  }
  if (textSurface == &surface) {
    textSurface = nullptr;
  }
  for (Incoming* each : {incoming.get(), dropping.get()}) {
    if (each && each->surface == &surface) {
      each->surface = nullptr;
    }
  }
}

void Display::Impl::send(TouchPhase phase, const Finger& finger, std::uint32_t time) {
  if (finger.surface) {
    finger.surface->scene->touch({phase, finger.id, finger.at, milliseconds(time)});
  }
}

void Display::Impl::key(std::uint32_t code, bool down, bool repeated) {
  if (!keys || !keyboardSurface) {
    return;
  }
  KeyEvent event;
  event.keysym = xkb_state_key_get_one_sym(keys, code + 8);
  event.pressed = down;
  event.repeated = repeated;
  event.control =
      xkb_state_mod_name_is_active(keys, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0;
  event.shift =
      xkb_state_mod_name_is_active(keys, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0;
  event.alt = xkb_state_mod_name_is_active(keys, XKB_MOD_NAME_ALT, XKB_STATE_MODS_EFFECTIVE) > 0;
  event.logo = xkb_state_mod_name_is_active(keys, XKB_MOD_NAME_LOGO, XKB_STATE_MODS_EFFECTIVE) > 0;
  char text[64] = {};
  if (xkb_state_key_get_utf8(keys, code + 8, text, sizeof(text)) > 0 &&
      static_cast<unsigned char>(text[0]) >= 0x20 && text[0] != 0x7F) {
    event.text = text;
  }
  keyboardSurface->scene->key(event);
}

void Display::Impl::repeat(std::uint32_t code, std::chrono::milliseconds delay) {
  repeatingKey = code;
  repeatTimer = loop.after(delay, [this, code] {
    key(code, true, true);
    repeat(code, std::chrono::milliseconds(1000 / std::max(repeatRate, 1)));
  });
}

void Display::Impl::sendTextState() {
  if (!textInput || !textSurface) {
    return;
  }
  const std::optional<TextInputState>& state = textSurface->textState;
  if (!state) {
    zwp_text_input_v3_disable(textInput);
    zwp_text_input_v3_commit(textInput);
    return;
  }
  zwp_text_input_v3_enable(textInput);
  if (!state->password) {
    zwp_text_input_v3_set_surrounding_text(textInput, state->surrounding.c_str(), state->cursor,
                                           state->anchor);
  }
  zwp_text_input_v3_set_content_type(textInput,
                                     state->password
                                         ? ZWP_TEXT_INPUT_V3_CONTENT_HINT_SENSITIVE_DATA |
                                               ZWP_TEXT_INPUT_V3_CONTENT_HINT_HIDDEN_TEXT
                                         : ZWP_TEXT_INPUT_V3_CONTENT_HINT_NONE,
                                     state->password ? ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_PASSWORD
                                                     : ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_NORMAL);
  const SkIRect& cursor = state->cursorRect;
  zwp_text_input_v3_set_cursor_rectangle(textInput, cursor.x(), cursor.y(), cursor.width(),
                                         cursor.height());
  zwp_text_input_v3_commit(textInput);
}

void Display::Impl::offer(std::map<std::string, std::string> formats) {
  if (!dataDevice) {
    return;
  }
  clipboard = std::move(formats);
  if (dataSource) {
    wl_data_source_destroy(dataSource);
  }
  dataSource = wl_data_device_manager_create_data_source(dataManager);
  wl_data_source_add_listener(dataSource, &kDataSource, this);
  for (const auto& [type, value] : clipboard) {
    wl_data_source_offer(dataSource, type.c_str());
  }
  wl_data_device_set_selection(dataDevice, dataSource, serial);
}

void Display::Impl::read(const std::string& type, std::function<void(std::string)> done) {
  if (!selection ||
      std::find(selectionTypes.begin(), selectionTypes.end(), type) == selectionTypes.end()) {
    return;
  }
  transfer = receive(selection, type, [done = std::move(done)](std::string text) {
    if (done && !text.empty()) {
      done(std::move(text));
    }
  });
}

std::unique_ptr<Transfer> Display::Impl::receive(wl_data_offer* from, const std::string& type,
                                                 std::function<void(std::string)> done) {
  int ends[2] = {-1, -1};
  if (!g_unix_open_pipe(ends, FD_CLOEXEC, nullptr)) {
    return nullptr;
  }
  wl_data_offer_receive(from, type.c_str(), ends[1]);
  close(ends[1]);
  wl_display_flush(display);
  auto reading = std::make_unique<Transfer>();
  reading->fd = ends[0];
  reading->done = std::move(done);
  reading->source = g_unix_fd_add(
      ends[0], static_cast<GIOCondition>(G_IO_IN | G_IO_HUP),
      [](int fd, GIOCondition, gpointer data) -> gboolean {
        auto* into = static_cast<Transfer*>(data);
        char buffer[4096];
        const ssize_t count = ::read(fd, buffer, sizeof(buffer));
        if (count > 0 && into->text.size() < kClipboardLimit) {
          into->text.append(buffer, static_cast<std::size_t>(count));
          return G_SOURCE_CONTINUE;
        }
        // GLib removes the source as this returns.
        into->source = 0;
        const auto finished = std::move(into->done);
        std::string text = std::move(into->text);
        // Last: it may destroy the transfer.
        finished(std::move(text));
        return G_SOURCE_REMOVE;
      },
      reading.get());
  return reading;
}

void Display::Impl::destroyOffer(wl_data_offer* offered) {
  if (offered) {
    offers.erase(offered);
    wl_data_offer_destroy(offered);
  }
}

void Display::Impl::dragEntered(std::uint32_t entered, wl_surface* surface, SkPoint at,
                                wl_data_offer* offered) {
  dragLeft();
  if (!offered) {
    return;
  }
  const Offer& announced = offers[offered];
  incoming = std::make_unique<Incoming>();
  incoming->offer = offered;
  incoming->surface = find(surface);
  incoming->serial = entered;
  incoming->at = at;
  incoming->drag.types = announced.types;
  // A source from before version 3 offers a copy.
  const std::uint32_t actions = announced.sourceActions;
  incoming->drag.copyAllowed = actions == 0 || (actions & WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
  incoming->drag.moveAllowed = (actions & WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE) != 0;
  for (const char* type : kDropTypes) {
    if (incoming->drag.offers(type)) {
      incoming->drag.type = type;
      break;
    }
  }
  if (!incoming->drag.type.empty()) {
    // Read as it comes, so that views can tell what they would take. The read is
    // the incoming drag's, so it never outlives it.
    Incoming* asked = incoming.get();
    incoming->reading = receive(offered, incoming->drag.type, [this, asked](std::string text) {
      asked->drag.data = std::move(text);
      asked->reading.reset();
      if (dropping.get() == asked) {
        deliver();
      } else if (incoming.get() == asked) {
        dragMoved(asked->at);
      }
    });
  }
  dragMoved(at);
}

void Display::Impl::dragMoved(SkPoint at) {
  if (!incoming) {
    return;
  }
  incoming->at = at;
  reply(incoming->surface && !incoming->drag.type.empty()
            ? incoming->surface->scene->dragMoved(at, incoming->drag)
            : DragAction::None);
}

void Display::Impl::reply(DragAction answer) {
  if (!incoming) {
    return;
  }
  Drag& drag = incoming->drag;
  if ((answer == DragAction::Move && !drag.moveAllowed) ||
      (answer == DragAction::Copy && !drag.copyAllowed)) {
    answer = DragAction::None;
  }
  incoming->answer = answer;
  wl_data_offer_accept(incoming->offer, incoming->serial,
                       answer == DragAction::None ? nullptr : drag.type.c_str());
  if (wl_data_offer_get_version(incoming->offer) >= WL_DATA_OFFER_SET_ACTIONS_SINCE_VERSION) {
    const std::uint32_t action = answer == DragAction::Move ? WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE
                                 : answer == DragAction::Copy
                                     ? WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY
                                     : WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE;
    wl_data_offer_set_actions(incoming->offer, action, action);
  }
  wl_display_flush(display);
}

void Display::Impl::dragLeft() {
  if (!incoming) {
    return;
  }
  const std::unique_ptr<Incoming> left = std::move(incoming);
  left->reading.reset();
  if (left->surface) {
    left->surface->scene->dragEnded();
  }
  destroyOffer(left->offer);
}

void Display::Impl::dragDropped() {
  if (!incoming) {
    return;
  }
  // One drop at a time: an earlier one still being read is given up.
  if (dropping) {
    dropping->reading.reset();
    destroyOffer(dropping->offer);
  }
  dropping = std::move(incoming);
  if (!dropping->reading) {
    deliver();
  } else if (dropping->surface) {
    // Nothing moves under it while its data arrives; it lands where it was let go.
    dropping->surface->scene->dragEnded();
  }
}

void Display::Impl::deliver() {
  const std::unique_ptr<Incoming> dropped = std::move(dropping);
  if (!dropped) {
    return;
  }
  const bool wanted = dropped->answer != DragAction::None && !dropped->drag.data.empty();
  bool taken = false;
  if (dropped->surface) {
    if (wanted) {
      taken = dropped->surface->scene->drop(dropped->at, dropped->drag);
    } else {
      dropped->surface->scene->dragEnded();
    }
  }
  const auto found = offers.find(dropped->offer);
  const std::uint32_t action = found == offers.end() ? 0 : found->second.action;
  // Finished only as the protocol allows; otherwise the source is told it was
  // cancelled as the offer goes.
  if (taken && wl_data_offer_get_version(dropped->offer) >= WL_DATA_OFFER_FINISH_SINCE_VERSION &&
      (action == WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY ||
       action == WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE)) {
    wl_data_offer_finish(dropped->offer);
  }
  destroyOffer(dropped->offer);
  wl_display_flush(display);
}

void Display::Impl::startDrag(Surface::Impl& origin, int pointId, DragContent content) {
  std::optional<std::uint32_t> pressSerialOfTouch;
  if (pointId == kPointerId) {
    if (pressed) {
      pressSerialOfTouch = pressSerial;
    }
  } else {
    for (const Finger& finger : fingers) {
      if (finger.id == pointId) {
        pressSerialOfTouch = finger.serial;
      }
    }
  }
  if (!pressSerialOfTouch || !dataDevice || !origin.surface ||
      wl_data_device_manager_get_version(dataManager) < WL_DATA_SOURCE_SET_ACTIONS_SINCE_VERSION) {
    if (content.ended) {
      content.ended();
    }
    return;
  }
  endDrag();
  auto drag = std::make_unique<Outgoing>();
  drag->ended = std::move(content.ended);
  drag->source = wl_data_device_manager_create_data_source(dataManager);
  wl_data_source_add_listener(drag->source, &kDragSource, this);
  for (auto& [type, data] : content.formats) {
    wl_data_source_offer(drag->source, type.c_str());
    drag->formats.emplace(std::move(type), std::move(data));
  }
  wl_data_source_set_actions(drag->source, content.movable
                                               ? WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY |
                                                     WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE
                                               : WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
  // The picture that follows the finger, above it and centred.
  const int width = static_cast<int>(std::ceil(content.size.width()));
  const int height = static_cast<int>(std::ceil(content.size.height()));
  if (content.paint && width > 0 && height > 0 && viewporter) {
    const float scale = origin.scale;
    const sk_sp<SkSurface> picture = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(
        static_cast<int>(std::ceil(static_cast<float>(width) * scale)),
        static_cast<int>(std::ceil(static_cast<float>(height) * scale))));
    if (picture) {
      SkCanvas& canvas = *picture->getCanvas();
      canvas.clear(SK_ColorTRANSPARENT);
      canvas.scale(static_cast<float>(picture->width()) / static_cast<float>(width),
                   static_cast<float>(picture->height()) / static_cast<float>(height));
      content.paint(canvas);
      drag->buffer = shmBuffer(shm, picture->makeImageSnapshot());
    }
    if (drag->buffer) {
      drag->icon = wl_compositor_create_surface(compositor);
      drag->viewport = wp_viewporter_get_viewport(viewporter, drag->icon);
      wp_viewport_set_destination(drag->viewport, width, height);
    }
  }
  wl_data_device_start_drag(dataDevice, drag->source, origin.surface, drag->icon,
                            *pressSerialOfTouch);
  if (drag->icon) {
    wl_surface_attach(drag->icon, drag->buffer, -width / 2, -height);
    wl_surface_damage(drag->icon, 0, 0, width, height);
    wl_surface_commit(drag->icon);
  }
  outgoing = std::move(drag);
  // The compositor takes the touch from here and sends nothing more of it.
  if (pointId == kPointerId) {
    pressed.reset();
  } else {
    std::erase_if(fingers, [pointId](const Finger& each) { return each.id == pointId; });
  }
  wl_display_flush(display);
}

void Display::Impl::endDrag() {
  const std::unique_ptr<Outgoing> ended = std::move(outgoing);
  if (ended && ended->ended) {
    ended->ended();
  }
}

bool Display::Impl::createContext() {
  const EGLint version[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
  context = eglCreateContext(egl, config, EGL_NO_CONTEXT, version);
  return context != EGL_NO_CONTEXT;
}

void Display::Impl::recover() {
  if (skia) {
    skia->abandonContext();
    skia.reset();
  }
  for (Surface::Impl* each : surfaces) {
    each->releaseEgl();
  }
  eglMakeCurrent(egl, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  eglDestroyContext(egl, context);
  if (!createContext()) {
    g_critical("window: the graphics cannot be restored");
    loop.quit();
    return;
  }
  for (Surface::Impl* each : surfaces) {
    if (each->isConfigured) {
      each->configured();
    }
  }
}

bool Display::Impl::makeCurrent(EGLSurface surface) {
  return egl != EGL_NO_DISPLAY && eglMakeCurrent(egl, surface, surface, context) == EGL_TRUE;
}

// The public interface.

Display::Display(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

Display::~Display() = default;

foundation::Result<std::unique_ptr<Display>> Display::connect(foundation::MainLoop& loop,
                                                              Options options) {
  auto impl = std::make_unique<Impl>(loop, std::move(options));
  if (auto ready = impl->initialize(); !ready) {
    return ready.error();
  }
  return std::unique_ptr<Display>(new Display(std::move(impl)));
}

foundation::MainLoop& Display::loop() const { return impl_->loop; }
wl_display* Display::connection() const { return impl_->display; }
wl_seat* Display::seat() const { return impl_->seat; }
wl_shm* Display::shm() const { return impl_->shm; }
wl_output* Display::output() const { return impl_->output; }
ext_session_lock_manager_v1* Display::lockManager() const { return impl_->lockManager; }
void Display::roundtrip() { wl_display_roundtrip(impl_->display); }

wl_buffer* Display::buffer(const sk_sp<SkImage>& image) const {
  return shmBuffer(impl_->shm, image);
}

void Display::copy(std::string text) { impl_->offer({{kTextMime, std::move(text)}}); }

void Display::paste(std::function<void(std::string)> done) {
  for (const char* type : {kTextMime, "text/plain", "UTF8_STRING"}) {
    const auto& types = impl_->selectionTypes;
    if (std::find(types.begin(), types.end(), type) != types.end()) {
      impl_->read(type, std::move(done));
      return;
    }
  }
}

void Display::offer(std::map<std::string, std::string> formats) {
  impl_->offer(std::move(formats));
}

const std::vector<std::string>& Display::selectionTypes() const { return impl_->selectionTypes; }

void Display::read(const std::string& type, std::function<void(std::string)> done) {
  impl_->read(type, std::move(done));
}

void Display::setOnSelection(std::function<void()> callback) {
  impl_->selectionChanged = std::move(callback);
}

}  // namespace veyrune::toolkit
