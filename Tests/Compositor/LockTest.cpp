// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The session lock of the patched compositor (Requirements 10.2, 12.2, 12.3).
// Runs as the session of a headless phoc; see Build/test-compositor.sh. Touch
// can't be tested here: there is no protocol that injects it.

#include <gtest/gtest.h>
#include <unistd.h>
#include <xcb/xcb.h>

#include <chrono>
#include <cstdlib>
#include <memory>
#include <thread>

#include "Client.h"

namespace veyrune::test {
namespace {

// The logical size of a 1080x2400 output at a scale of 2.75, rounded up, and the
// bottom bar.
constexpr int kWidth = 393;
constexpr int kHeight = 873;
constexpr int kBar = 24;

// Shows `toplevel` and waits until the output does too.
void expectVisible(Client& client) {
  EXPECT_TRUE(waitFor([&] { return client.roundtrip() && client.capture().red > 0; }))
      << "the application is not visible";
}

// Locks and waits until the lock screen is on the output. The first picture
// after `locked` must already be free of application content.
void lockAndShow(Client& client, Lock& lock) {
  ASSERT_TRUE(waitFor([&] { return client.roundtrip() && lock.locked; })) << "never locked";
  EXPECT_FALSE(client.capture().showsApplications()) << "content visible after `locked`";
  ASSERT_TRUE(waitFor([&] {
    client.roundtrip();
    const Picture picture = client.capture();
    EXPECT_FALSE(picture.showsApplications());
    return picture.blue > 0;
  })) << "the lock screen is not visible";
}

class SessionLockTest : public ::testing::Test {
 protected:
  // A client that is neither application nor lock screen, with virtual input
  // devices like any other client can create.
  static void SetUpTestSuite() {
    other = std::make_unique<Client>();
    otherInput = std::make_unique<Injector>(*other, kWidth, kHeight);
  }
  static void TearDownTestSuite() {
    otherInput.reset();
    other.reset();
  }

  // Types and clicks on the window, the lock screen and the bar.
  static void useOtherDevices() {
    otherInput->click(100, 100);
    otherInput->click(kWidth / 2, kHeight - 1);
    otherInput->key();
  }

  static inline std::unique_ptr<Client> other;
  static inline std::unique_ptr<Injector> otherInput;
};

TEST_F(SessionLockTest, OffersTheRequiredProtocols) {
  Client client;
  for (const char* interface :
       {"xdg_wm_base", "zwlr_layer_shell_v1", "zwlr_foreign_toplevel_manager_v1",
        "xdg_activation_v1", "wl_data_device_manager", "zwp_text_input_manager_v3",
        "zwp_input_method_manager_v2", "zwp_virtual_keyboard_manager_v1", "wl_output",
        "zxdg_output_manager_v1", "wp_fractional_scale_manager_v1", "wp_viewporter",
        "zwlr_output_manager_v1", "ext_idle_notifier_v1", "zwlr_output_power_manager_v1",
        "ext_session_lock_manager_v1"}) {
    EXPECT_TRUE(client.hasGlobal(interface)) << interface;
  }
}

TEST_F(SessionLockTest, ShowsAndHearsOnlyTheLockScreen) {
  Client app;
  LayerSurface bar(app, ZWLR_LAYER_SHELL_V1_LAYER_TOP, kGreen, kBar, false);
  ASSERT_TRUE(waitFor([&] { return app.roundtrip() && app.capture().green > 0; }));
  Toplevel window(app, kRed);
  ASSERT_TRUE(waitFor([&] {
    app.roundtrip();
    const Picture picture = app.capture();
    return picture.red > 0 && picture.green > 0;
  }));
  // Maximized between the top edge and the bar (Requirements 10.7, 14.1)
  EXPECT_EQ(window.width, kWidth);
  EXPECT_EQ(window.height, kHeight - kBar);
  otherInput->click(100, 100);
  otherInput->key();
  app.roundtrip();
  EXPECT_GT(app.input.buttons, 0);
  EXPECT_GT(app.input.keys, 0);

  Client locker;
  Lock lock(locker);
  lockAndShow(locker, lock);
  EXPECT_EQ(lock.width, kWidth);
  EXPECT_EQ(lock.height, kHeight);
  app.roundtrip();
  EXPECT_EQ(app.input.pointerFocus, nullptr);
  EXPECT_EQ(app.input.keyboardFocus, nullptr);

  app.input.resetCounts();
  locker.input.resetCounts();
  useOtherDevices();
  app.roundtrip();
  locker.roundtrip();
  EXPECT_EQ(app.input.buttons + app.input.keys, 0);
  EXPECT_EQ(locker.input.buttons + locker.input.keys, 0) << "another client typed into the lock";

  Injector own(locker, kWidth, kHeight);
  own.click(100, 100);
  own.click(kWidth / 2, kHeight - 1);  // where the bar is
  own.key();
  locker.roundtrip();
  app.roundtrip();
  EXPECT_EQ(locker.input.pointerFocus, lock.surface);
  EXPECT_EQ(locker.input.keyboardFocus, lock.surface);
  EXPECT_EQ(locker.input.buttons, 4);
  EXPECT_EQ(locker.input.keys, 2);
  EXPECT_EQ(app.input.buttons + app.input.keys, 0);

  lock.unlock();
  expectVisible(app);
  app.input.resetCounts();
  otherInput->click(100, 100);
  otherInput->key();
  app.roundtrip();
  EXPECT_GT(app.input.buttons, 0);
  EXPECT_GT(app.input.keys, 0);
  EXPECT_EQ(app.input.keyboardFocus, window.surface);
}

// The output is not a whole number of logical pixels wide or high. A column or
// row that no surface draws would show as a line at the edge.
TEST_F(SessionLockTest, DrawsToTheLastColumnAndRow) {
  Client app;
  LayerSurface bar(app, ZWLR_LAYER_SHELL_V1_LAYER_TOP, kGreen, kBar, false);
  Toplevel window(app, kRed);
  ASSERT_TRUE(waitFor([&] {
    app.roundtrip();
    const Picture picture = app.capture();
    return picture.red > 0 && picture.green > 0;
  }));
  EXPECT_EQ(app.capture().uncovered, 0U) << "maximized window and bar";
  Client locker;
  Lock lock(locker);
  lockAndShow(locker, lock);
  EXPECT_EQ(locker.capture().uncovered, 0U) << "lock screen";
  lock.unlock();
  expectVisible(app);
  EXPECT_EQ(app.capture().uncovered, 0U) << "after unlocking";
}

TEST_F(SessionLockTest, StaysLockedWithoutALockClient) {
  Client app;
  Toplevel window(app, kRed);
  expectVisible(app);
  {
    Client locker;
    Lock lock(locker);
    lockAndShow(locker, lock);
  }  // the lock client disappears without unlocking

  ASSERT_TRUE(waitFor([&] {
    const Picture picture = other->capture();
    EXPECT_FALSE(picture.showsApplications());
    return picture.blue == 0;
  }));

  // Windows and layers that appear now stay hidden and get no focus
  Toplevel late(app, kRed);
  LayerSurface overlay(app, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, kGreen, 100, true);
  app.roundtrip();
  app.roundtrip();
  app.input.resetCounts();
  useOtherDevices();
  app.roundtrip();
  EXPECT_FALSE(app.capture().showsApplications());
  EXPECT_EQ(app.input.buttons + app.input.keys, 0);
  EXPECT_EQ(app.input.keyboardFocus, nullptr);

  Client second;
  Lock replacement(second);
  lockAndShow(second, replacement);
  EXPECT_FALSE(replacement.finished);

  Client third;
  Lock rival(third);
  EXPECT_TRUE(waitFor([&] { return third.roundtrip() && rival.finished; }));
  EXPECT_FALSE(rival.locked);

  Injector own(second, kWidth, kHeight);
  own.key();
  second.roundtrip();
  third.roundtrip();
  EXPECT_EQ(second.input.keys, 2);
  EXPECT_EQ(third.input.keys, 0);

  replacement.unlock();
  expectVisible(app);
  app.roundtrip();
  EXPECT_EQ(app.input.keyboardFocus, overlay.surface);
}

// What an input method receives through its keyboard grab.
const zwp_input_method_keyboard_grab_v2_listener* grabListener() {
  static const zwp_input_method_keyboard_grab_v2_listener listener = [] {
    zwp_input_method_keyboard_grab_v2_listener l{};
    l.keymap = [](void*, zwp_input_method_keyboard_grab_v2*, std::uint32_t, std::int32_t fd,
                  std::uint32_t) { close(fd); };
    l.key = [](void* data, zwp_input_method_keyboard_grab_v2*, std::uint32_t, std::uint32_t,
               std::uint32_t, std::uint32_t) { ++*static_cast<int*>(data); };
    l.modifiers = [](void*, zwp_input_method_keyboard_grab_v2*, std::uint32_t, std::uint32_t,
                     std::uint32_t, std::uint32_t, std::uint32_t) {};
    l.repeat_info = [](void*, zwp_input_method_keyboard_grab_v2*, std::int32_t, std::int32_t) {};
    return l;
  }();
  return &listener;
}

const zwp_text_input_v3_listener* textInputListener() {
  static const zwp_text_input_v3_listener listener = [] {
    zwp_text_input_v3_listener l{};
    l.enter = [](void* data, zwp_text_input_v3*, wl_surface*) {
      ++static_cast<Client*>(data)->input.textEnters;
    };
    l.leave = [](void*, zwp_text_input_v3*, wl_surface*) {};
    l.preedit_string = [](void*, zwp_text_input_v3*, const char*, std::int32_t, std::int32_t) {};
    l.commit_string = [](void*, zwp_text_input_v3*, const char*) {};
    l.delete_surrounding_text = [](void*, zwp_text_input_v3*, std::uint32_t, std::uint32_t) {};
    l.done = [](void*, zwp_text_input_v3*, std::uint32_t) {};
    return l;
  }();
  return &listener;
}

TEST_F(SessionLockTest, GivesGrabsAndInputMethodsNothing) {
  Client method;
  int grabbed = 0;
  zwp_input_method_v2* inputMethod =
      zwp_input_method_manager_v2_get_input_method(method.inputMethods, method.seat);
  zwp_input_method_keyboard_grab_v2* grab = zwp_input_method_v2_grab_keyboard(inputMethod);
  zwp_input_method_keyboard_grab_v2_add_listener(grab, grabListener(), &grabbed);
  method.roundtrip();

  Client app;
  zwp_text_input_v3_add_listener(zwp_text_input_manager_v3_get_text_input(app.textInputs, app.seat),
                                 textInputListener(), &app);
  Toplevel window(app, kRed);
  expectVisible(app);
  EXPECT_GT(app.input.textEnters, 0);
  Popup menu(app, window, kRed);
  app.roundtrip();
  app.roundtrip();
  EXPECT_FALSE(menu.dismissed);
  otherInput->key();
  method.roundtrip();
  EXPECT_GT(grabbed, 0) << "the input method grab does not work at all";

  Client locker;
  zwp_text_input_v3_add_listener(
      zwp_text_input_manager_v3_get_text_input(locker.textInputs, locker.seat), textInputListener(),
      &locker);
  Lock lock(locker);
  lockAndShow(locker, lock);
  EXPECT_TRUE(waitFor([&] { return app.roundtrip() && menu.dismissed; }))
      << "the popup kept its grab";

  // A popup may ask for a grab at any time
  Popup another(app, window, kRed);
  EXPECT_TRUE(waitFor([&] { return app.roundtrip() && another.dismissed; }));

  grabbed = 0;
  app.input.resetCounts();
  locker.input.resetCounts();
  Injector own(locker, kWidth, kHeight);
  own.key();
  locker.roundtrip();
  method.roundtrip();
  app.roundtrip();
  EXPECT_EQ(locker.input.keys, 2);
  EXPECT_EQ(grabbed, 0) << "the input method saw what was typed into the lock";
  EXPECT_EQ(app.input.keys, 0);
  EXPECT_EQ(locker.input.textEnters, 0);

  lock.unlock();
  expectVisible(app);
}

TEST_F(SessionLockTest, LocksWhileTheDisplayIsOff) {
  Client app;
  Toplevel window(app, kRed);
  expectVisible(app);
  zwlr_output_power_v1* power =
      zwlr_output_power_manager_v1_get_output_power(app.outputPower, app.output);
  zwlr_output_power_v1_set_mode(power, ZWLR_OUTPUT_POWER_V1_MODE_OFF);
  app.roundtrip();

  Client locker;
  Lock lock(locker);
  ASSERT_TRUE(waitFor([&] { return locker.roundtrip() && lock.locked; }));
  zwlr_output_power_v1_set_mode(power, ZWLR_OUTPUT_POWER_V1_MODE_ON);
  app.roundtrip();
  lockAndShow(locker, lock);
  lock.unlock();
  expectVisible(app);
  zwlr_output_power_v1_destroy(power);
}

TEST_F(SessionLockTest, WithholdsThumbnails) {
  Client app;
  Toplevel window(app, kRed);
  expectVisible(app);
  ASSERT_FALSE(app.toplevelHandles.empty());
  zwlr_foreign_toplevel_handle_v1* handle = app.toplevelHandles.back();
  EXPECT_TRUE(app.thumbnail(handle));

  Client locker;
  Lock lock(locker);
  lockAndShow(locker, lock);
  EXPECT_FALSE(app.thumbnail(handle));
  lock.unlock();
  EXPECT_TRUE(app.thumbnail(handle));
}

// The key presses waiting on an X11 connection.
int keyPresses(xcb_connection_t* x11) {
  int count = 0;
  while (xcb_generic_event_t* event = xcb_poll_for_event(x11)) {
    if ((event->response_type & 0x7f) == XCB_KEY_PRESS) ++count;
    std::free(event);
  }
  return count;
}

// A yellow X11 window.
void mapX11Window(xcb_connection_t* x11, bool overrideRedirect) {
  const xcb_screen_t* screen = xcb_setup_roots_iterator(xcb_get_setup(x11)).data;
  const xcb_window_t window = xcb_generate_id(x11);
  const std::uint32_t values[] = {kYellow, overrideRedirect ? 1U : 0U, XCB_EVENT_MASK_KEY_PRESS};
  xcb_create_window(x11, XCB_COPY_FROM_PARENT, window, screen->root, 0, 0, 200, 200, 0,
                    XCB_WINDOW_CLASS_INPUT_OUTPUT, screen->root_visual,
                    XCB_CW_BACK_PIXEL | XCB_CW_OVERRIDE_REDIRECT | XCB_CW_EVENT_MASK, values);
  xcb_map_window(x11, window);
  xcb_flush(x11);
}

// Also covers that Xwayland starts on demand (Requirement 10.3).
TEST_F(SessionLockTest, HidesX11WindowsAndKeepsKeysFromThem) {
  const std::unique_ptr<xcb_connection_t, decltype(&xcb_disconnect)> x11(
      xcb_connect(nullptr, nullptr), &xcb_disconnect);
  ASSERT_EQ(xcb_connection_has_error(x11.get()), 0);
  mapX11Window(x11.get(), false);
  ASSERT_TRUE(waitFor([&] { return other->capture().yellow > 0; }));
  ASSERT_TRUE(waitFor([&] {
    otherInput->key();
    return keyPresses(x11.get()) > 0;
  }));

  Client locker;
  Lock lock(locker);
  lockAndShow(locker, lock);
  keyPresses(x11.get());
  mapX11Window(x11.get(), true);
  Injector own(locker, kWidth, kHeight);
  useOtherDevices();
  own.key();
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  EXPECT_EQ(keyPresses(x11.get()), 0);
  EXPECT_FALSE(locker.capture().showsApplications());

  lock.unlock();
  EXPECT_TRUE(waitFor([&] { return other->capture().yellow > 0; }));
}

}  // namespace
}  // namespace veyrune::test
