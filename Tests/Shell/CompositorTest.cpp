// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The shell against the patched phoc: its bars and screens as layer surfaces,
// and the windows of applications. Runs as the session of a headless phoc; see
// ../Session/compositor.sh. Screens are read with grim; touches are played into
// the shell's surfaces.
#include <gio/gio.h>
#include <glib.h>
#include <gtest/gtest.h>

#include <chrono>
#include <csignal>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "../Graphics/CpuTime.h"
#include "../Graphics/Screenshot.h"
#include "../Services/Bus.h"
#include "Foundation/MainLoop.h"
#include "Graphics/Display.h"
#include "Icons/Loader.h"
#include "Icons/Resolver.h"
#include "Shell/Shell.h"

namespace veyrune::shell {
namespace {

using std::chrono::milliseconds;
using std::chrono::seconds;
using testing_support::outputColor;
using testing_support::outputUncoveredPixels;

constexpr const char* kAppId = "org.veyrune.TestWindow";
constexpr const char* kDesktopId = "org.veyrune.TestWindow.desktop";
// The logical size of the phone's screen, as the compositor computes it from
// 1080x2400 at scale 2.75, rounding up.
constexpr int kWidth = 393;
constexpr int kHeight = 873;

class CompositorTest : public testing::Test {
 protected:
  void SetUp() override {
    // GTestDBus unsets the runtime directory, which holds the compositor's socket.
    const char* runtime = g_getenv("XDG_RUNTIME_DIR");
    ASSERT_NE(runtime, nullptr) << "set by compositor.sh";
    const std::string directory = runtime;
    services::test::usePrivateBus();
    g_setenv("XDG_RUNTIME_DIR", directory.c_str(), TRUE);
    // An application to launch, before anything reads the data directories.
    const std::filesystem::path data = std::filesystem::path(g_get_tmp_dir()) / "veyrune-shell";
    std::filesystem::create_directories(data / "applications");
    const std::string entry = std::string("[Desktop Entry]\nType=Application\nName=Test Window\n") +
                              "Icon=utilities-terminal\nExec=" + VEYRUNE_TEST_WINDOW + " " +
                              kAppId + " Test\n";
    ASSERT_TRUE(g_file_set_contents((data / "applications" / kDesktopId).c_str(), entry.c_str(), -1,
                                    nullptr));
    g_setenv("XDG_DATA_HOME", data.c_str(), TRUE);
    auto connected = graphics::Display::connect(
        loop, [](const foundation::Error& error) { ADD_FAILURE() << error.describe(); });
    ASSERT_TRUE(connected) << connected.error().describe();
    display = std::move(connected).value();
  }

  // No window is left when the compositor ends: phoc 0.46.0 aborts otherwise.
  void TearDown() override {
    if (window) {
      g_subprocess_force_exit(window.get());
      g_subprocess_wait(window.get(), nullptr, nullptr);
    }
    if (shell) {
      EXPECT_TRUE(waitFor([&] { return shell->navigation().running().empty(); }));
    }
  }

  void start() {
    icons::IconPaths paths;
    paths.vetrio = VEYRUNE_VETRIO_DIR;
    auto resolver = icons::Resolver::open(paths);
    ASSERT_TRUE(resolver) << resolver.error().describe();
    loader = std::make_unique<icons::Loader>(loop, std::move(resolver).value());
    system = std::make_unique<System>(loop);
    auto created = Shell::create(loop, *display, *loader,
                                 {.applications = system->applications,
                                  .network = system->network,
                                  .audio = system->audio,
                                  .power = system->power,
                                  .backlight = system->backlight,
                                  .bluetooth = system->bluetooth,
                                  .login = system->login,
                                  .notifications = system->notifications,
                                  .keyboard = system->keyboard});
    ASSERT_TRUE(created) << created.error().describe();
    shell = std::move(created).value();
  }

  void openWindow() {
    GError* error = nullptr;
    window.reset(g_subprocess_new(G_SUBPROCESS_FLAGS_NONE, &error, VEYRUNE_TEST_WINDOW, kAppId,
                                  "Test", nullptr));
    ASSERT_TRUE(window) << (error ? error->message : "");
    g_clear_error(&error);
  }

  void runFor(milliseconds time) {
    const auto stop = loop.after(time, [this] { loop.quit(); });
    loop.run();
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

  static SkColor background() {
    return ui::Appearance::darkGraphite().color(ui::ColorRole::Background);
  }
  // The application's window is seen.
  static bool showsWindow() { return outputColor(20, kHeight / 2) == SK_ColorRED; }
  // The home screen is seen, between the bars.
  static bool showsHome() { return outputColor(3, kHeight / 2) == background(); }

  static void send(Window& surface, ui::TouchPhase phase, SkPoint point, int time) {
    surface.touch({phase, 1, point, milliseconds(time)});
  }
  static void tap(Window& surface, const ui::View& view) {
    const SkPoint origin = view.originInSurface();
    const SkPoint middle = {origin.x() + view.size().width() / 2,
                            origin.y() + view.size().height() / 2};
    send(surface, ui::TouchPhase::Down, middle, 0);
    send(surface, ui::TouchPhase::Up, middle, 30);
  }
  void swipeHome() {
    Window& bar = shell->gestureWindow();
    send(bar, ui::TouchPhase::Down, {196, 12}, 0);
    send(bar, ui::TouchPhase::Motion, {196, -100}, 30);
    send(bar, ui::TouchPhase::Up, {196, -200}, 60);
  }
  // Swipes up and holds until the switcher opens.
  void holdForSwitcher() {
    Window& bar = shell->gestureWindow();
    send(bar, ui::TouchPhase::Down, {196, 12}, 0);
    send(bar, ui::TouchPhase::Motion, {196, -100}, 30);
    runFor(milliseconds(400));
    send(bar, ui::TouchPhase::Up, {196, -100}, 500);
  }
  // The card of the only window, once it is laid out on its surface.
  TaskCard* card() {
    TaskCard* found = nullptr;
    waitFor([&] {
      const auto running = shell->navigation().running();
      found = running.empty() ? nullptr : shell->switcher().card(running.front().id);
      return found && shell->switcherWindow().shown() && found->originInSurface().y() > 0;
    });
    return found;
  }

  // Swipes the card of the only window up and out of the switcher.
  void closeFromSwitcher() {
    holdForSwitcher();
    TaskCard* found = card();
    ASSERT_NE(found, nullptr);
    const SkPoint origin = found->originInSurface();
    Window& switcher = shell->switcherWindow();
    send(switcher, ui::TouchPhase::Down, {origin.x() + 100, origin.y() + 200}, 0);
    send(switcher, ui::TouchPhase::Motion, {origin.x() + 100, origin.y() + 50}, 30);
    send(switcher, ui::TouchPhase::Motion, {origin.x() + 100, origin.y() - 100}, 60);
    send(switcher, ui::TouchPhase::Up, {origin.x() + 100, origin.y() - 100}, 60);
    ASSERT_TRUE(
        waitFor([&] { return shell->navigation().screen() == Screen::Home && showsHome(); }));
    EXPECT_TRUE(shell->navigation().running().empty());
  }

  struct System {
    explicit System(foundation::MainLoop& loop) : network(loop), audio(loop), notifications(loop) {}
    services::Applications applications;
    services::Network network;
    services::Audio audio;
    services::Power power;
    services::Display backlight;
    services::Bluetooth bluetooth;
    services::Login login;
    services::Notifications notifications;
    services::OnScreenKeyboard keyboard;
  };

  foundation::MainLoop loop;
  std::unique_ptr<graphics::Display> display;
  std::unique_ptr<icons::Loader> loader;
  std::unique_ptr<System> system;
  std::unique_ptr<Shell> shell;
  foundation::GObjectPtr<GSubprocess> window;
};

// Nothing happens, so the main loop has to sleep (Requirement 21.1).
TEST_F(CompositorTest, UsesAlmostNoProcessorTimeWhileIdle) {
  start();
  ASSERT_TRUE(waitFor([] { return showsHome(); }));
  runFor(seconds(2));  // the icons are decoded and drawn
  EXPECT_LT(testing_support::cpuMilliseconds([&] { runFor(seconds(3)); }), 300);
}

TEST_F(CompositorTest, LaunchesFromHomeAndFitsTheWindowBetweenTheBars) {
  start();
  ASSERT_TRUE(waitFor([&] {
    const ui::Button* tile = shell->home().tile(kDesktopId);
    return tile && tile->originInSurface().y() > 0 && showsHome();
  }));
  tap(shell->homeWindow(), *shell->home().tile(kDesktopId));
  ASSERT_TRUE(waitFor(
      [&] { return shell->navigation().screen() == Screen::Application && showsWindow(); }));
  EXPECT_FALSE(shell->homeWindow().shown());
  // The window reaches the bars and the sides, and no further.
  EXPECT_EQ(outputColor(3, static_cast<int>(StatusBar::kHeight) + 2), SK_ColorRED);
  EXPECT_EQ(outputColor(3, kHeight - static_cast<int>(GestureBar::kHeight) - 2), SK_ColorRED);
  EXPECT_EQ(outputColor(kWidth - 3, kHeight / 2), SK_ColorRED);
  EXPECT_EQ(outputColor(3, 3), background());
  EXPECT_EQ(outputColor(3, kHeight - 3), background());
  // Also closes the window that the shell launched.
  closeFromSwitcher();
}

// A thin line along the right or bottom edge would be a pixel that no surface
// draws.
TEST_F(CompositorTest, CoversTheScreenToItsLastColumnAndRow) {
  start();
  ASSERT_TRUE(waitFor([] { return showsHome(); }));
  EXPECT_EQ(outputUncoveredPixels(), 0) << "home";
  openWindow();
  ASSERT_TRUE(waitFor([] { return showsWindow(); }));
  EXPECT_EQ(outputUncoveredPixels(), 0) << "maximized window";
  swipeHome();
  ASSERT_TRUE(waitFor([] { return showsHome(); }));
  EXPECT_EQ(outputUncoveredPixels(), 0) << "home over the window";

  holdForSwitcher();
  TaskCard* found = card();
  ASSERT_NE(found, nullptr);
  EXPECT_EQ(outputUncoveredPixels(), 0) << "switcher";
  tap(shell->switcherWindow(), *found);
  ASSERT_TRUE(waitFor([] { return showsWindow(); }));
  EXPECT_EQ(outputUncoveredPixels(), 0) << "window after the switcher";
  closeFromSwitcher();
}

TEST_F(CompositorTest, ShowsTheApplicationThatRanBeforeTheShell) {
  openWindow();
  ASSERT_TRUE(waitFor([] { return showsWindow(); }));
  start();
  EXPECT_EQ(shell->navigation().screen(), Screen::Application);
  EXPECT_FALSE(shell->homeWindow().shown());
}

TEST_F(CompositorTest, GoesHomeSwitchesAndClosesByGestures) {
  start();
  openWindow();
  ASSERT_TRUE(waitFor(
      [&] { return shell->navigation().screen() == Screen::Application && showsWindow(); }));
  swipeHome();
  ASSERT_TRUE(waitFor([] { return showsHome(); }));

  holdForSwitcher();
  EXPECT_EQ(shell->navigation().screen(), Screen::Switcher);
  TaskCard* found = card();
  ASSERT_NE(found, nullptr);
  EXPECT_EQ(shell->switcher().tasks().front().title, "Test");
  tap(shell->switcherWindow(), *found);
  ASSERT_TRUE(waitFor([] { return showsWindow(); }));
  EXPECT_EQ(shell->navigation().screen(), Screen::Application);
  EXPECT_FALSE(shell->switcherWindow().shown());

  closeFromSwitcher();
  EXPECT_TRUE(g_subprocess_wait(window.get(), nullptr, nullptr));
}

TEST_F(CompositorTest, PullsTheControlCenterOverTheApplication) {
  start();
  openWindow();
  ASSERT_TRUE(waitFor([] { return showsWindow(); }));
  Window& bar = shell->statusWindow();
  send(bar, ui::TouchPhase::Down, {196, 10}, 0);
  send(bar, ui::TouchPhase::Motion, {196, 300}, 30);
  send(bar, ui::TouchPhase::Motion, {196, 600}, 60);
  send(bar, ui::TouchPhase::Up, {196, 600}, 60);
  ControlCenter& center = shell->controlCenter();
  ASSERT_TRUE(waitFor([&] {
    const float open = center.size().height() - ControlCenter::kBelow;
    return open > 0 && center.revealed() == open && !showsWindow();
  }));
  // Below the panel, on the scrim.
  const SkPoint below = {196, center.size().height() - 20};
  send(shell->shadeWindow(), ui::TouchPhase::Down, below, 0);
  send(shell->shadeWindow(), ui::TouchPhase::Up, below, 30);
  EXPECT_TRUE(waitFor([&] { return !shell->shadeWindow().shown() && showsWindow(); }));
}

TEST_F(CompositorTest, ShowsNotificationsAboveTheApplication) {
  start();
  openWindow();
  ASSERT_TRUE(waitFor([&] { return showsWindow() && system->notifications.list(); }));
  const foundation::GObjectPtr<GDBusConnection> bus(
      g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr));
  ASSERT_TRUE(bus);
  g_dbus_connection_call(bus.get(), "org.freedesktop.Notifications",
                         "/org/freedesktop/Notifications", "org.freedesktop.Notifications",
                         "Notify",
                         g_variant_new("(susssasa{sv}i)", "test", 0U, "", "Download finished",
                                       "Done", nullptr, nullptr, 0),
                         nullptr, G_DBUS_CALL_FLAGS_NONE, -1, nullptr, nullptr, nullptr);
  const SkColor card = ui::Appearance::darkGraphite().color(ui::ColorRole::SurfaceRaised);
  const int inside = static_cast<int>(StatusBar::kHeight + Banner::kMargin) + 4;
  ASSERT_TRUE(waitFor([&] { return outputColor(kWidth / 2, inside) == card; }));
  // Swiped up, it goes.
  Window& banner = shell->bannerWindow();
  send(banner, ui::TouchPhase::Down, {196, 60}, 0);
  send(banner, ui::TouchPhase::Motion, {196, 20}, 30);
  send(banner, ui::TouchPhase::Motion, {196, -100}, 60);
  send(banner, ui::TouchPhase::Up, {196, -100}, 60);
  EXPECT_TRUE(waitFor([&] { return !banner.shown() && showsWindow(); }));
}

}  // namespace
}  // namespace veyrune::shell
