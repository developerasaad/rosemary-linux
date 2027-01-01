// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// veyrune: the compositor process. It composes the compositor and the core, and
// starts the graphical interface, veyrune-interface, as its client. As
// "veyrune --greeter" it is the lock screen, or the setup assistant, that greetd
// runs before a user's session.
#include <fcntl.h>
#include <glib-unix.h>
#include <glib.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <array>
#include <cerrno>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Core/Core.h"
#include "Foundation/DisplayConfig.h"
#include "Foundation/MainLoop.h"
#include "Foundation/UniqueFd.h"
#include "Graphics/Compositor/Compositor.h"
#include "Services/Configuration/Setup/Setup.h"

namespace veyrune {
namespace {

// Screen capture and the test control exist only with this file, which only root
// can make.
constexpr const char* kTestHooks = "/etc/veyrune/test-hooks";

bool testHooks() {
  struct stat status = {};
  return stat(kTestHooks, &status) == 0 && status.st_uid == 0;
}

// The password that the interface wrote into the pipe. It never blocks: what has
// not arrived by now is not part of it.
auth::Secret readPassword(const foundation::UniqueFd& pipe) {
  auth::Secret password;
  std::array<char, 512> buffer{};
  fcntl(pipe.get(), F_SETFL, O_NONBLOCK);
  while (true) {
    const ssize_t count = read(pipe.get(), buffer.data(), buffer.size());
    if (count < 0 && errno == EINTR) {
      continue;
    }
    if (count <= 0 || !password.append({buffer.data(), static_cast<std::size_t>(count)})) {
      break;
    }
  }
  explicit_bzero(buffer.data(), buffer.size());
  return password;
}

// Connects what the core decides with what the compositor enforces, both ways.
class Session final : public core::Shell, public graphics::CompositorDelegate {
 public:
  Session(foundation::MainLoop& loop, core::Core& core) : loop_(loop), core_(core) {}

  void attach(graphics::Compositor& compositor) { compositor_ = &compositor; }

  // core::Shell
  void showLock() override { compositor_->setLocked(true); }
  void hideLock() override { compositor_->setLocked(false); }
  void setLockBusy(bool busy) override {
    busy_ = busy;
    if (busy) {
      message_.clear();
    }
    compositor_->setAuthentication(busy_, message_);
  }
  void showLockMessage(const std::string& message) override {
    message_ = message;
    compositor_->setAuthentication(busy_, message_);
  }
  void setDisplayOn(bool on) override { compositor_->setDisplayOn(on); }
  bool idleInhibited() const override { return compositor_->idleInhibited(); }
  void showPowerMenu() override { compositor_->showPowerMenu(); }
  void showMessage(const std::string& message) override { compositor_->showMessage(message); }
  void closeApplications(std::function<void()> done) override {
    compositor_->closeApplications(std::move(done));
  }
  void setupEnded() override {
    // The account exists now.
    compositor_->setMode(graphics::SessionMode::Greeter, core_.lockUser());
  }

  // graphics::CompositorDelegate
  bool key(const graphics::KeyEvent& event) override {
    if (event.keysym == XKB_KEY_XF86PowerOff) {
      core_.powerKey(event.pressed);
      return true;
    }
    if (event.keysym == XKB_KEY_XF86AudioRaiseVolume ||
        event.keysym == XKB_KEY_XF86AudioLowerVolume) {
      if (event.pressed) {
        compositor_->volumeKey(event.keysym == XKB_KEY_XF86AudioRaiseVolume ? 1 : -1);
      }
      return true;
    }
    if (!core_.displayOn()) {
      return true;
    }
    if (event.pressed) {
      core_.userActivity();
    }
    return false;
  }
  bool userInput() override {
    // A touch does not wake the display; the power key does.
    if (!core_.displayOn()) {
      return false;
    }
    core_.touchActivity();
    return true;
  }
  void lockPresented() override { core_.lockPresented(); }
  void passwordSubmitted(std::string user, foundation::UniqueFd password) override {
    message_.clear();
    auth::Secret secret = readPassword(password);
    if (!secret.empty()) {
      core_.submitPassword(std::move(secret), std::move(user));
    }
  }
  void setupCompleted(std::string user, foundation::UniqueFd password) override {
    if (core_.setupActive()) {
      core_.completeSetup(std::move(user), readPassword(password));
    }
  }
  void lockRequested() override { core_.lock(); }
  void suspendRequested() override { core_.suspend(report("Sleep")); }
  void restartRequested() override { core_.restart(report("Restart")); }
  void powerOffRequested() override { core_.powerOff(report("Power off")); }
  void logOutRequested() override { core_.logOut(); }
  void graphicsFailed() override {
    g_critical("the graphics cannot be restored; ending the session");
    loop_.quit();
  }
  void interfaceFailed() override {
    g_critical("the graphical interface cannot run; ending the session");
    loop_.quit();
  }

 private:
  services::Completion report(std::string what) {
    return [this, what = std::move(what)](const foundation::Result<void>& result) {
      if (!result) {
        compositor_->showMessage(what + ": " + result.error().message);
      }
    };
  }

  foundation::MainLoop& loop_;
  core::Core& core_;
  graphics::Compositor* compositor_ = nullptr;
  bool busy_ = false;
  std::string message_;
};

// The test control: lines written to the named pipe of VEYRUNE_CONTROL drive the
// system, in tests only.
class Control {
 public:
  Control(graphics::Compositor& compositor, core::Core& core, foundation::MainLoop& loop,
          const char* path)
      : compositor_(compositor), core_(core), loop_(loop) {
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
      if (line == "lock") {
        core_.lock();
      } else if (line == "quit") {
        loop_.quit();
      } else {
        compositor_.control(line);
      }
    }
  }

  graphics::Compositor& compositor_;
  core::Core& core_;
  foundation::MainLoop& loop_;
  foundation::UniqueFd fd_;
  guint source_ = 0;
  std::string pending_;
};

int run(bool greeter) {
  // No core dump or debugger may read a password from memory.
  prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);

  core::Core::Options coreOptions;
  coreOptions.greeter = greeter;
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
  // The core exists before the compositor that relays its decisions.
  core::Core systemCore(loop, std::move(coreOptions));
  Session session(loop, systemCore);

  graphics::Compositor::Options options;
  const foundation::DisplayConfig display = foundation::loadDisplayConfig();
  options.scale = display.scale;
  options.cornerRadius = static_cast<float>(display.cornerRadius) / display.scale;
  options.x11 = !greeter;
  options.testHooks = testHooks();
  options.mode = !greeter                   ? graphics::SessionMode::Session
                 : systemCore.setupActive() ? graphics::SessionMode::Setup
                                            : graphics::SessionMode::Greeter;
  options.user = systemCore.lockUser();
  options.interface = {VEYRUNE_LIBEXEC_DIR "/veyrune-interface"};
  auto compositor = graphics::Compositor::create(loop, session, std::move(options));
  if (!compositor) {
    g_critical("%s", compositor.error().describe().c_str());
    return 1;
  }
  session.attach(*compositor.value());
  systemCore.attach(&session);

  // Applications and services connect to this compositor.
  g_setenv("WAYLAND_DISPLAY", compositor.value()->socket().c_str(), TRUE);
  if (const std::string x11 = compositor.value()->x11Display(); !x11.empty()) {
    g_setenv("DISPLAY", x11.c_str(), TRUE);
  }
  if (auto started = compositor.value()->start(); !started) {
    g_critical("%s", started.error().describe().c_str());
    return 1;
  }
  // The login screen locks here; a session starts its idle timer.
  systemCore.start();

  std::unique_ptr<Control> control;
  if (const char* path = g_getenv("VEYRUNE_CONTROL"); path && testHooks()) {
    control = std::make_unique<Control>(*compositor.value(), systemCore, loop, path);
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
  // Nothing calls back into the compositor once it goes.
  systemCore.attach(nullptr);
  return 0;
}

}  // namespace
}  // namespace veyrune

int main(int argc, char** argv) {
  const bool greeter = argc == 2 && std::strcmp(argv[1], "--greeter") == 0;
  if (argc > 1 && !greeter) {
    g_printerr("usage: veyrune [--greeter]\n");
    return 2;
  }
  return veyrune::run(greeter);
}
