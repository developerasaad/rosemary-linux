// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Graphics/Display.h"

#include <glib.h>
#include <sys/mman.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <string_view>
#include <utility>

#include "Foundation/UniqueFd.h"
#include "Graphics/Connection.h"
#include "Graphics/Renderer.h"
#include "Graphics/WaylandSource.h"
#include "include/core/SkGraphics.h"

namespace veyrune::graphics {
namespace {

SkPoint point(wl_fixed_t x, wl_fixed_t y) {
  return {static_cast<float>(wl_fixed_to_double(x)), static_cast<float>(wl_fixed_to_double(y))};
}

Surface* surfaceOf(wl_surface* surface) {
  return surface ? static_cast<Surface*>(wl_surface_get_user_data(surface)) : nullptr;
}

foundation::Error waylandError(const char* message) { return {"wayland", message}; }

// The longest surrounding text that text-input-v3 accepts.
constexpr std::size_t kSurroundingBytes = 4000;

}  // namespace

Display::Display(foundation::MainLoop& loop, FailureHandler onFailure)
    : loop_(loop), onFailure_(std::move(onFailure)), connection_(std::make_unique<Connection>()) {}

Display::~Display() = default;

foundation::Result<std::unique_ptr<Display>> Display::connect(foundation::MainLoop& loop,
                                                              FailureHandler onFailure) {
  std::unique_ptr<Display> display(new Display(loop, std::move(onFailure)));
  if (auto ready = display->initialize(); !ready) {
    return ready.error();
  }
  return display;
}

foundation::Result<void> Display::initialize() {
  Connection& connection = *connection_;
  connection.display.reset(wl_display_connect(nullptr));
  if (!connection.display) {
    return waylandError("cannot connect to the compositor");
  }
  connection.registry.reset(wl_display_get_registry(connection.display.get()));
  static const wl_registry_listener listener = {
      .global =
          [](void* data, wl_registry*, std::uint32_t name, const char* interface,
             std::uint32_t version) {
            static_cast<Display*>(data)->bindGlobal(name, interface, version);
          },
      .global_remove = [](void* data, wl_registry*,
                          std::uint32_t name) { static_cast<Display*>(data)->removeGlobal(name); }};
  wl_registry_add_listener(connection.registry.get(), &listener, this);
  // One roundtrip for the globals, one for what they send when bound.
  for (int i = 0; i < 2; ++i) {
    if (auto done = roundtrip(); !done) {
      return done;
    }
  }
  if (!connection.compositor || !connection.shm || !connection.viewporter ||
      !connection.layerShell) {
    return waylandError(
        "the compositor lacks wl_compositor 4, wl_shm, wp_viewporter or zwlr_layer_shell_v1");
  }

  SkGraphics::SetFontCacheLimit(kGlyphCacheBytes);
  SkGraphics::SetResourceCacheTotalByteLimit(kImageCacheBytes);
  createTextInput();

  frameStats_ = g_strcmp0(g_getenv("VEYRUNE_FRAME_STATS"), "1") == 0;
  const char* renderer = g_getenv("VEYRUNE_RENDERER");
  if (g_strcmp0(renderer, "software") == 0) {
    g_warning("software rendering is active (VEYRUNE_RENDERER=software)");
    renderer_ = createShmRenderer(connection.shm.get());
  } else {
    if (renderer && *renderer) {
      g_warning("ignoring unknown VEYRUNE_RENDERER=%s", renderer);
    }
    auto egl = createEglRenderer(connection.display.get());
    if (!egl) {
      return egl.error();
    }
    renderer_ = std::move(egl).value();
  }
  source_ = std::make_unique<WaylandSource>(
      connection.display.get(), loop_.context(),
      [](void* data) {
        static_cast<Display*>(data)->fail(waylandError("the connection was lost"));
      },
      this);
  return {};
}

void Display::bindGlobal(std::uint32_t name, const char* interface, std::uint32_t version) {
  Connection& connection = *connection_;
  wl_registry* registry = connection.registry.get();
  const std::string_view offered = interface;
  const auto bind = [&](const wl_interface& type, std::uint32_t highest) {
    return wl_registry_bind(registry, name, &type, std::min(version, highest));
  };
  if (offered == wl_compositor_interface.name && version >= 4) {
    connection.compositor.reset(static_cast<wl_compositor*>(bind(wl_compositor_interface, 6)));
  } else if (offered == wl_shm_interface.name) {
    connection.shm.reset(static_cast<wl_shm*>(bind(wl_shm_interface, 1)));
  } else if (offered == wp_viewporter_interface.name) {
    connection.viewporter.reset(static_cast<wp_viewporter*>(bind(wp_viewporter_interface, 1)));
  } else if (offered == wp_fractional_scale_manager_v1_interface.name) {
    connection.fractionalScale.reset(static_cast<wp_fractional_scale_manager_v1*>(
        bind(wp_fractional_scale_manager_v1_interface, 1)));
  } else if (offered == zwlr_layer_shell_v1_interface.name && version >= 3) {
    // Phoc offers version 3, which lacks only on-demand keyboard focus.
    connection.layerShell.reset(
        static_cast<zwlr_layer_shell_v1*>(bind(zwlr_layer_shell_v1_interface, 4)));
  } else if (offered == ext_session_lock_manager_v1_interface.name) {
    connection.lockManager.reset(
        static_cast<ext_session_lock_manager_v1*>(bind(ext_session_lock_manager_v1_interface, 1)));
  } else if (offered == ext_idle_notifier_v1_interface.name) {
    connection.idleNotifier.reset(
        static_cast<ext_idle_notifier_v1*>(bind(ext_idle_notifier_v1_interface, 1)));
  } else if (offered == zwlr_output_power_manager_v1_interface.name) {
    connection.outputPowerManager.reset(static_cast<zwlr_output_power_manager_v1*>(
        bind(zwlr_output_power_manager_v1_interface, 1)));
  } else if (offered == zwlr_foreign_toplevel_manager_v1_interface.name) {
    connection.toplevelName = name;
    connection.toplevelVersion = version;
  } else if (offered == zwp_text_input_manager_v3_interface.name) {
    connection.textInputManager.reset(
        static_cast<zwp_text_input_manager_v3*>(bind(zwp_text_input_manager_v3_interface, 1)));
  } else if (offered == wl_seat_interface.name && version >= 5 && !connection.seat) {
    // Version 5 has touch frames; later versions add events nothing here uses.
    connection.seat.reset(static_cast<wl_seat*>(bind(wl_seat_interface, 5)));
    static const wl_seat_listener listener = {
        .capabilities =
            [](void* data, wl_seat*, std::uint32_t capabilities) {
              static_cast<Display*>(data)->setSeatCapabilities(capabilities);
            },
        .name = [](void*, wl_seat*, const char*) {}};
    wl_seat_add_listener(connection.seat.get(), &listener, this);
  } else if (offered == wl_output_interface.name && version >= 3) {
    auto output = std::make_unique<Output>();
    output->name = name;
    output->output.reset(static_cast<wl_output*>(bind(wl_output_interface, 3)));
    if (sessionLock_) {
      sessionLock_->addOutput(name, output->output.get());
    }
    if (outputPower_) {
      outputPower_->addOutput(name, output->output.get());
    }
    connection.outputs.push_back(std::move(output));
  }
}

void Display::removeGlobal(std::uint32_t name) {
  if (sessionLock_) {
    sessionLock_->removeOutput(name);
  }
  if (outputPower_) {
    outputPower_->removeOutput(name);
  }
  std::erase_if(connection_->outputs, [name](const auto& output) { return output->name == name; });
}

void Display::setSeatCapabilities(std::uint32_t capabilities) {
  Connection& connection = *connection_;
  if (!(capabilities & WL_SEAT_CAPABILITY_TOUCH)) {
    cancelTouches();
    connection.touch.reset();
  } else if (!connection.touch) {
    connection.touch.reset(wl_seat_get_touch(connection.seat.get()));
    listenToTouch();
  }
  if (!(capabilities & WL_SEAT_CAPABILITY_KEYBOARD)) {
    keyboardFocus_ = nullptr;
    stopRepeat();
    connection.keyboard.reset();
  } else if (!connection.keyboard) {
    connection.keyboard.reset(wl_seat_get_keyboard(connection.seat.get()));
    listenToKeyboard();
  }
}

// A delegate may destroy its surface while it handles an event, so nothing uses
// the surface after the call.
void Display::listenToTouch() {
  static const wl_touch_listener listener = {
      .down =
          [](void* data, wl_touch*, std::uint32_t, std::uint32_t time, wl_surface* surface,
             std::int32_t id, wl_fixed_t x, wl_fixed_t y) {
            Display* self = static_cast<Display*>(data);
            Surface* target = surfaceOf(surface);
            if (!target) {
              return;
            }
            self->touches_.down(id, target, point(x, y));
            target->delegate_.onTouch(
                *target, {TouchPhase::Down, id, point(x, y), std::chrono::milliseconds(time)});
          },
      .up =
          [](void* data, wl_touch*, std::uint32_t, std::uint32_t time, std::int32_t id) {
            Display* self = static_cast<Display*>(data);
            if (const auto lifted = self->touches_.lift(id)) {
              lifted->target->delegate_.onTouch(
                  *lifted->target,
                  {TouchPhase::Up, id, lifted->position, std::chrono::milliseconds(time)});
            }
          },
      .motion =
          [](void* data, wl_touch*, std::uint32_t time, std::int32_t id, wl_fixed_t x,
             wl_fixed_t y) {
            Display* self = static_cast<Display*>(data);
            if (const auto moved = self->touches_.move(id, point(x, y))) {
              moved->target->delegate_.onTouch(
                  *moved->target,
                  {TouchPhase::Motion, id, moved->position, std::chrono::milliseconds(time)});
            }
          },
      .frame = [](void*, wl_touch*) {},
      .cancel = [](void* data, wl_touch*) { static_cast<Display*>(data)->cancelTouches(); },
      .shape = [](void*, wl_touch*, std::int32_t, wl_fixed_t, wl_fixed_t) {},
      .orientation = [](void*, wl_touch*, std::int32_t, wl_fixed_t) {}};
  wl_touch_add_listener(connection_->touch.get(), &listener, this);
}

void Display::cancelTouches() {
  while (const auto cancelled = touches_.takeAny()) {
    cancelled->target->delegate_.onTouch(
        *cancelled->target,
        {TouchPhase::Cancel, cancelled->id, cancelled->position, std::chrono::milliseconds(0)});
  }
}

void Display::listenToKeyboard() {
  static const wl_keyboard_listener listener = {
      .keymap =
          [](void* data, wl_keyboard*, std::uint32_t format, std::int32_t fd, std::uint32_t size) {
            const foundation::UniqueFd file(fd);
            if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 || size == 0) {
              return;
            }
            void* map = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, file.get(), 0);
            if (map == reinterpret_cast<void*>(-1)) {  // MAP_FAILED, without its C cast
              g_warning("cannot map the keymap: %s", g_strerror(errno));
              return;
            }
            const char* text = static_cast<const char*>(map);
            if (!static_cast<Display*>(data)->keyboard_.setKeymap({text, strnlen(text, size)})) {
              g_warning("cannot compile the keymap");
            }
            munmap(map, size);
          },
      .enter = [](void* data, wl_keyboard*, std::uint32_t, wl_surface* surface,
                  wl_array*) { static_cast<Display*>(data)->keyboardFocus_ = surfaceOf(surface); },
      .leave =
          [](void* data, wl_keyboard*, std::uint32_t, wl_surface*) {
            Display* self = static_cast<Display*>(data);
            self->keyboardFocus_ = nullptr;
            self->stopRepeat();
          },
      .key =
          [](void* data, wl_keyboard*, std::uint32_t, std::uint32_t, std::uint32_t key,
             std::uint32_t state) {
            Display* self = static_cast<Display*>(data);
            const bool pressed = state == WL_KEYBOARD_KEY_STATE_PRESSED;
            if (pressed && self->repeatRate_ > 0 && self->keyboard_.repeats(key)) {
              self->repeatKey(key, std::chrono::milliseconds(self->repeatDelay_));
            } else if (!pressed && key == self->repeatCode_) {
              self->stopRepeat();
            }
            Surface* target = self->keyboardFocus_;
            if (!target) {
              return;
            }
            if (const auto event = self->keyboard_.translate(key, pressed)) {
              target->delegate_.onKey(*target, *event);
            }
          },
      .modifiers =
          [](void* data, wl_keyboard*, std::uint32_t, std::uint32_t depressed,
             std::uint32_t latched, std::uint32_t locked, std::uint32_t group) {
            static_cast<Display*>(data)->keyboard_.setModifiers(depressed, latched, locked, group);
          },
      .repeat_info =
          [](void* data, wl_keyboard*, std::int32_t rate, std::int32_t delay) {
            Display* self = static_cast<Display*>(data);
            self->repeatRate_ = rate;
            self->repeatDelay_ = delay;
            if (rate <= 0) {
              self->stopRepeat();
            }
          }};
  wl_keyboard_add_listener(connection_->keyboard.get(), &listener, this);
}

void Display::repeatKey(std::uint32_t code, std::chrono::milliseconds delay) {
  repeatCode_ = code;
  repeatTimer_ = loop_.after(delay, [this, code] {
    Surface* target = keyboardFocus_;
    auto event = keyboard_.translate(code, true);
    if (!target || !event) {
      return;
    }
    event->repeated = true;
    // Before the delegate, which may destroy the surface and so stop this.
    repeatKey(code, std::chrono::milliseconds(1000 / std::max(repeatRate_, 1)));
    target->delegate_.onKey(*target, *event);
  });
}

void Display::stopRepeat() {
  repeatTimer_.reset();
  repeatCode_ = 0;
}

void Display::createTextInput() {
  Connection& connection = *connection_;
  if (!connection.textInputManager || !connection.seat) {
    g_warning("the compositor lacks text input; the on-screen keyboard will not open by itself");
    return;
  }
  connection.textInput.reset(zwp_text_input_manager_v3_get_text_input(
      connection.textInputManager.get(), connection.seat.get()));
  static const zwp_text_input_v3_listener listener = {
      .enter =
          [](void* data, zwp_text_input_v3*, wl_surface* surface) {
            Display* self = static_cast<Display*>(data);
            self->textFocus_ = surfaceOf(surface);
            self->textEnabled_ = false;
            self->sendTextInput();
          },
      .leave =
          [](void* data, zwp_text_input_v3* textInput, wl_surface*) {
            Display* self = static_cast<Display*>(data);
            if (self->textEnabled_) {
              zwp_text_input_v3_disable(textInput);
              zwp_text_input_v3_commit(textInput);
            }
            self->textFocus_ = nullptr;
            self->textEnabled_ = false;
            self->textUpdate_.take();
          },
      .preedit_string =
          [](void* data, zwp_text_input_v3*, const char* text, std::int32_t, std::int32_t) {
            static_cast<Display*>(data)->textUpdate_.preedit(text ? text : "");
          },
      .commit_string =
          [](void* data, zwp_text_input_v3*, const char* text) {
            static_cast<Display*>(data)->textUpdate_.commit(text ? text : "");
          },
      .delete_surrounding_text =
          [](void* data, zwp_text_input_v3*, std::uint32_t before, std::uint32_t after) {
            static_cast<Display*>(data)->textUpdate_.deleteSurrounding(before, after);
          },
      // The serial only tells whether the input method saw the latest state; the
      // change applies either way, and the field then sends its new state.
      .done =
          [](void* data, zwp_text_input_v3*, std::uint32_t) {
            Display* self = static_cast<Display*>(data);
            const TextInputEvent event = self->textUpdate_.take();
            if (Surface* target = self->textFocus_) {
              target->delegate_.onTextInput(*target, event);
            }
          }};
  zwp_text_input_v3_add_listener(connection.textInput.get(), &listener, this);
}

void Display::updateTextInput(const Surface& surface) {
  if (&surface == textFocus_) {
    sendTextInput();
  }
}

void Display::sendTextInput() {
  zwp_text_input_v3* textInput = connection_->textInput.get();
  if (!textInput || !textFocus_) {
    return;
  }
  const std::optional<TextInputState>& state = textFocus_->textInput_;
  if (!state) {
    if (textEnabled_) {
      zwp_text_input_v3_disable(textInput);
      zwp_text_input_v3_commit(textInput);
      textEnabled_ = false;
    }
    return;
  }
  if (!textEnabled_) {
    zwp_text_input_v3_enable(textInput);
    textEnabled_ = true;
  }
  std::uint32_t hint = ZWP_TEXT_INPUT_V3_CONTENT_HINT_NONE;
  std::uint32_t purpose = ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_NORMAL;
  if (state->password) {
    hint = static_cast<std::uint32_t>(ZWP_TEXT_INPUT_V3_CONTENT_HINT_HIDDEN_TEXT) |
           static_cast<std::uint32_t>(ZWP_TEXT_INPUT_V3_CONTENT_HINT_SENSITIVE_DATA);
    purpose = ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_PASSWORD;
  }
  zwp_text_input_v3_set_content_type(textInput, hint, purpose);
  if (!state->password && state->surrounding.size() <= kSurroundingBytes) {
    zwp_text_input_v3_set_surrounding_text(textInput, state->surrounding.c_str(), state->cursor,
                                           state->anchor);
  }
  const SkIRect& cursor = state->cursorRect;
  zwp_text_input_v3_set_cursor_rectangle(textInput, cursor.x(), cursor.y(), cursor.width(),
                                         cursor.height());
  zwp_text_input_v3_commit(textInput);
}

std::unique_ptr<LayerSurface> Display::createLayerSurface(const LayerOptions& options,
                                                          SurfaceDelegate& delegate) {
  return std::unique_ptr<LayerSurface>(new LayerSurface(*this, options, delegate));
}

foundation::Result<std::unique_ptr<SessionLock>> Display::lockSession(SurfaceDelegate& delegate,
                                                                      LockCallbacks callbacks) {
  if (!connection_->lockManager) {
    return waylandError("the compositor lacks ext_session_lock_manager_v1");
  }
  if (sessionLock_) {
    return waylandError("the session is already being locked");
  }
  std::unique_ptr<SessionLock> lock(new SessionLock(*this, delegate, std::move(callbacks)));
  sessionLock_ = lock.get();
  return lock;
}

foundation::Result<std::unique_ptr<IdleTimer>> Display::createIdleTimer(
    std::chrono::milliseconds timeout, IdleTimer::Callbacks callbacks) {
  Connection& connection = *connection_;
  if (!connection.idleNotifier || !connection.seat) {
    return waylandError("the compositor lacks ext_idle_notifier_v1");
  }
  return std::unique_ptr<IdleTimer>(new IdleTimer(
      ext_idle_notifier_v1_get_idle_notification(connection.idleNotifier.get(),
                                                 static_cast<std::uint32_t>(timeout.count()),
                                                 connection.seat.get()),
      std::move(callbacks)));
}

foundation::Result<std::unique_ptr<OutputPower>> Display::createOutputPower(
    OutputPower::Changed changed) {
  Connection& connection = *connection_;
  if (!connection.outputPowerManager) {
    return waylandError("the compositor lacks zwlr_output_power_manager_v1");
  }
  if (outputPower_) {
    return waylandError("the display power is already controlled");
  }
  std::unique_ptr<OutputPower> power(
      new OutputPower(*this, connection.outputPowerManager.get(), std::move(changed)));
  outputPower_ = power.get();
  for (const auto& output : connection.outputs) {
    power->addOutput(output->name, output->output.get());
  }
  return power;
}

foundation::Result<std::unique_ptr<Toplevels>> Display::createToplevels(
    std::function<void()> changed) {
  Connection& connection = *connection_;
  if (!connection.toplevelName || !connection.seat) {
    return waylandError("the compositor lacks zwlr_foreign_toplevel_manager_v1");
  }
  // Version 3 names the window that a dialog belongs to.
  auto* manager = static_cast<zwlr_foreign_toplevel_manager_v1*>(wl_registry_bind(
      connection.registry.get(), connection.toplevelName,
      &zwlr_foreign_toplevel_manager_v1_interface, std::min(connection.toplevelVersion, 3U)));
  return std::unique_ptr<Toplevels>(
      new Toplevels(manager, connection.seat.get(), std::move(changed)));
}

foundation::Result<void> Display::roundtrip() {
  releaseRead();
  if (wl_display_roundtrip(connection_->display.get()) < 0) {
    return waylandError("the connection was lost");
  }
  return {};
}

void Display::releaseRead() {
  if (source_) {
    source_->releaseRead();
  }
}

void Display::forget(const Surface& surface) {
  touches_.forget(&surface);
  if (keyboardFocus_ == &surface) {
    keyboardFocus_ = nullptr;
    stopRepeat();
  }
  if (textFocus_ == &surface) {
    textFocus_ = nullptr;
    textEnabled_ = false;
  }
}

void Display::fail(const foundation::Error& error) {
  if (failed_) {
    return;
  }
  failed_ = true;
  g_critical("%s", error.describe().c_str());
  if (onFailure_) {
    onFailure_(error);
  }
}

}  // namespace veyrune::graphics
