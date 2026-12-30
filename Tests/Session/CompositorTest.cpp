// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The lock screen and the greeter against the patched phoc, as the test user
// with real PAM. Runs as the session of a headless phoc; see compositor.sh.
// Screens are read with grim; typing is done by touching the screen's keyboard.
#include <gio/gio.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <gtest/gtest.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <chrono>
#include <csignal>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../Graphics/CpuTime.h"
#include "../Graphics/Screenshot.h"
#include "FakeGreetd.h"
#include "Foundation/MainLoop.h"
#include "Graphics/Display.h"
#include "Session/Greeter.h"
#include "Session/LockService.h"
#include "Session/Pam.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"

namespace veyrune::session {
namespace {

using std::chrono::milliseconds;
using std::chrono::seconds;

// What the headless output shows, as fractions of its pixels.
struct Picture {
  double red = 0;         // the application behind the lock
  double black = 0;       // the compositor's background while locked
  double background = 0;  // the access screen's own
  int uncovered = -1;     // see testing_support::uncoveredPixels
};

std::string environment(const char* name) {
  const char* value = g_getenv(name);
  EXPECT_NE(value, nullptr) << name << " is set by compositor.sh";
  return value ? value : "";
}

Picture screenshot() {
  const std::string path = std::string(g_get_tmp_dir()) + "/veyrune-session.ppm";
  const char* command[] = {"grim", "-t", "ppm", path.c_str(), nullptr};
  int status = 0;
  EXPECT_TRUE(g_spawn_sync(nullptr, const_cast<char**>(command), nullptr, G_SPAWN_SEARCH_PATH,
                           nullptr, nullptr, nullptr, nullptr, &status, nullptr));
  gchar* contents = nullptr;
  gsize length = 0;
  Picture picture;
  if (status != 0 || !g_file_get_contents(path.c_str(), &contents, &length, nullptr)) {
    return picture;
  }
  const foundation::GCharPtr image(contents);
  g_unlink(path.c_str());
  int width = 0;
  int height = 0;
  int header = 0;
  if (std::sscanf(contents, "P6 %d %d 255%n", &width, &height, &header) != 2) {
    return picture;
  }
  const auto pixels = static_cast<gsize>(width) * static_cast<gsize>(height);
  const auto start = static_cast<gsize>(header) + 1;
  if (pixels == 0 || start + pixels * 3 > length) {
    return picture;
  }
  gsize red = 0;
  gsize black = 0;
  gsize background = 0;
  const auto* data = reinterpret_cast<const unsigned char*>(contents) + start;
  picture.uncovered = testing_support::uncoveredPixels(data, width, height);
  for (gsize i = 0; i < pixels; ++i) {
    const unsigned char* rgb = data + i * 3;
    if (rgb[0] > 200 && rgb[1] < 50 && rgb[2] < 50) {
      ++red;
    }
    if (rgb[0] == 0 && rgb[1] == 0 && rgb[2] == 0) {
      ++black;
    }
    if (rgb[0] == 0x15 && rgb[1] == 0x16 && rgb[2] == 0x19) {
      ++background;
    }
  }
  const auto total = static_cast<double>(pixels);
  picture.red = static_cast<double>(red) / total;
  picture.black = static_cast<double>(black) / total;
  picture.background = static_cast<double>(background) / total;
  return picture;
}

// An application that fills the screen with red.
class Application final : public graphics::SurfaceDelegate {
 public:
  explicit Application(graphics::Display& display)
      : surface_(display.createLayerSurface({.name = "application",
                                             .layer = graphics::Layer::Top,
                                             .anchor = graphics::anchor::kAll,
                                             .exclusiveZone = -1,
                                             .opaque = true},
                                            *this)) {}

  void onPaint(graphics::Surface&, SkCanvas& canvas) override { canvas.clear(SK_ColorRED); }

 private:
  std::unique_ptr<graphics::LayerSurface> surface_;
};

class CompositorTest : public testing::Test {
 protected:
  void SetUp() override {
    auto connected = graphics::Display::connect(
        loop, [](const foundation::Error& error) { ADD_FAILURE() << error.describe(); });
    ASSERT_TRUE(connected) << connected.error().describe();
    display = std::move(connected).value();
    application = std::make_unique<Application>(*display);
    ASSERT_TRUE(waitFor([] { return screenshot().red > 0.9; }));
    marker = std::filesystem::path(environment("XDG_RUNTIME_DIR")) / "veyrune" / "session-locked";
    std::filesystem::remove(marker);
  }

  // Runs the loop until done() holds.
  bool waitFor(const std::function<bool()>& done, seconds limit = seconds(20)) {
    const auto end = std::chrono::steady_clock::now() + limit;
    while (std::chrono::steady_clock::now() < end) {
      if (!display->roundtrip()) {
        return false;
      }
      runFor(milliseconds(50));
      if (done()) {
        return true;
      }
    }
    return false;
  }

  void runFor(milliseconds time) {
    const auto stop = loop.after(time, [this] { loop.quit(); });
    loop.run();
  }

  std::unique_ptr<LockService> lockService(seconds idle = seconds(600)) {
    auto service =
        LockService::create(loop, *display, authenticator, {.marker = marker, .idleTimeout = idle});
    EXPECT_TRUE(service) << service.error().describe();
    return service ? std::move(service).value() : nullptr;
  }

  static void tap(AccessSurface& surface, SkPoint point) {
    surface.touch({graphics::TouchPhase::Down, 1, point, milliseconds(0)});
    surface.touch({graphics::TouchPhase::Up, 1, point, milliseconds(20)});
  }

  // Types on the screen's keyboard and presses Return; letters only.
  static void type(AccessSurface& surface, const std::string& text) {
    const ui::Keyboard& keyboard = surface.screen().keyboard();
    const auto press = [&](const std::function<bool(const ui::Keyboard::Key&)>& wanted) {
      for (const ui::Keyboard::Key& key : keyboard.keys()) {
        if (wanted(key)) {
          const SkPoint origin = keyboard.originInSurface();
          tap(surface, {origin.x() + key.area.centerX(), origin.y() + key.area.centerY()});
          return;
        }
      }
      ADD_FAILURE() << "no such key";
    };
    for (const char letter : text) {
      press([letter](const ui::Keyboard::Key& key) {
        return key.action == ui::Keyboard::Action::Type && key.label == std::string(1, letter);
      });
    }
    press([](const ui::Keyboard::Key& key) { return key.action == ui::Keyboard::Action::Return; });
  }

  // The compositor shows the lock screen and nothing of the application.
  bool showsLockScreen() {
    const Picture picture = screenshot();
    return picture.red == 0 && picture.background > 0.3;
  }

  foundation::MainLoop loop;
  std::unique_ptr<graphics::Display> display;
  std::unique_ptr<Application> application;
  PamAuthenticator authenticator{loop, kPamService, currentUser()};
  std::filesystem::path marker;
};

TEST_F(CompositorTest, UnlocksOnlyWithThePassword) {
  const std::unique_ptr<LockService> service = lockService();
  ASSERT_TRUE(service);
  EXPECT_EQ(service->phase(), LockPhase::Unlocked);

  // The power key locks and turns the display off.
  service->lockSignal();
  ASSERT_TRUE(
      waitFor([&] { return service->phase() == LockPhase::Locked && !service->surface().lit(); }));
  EXPECT_TRUE(std::filesystem::exists(marker));
  // Pressed again, it wakes the display without unlocking.
  service->lockSignal();
  ASSERT_TRUE(waitFor([&] { return service->surface().lit() && showsLockScreen(); }));
  EXPECT_EQ(service->phase(), LockPhase::Locked);
  EXPECT_EQ(screenshot().uncovered, 0) << "lock screen";

  type(service->surface(), "wrong");
  EXPECT_EQ(service->phase(), LockPhase::Authenticating);
  ASSERT_TRUE(waitFor([&] { return service->phase() == LockPhase::Locked; }));
  EXPECT_EQ(service->surface().screen().message(), "Wrong password");
  EXPECT_TRUE(showsLockScreen());
  EXPECT_EQ(screenshot().uncovered, 0) << "lock screen, repainted";

  type(service->surface(), environment("VEYRUNE_TEST_PASSWORD"));
  ASSERT_TRUE(waitFor([&] { return service->phase() == LockPhase::Unlocked; }));
  EXPECT_TRUE(waitFor([] { return screenshot().red > 0.9; }));
  EXPECT_EQ(screenshot().uncovered, 0) << "application after unlock";
  EXPECT_FALSE(std::filesystem::exists(marker));
}

// Nothing happens, so the main loop has to sleep (Requirement 21.1).
TEST_F(CompositorTest, TheLockerUsesAlmostNoProcessorTimeWhileIdle) {
  const std::unique_ptr<LockService> service = lockService();
  ASSERT_TRUE(service);
  const auto idle = [&] {
    runFor(seconds(1));  // what was asked for is drawn
    return testing_support::cpuMilliseconds([&] { runFor(seconds(3)); });
  };
  EXPECT_LT(idle(), 300) << "unlocked";

  service->lockSignal();
  ASSERT_TRUE(
      waitFor([&] { return service->phase() == LockPhase::Locked && !service->surface().lit(); }));
  EXPECT_LT(idle(), 300) << "locked, display off";

  service->lockSignal();
  ASSERT_TRUE(waitFor([&] { return service->surface().lit() && showsLockScreen(); }));
  EXPECT_LT(idle(), 300) << "locked, display on";
}

TEST_F(CompositorTest, LocksAndBlanksWhenIdle) {
  const std::unique_ptr<LockService> service = lockService(seconds(2));
  ASSERT_TRUE(service);
  ASSERT_TRUE(
      waitFor([&] { return service->phase() == LockPhase::Locked && !service->surface().lit(); }));
  // Nothing typed reaches a dark screen.
  service->surface().touch({graphics::TouchPhase::Down, 1, {100, 700}, milliseconds(0)});
  EXPECT_TRUE(service->surface().screen().password().text().empty());

  service->lockSignal();
  ASSERT_TRUE(waitFor([&] { return service->surface().lit() && showsLockScreen(); }));
  // A woken screen that is left alone turns off again.
  EXPECT_TRUE(waitFor([&] { return !service->surface().lit(); }));
  service->lockSignal();
  ASSERT_TRUE(waitFor([&] { return service->surface().lit(); }));
  type(service->surface(), environment("VEYRUNE_TEST_PASSWORD"));
  EXPECT_TRUE(waitFor([&] { return service->phase() == LockPhase::Unlocked; }));
}

TEST_F(CompositorTest, StaysLockedWhenTheLockerDiesAndTheNextOneTakesTheLock) {
  const std::string binary = environment("VEYRUNE_SESSION_BINARY");
  std::filesystem::create_directories(marker.parent_path());
  const auto start = [&] {
    GError* error = nullptr;
    foundation::GObjectPtr<GSubprocess> process(
        g_subprocess_new(G_SUBPROCESS_FLAGS_NONE, &error, binary.c_str(), nullptr));
    EXPECT_TRUE(process) << (error ? error->message : "");
    g_clear_error(&error);
    return process;
  };
  const auto end = [&](const foundation::GObjectPtr<GSubprocess>& process, int signal) {
    g_subprocess_send_signal(process.get(), signal);
    EXPECT_TRUE(g_subprocess_wait(process.get(), nullptr, nullptr));
  };

  // As after a crash: the marker says that the session must be locked.
  ASSERT_TRUE(g_file_set_contents(marker.c_str(), "", 0, nullptr));
  auto locker = start();
  ASSERT_TRUE(locker);
  ASSERT_TRUE(waitFor([&] { return showsLockScreen(); }));

  end(locker, SIGKILL);
  ASSERT_TRUE(waitFor([] { return screenshot().black > 0.9; }));
  runFor(seconds(1));
  EXPECT_EQ(screenshot().red, 0) << "the session unlocked";

  // The replacement takes the lock again.
  locker = start();
  ASSERT_TRUE(locker);
  ASSERT_TRUE(waitFor([&] { return showsLockScreen(); }));
  // Stopping it does not unlock either.
  end(locker, SIGTERM);
  EXPECT_TRUE(g_subprocess_get_successful(locker.get()));
  runFor(seconds(1));
  EXPECT_EQ(screenshot().red, 0) << "the session unlocked";

  const std::unique_ptr<LockService> service = lockService();
  ASSERT_TRUE(service);
  ASSERT_TRUE(waitFor([&] { return service->phase() == LockPhase::Locked && showsLockScreen(); }));
  type(service->surface(), environment("VEYRUNE_TEST_PASSWORD"));
  ASSERT_TRUE(waitFor([&] { return service->phase() == LockPhase::Unlocked; }));
  EXPECT_TRUE(waitFor([] { return screenshot().red > 0.9; }));
}

TEST_F(CompositorTest, TheGreeterHandsThePasswordToGreetd) {
  const std::string path = environment("XDG_RUNTIME_DIR") + "/greetd.sock";
  g_unlink(path.c_str());
  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  path.copy(address.sun_path, sizeof(address.sun_path) - 1);
  const foundation::UniqueFd listener(socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0));
  ASSERT_EQ(bind(listener.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)), 0);
  ASSERT_EQ(listen(listener.get(), 1), 0);

  bool started = false;
  auto created = Greeter::create(loop, *display,
                                 {.greetdSocket = path,
                                  .userName = currentUser(),
                                  .session = {.command = {"session"}, .environment = {}}},
                                 [&] { started = true; });
  ASSERT_TRUE(created) << created.error().describe();
  Greeter& greeter = *created.value();
  ASSERT_TRUE(waitFor([&] { return showsLockScreen(); }));
  EXPECT_LT(testing_support::cpuMilliseconds([&] { runFor(seconds(3)); }), 300) << "idle";
  EXPECT_EQ(screenshot().uncovered, 0) << "greeter";

  // The power key turns the display off and on again.
  ui::KeyEvent power;
  power.keysym = XKB_KEY_XF86PowerOff;
  power.pressed = true;
  greeter.surface().key(power);
  ASSERT_TRUE(waitFor([&] { return !greeter.surface().lit(); }));
  greeter.surface().key(power);
  ASSERT_TRUE(waitFor([&] { return greeter.surface().lit() && showsLockScreen(); }));

  type(greeter.surface(), "secret");
  foundation::UniqueFd connection(accept(listener.get(), nullptr, nullptr));
  ASSERT_TRUE(connection);
  test::FakeGreetd greetd(std::move(connection),
                          {test::kSecretPrompt, test::kSuccess, test::kSuccess});
  EXPECT_TRUE(waitFor([&] { return started; }));
  const std::vector<test::Request>& requests = greetd.requests();
  ASSERT_EQ(requests.size(), 3U);
  EXPECT_EQ(requests[0].at("username"), currentUser());
  EXPECT_EQ(requests[1].at("response"), "secret");
  EXPECT_EQ(requests[2].at("cmd"), "session");
}

}  // namespace
}  // namespace veyrune::session
