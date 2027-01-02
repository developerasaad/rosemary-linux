// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Graphics/Compositor/InterfaceChannel.h"

#include <glib.h>
#include <signal.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <string_view>
#include <utility>

#include "Graphics/Compositor/Wlroots.h"
#include "veyrune-interface-v1-protocol.h"

namespace veyrune::graphics {

namespace {

// Restarting stops after this many ends within a minute.
constexpr std::size_t kMaxExits = 5;
constexpr std::int64_t kExitWindow = 60 * G_USEC_PER_SEC;
// The descriptor of the interface's connection.
constexpr int kConnectionFd = 3;

// Globals that only the interface may see: they could draw over the system, type
// for the user, lock or unlock the screen, or control windows.
constexpr std::array<std::string_view, 5> kPrivileged = {
    "veyrune_interface_v1", "zwlr_layer_shell_v1", "ext_session_lock_manager_v1",
    "zwp_input_method_manager_v2", "zwp_virtual_keyboard_manager_v1"};

InterfaceChannel* channel(wl_resource* resource) {
  return static_cast<InterfaceChannel*>(wl_resource_get_user_data(resource));
}

std::string text(const char* value) { return value ? value : ""; }

}  // namespace

// The requests, as libwayland calls them. A struct so that they may reach the
// channel's private members.
struct InterfaceChannel::Requests {
  static InterfaceHandler& handler(wl_resource* resource) { return channel(resource)->handler_; }

  static void activate(wl_client*, wl_resource* resource, std::uint32_t id) {
    handler(resource).activateWindow(id);
  }
  static void close(wl_client*, wl_resource* resource, std::uint32_t id) {
    handler(resource).closeWindow(id);
  }
  static void closeAll(wl_client*, wl_resource* resource) { handler(resource).closeAllWindows(); }
  static void home(wl_client*, wl_resource* resource) { handler(resource).showHome(); }
  static void getToken(wl_client*, wl_resource* resource, std::uint32_t serial, const char* appId,
                       const char* startupClass) {
    const std::string token = handler(resource).beginLaunch(text(appId), text(startupClass), {});
    veyrune_interface_v1_send_token(resource, serial, token.c_str());
  }
  static void getLaunchToken(wl_client*, wl_resource* resource, std::uint32_t serial,
                             const char* appId, const char* startupClass, const char* launcher) {
    const std::string token =
        handler(resource).beginLaunch(text(appId), text(startupClass), text(launcher));
    veyrune_interface_v1_send_token(resource, serial, token.c_str());
  }
  static void launchFailed(wl_client*, wl_resource* resource, const char* appId) {
    handler(resource).abandonLaunch(text(appId));
  }
  static void setApplication(wl_client*, wl_resource* resource, const char* appId,
                             wl_resource* icon, std::int32_t x, std::int32_t y, std::int32_t width,
                             std::int32_t height) {
    wlr_buffer* buffer = icon ? wlr_buffer_try_from_resource(icon) : nullptr;
    handler(resource).setApplication(
        text(appId), buffer,
        width > 0 && height > 0 ? SkIRect::MakeXYWH(x, y, width, height) : SkIRect::MakeEmpty());
    if (buffer) {
      wlr_buffer_unlock(buffer);
    }
  }
  static void setLabel(wl_client*, wl_resource* resource, const char* appId, wl_resource* label) {
    if (wlr_buffer* buffer = wlr_buffer_try_from_resource(label)) {
      handler(resource).setLabel(text(appId), buffer);
      wlr_buffer_unlock(buffer);
    }
  }
  static void setTheme(wl_client*, wl_resource* resource, std::uint32_t color) {
    handler(resource).setSplashColor(color);
  }
  static void setGestureColors(wl_client*, wl_resource* resource, std::uint32_t surface,
                               std::uint32_t onSurface, std::uint32_t accent,
                               std::uint32_t onAccent) {
    handler(resource).setGestureColors(
        {.surface = surface, .onSurface = onSurface, .accent = accent, .onAccent = onAccent});
  }
  static void setRecentsArea(wl_client*, wl_resource* resource, std::int32_t x, std::int32_t y,
                             std::int32_t width, std::int32_t height) {
    handler(resource).setRecentsArea(
        SkIRect::MakeXYWH(x, y, std::max(width, 0), std::max(height, 0)));
  }
  static void submitPassword(wl_client*, wl_resource* resource, const char* user,
                             std::int32_t password) {
    handler(resource).submitPassword(text(user), foundation::UniqueFd(password));
  }
  static void completeSetup(wl_client*, wl_resource* resource, const char* user,
                            std::int32_t password) {
    handler(resource).completeSetup(text(user), foundation::UniqueFd(password));
  }
  static void lock(wl_client*, wl_resource* resource) {
    handler(resource).delegate().lockRequested();
  }
  static void suspend(wl_client*, wl_resource* resource) {
    handler(resource).delegate().suspendRequested();
  }
  static void restart(wl_client*, wl_resource* resource) {
    handler(resource).delegate().restartRequested();
  }
  static void powerOff(wl_client*, wl_resource* resource) {
    handler(resource).delegate().powerOffRequested();
  }
  static void logOut(wl_client*, wl_resource* resource) {
    handler(resource).delegate().logOutRequested();
  }
  static void drawn(wl_client*, wl_resource* resource) { handler(resource).interfaceDrawn(); }
  static void acknowledgeIcons(wl_client*, wl_resource* resource, std::uint32_t serial) {
    handler(resource).acknowledgeIcons(serial);
  }
  static void setBackdrop(wl_client*, wl_resource* resource, wl_fixed_t strength) {
    handler(resource).setBackdrop(
        std::clamp(static_cast<float>(wl_fixed_to_double(strength)), 0.0F, 1.0F));
  }

  static void setTakesBack(wl_client*, wl_resource* resource, std::uint32_t takes) {
    handler(resource).setTakesBack(takes != 0);
  }
  static void dismissKeyboard(wl_client*, wl_resource* resource) {
    handler(resource).dismissKeyboard();
  }
  static void setClipboard(wl_client*, wl_resource* resource, std::int32_t files) {
    handler(resource).setClipboard(foundation::UniqueFd(files));
  }
  static void clearClipboard(wl_client*, wl_resource* resource, std::uint32_t generation) {
    handler(resource).clearClipboard(generation);
  }
  static void destroyed(wl_resource* resource) {
    InterfaceChannel* owner = channel(resource);
    if (owner && owner->resource_ == resource) {
      owner->resource_ = nullptr;
    }
  }

  static const struct veyrune_interface_v1_interface kImplementation;
};

const struct veyrune_interface_v1_interface InterfaceChannel::Requests::kImplementation = {
    .activate = activate,
    .close = close,
    .close_all = closeAll,
    .home = home,
    .get_token = getToken,
    .launch_failed = launchFailed,
    .set_application = setApplication,
    .set_label = setLabel,
    .set_theme = setTheme,
    .set_recents_area = setRecentsArea,
    .submit_password = submitPassword,
    .complete_setup = completeSetup,
    .lock = lock,
    .suspend = suspend,
    .restart = restart,
    .power_off = powerOff,
    .log_out = logOut,
    .drawn = drawn,
    .acknowledge_icons = acknowledgeIcons,
    .set_backdrop = setBackdrop,
    .dismiss_keyboard = dismissKeyboard,
    .set_clipboard = setClipboard,
    .clear_clipboard = clearClipboard,
    .get_launch_token = getLaunchToken,
    .set_takes_back = setTakesBack,
    .set_gesture_colors = setGestureColors,
};

InterfaceChannel::InterfaceChannel(foundation::MainLoop& loop, wl_display* display,
                                   InterfaceHandler& handler, std::vector<std::string> command,
                                   bool testHooks)
    : loop_(loop),
      display_(display),
      handler_(handler),
      command_(std::move(command)),
      testHooks_(testHooks) {
  global_ = wl_global_create(display_, &veyrune_interface_v1_interface, 9, this, &bind);
  wl_display_set_global_filter(display_, &filter, this);
  clientDestroy_.owner = this;
  clientDestroy_.listener.notify = [](wl_listener* listener, void*) {
    InterfaceChannel* self = reinterpret_cast<ClientDestroy*>(listener)->owner;
    wl_list_remove(&self->clientDestroy_.listener.link);
    self->client_ = nullptr;
  };
}

InterfaceChannel::~InterfaceChannel() {
  if (pid_ > 0) {
    kill(pid_, SIGTERM);
  }
  if (client_) {
    wl_client_destroy(client_);
  }
  wl_display_set_global_filter(display_, nullptr, nullptr);
  wl_global_destroy(global_);
}

bool InterfaceChannel::filter(const wl_client* client, const wl_global* global, void* data) {
  const auto* self = static_cast<const InterfaceChannel*>(data);
  const std::string_view name = wl_global_get_interface(global)->name;
  if (std::find(kPrivileged.begin(), kPrivileged.end(), name) != kPrivileged.end()) {
    return self->isInterface(client);
  }
  // Screen capture exists only for tests.
  return name != "zwlr_screencopy_manager_v1" || self->testHooks_;
}

void InterfaceChannel::bind(wl_client* client, void* data, std::uint32_t version,
                            std::uint32_t id) {
  auto* self = static_cast<InterfaceChannel*>(data);
  wl_resource* resource =
      wl_resource_create(client, &veyrune_interface_v1_interface, static_cast<int>(version), id);
  if (!resource) {
    wl_client_post_no_memory(client);
    return;
  }
  wl_resource_set_implementation(resource, &Requests::kImplementation, self, &Requests::destroyed);
  self->resource_ = resource;
  self->handler_.interfaceBound();
}

void InterfaceChannel::start(std::vector<std::string> environment) {
  environment_ = std::move(environment);
  spawn();
}

void InterfaceChannel::spawn() {
  if (command_.empty()) {
    return;
  }
  int ends[2] = {-1, -1};
  if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends) != 0) {
    g_critical("interface: cannot make a connection: %s", g_strerror(errno));
    return;
  }
  foundation::UniqueFd ours(ends[0]);
  foundation::UniqueFd theirs(ends[1]);
  client_ = wl_client_create(display_, ours.get());
  if (!client_) {
    g_critical("interface: cannot accept the connection");
    return;
  }
  // The client owns the descriptor now.
  static_cast<void>(ours.release());
  wl_client_add_destroy_listener(client_, &clientDestroy_.listener);

  gchar** environment = g_get_environ();
  for (const std::string& entry : environment_) {
    const std::size_t at = entry.find('=');
    environment = g_environ_setenv(environment, entry.substr(0, at).c_str(),
                                   entry.substr(at + 1).c_str(), TRUE);
  }
  environment =
      g_environ_setenv(environment, "WAYLAND_SOCKET", std::to_string(kConnectionFd).c_str(), TRUE);
  environment = g_environ_unsetenv(environment, "VEYRUNE_CONTROL");
  std::vector<const char*> arguments;
  for (const std::string& argument : command_) {
    arguments.push_back(argument.c_str());
  }
  arguments.push_back(nullptr);
  const int source = theirs.get();
  const int target = kConnectionFd;
  GPid pid = 0;
  GError* error = nullptr;
  const gboolean spawned = g_spawn_async_with_pipes_and_fds(
      nullptr, arguments.data(), environment, G_SPAWN_DO_NOT_REAP_CHILD, nullptr, nullptr, -1, -1,
      -1, &source, &target, 1, &pid, nullptr, nullptr, nullptr, &error);
  g_strfreev(environment);
  if (!spawned) {
    g_critical("interface: cannot start %s: %s", command_.front().c_str(), error->message);
    g_error_free(error);
    wl_client_destroy(client_);
    // Posted: at start the loop does not run yet, and a quit would be lost.
    loop_.post([&handler = handler_] { handler.interfaceEnded(); });
    return;
  }
  pid_ = pid;
  watch_.reset(g_child_watch_source_new(pid));
  g_source_set_callback(watch_.get(), G_SOURCE_FUNC(+[](GPid child, gint status, gpointer self) {
                          g_spawn_close_pid(child);
                          static_cast<InterfaceChannel*>(self)->ended(status);
                        }),
                        this, nullptr);
  g_source_attach(watch_.get(), loop_.context());
}

void InterfaceChannel::ended(int status) {
  pid_ = 0;
  if (client_) {
    wl_client_destroy(client_);
  }
  const std::int64_t now = g_get_monotonic_time();
  exits_.push_back(now);
  while (!exits_.empty() && now - exits_.front() > kExitWindow) {
    exits_.pop_front();
  }
  g_warning("interface: ended with status %d", status);
  if (exits_.size() > kMaxExits) {
    g_critical("interface: ended %zu times within a minute", exits_.size());
    handler_.interfaceEnded();
    return;
  }
  // A short, growing delay, so that a crash at start does not spin.
  restart_ = loop_.after(std::chrono::milliseconds(100 * exits_.size()), [this] {
    restart_.reset();
    spawn();
  });
}

void InterfaceChannel::sendMode(SessionMode mode, const std::string& user) {
  if (resource_) {
    veyrune_interface_v1_send_mode(resource_, static_cast<std::uint32_t>(mode), user.c_str());
  }
}

void InterfaceChannel::sendLocked(bool locked) {
  if (resource_) {
    veyrune_interface_v1_send_locked(resource_, locked ? 1 : 0);
  }
}

void InterfaceChannel::sendDisplay(bool on) {
  if (resource_) {
    veyrune_interface_v1_send_display(resource_, on ? 1 : 0);
  }
}

void InterfaceChannel::sendAuthentication(bool busy, const std::string& message) {
  if (resource_) {
    veyrune_interface_v1_send_authentication(resource_, busy ? 1 : 0, message.c_str());
  }
}

void InterfaceChannel::sendWindow(std::uint32_t id, const std::string& appId,
                                  const std::string& title, std::uint32_t state) {
  if (resource_) {
    veyrune_interface_v1_send_window(resource_, id, appId.c_str(), title.c_str(), state);
  }
}

void InterfaceChannel::sendWindowClosed(std::uint32_t id) {
  if (resource_) {
    veyrune_interface_v1_send_window_closed(resource_, id);
  }
}

void InterfaceChannel::sendFront(std::uint32_t front) {
  if (resource_) {
    veyrune_interface_v1_send_front(resource_, front);
  }
}

void InterfaceChannel::sendLaunchFailed(const std::string& appId) {
  if (resource_) {
    veyrune_interface_v1_send_launch_failed(resource_, appId.c_str());
  }
}

void InterfaceChannel::sendVolumeKey(int direction) {
  if (resource_) {
    veyrune_interface_v1_send_volume_key(resource_, direction);
  }
}

void InterfaceChannel::sendPowerMenu() {
  if (resource_) {
    veyrune_interface_v1_send_power_menu(resource_);
  }
}

void InterfaceChannel::sendBack() {
  if (resource_) {
    veyrune_interface_v1_send_back(resource_);
  }
}

void InterfaceChannel::sendMessage(const std::string& message) {
  if (resource_) {
    veyrune_interface_v1_send_message(resource_, message.c_str());
  }
}

void InterfaceChannel::sendControl(const std::string& line) {
  if (resource_ && testHooks_) {
    veyrune_interface_v1_send_control(resource_, line.c_str());
  }
}

void InterfaceChannel::sendRedraw() {
  if (resource_) {
    veyrune_interface_v1_send_redraw(resource_);
  }
}

void InterfaceChannel::sendTileIcon(const std::string& appId, bool hidden, std::uint32_t serial) {
  if (resource_ &&
      wl_resource_get_version(resource_) >= VEYRUNE_INTERFACE_V1_TILE_ICON_SINCE_VERSION) {
    veyrune_interface_v1_send_tile_icon(resource_, appId.c_str(), hidden ? 1 : 0, serial);
  }
}

void InterfaceChannel::sendBarTone(std::uint32_t top, std::uint32_t bottom) {
  if (resource_ &&
      wl_resource_get_version(resource_) >= VEYRUNE_INTERFACE_V1_BAR_TONE_SINCE_VERSION) {
    veyrune_interface_v1_send_bar_tone(resource_, top, bottom);
  }
}

void InterfaceChannel::sendOverview(float hint, float shown) {
  if (resource_ &&
      wl_resource_get_version(resource_) >= VEYRUNE_INTERFACE_V1_OVERVIEW_SINCE_VERSION) {
    veyrune_interface_v1_send_overview(resource_, wl_fixed_from_double(static_cast<double>(hint)),
                                       wl_fixed_from_double(static_cast<double>(shown)));
  }
}
void InterfaceChannel::sendBehind(float amount) {
  if (resource_ &&
      wl_resource_get_version(resource_) >= VEYRUNE_INTERFACE_V1_BEHIND_SINCE_VERSION) {
    veyrune_interface_v1_send_behind(resource_, wl_fixed_from_double(static_cast<double>(amount)));
  }
}

void InterfaceChannel::sendClipboard(std::uint32_t generation, const std::string& files) {
  if (!resource_ ||
      wl_resource_get_version(resource_) < VEYRUNE_INTERFACE_V1_FILES_CLIPBOARD_SINCE_VERSION) {
    return;
  }
  // A file in memory, so that neither side blocks on the other.
  const foundation::UniqueFd memory(memfd_create("veyrune-clipboard", MFD_CLOEXEC));
  if (!memory ||
      write(memory.get(), files.data(), files.size()) != static_cast<ssize_t>(files.size()) ||
      lseek(memory.get(), 0, SEEK_SET) != 0) {
    return;
  }
  veyrune_interface_v1_send_files_clipboard(resource_, generation, memory.get());
}

void InterfaceChannel::sendReady() {
  if (resource_) {
    veyrune_interface_v1_send_ready(resource_);
  }
}

}  // namespace veyrune::graphics
