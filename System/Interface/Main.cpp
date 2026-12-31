// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// veyrune-interface: the system's graphical interface, a client that the
// compositor starts over a connection of its own and starts again if it ends.
// The greeter runs it too, so that the lock screen is one implementation.
#include <glib-unix.h>
#include <glib.h>
#include <sys/prctl.h>

#include <csignal>
#include <string_view>
#include <utility>

#include "Foundation/DisplayConfig.h"
#include "Foundation/MainLoop.h"
#include "Interface/Presentation.h"
#include "Interface/Presentation/CompositorLink.h"
#include "Interface/Presentation/InputMethod.h"
#include "Interface/Toolkit/Display.h"

namespace veyrune::interface {
namespace {

int run() {
  // No core dump or debugger may read a password from memory.
  prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);

  foundation::MainLoop loop;
  // The display goes last: the link's and the input method's objects are of it.
  std::unique_ptr<toolkit::Display> display;
  CompositorLink link;
  InputMethod inputMethod;

  toolkit::Display::Options displayOptions;
  displayOptions.textInput = false;
  displayOptions.binder = [bindLink = link.binder(), &inputMethod](
                              wl_registry* registry, std::uint32_t name, std::string_view interface,
                              std::uint32_t version) {
    bindLink(registry, name, interface, version);
    inputMethod.bind(registry, name, interface);
  };
  auto connected = toolkit::Display::connect(loop, std::move(displayOptions));
  if (!connected) {
    g_critical("%s", connected.error().describe().c_str());
    return 1;
  }
  display = std::move(connected).value();
  if (!link.bound()) {
    g_critical("veyrune-interface is started by the compositor, veyrune");
    return 1;
  }
  if (auto started = inputMethod.start(*display); !started) {
    g_warning("%s", started.error().describe().c_str());
  }

  Presentation::Options options;
  options.display = foundation::loadDisplayConfig();
  options.settingsProgram = VEYRUNE_LIBEXEC_DIR "/veyrune-settings";
  auto presentation = Presentation::create(loop, *display, link, inputMethod, std::move(options));
  if (!presentation) {
    g_critical("%s", presentation.error().describe().c_str());
    return 1;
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
}  // namespace veyrune::interface

int main() { return veyrune::interface::run(); }
