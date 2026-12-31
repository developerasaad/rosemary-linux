// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// veyrune: the system's graphical environment, one process with the compositor
// and the built-in interface. As "veyrune --greeter" it is the lock screen, or
// the setup assistant, that greetd runs before a user's session.
#include <fcntl.h>
#include <glib-unix.h>
#include <glib.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "Applications/Settings/Settings.h"
#include "Applications/Terminal/TerminalView.h"
#include "Foundation/Handle.h"
#include "Foundation/MainLoop.h"
#include "Foundation/UniqueFd.h"
#include "Interface/Presentation.h"
#include "Services/Configuration/Setup/Setup.h"

namespace veyrune::screens {
namespace {

// Of the device: the display's scale.
constexpr const char* kDeviceConfig = "/etc/veyrune/device.ini";

float displayScale() {
  const foundation::Handle<GKeyFile, g_key_file_unref> file(g_key_file_new());
  if (const char* forced = g_getenv("VEYRUNE_SCALE")) {
    return std::clamp(static_cast<float>(g_ascii_strtod(forced, nullptr)), 1.0F, 4.0F);
  }
  if (!g_key_file_load_from_file(file.get(), kDeviceConfig, G_KEY_FILE_NONE, nullptr)) {
    return 1;
  }
  const double scale = g_key_file_get_double(file.get(), "display", "scale", nullptr);
  return scale > 0 ? std::clamp(static_cast<float>(scale), 1.0F, 4.0F) : 1.0F;
}

// Of the device: the opening of the display, such as a camera, in panel pixels, as
// "x,y,width,height". A device without one, or not measured, names none.
constexpr const char* kDisplayConfig = "/etc/veyrune/display.ini";

SkIRect displayOpening() {
  std::string text;
  const foundation::Handle<GKeyFile, g_key_file_unref> file(g_key_file_new());
  if (const char* forced = g_getenv("VEYRUNE_CUTOUT")) {
    text = forced;
  } else if (g_key_file_load_from_file(file.get(), kDisplayConfig, G_KEY_FILE_NONE, nullptr)) {
    if (gchar* value = g_key_file_get_string(file.get(), "display", "cutout", nullptr)) {
      text = value;
      g_free(value);
    }
  }
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0;
  if (std::sscanf(text.c_str(), "%d,%d,%d,%d", &x, &y, &width, &height) == 4 && width > 0 &&
      height > 0) {
    return SkIRect::MakeXYWH(x, y, width, height);
  }
  return SkIRect::MakeEmpty();
}

// The test control: lines written to the named pipe of VEYRUNE_CONTROL drive the
// interface, for tests and diagnosis. Only whoever starts the process can set it.
class Control {
 public:
  Control(Presentation& presentation, const char* path) : presentation_(presentation) {
    mkfifo(path, 0600);
    fd_.reset(open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC));
    if (fd_) {
      source_ = g_unix_fd_add(
          fd_.get(), G_IO_IN,
          [](int fd, GIOCondition, gpointer self) -> gboolean {
            static_cast<Control*>(self)->read(fd);
            return G_SOURCE_CONTINUE;
          },
          this);
    }
  }
  Control(const Control&) = delete;
  Control& operator=(const Control&) = delete;
  ~Control() {
    if (source_ != 0) {
      g_source_remove(source_);
    }
  }

 private:
  void read(int fd) {
    char buffer[512];
    const ssize_t count = ::read(fd, buffer, sizeof(buffer));
    if (count <= 0) {
      return;
    }
    pending_.append(buffer, static_cast<std::size_t>(count));
    std::size_t end = 0;
    while ((end = pending_.find('\n')) != std::string::npos) {
      const std::string line = pending_.substr(0, end);
      pending_.erase(0, end + 1);
      presentation_.control(line);
    }
  }

  Presentation& presentation_;
  foundation::UniqueFd fd_;
  guint source_ = 0;
  std::string pending_;
};

// The first-party applications that the root opens. Only the composition root
// links them.
Applications bundledApplications() {
  return Applications{
      .settings = [](Context& context, float top,
                     const std::string& screen) -> std::unique_ptr<ui::View> {
        auto settings = std::make_unique<Settings>(context, top);
        settings->open(screen);
        return settings;
      },
      .terminal = [](ApplicationHost host) -> std::unique_ptr<ui::View> {
        return std::make_unique<TerminalView>(
            host.loop,
            TerminalView::Clipboard{.copy = std::move(host.copy), .paste = std::move(host.paste)},
            std::move(host.close), host.top);
      }};
}

int run(bool greeter) {
  // No core dump or debugger may read a password from memory.
  prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);

  core::Core::Options coreOptions;
  coreOptions.greeter = greeter;
  Presentation::Options options;
  options.scale = displayScale();
  options.applications = bundledApplications();
  options.opening = displayOpening();
  if (greeter) {
    const char* socket = g_getenv("GREETD_SOCK");
    if (!socket) {
      g_critical("GREETD_SOCK is not set; greetd runs the login screen");
      return 1;
    }
    coreOptions.setup = setup::needed();
    coreOptions.greetdSocket = socket;
    coreOptions.session = {
        .command = {VEYRUNE_LIBEXEC_DIR "/veyrune-session"},
        .environment = {"XDG_SESSION_TYPE=wayland", "XDG_SESSION_DESKTOP=veyrune",
                        "XDG_CURRENT_DESKTOP=Veyrune"}};
  }

  foundation::MainLoop loop;
  // The services and the lifecycle exist before the presentation that shows them.
  core::Core systemCore(loop, std::move(coreOptions));
  auto presentation = Presentation::create(loop, std::move(options), systemCore);
  if (!presentation) {
    g_critical("%s", presentation.error().describe().c_str());
    return 1;
  }
  // Applications and services connect to this compositor.
  g_setenv("WAYLAND_DISPLAY", presentation.value()->socket().c_str(), TRUE);
  if (const std::string x11 = presentation.value()->x11Display(); !x11.empty()) {
    g_setenv("DISPLAY", x11.c_str(), TRUE);
  }
  if (auto started = presentation.value()->start(); !started) {
    g_critical("%s", started.error().describe().c_str());
    return 1;
  }
  std::unique_ptr<Control> control;
  if (const char* path = g_getenv("VEYRUNE_CONTROL")) {
    control = std::make_unique<Control>(*presentation.value(), path);
  }
  // The session script tells the user's services about the compositor.
  if (const char* ready = g_getenv("VEYRUNE_READY")) {
    const std::vector<const char*> command = {ready, nullptr};
    GError* error = nullptr;
    if (!g_spawn_async(nullptr, const_cast<char**>(command.data()), nullptr, G_SPAWN_DEFAULT,
                       nullptr, nullptr, nullptr, &error)) {
      g_warning("cannot run %s: %s", ready, error->message);
      g_error_free(error);
    }
  }
  for (const int signal : {SIGTERM, SIGINT, SIGHUP}) {
    g_unix_signal_add(
        signal,
        [](gpointer quit) -> gboolean {
          static_cast<foundation::MainLoop*>(quit)->quit();
          return G_SOURCE_CONTINUE;
        },
        &loop);
  }
  loop.run();
  return 0;
}

}  // namespace
}  // namespace veyrune::screens

int main(int argc, char** argv) {
  const bool greeter = argc == 2 && std::strcmp(argv[1], "--greeter") == 0;
  if (argc > 1 && !greeter) {
    g_printerr("usage: veyrune [--greeter]\n");
    return 2;
  }
  return veyrune::screens::run(greeter);
}
