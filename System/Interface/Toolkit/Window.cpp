// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Window.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <fcntl.h>
#include <glib-unix.h>
#include <glib.h>
#include <linux/input-event-codes.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include <wayland-egl.h>
#include <xkbcommon/xkbcommon.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <utility>
#include <vector>

#include "fractional-scale-v1-client-protocol.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkSurface.h"
#include "include/gpu/ganesh/GrBackendSurface.h"
#include "include/gpu/ganesh/GrDirectContext.h"
#include "include/gpu/ganesh/SkSurfaceGanesh.h"
#include "include/gpu/ganesh/gl/GrGLBackendSurface.h"
#include "include/gpu/ganesh/gl/GrGLDirectContext.h"
#include "include/gpu/ganesh/gl/GrGLInterface.h"
#include "include/gpu/ganesh/gl/GrGLTypes.h"
#include "include/gpu/ganesh/gl/egl/GrGLMakeEGLInterface.h"
#include "text-input-unstable-v3-client-protocol.h"
#include "viewporter-client-protocol.h"
#include "xdg-shell-client-protocol.h"

namespace veyrune::toolkit {
namespace {

using namespace std::chrono_literals;

constexpr const char* kTextMime = "text/plain;charset=utf-8";
constexpr unsigned kRgba8 = 0x8058;
constexpr std::size_t kClipboardLimit = 1 << 20;
// The pointer is one more touch point, apart from any finger's.
constexpr int kPointerId = -1;

std::chrono::milliseconds milliseconds(std::uint32_t time) {
  return std::chrono::milliseconds(time);
}

SkPoint point(wl_fixed_t x, wl_fixed_t y) {
  return {static_cast<float>(wl_fixed_to_double(x)), static_cast<float>(wl_fixed_to_double(y))};
}

// A paste in progress: the pipe's read end and what has arrived.
struct Transfer {
  int fd = -1;
  guint source = 0;
  std::string text;
  std::function<void(std::string)> done;

  ~Transfer() {
    if (source != 0) {
      g_source_remove(source);
    }
    if (fd >= 0) {
      close(fd);
    }
  }
};

}  // namespace

struct Window::Impl final : SceneOutput {
  struct DisplaySource {
    GSource base;
    Impl* impl;
    gpointer tag;
    bool reading;
  };

  foundation::MainLoop& loop;
  Options options;
  std::unique_ptr<Scene> scene;
  std::function<void()> closed;
  std::function<void(float)> scaled;

  wl_display* display = nullptr;
  wl_registry* registry = nullptr;
  wl_compositor* compositor = nullptr;
  xdg_wm_base* shell = nullptr;
  wl_seat* seat = nullptr;
  wl_touch* touch = nullptr;
  wl_pointer* pointer = nullptr;
  wl_keyboard* keyboard = nullptr;
  wl_data_device_manager* dataManager = nullptr;
  wl_data_device* dataDevice = nullptr;
  wl_data_source* dataSource = nullptr;
  wl_data_offer* offer = nullptr;
  wl_data_offer* selection = nullptr;
  wp_viewporter* viewporter = nullptr;
  wp_viewport* viewport = nullptr;
  wp_fractional_scale_manager_v1* scaleManager = nullptr;
  wp_fractional_scale_v1* fractional = nullptr;
  zwp_text_input_manager_v3* textManager = nullptr;
  zwp_text_input_v3* textInput = nullptr;
  wl_surface* surface = nullptr;
  xdg_surface* shellSurface = nullptr;
  xdg_toplevel* toplevel = nullptr;
  wl_callback* frameCallback = nullptr;
  GSource* source = nullptr;

  EGLDisplay egl = EGL_NO_DISPLAY;
  EGLContext context = EGL_NO_CONTEXT;
  EGLSurface eglSurface = EGL_NO_SURFACE;
  EGLConfig config = nullptr;
  wl_egl_window* native = nullptr;
  sk_sp<GrDirectContext> skia;

  SkISize size = SkISize::Make(360, 640);
  SkISize pending = SkISize::MakeEmpty();
  float scale = 1;
  bool configured = false;
  bool dirty = true;
  bool frameRequested = false;
  foundation::Source drawTimer;

  xkb_context* xkb = nullptr;
  xkb_keymap* keymap = nullptr;
  xkb_state* keys = nullptr;
  std::int32_t repeatRate = 25;
  std::int32_t repeatDelay = 500;
  foundation::Source repeatTimer;
  std::uint32_t repeatingKey = 0;

  std::optional<SkPoint> pressed;  // where the pointer's button is down
  SkPoint pointerAt = {0, 0};
  std::uint32_t serial = 0;

  bool textEntered = false;
  std::optional<TextInputState> textState;
  graphics::TextInputUpdate textUpdate;

  std::string clipboard;  // what this window offers
  std::unique_ptr<Transfer> transfer;

  Impl(foundation::MainLoop& mainLoop, Options given) : loop(mainLoop), options(std::move(given)) {}

  ~Impl() override {
    if (scene) {
      scene->setOutput(nullptr);
    }
    transfer.reset();
    drawTimer.reset();
    repeatTimer.reset();
    if (source) {
      g_source_destroy(source);
      g_source_unref(source);
    }
    // Skia releases its objects while the context is current.
    skia.reset();
    if (egl != EGL_NO_DISPLAY) {
      eglMakeCurrent(egl, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
      if (eglSurface != EGL_NO_SURFACE) {
        eglDestroySurface(egl, eglSurface);
      }
      if (context != EGL_NO_CONTEXT) {
        eglDestroyContext(egl, context);
      }
      eglTerminate(egl);
    }
    if (native) {
      wl_egl_window_destroy(native);
    }
    if (keys) {
      xkb_state_unref(keys);
    }
    if (keymap) {
      xkb_keymap_unref(keymap);
    }
    if (xkb) {
      xkb_context_unref(xkb);
    }
    // Disconnecting frees every object of the connection in the compositor.
    if (display) {
      wl_display_disconnect(display);
    }
  }

  // Connection.

  static gboolean prepare(GSource* base, gint* timeout) {
    auto* self = reinterpret_cast<DisplaySource*>(base);
    wl_display* connection = self->impl->display;
    *timeout = -1;
    if (wl_display_prepare_read(connection) != 0) {
      return TRUE;  // events wait to be dispatched
    }
    self->reading = true;
    wl_display_flush(connection);
    return FALSE;
  }

  static gboolean check(GSource* base) {
    auto* self = reinterpret_cast<DisplaySource*>(base);
    const bool readable = (g_source_query_unix_fd(base, self->tag) & G_IO_IN) != 0;
    if (self->reading) {
      self->reading = false;
      if (readable) {
        wl_display_read_events(self->impl->display);
      } else {
        wl_display_cancel_read(self->impl->display);
      }
    }
    return g_source_query_unix_fd(base, self->tag) != 0;
  }

  static gboolean dispatch(GSource* base, GSourceFunc, gpointer) {
    Impl* impl = reinterpret_cast<DisplaySource*>(base)->impl;
    if (wl_display_dispatch_pending(impl->display) < 0 ||
        wl_display_get_error(impl->display) != 0) {
      // Without the compositor there is no window, and nobody to ask.
      impl->loop.quit();
      return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
  }

  void attachSource() {
    static GSourceFuncs functions = [] {
      GSourceFuncs made{};
      made.prepare = prepare;
      made.check = check;
      made.dispatch = dispatch;
      return made;
    }();
    source = g_source_new(&functions, sizeof(DisplaySource));
    auto* self = reinterpret_cast<DisplaySource*>(source);
    self->impl = this;
    self->reading = false;
    self->tag = g_source_add_unix_fd(source, wl_display_get_fd(display),
                                     static_cast<GIOCondition>(G_IO_IN | G_IO_ERR | G_IO_HUP));
    g_source_attach(source, loop.context());
  }

  template <typename T>
  T* bind(std::uint32_t name, const wl_interface& interface, std::uint32_t version,
          std::uint32_t wanted) {
    return static_cast<T*>(wl_registry_bind(registry, name, &interface, std::min(version, wanted)));
  }

  static const wl_registry_listener& registryListener() {
    static const wl_registry_listener listener = [] {
      wl_registry_listener made{};
      made.global = [](void* data, wl_registry*, std::uint32_t name, const char* interface,
                       std::uint32_t version) {
        auto* self = static_cast<Impl*>(data);
        const auto is = [interface](const wl_interface& wanted) {
          return std::strcmp(interface, wanted.name) == 0;
        };
        if (is(wl_compositor_interface)) {
          self->compositor = self->bind<wl_compositor>(name, wl_compositor_interface, version, 4);
        } else if (is(xdg_wm_base_interface)) {
          self->shell = self->bind<xdg_wm_base>(name, xdg_wm_base_interface, version, 2);
        } else if (is(wl_seat_interface) && !self->seat) {
          self->seat = self->bind<wl_seat>(name, wl_seat_interface, version, 5);
        } else if (is(wl_data_device_manager_interface)) {
          self->dataManager = self->bind<wl_data_device_manager>(
              name, wl_data_device_manager_interface, version, 1);
        } else if (is(wp_viewporter_interface)) {
          self->viewporter = self->bind<wp_viewporter>(name, wp_viewporter_interface, version, 1);
        } else if (is(wp_fractional_scale_manager_v1_interface)) {
          self->scaleManager = self->bind<wp_fractional_scale_manager_v1>(
              name, wp_fractional_scale_manager_v1_interface, version, 1);
        } else if (is(zwp_text_input_manager_v3_interface)) {
          self->textManager = self->bind<zwp_text_input_manager_v3>(
              name, zwp_text_input_manager_v3_interface, version, 1);
        }
      };
      made.global_remove = [](void*, wl_registry*, std::uint32_t) {};
      return made;
    }();
    return listener;
  }

  static const xdg_wm_base_listener& shellListener() {
    static const xdg_wm_base_listener listener = [] {
      xdg_wm_base_listener made{};
      made.ping = [](void*, xdg_wm_base* base, std::uint32_t id) { xdg_wm_base_pong(base, id); };
      return made;
    }();
    return listener;
  }

  static const xdg_surface_listener& surfaceListener() {
    static const xdg_surface_listener listener = [] {
      xdg_surface_listener made{};
      made.configure = [](void* data, xdg_surface* acknowledged, std::uint32_t id) {
        auto* self = static_cast<Impl*>(data);
        xdg_surface_ack_configure(acknowledged, id);
        if (!self->pending.isEmpty()) {
          self->size = self->pending;
        }
        self->configured = true;
        self->applySize();
      };
      return made;
    }();
    return listener;
  }

  static const xdg_toplevel_listener& toplevelListener() {
    static const xdg_toplevel_listener listener = [] {
      xdg_toplevel_listener made{};
      made.configure = [](void* data, xdg_toplevel*, std::int32_t width, std::int32_t height,
                          wl_array*) {
        auto* self = static_cast<Impl*>(data);
        self->pending = SkISize::Make(width, height);
      };
      made.close = [](void* data, xdg_toplevel*) {
        auto* self = static_cast<Impl*>(data);
        if (self->closed) {
          self->closed();
        }
      };
      return made;
    }();
    return listener;
  }

  static const wp_fractional_scale_v1_listener& scaleListener() {
    static const wp_fractional_scale_v1_listener listener = [] {
      wp_fractional_scale_v1_listener made{};
      made.preferred_scale = [](void* data, wp_fractional_scale_v1*, std::uint32_t in120ths) {
        auto* self = static_cast<Impl*>(data);
        self->scale = static_cast<float>(in120ths) / 120;
        if (self->scaled) {
          self->scaled(self->scale);
        }
        if (self->configured) {
          self->applySize();
        }
      };
      return made;
    }();
    return listener;
  }

  // Drawing.

  int pixels(int logical) const {
    return static_cast<int>(std::lround(static_cast<float>(logical) * scale));
  }

  void applySize() {
    if (native) {
      wl_egl_window_resize(native, pixels(size.width()), pixels(size.height()), 0, 0);
    }
    if (viewport) {
      wp_viewport_set_destination(viewport, size.width(), size.height());
    }
    scene->resize(size);
    dirty = true;
    schedule();
  }

  void schedule() {
    if (configured && !frameCallback && !drawTimer) {
      drawTimer = loop.after(0ms, [this] {
        drawTimer.reset();
        draw();
      });
    }
  }

  bool createSurface() {
    native = wl_egl_window_create(surface, pixels(size.width()), pixels(size.height()));
    if (!native) {
      return false;
    }
    eglSurface = eglCreatePlatformWindowSurface(egl, config, native, nullptr);
    if (eglSurface == EGL_NO_SURFACE || !eglMakeCurrent(egl, eglSurface, eglSurface, context)) {
      return false;
    }
    // The frame callbacks pace the drawing, so the swap never blocks the loop.
    eglSwapInterval(egl, 0);
    skia = GrDirectContexts::MakeGL(GrGLInterfaces::MakeEGL());
    return skia != nullptr;
  }

  void draw() {
    if (!configured || frameCallback) {
      return;
    }
    if (std::exchange(frameRequested, false)) {
      scene->frame(std::chrono::steady_clock::now());
    }
    if (!dirty) {
      // An animation that changed nothing yet has no buffer to wait for.
      if (frameRequested) {
        drawTimer = loop.after(16ms, [this] {
          drawTimer.reset();
          draw();
        });
      }
      return;
    }
    if (!eglMakeCurrent(egl, eglSurface, eglSurface, context)) {
      return;
    }
    const int width = pixels(size.width());
    const int height = pixels(size.height());
    GrGLFramebufferInfo info;
    info.fFBOID = 0;
    info.fFormat = kRgba8;
    const GrBackendRenderTarget target = GrBackendRenderTargets::MakeGL(width, height, 0, 8, info);
    const sk_sp<SkSurface> frame = SkSurfaces::WrapBackendRenderTarget(
        skia.get(), target, kBottomLeft_GrSurfaceOrigin, kRGBA_8888_SkColorType, nullptr, nullptr);
    if (!frame) {
      return;
    }
    dirty = false;
    SkCanvas& canvas = *frame->getCanvas();
    canvas.clear(SK_ColorBLACK);
    canvas.save();
    canvas.scale(static_cast<float>(width) / static_cast<float>(size.width()),
                 static_cast<float>(height) / static_cast<float>(size.height()));
    scene->paint(canvas);
    canvas.restore();
    skia->flushAndSubmit(frame.get());

    static const wl_callback_listener listener = [] {
      wl_callback_listener made{};
      made.done = [](void* data, wl_callback* callback, std::uint32_t) {
        auto* self = static_cast<Impl*>(data);
        wl_callback_destroy(callback);
        self->frameCallback = nullptr;
        if (self->dirty || self->frameRequested) {
          self->draw();
        }
      };
      return made;
    }();
    frameCallback = wl_surface_frame(surface);
    wl_callback_add_listener(frameCallback, &listener, this);
    if (!eglSwapBuffers(egl, eglSurface)) {
      // Nothing was committed, so the callback would never be done.
      g_warning("window: cannot show a frame: EGL error %#x", static_cast<unsigned>(eglGetError()));
      wl_callback_destroy(frameCallback);
      frameCallback = nullptr;
      dirty = true;
      drawTimer = loop.after(100ms, [this] {
        drawTimer.reset();
        draw();
      });
    }
  }

  void damage(const SkIRect&) override {
    dirty = true;
    schedule();
  }

  void requestFrame() override {
    frameRequested = true;
    schedule();
  }

  // Text input.

  void setTextInput(const std::optional<TextInputState>& state) override {
    textState = state;
    sendTextState();
  }

  void sendTextState() {
    if (!textInput || !textEntered) {
      return;
    }
    if (!textState) {
      zwp_text_input_v3_disable(textInput);
      zwp_text_input_v3_commit(textInput);
      return;
    }
    zwp_text_input_v3_enable(textInput);
    if (!textState->password) {
      zwp_text_input_v3_set_surrounding_text(textInput, textState->surrounding.c_str(),
                                             textState->cursor, textState->anchor);
    }
    zwp_text_input_v3_set_content_type(
        textInput,
        textState->password ? ZWP_TEXT_INPUT_V3_CONTENT_HINT_SENSITIVE_DATA |
                                  ZWP_TEXT_INPUT_V3_CONTENT_HINT_HIDDEN_TEXT
                            : ZWP_TEXT_INPUT_V3_CONTENT_HINT_NONE,
        textState->password ? ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_PASSWORD
                            : ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_NORMAL);
    const SkIRect& cursor = textState->cursorRect;
    zwp_text_input_v3_set_cursor_rectangle(textInput, cursor.x(), cursor.y(), cursor.width(),
                                           cursor.height());
    zwp_text_input_v3_commit(textInput);
  }

  static const zwp_text_input_v3_listener& textListener() {
    static const zwp_text_input_v3_listener listener = [] {
      zwp_text_input_v3_listener made{};
      made.enter = [](void* data, zwp_text_input_v3*, wl_surface*) {
        auto* self = static_cast<Impl*>(data);
        self->textEntered = true;
        self->sendTextState();
      };
      made.leave = [](void* data, zwp_text_input_v3* input, wl_surface*) {
        auto* self = static_cast<Impl*>(data);
        self->textEntered = false;
        zwp_text_input_v3_disable(input);
        zwp_text_input_v3_commit(input);
      };
      made.preedit_string = [](void* data, zwp_text_input_v3*, const char* text, std::int32_t,
                               std::int32_t) {
        static_cast<Impl*>(data)->textUpdate.preedit(text ? text : "");
      };
      made.commit_string = [](void* data, zwp_text_input_v3*, const char* text) {
        static_cast<Impl*>(data)->textUpdate.commit(text ? text : "");
      };
      made.delete_surrounding_text = [](void* data, zwp_text_input_v3*, std::uint32_t before,
                                        std::uint32_t after) {
        static_cast<Impl*>(data)->textUpdate.deleteSurrounding(before, after);
      };
      made.done = [](void* data, zwp_text_input_v3*, std::uint32_t) {
        auto* self = static_cast<Impl*>(data);
        self->scene->textInput(self->textUpdate.take());
      };
      return made;
    }();
    return listener;
  }

  // Touch and pointer.

  void send(TouchPhase phase, int id, SkPoint at, std::uint32_t time) {
    scene->touch({phase, id, at, milliseconds(time)});
  }

  std::vector<std::pair<int, SkPoint>> fingers;

  static const wl_touch_listener& touchListener() {
    static const wl_touch_listener listener = [] {
      wl_touch_listener made{};
      made.down = [](void* data, wl_touch*, std::uint32_t id, std::uint32_t time, wl_surface*,
                     std::int32_t finger, wl_fixed_t x, wl_fixed_t y) {
        auto* self = static_cast<Impl*>(data);
        self->serial = id;
        self->fingers.emplace_back(finger, point(x, y));
        self->send(TouchPhase::Down, finger, point(x, y), time);
      };
      made.up = [](void* data, wl_touch*, std::uint32_t id, std::uint32_t time,
                   std::int32_t finger) {
        auto* self = static_cast<Impl*>(data);
        self->serial = id;
        for (auto each = self->fingers.begin(); each != self->fingers.end(); ++each) {
          if (each->first == finger) {
            const SkPoint at = each->second;
            self->fingers.erase(each);
            self->send(TouchPhase::Up, finger, at, time);
            return;
          }
        }
      };
      made.motion = [](void* data, wl_touch*, std::uint32_t time, std::int32_t finger, wl_fixed_t x,
                       wl_fixed_t y) {
        auto* self = static_cast<Impl*>(data);
        for (auto& each : self->fingers) {
          if (each.first == finger) {
            each.second = point(x, y);
            self->send(TouchPhase::Motion, finger, each.second, time);
          }
        }
      };
      made.frame = [](void*, wl_touch*) {};
      made.cancel = [](void* data, wl_touch*) {
        auto* self = static_cast<Impl*>(data);
        const auto held = std::exchange(self->fingers, {});
        for (const auto& [finger, at] : held) {
          self->send(TouchPhase::Cancel, finger, at, 0);
        }
      };
      return made;
    }();
    return listener;
  }

  static const wl_pointer_listener& pointerListener() {
    static const wl_pointer_listener listener = [] {
      wl_pointer_listener made{};
      made.enter = [](void* data, wl_pointer*, std::uint32_t, wl_surface*, wl_fixed_t x,
                      wl_fixed_t y) { static_cast<Impl*>(data)->pointerAt = point(x, y); };
      made.leave = [](void*, wl_pointer*, std::uint32_t, wl_surface*) {};
      made.motion = [](void* data, wl_pointer*, std::uint32_t time, wl_fixed_t x, wl_fixed_t y) {
        auto* self = static_cast<Impl*>(data);
        self->pointerAt = point(x, y);
        if (self->pressed) {
          self->send(TouchPhase::Motion, kPointerId, self->pointerAt, time);
        }
      };
      made.button = [](void* data, wl_pointer*, std::uint32_t id, std::uint32_t time,
                       std::uint32_t button, std::uint32_t state) {
        auto* self = static_cast<Impl*>(data);
        self->serial = id;
        if (button != BTN_LEFT) {
          return;
        }
        const bool down = state == WL_POINTER_BUTTON_STATE_PRESSED;
        if (down == self->pressed.has_value()) {
          return;
        }
        self->pressed = down ? std::optional<SkPoint>(self->pointerAt) : std::nullopt;
        self->send(down ? TouchPhase::Down : TouchPhase::Up, kPointerId, self->pointerAt, time);
      };
      made.axis = [](void*, wl_pointer*, std::uint32_t, std::uint32_t, wl_fixed_t) {};
      made.frame = [](void*, wl_pointer*) {};
      made.axis_source = [](void*, wl_pointer*, std::uint32_t) {};
      made.axis_stop = [](void*, wl_pointer*, std::uint32_t, std::uint32_t) {};
      made.axis_discrete = [](void*, wl_pointer*, std::uint32_t, std::int32_t) {};
      return made;
    }();
    return listener;
  }

  // Keys.

  void key(std::uint32_t code, bool down, bool repeated) {
    if (!keys) {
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
    char text[64];
    if (xkb_state_key_get_utf8(keys, code + 8, text, sizeof(text)) > 0 &&
        static_cast<unsigned char>(text[0]) >= 0x20 && text[0] != 0x7F) {
      event.text = text;
    }
    scene->key(event);
  }

  void repeat(std::uint32_t code, std::chrono::milliseconds delay) {
    repeatingKey = code;
    repeatTimer = loop.after(delay, [this, code] {
      key(code, true, true);
      repeat(code, std::chrono::milliseconds(1000 / std::max(repeatRate, 1)));
    });
  }

  static const wl_keyboard_listener& keyboardListener() {
    static const wl_keyboard_listener listener = [] {
      wl_keyboard_listener made{};
      made.keymap = [](void* data, wl_keyboard*, std::uint32_t format, std::int32_t fd,
                       std::uint32_t length) {
        auto* self = static_cast<Impl*>(data);
        if (format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 && length > 0) {
          void* mapped = mmap(nullptr, length, PROT_READ, MAP_PRIVATE, fd, 0);
          if (mapped != MAP_FAILED) {
            xkb_keymap* next =
                xkb_keymap_new_from_buffer(self->xkb, static_cast<const char*>(mapped),
                                           strnlen(static_cast<const char*>(mapped), length),
                                           XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
            munmap(mapped, length);
            if (next) {
              if (self->keys) {
                xkb_state_unref(self->keys);
              }
              if (self->keymap) {
                xkb_keymap_unref(self->keymap);
              }
              self->keymap = next;
              self->keys = xkb_state_new(next);
            }
          }
        }
        close(fd);
      };
      made.enter = [](void* data, wl_keyboard*, std::uint32_t id, wl_surface*, wl_array*) {
        static_cast<Impl*>(data)->serial = id;
      };
      made.leave = [](void* data, wl_keyboard*, std::uint32_t, wl_surface*) {
        static_cast<Impl*>(data)->repeatTimer.reset();
      };
      made.key = [](void* data, wl_keyboard*, std::uint32_t id, std::uint32_t, std::uint32_t code,
                    std::uint32_t state) {
        auto* self = static_cast<Impl*>(data);
        self->serial = id;
        const bool down = state == WL_KEYBOARD_KEY_STATE_PRESSED;
        if (!down && code == self->repeatingKey) {
          self->repeatTimer.reset();
        }
        self->key(code, down, false);
        if (down && self->keymap && self->repeatRate > 0 &&
            xkb_keymap_key_repeats(self->keymap, code + 8)) {
          self->repeat(code, std::chrono::milliseconds(self->repeatDelay));
        }
      };
      made.modifiers = [](void* data, wl_keyboard*, std::uint32_t, std::uint32_t depressed,
                          std::uint32_t latched, std::uint32_t locked, std::uint32_t group) {
        auto* self = static_cast<Impl*>(data);
        if (self->keys) {
          xkb_state_update_mask(self->keys, depressed, latched, locked, 0, 0, group);
        }
      };
      made.repeat_info = [](void* data, wl_keyboard*, std::int32_t rate, std::int32_t delay) {
        auto* self = static_cast<Impl*>(data);
        self->repeatRate = rate;
        self->repeatDelay = delay;
      };
      return made;
    }();
    return listener;
  }

  static const wl_seat_listener& seatListener() {
    static const wl_seat_listener listener = [] {
      wl_seat_listener made{};
      made.capabilities = [](void* data, wl_seat* announced, std::uint32_t capabilities) {
        auto* self = static_cast<Impl*>(data);
        if ((capabilities & WL_SEAT_CAPABILITY_TOUCH) != 0 && !self->touch) {
          self->touch = wl_seat_get_touch(announced);
          wl_touch_add_listener(self->touch, &touchListener(), self);
        }
        if ((capabilities & WL_SEAT_CAPABILITY_POINTER) != 0 && !self->pointer) {
          self->pointer = wl_seat_get_pointer(announced);
          wl_pointer_add_listener(self->pointer, &pointerListener(), self);
        }
        if ((capabilities & WL_SEAT_CAPABILITY_KEYBOARD) != 0 && !self->keyboard) {
          self->keyboard = wl_seat_get_keyboard(announced);
          wl_keyboard_add_listener(self->keyboard, &keyboardListener(), self);
        }
      };
      made.name = [](void*, wl_seat*, const char*) {};
      return made;
    }();
    return listener;
  }

  // Clipboard.

  static const wl_data_device_listener& deviceListener() {
    static const wl_data_device_listener listener = [] {
      wl_data_device_listener made{};
      made.data_offer = [](void* data, wl_data_device*, wl_data_offer* offered) {
        static_cast<Impl*>(data)->offer = offered;
      };
      made.enter = [](void*, wl_data_device*, std::uint32_t, wl_surface*, wl_fixed_t, wl_fixed_t,
                      wl_data_offer*) {};
      made.leave = [](void*, wl_data_device*) {};
      made.motion = [](void*, wl_data_device*, std::uint32_t, wl_fixed_t, wl_fixed_t) {};
      made.drop = [](void*, wl_data_device*) {};
      made.selection = [](void* data, wl_data_device*, wl_data_offer* chosen) {
        auto* self = static_cast<Impl*>(data);
        if (self->selection && self->selection != chosen) {
          wl_data_offer_destroy(self->selection);
        }
        self->selection = chosen;
      };
      return made;
    }();
    return listener;
  }

  static const wl_data_source_listener& sourceListener() {
    static const wl_data_source_listener listener = [] {
      wl_data_source_listener made{};
      made.target = [](void*, wl_data_source*, const char*) {};
      made.send = [](void* data, wl_data_source*, const char*, std::int32_t fd) {
        const auto* self = static_cast<Impl*>(data);
        // A reader that stops reading must not block the window.
        fcntl(fd, F_SETFL, O_NONBLOCK);
        std::size_t sent = 0;
        while (sent < self->clipboard.size()) {
          const ssize_t count =
              write(fd, self->clipboard.data() + sent, self->clipboard.size() - sent);
          if (count <= 0) {
            break;
          }
          sent += static_cast<std::size_t>(count);
        }
        close(fd);
      };
      made.cancelled = [](void* data, wl_data_source* cancelled) {
        auto* self = static_cast<Impl*>(data);
        wl_data_source_destroy(cancelled);
        if (self->dataSource == cancelled) {
          self->dataSource = nullptr;
        }
      };
      return made;
    }();
    return listener;
  }

  void receive(std::function<void(std::string)> done) {
    if (!selection) {
      return;
    }
    int ends[2] = {-1, -1};
    if (!g_unix_open_pipe(ends, FD_CLOEXEC, nullptr)) {
      return;
    }
    wl_data_offer_receive(selection, kTextMime, ends[1]);
    close(ends[1]);
    transfer = std::make_unique<Transfer>();
    transfer->fd = ends[0];
    transfer->done = std::move(done);
    transfer->source = g_unix_fd_add(
        ends[0], static_cast<GIOCondition>(G_IO_IN | G_IO_HUP),
        [](int fd, GIOCondition, gpointer data) -> gboolean {
          auto* self = static_cast<Impl*>(data);
          char buffer[4096];
          const ssize_t count = read(fd, buffer, sizeof(buffer));
          if (count > 0 && self->transfer->text.size() < kClipboardLimit) {
            self->transfer->text.append(buffer, static_cast<std::size_t>(count));
            return G_SOURCE_CONTINUE;
          }
          const auto finished = std::move(self->transfer);
          // GLib removes the source as this returns.
          finished->source = 0;
          if (finished->done && !finished->text.empty()) {
            finished->done(std::move(finished->text));
          }
          return G_SOURCE_REMOVE;
        },
        this);
  }

  foundation::Result<void> initialize(const Appearance& appearance, std::unique_ptr<View> root) {
    scene = std::make_unique<Scene>(loop, appearance, std::move(root));
    display = wl_display_connect(nullptr);
    if (!display) {
      return foundation::Error{"window", "cannot connect to the compositor"};
    }
    registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &registryListener(), this);
    wl_display_roundtrip(display);
    if (!compositor || !shell) {
      return foundation::Error{"window", "the compositor lacks a required protocol"};
    }
    xdg_wm_base_add_listener(shell, &shellListener(), this);
    xkb = xkb_context_new(XKB_CONTEXT_NO_FLAGS);

    surface = wl_compositor_create_surface(compositor);
    if (viewporter && scaleManager) {
      viewport = wp_viewporter_get_viewport(viewporter, surface);
      fractional = wp_fractional_scale_manager_v1_get_fractional_scale(scaleManager, surface);
      wp_fractional_scale_v1_add_listener(fractional, &scaleListener(), this);
    }
    if (seat) {
      wl_seat_add_listener(seat, &seatListener(), this);
      if (dataManager) {
        dataDevice = wl_data_device_manager_get_data_device(dataManager, seat);
        wl_data_device_add_listener(dataDevice, &deviceListener(), this);
      }
      if (textManager) {
        textInput = zwp_text_input_manager_v3_get_text_input(textManager, seat);
        zwp_text_input_v3_add_listener(textInput, &textListener(), this);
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
    const EGLint version[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    if (!eglBindAPI(EGL_OPENGL_ES_API) || !eglChooseConfig(egl, attributes, &config, 1, &found) ||
        found < 1) {
      return foundation::Error{"window", "no suitable EGL configuration"};
    }
    context = eglCreateContext(egl, config, EGL_NO_CONTEXT, version);
    if (context == EGL_NO_CONTEXT || !createSurface()) {
      return foundation::Error{"window", "cannot create the OpenGL ES surface"};
    }

    shellSurface = xdg_wm_base_get_xdg_surface(shell, surface);
    xdg_surface_add_listener(shellSurface, &surfaceListener(), this);
    toplevel = xdg_surface_get_toplevel(shellSurface);
    xdg_toplevel_add_listener(toplevel, &toplevelListener(), this);
    xdg_toplevel_set_app_id(toplevel, options.appId.c_str());
    xdg_toplevel_set_title(toplevel, options.title.c_str());
    scene->setOutput(this);
    wl_surface_commit(surface);
    attachSource();
    return {};
  }
};

foundation::Result<std::unique_ptr<Window>> Window::open(foundation::MainLoop& loop,
                                                         const Appearance& appearance,
                                                         std::unique_ptr<View> root,
                                                         Options options) {
  auto impl = std::make_unique<Impl>(loop, std::move(options));
  if (auto ready = impl->initialize(appearance, std::move(root)); !ready) {
    return ready.error();
  }
  return std::unique_ptr<Window>(new Window(std::move(impl)));
}

Window::Window(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Window::~Window() = default;

Scene& Window::scene() { return *impl_->scene; }

void Window::setOnClose(std::function<void()> callback) { impl_->closed = std::move(callback); }

void Window::setOnScale(std::function<void(float)> callback) {
  impl_->scaled = std::move(callback);
  impl_->scaled(impl_->scale);
}

void Window::copy(std::string text) {
  if (!impl_->dataDevice) {
    return;
  }
  impl_->clipboard = std::move(text);
  if (impl_->dataSource) {
    wl_data_source_destroy(impl_->dataSource);
  }
  impl_->dataSource = wl_data_device_manager_create_data_source(impl_->dataManager);
  wl_data_source_add_listener(impl_->dataSource, &Impl::sourceListener(), impl_.get());
  wl_data_source_offer(impl_->dataSource, kTextMime);
  wl_data_device_set_selection(impl_->dataDevice, impl_->dataSource, impl_->serial);
}

void Window::paste(std::function<void(std::string)> done) { impl_->receive(std::move(done)); }

}  // namespace veyrune::toolkit
