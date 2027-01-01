// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Presentation/CompositorLink.h"

#include <fcntl.h>
#include <glib.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

#include <algorithm>
#include <utility>

#include "Foundation/FileSelection.h"
#include "Foundation/UniqueFd.h"
#include "include/core/SkImageInfo.h"
#include "veyrune-interface-v1-client-protocol.h"

namespace veyrune::interface {
namespace {

// The image in a shared memory buffer, or null. The caller destroys it.
wl_buffer* upload(toolkit::Display& display, const sk_sp<SkImage>& image) {
  if (!image || !display.shm()) {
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
    wl_shm_pool* pool =
        wl_shm_create_pool(display.shm(), memory.get(), static_cast<std::int32_t>(bytes));
    buffer = wl_shm_pool_create_buffer(pool, 0, info.width(), info.height(),
                                       static_cast<std::int32_t>(stride), WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
  }
  munmap(mapped, bytes);
  return buffer;
}

}  // namespace

struct CompositorLink::Listener {
  static CompositorLink* self(void* data) { return static_cast<CompositorLink*>(data); }

  static void mode(void* data, veyrune_interface_v1*, std::uint32_t mode, const char* user) {
    if (self(data)->events_.mode) {
      self(data)->events_.mode(static_cast<graphics::SessionMode>(mode), user);
    }
  }
  static void locked(void* data, veyrune_interface_v1*, std::uint32_t locked) {
    if (self(data)->events_.locked) {
      self(data)->events_.locked(locked != 0);
    }
  }
  static void display(void* data, veyrune_interface_v1*, std::uint32_t on) {
    if (self(data)->events_.display) {
      self(data)->events_.display(on != 0);
    }
  }
  static void authentication(void* data, veyrune_interface_v1*, std::uint32_t busy,
                             const char* message) {
    if (self(data)->events_.authentication) {
      self(data)->events_.authentication(busy != 0, message);
    }
  }
  static void window(void* data, veyrune_interface_v1*, std::uint32_t id, const char* appId,
                     const char* title, std::uint32_t state) {
    CompositorLink* link = self(data);
    std::erase_if(link->windows_, [id](const auto& each) { return each.id == id; });
    link->windows_.push_back(
        {.id = id,
         .appId = appId,
         .title = title,
         .active = (state & VEYRUNE_INTERFACE_V1_WINDOW_STATE_ACTIVE) != 0,
         .minimized = (state & VEYRUNE_INTERFACE_V1_WINDOW_STATE_MINIMIZED) != 0});
    if (link->events_.windows) {
      link->events_.windows();
    }
  }
  static void windowClosed(void* data, veyrune_interface_v1*, std::uint32_t id) {
    CompositorLink* link = self(data);
    std::erase_if(link->windows_, [id](const auto& each) { return each.id == id; });
    if (link->events_.windows) {
      link->events_.windows();
    }
  }
  static void front(void* data, veyrune_interface_v1*, std::uint32_t front) {
    if (self(data)->events_.front) {
      self(data)->events_.front(static_cast<Front>(front));
    }
  }
  static void token(void* data, veyrune_interface_v1*, std::uint32_t serial, const char* token) {
    CompositorLink* link = self(data);
    if (const auto found = link->tokens_.find(serial); found != link->tokens_.end()) {
      const auto done = std::move(found->second);
      link->tokens_.erase(found);
      done(token);
    }
  }
  static void launchFailed(void* data, veyrune_interface_v1*, const char* appId) {
    if (self(data)->events_.launchFailed) {
      self(data)->events_.launchFailed(appId);
    }
  }
  static void volumeKey(void* data, veyrune_interface_v1*, std::int32_t direction) {
    if (self(data)->events_.volumeKey) {
      self(data)->events_.volumeKey(direction);
    }
  }
  static void powerMenu(void* data, veyrune_interface_v1*) {
    if (self(data)->events_.powerMenu) {
      self(data)->events_.powerMenu();
    }
  }
  static void back(void* data, veyrune_interface_v1*) {
    if (self(data)->events_.back) {
      self(data)->events_.back();
    }
  }
  static void message(void* data, veyrune_interface_v1*, const char* text) {
    if (self(data)->events_.message) {
      self(data)->events_.message(text);
    }
  }
  static void control(void* data, veyrune_interface_v1*, const char* line) {
    if (self(data)->events_.control) {
      self(data)->events_.control(line);
    }
  }
  static void redraw(void* data, veyrune_interface_v1*) {
    if (self(data)->events_.redraw) {
      self(data)->events_.redraw();
    }
  }
  static void ready(void* data, veyrune_interface_v1*) {
    if (self(data)->events_.ready) {
      self(data)->events_.ready();
    }
  }

  static void tileIcon(void* data, veyrune_interface_v1*, const char* appId, std::uint32_t hidden,
                       std::uint32_t serial) {
    if (self(data)->events_.tileIcon) {
      self(data)->events_.tileIcon(appId, hidden != 0, serial);
    }
  }

  static void barTone(void* data, veyrune_interface_v1*, std::uint32_t top, std::uint32_t bottom) {
    const auto tone = [](std::uint32_t value) {
      return value == VEYRUNE_INTERFACE_V1_TONE_DARK    ? toolkit::BarTone::DarkContent
             : value == VEYRUNE_INTERFACE_V1_TONE_LIGHT ? toolkit::BarTone::LightContent
                                                        : toolkit::BarTone::Appearance;
    };
    if (self(data)->events_.barTone) {
      self(data)->events_.barTone(tone(top), tone(bottom));
    }
  }

  static void overview(void* data, veyrune_interface_v1*, wl_fixed_t hint, wl_fixed_t shown) {
    const auto part = [](wl_fixed_t value) {
      return std::clamp(static_cast<float>(wl_fixed_to_double(value)), 0.0F, 1.0F);
    };
    if (self(data)->events_.overview) {
      self(data)->events_.overview(part(hint), part(shown));
    }
  }

  static void behind(void* data, veyrune_interface_v1*, wl_fixed_t amount) {
    if (self(data)->events_.behind) {
      self(data)->events_.behind(
          std::clamp(static_cast<float>(wl_fixed_to_double(amount)), 0.0F, 1.0F));
    }
  }

  static void filesClipboard(void* data, veyrune_interface_v1*, std::uint32_t generation,
                             std::int32_t descriptor) {
    const foundation::UniqueFd files(descriptor);
    // A file in memory, complete when it arrives.
    std::string text;
    char buffer[65536];
    while (text.size() <= foundation::kMaximumSelectionBytes) {
      const ssize_t count = read(files.get(), buffer, sizeof(buffer));
      if (count <= 0) {
        break;
      }
      text.append(buffer, static_cast<std::size_t>(count));
    }
    if (self(data)->events_.filesClipboard) {
      self(data)->events_.filesClipboard(generation, std::move(text));
    }
  }

  static const veyrune_interface_v1_listener kListener;
};

const veyrune_interface_v1_listener CompositorLink::Listener::kListener = {
    .mode = mode,
    .locked = locked,
    .display = display,
    .authentication = authentication,
    .window = window,
    .window_closed = windowClosed,
    .front = front,
    .token = token,
    .launch_failed = launchFailed,
    .volume_key = volumeKey,
    .power_menu = powerMenu,
    .back = back,
    .message = message,
    .control = control,
    .redraw = redraw,
    .ready = ready,
    .tile_icon = tileIcon,
    .bar_tone = barTone,
    .overview = overview,
    .behind = behind,
    .files_clipboard = filesClipboard,
};

CompositorLink::~CompositorLink() {
  if (link_) {
    veyrune_interface_v1_destroy(link_);
  }
}

toolkit::Display::Binder CompositorLink::binder() {
  return [this](wl_registry* registry, std::uint32_t name, std::string_view interface,
                std::uint32_t version) {
    if (interface == veyrune_interface_v1_interface.name && !link_) {
      link_ = static_cast<veyrune_interface_v1*>(
          wl_registry_bind(registry, name, &veyrune_interface_v1_interface, std::min(version, 8U)));
      veyrune_interface_v1_add_listener(link_, &Listener::kListener, this);
    }
  };
}

const ApplicationWindow* CompositorLink::findApplication(std::string_view appId) const {
  // The most recently used of its windows.
  for (auto it = windows_.rbegin(); it != windows_.rend(); ++it) {
    if (it->appId.size() == appId.size() &&
        g_ascii_strncasecmp(it->appId.data(), appId.data(), appId.size()) == 0) {
      return &*it;
    }
  }
  return nullptr;
}

void CompositorLink::activate(std::uint32_t id) { veyrune_interface_v1_activate(link_, id); }
void CompositorLink::close(std::uint32_t id) { veyrune_interface_v1_close(link_, id); }
void CompositorLink::closeAll() { veyrune_interface_v1_close_all(link_); }
void CompositorLink::home() { veyrune_interface_v1_home(link_); }

void CompositorLink::getToken(const std::string& appId, const std::string& startupClass,
                              const std::string& launcher, std::function<void(std::string)> token) {
  const std::uint32_t serial = ++serial_;
  tokens_[serial] = std::move(token);
  // A compositor that is still the older one treats the launcher as its app.
  if (!launcher.empty() && veyrune_interface_v1_get_version(link_) >=
                               VEYRUNE_INTERFACE_V1_GET_LAUNCH_TOKEN_SINCE_VERSION) {
    veyrune_interface_v1_get_launch_token(link_, serial, appId.c_str(), startupClass.c_str(),
                                          launcher.c_str());
  } else {
    veyrune_interface_v1_get_token(link_, serial, appId.c_str(), startupClass.c_str());
  }
}

void CompositorLink::launchFailed(const std::string& appId) {
  veyrune_interface_v1_launch_failed(link_, appId.c_str());
}

void CompositorLink::setApplication(toolkit::Display& display, const std::string& appId,
                                    const sk_sp<SkImage>& icon, const SkIRect& tile) {
  wl_buffer* buffer = upload(display, icon);
  veyrune_interface_v1_set_application(link_, appId.c_str(), buffer, tile.x(), tile.y(),
                                       tile.width(), tile.height());
  // The compositor copies it while handling the request.
  if (buffer) {
    wl_buffer_destroy(buffer);
  }
}

void CompositorLink::setLabel(toolkit::Display& display, const std::string& appId,
                              const sk_sp<SkImage>& label) {
  if (veyrune_interface_v1_get_version(link_) < VEYRUNE_INTERFACE_V1_SET_LABEL_SINCE_VERSION) {
    return;
  }
  if (wl_buffer* buffer = upload(display, label)) {
    veyrune_interface_v1_set_label(link_, appId.c_str(), buffer);
    wl_buffer_destroy(buffer);
  }
}

void CompositorLink::setTheme(std::uint32_t splashColor) {
  veyrune_interface_v1_set_theme(link_, splashColor);
}

void CompositorLink::setRecentsArea(const SkIRect& area) {
  veyrune_interface_v1_set_recents_area(link_, area.x(), area.y(), area.width(), area.height());
}

void CompositorLink::setClipboard(const std::string& files) {
  if (veyrune_interface_v1_get_version(link_) < VEYRUNE_INTERFACE_V1_SET_CLIPBOARD_SINCE_VERSION) {
    return;
  }
  const foundation::UniqueFd memory(memfd_create("veyrune-clipboard", MFD_CLOEXEC));
  if (!memory ||
      write(memory.get(), files.data(), files.size()) != static_cast<ssize_t>(files.size()) ||
      lseek(memory.get(), 0, SEEK_SET) != 0) {
    g_warning("cannot put files on the clipboard");
    return;
  }
  veyrune_interface_v1_set_clipboard(link_, memory.get());
}

void CompositorLink::clearClipboard(std::uint32_t generation) {
  if (veyrune_interface_v1_get_version(link_) >=
      VEYRUNE_INTERFACE_V1_CLEAR_CLIPBOARD_SINCE_VERSION) {
    veyrune_interface_v1_clear_clipboard(link_, generation);
  }
}

void CompositorLink::sendSecret(const std::string& user, const auth::Secret& password, bool setup) {
  int ends[2] = {-1, -1};
  if (pipe2(ends, O_CLOEXEC | O_NONBLOCK) != 0) {
    g_warning("cannot pass the password: %s", g_strerror(errno));
    return;
  }
  const foundation::UniqueFd readable(ends[0]);
  foundation::UniqueFd writable(ends[1]);
  // A password fits the pipe's buffer, so this never waits.
  if (write(writable.get(), password.data(), password.size()) !=
      static_cast<ssize_t>(password.size())) {
    g_warning("cannot pass the password");
    return;
  }
  writable.reset();
  if (setup) {
    veyrune_interface_v1_complete_setup(link_, user.c_str(), readable.get());
  } else {
    veyrune_interface_v1_submit_password(link_, user.c_str(), readable.get());
  }
}

void CompositorLink::submitPassword(const std::string& user, const auth::Secret& password) {
  sendSecret(user, password, false);
}

void CompositorLink::completeSetup(const std::string& user, const auth::Secret& password) {
  sendSecret(user, password, true);
}

void CompositorLink::lock() { veyrune_interface_v1_lock(link_); }
void CompositorLink::suspend() { veyrune_interface_v1_suspend(link_); }
void CompositorLink::restart() { veyrune_interface_v1_restart(link_); }
void CompositorLink::powerOff() { veyrune_interface_v1_power_off(link_); }
void CompositorLink::logOut() { veyrune_interface_v1_log_out(link_); }
void CompositorLink::drawn() { veyrune_interface_v1_drawn(link_); }

void CompositorLink::acknowledgeIcons(std::uint32_t serial) {
  if (veyrune_interface_v1_get_version(link_) >=
      VEYRUNE_INTERFACE_V1_ACKNOWLEDGE_ICONS_SINCE_VERSION) {
    veyrune_interface_v1_acknowledge_icons(link_, serial);
  }
}

void CompositorLink::dismissKeyboard() {
  if (veyrune_interface_v1_get_version(link_) >=
      VEYRUNE_INTERFACE_V1_DISMISS_KEYBOARD_SINCE_VERSION) {
    veyrune_interface_v1_dismiss_keyboard(link_);
  }
}

void CompositorLink::setTakesBack(bool takes) {
  if (takes != takesBack_ && veyrune_interface_v1_get_version(link_) >=
                                 VEYRUNE_INTERFACE_V1_SET_TAKES_BACK_SINCE_VERSION) {
    takesBack_ = takes;
    veyrune_interface_v1_set_takes_back(link_, takes ? 1 : 0);
  }
}

void CompositorLink::setBackdrop(float strength) {
  if (strength != backdrop_ &&
      veyrune_interface_v1_get_version(link_) >= VEYRUNE_INTERFACE_V1_SET_BACKDROP_SINCE_VERSION) {
    backdrop_ = strength;
    veyrune_interface_v1_set_backdrop(link_, wl_fixed_from_double(static_cast<double>(strength)));
  }
}

}  // namespace veyrune::interface
