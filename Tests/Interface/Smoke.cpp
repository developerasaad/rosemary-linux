// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The interface on a real compositor, run by Tests/Graphics/smoke.sh: controls on
// a layer surface, and text from an input method through text-input-v3.
#include <gtest/gtest.h>
#include <wayland-client.h>

#include <chrono>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>

#include "../Graphics/Screenshot.h"
#include "Foundation/Handle.h"
#include "Foundation/MainLoop.h"
#include "Graphics/Display.h"
#include "Interface/Controls.h"
#include "Interface/Scene.h"
#include "Interface/TextField.h"
#include "input-method-unstable-v2-client-protocol.h"

namespace veyrune::ui {
namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using foundation::Handle;

// An input method of its own connection, as the on-screen keyboard is.
class InputMethod {
 public:
  InputMethod() {
    display_.reset(wl_display_connect(nullptr));
    if (!display_) {
      return;
    }
    registry_.reset(wl_display_get_registry(display_.get()));
    static const wl_registry_listener globals = {
        .global =
            [](void* data, wl_registry* registry, std::uint32_t name, const char* interface,
               std::uint32_t) {
              auto* self = static_cast<InputMethod*>(data);
              if (std::strcmp(interface, wl_seat_interface.name) == 0) {
                self->seat_.reset(
                    static_cast<wl_seat*>(wl_registry_bind(registry, name, &wl_seat_interface, 1)));
              } else if (std::strcmp(interface, zwp_input_method_manager_v2_interface.name) == 0) {
                self->manager_.reset(static_cast<zwp_input_method_manager_v2*>(
                    wl_registry_bind(registry, name, &zwp_input_method_manager_v2_interface, 1)));
              }
            },
        .global_remove = [](void*, wl_registry*, std::uint32_t) {}};
    wl_registry_add_listener(registry_.get(), &globals, this);
    pump();
    if (!manager_ || !seat_) {
      return;
    }
    method_.reset(zwp_input_method_manager_v2_get_input_method(manager_.get(), seat_.get()));
    static const zwp_input_method_v2_listener events = {
        .activate = [](void* data,
                       zwp_input_method_v2*) { static_cast<InputMethod*>(data)->next_ = true; },
        .deactivate = [](void* data,
                         zwp_input_method_v2*) { static_cast<InputMethod*>(data)->next_ = false; },
        .surrounding_text = [](void*, zwp_input_method_v2*, const char*, std::uint32_t,
                               std::uint32_t) {},
        .text_change_cause = [](void*, zwp_input_method_v2*, std::uint32_t) {},
        .content_type =
            [](void* data, zwp_input_method_v2*, std::uint32_t, std::uint32_t purpose) {
              static_cast<InputMethod*>(data)->purpose = purpose;
            },
        .done =
            [](void* data, zwp_input_method_v2*) {
              auto* self = static_cast<InputMethod*>(data);
              ++self->serial_;
              self->active = self->next_;
            },
        .unavailable = [](void*, zwp_input_method_v2*) {}};
    zwp_input_method_v2_add_listener(method_.get(), &events, this);
    pump();
  }

  bool ready() const { return static_cast<bool>(method_); }
  void pump() { wl_display_roundtrip(display_.get()); }
  void type(const char* text) {
    zwp_input_method_v2_commit_string(method_.get(), text);
    zwp_input_method_v2_commit(method_.get(), serial_);
    pump();
  }

  bool active = false;
  std::uint32_t purpose = 0;

 private:
  // Destroyed last, after the objects on it.
  Handle<wl_display, wl_display_disconnect> display_;
  Handle<wl_registry, wl_registry_destroy> registry_;
  Handle<wl_seat, wl_seat_destroy> seat_;
  Handle<zwp_input_method_manager_v2, zwp_input_method_manager_v2_destroy> manager_;
  Handle<zwp_input_method_v2, zwp_input_method_v2_destroy> method_;
  bool next_ = false;
  std::uint32_t serial_ = 0;
};

class InterfaceSmoke : public testing::Test {
 protected:
  void SetUp() override {
    auto connected = graphics::Display::connect(
        loop, [](const foundation::Error& error) { ADD_FAILURE() << error.describe(); });
    ASSERT_TRUE(connected) << connected.error().describe();
    display = std::move(connected).value();
  }

  template <typename Done>
  bool runUntil(Done done, std::chrono::milliseconds limit = 5000ms) {
    const auto end = Clock::now() + limit;
    while (!done()) {
      if (Clock::now() >= end) {
        return false;
      }
      const auto tick = loop.after(5ms, [] {});
      g_main_context_iteration(loop.context(), TRUE);
    }
    return true;
  }

  std::unique_ptr<graphics::LayerSurface> overlay(Scene& scene,
                                                  graphics::KeyboardInteractivity keyboard) {
    return display->createLayerSurface({.name = "veyrune-smoke",
                                        .layer = graphics::Layer::Overlay,
                                        .anchor = graphics::anchor::kAll,
                                        .exclusiveZone = -1,
                                        .keyboard = keyboard},
                                       scene);
  }

  foundation::MainLoop loop;
  std::unique_ptr<graphics::Display> display;
};

TEST_F(InterfaceSmoke, ShowsControlsAtTheOutputScale) {
  const Appearance appearance = Appearance::light();
  auto root = std::make_unique<Panel>(ColorRole::Background, 0, Insets::all(40));
  Button& button = root->emplace<Button>("Connect");
  button.setAlign(Align::Stretch, Align::Start);
  Scene scene(loop, appearance, std::move(root));
  auto surface = overlay(scene, graphics::KeyboardInteractivity::None);
  ASSERT_TRUE(runUntil([&] { return surface->scale120() == 330 && button.size().width() > 0; }));
  ASSERT_TRUE(display->roundtrip());
  runUntil([] { return false; }, 300ms);
  // Inside the capsule, beside its title, and the background around it.
  EXPECT_EQ(testing_support::outputColor(70, 66), appearance.color(ColorRole::Accent));
  EXPECT_EQ(testing_support::outputColor(200, 400), appearance.color(ColorRole::Background));
}

TEST_F(InterfaceSmoke, TakesTextFromAnInputMethod) {
  InputMethod method;
  ASSERT_TRUE(method.ready());
  auto root = std::make_unique<Overlay>(Insets::all(40));
  TextField& field = root->emplace<TextField>("Password", TextFieldKind::Password);
  field.setAlign(Align::Stretch, Align::Start);
  Scene scene(loop, Appearance::light(), std::move(root));
  auto surface = overlay(scene, graphics::KeyboardInteractivity::Exclusive);
  ASSERT_TRUE(runUntil([&] { return field.size().width() > 0; }));
  field.focus();
  ASSERT_TRUE(runUntil([&] {
    method.pump();
    return method.active;
  }));
  EXPECT_EQ(method.purpose, 8U);  // password
  method.type("veyrune");
  EXPECT_TRUE(runUntil([&] { return field.text() == "veyrune"; })) << field.text();
  scene.focus(nullptr);
  EXPECT_TRUE(runUntil([&] {
    method.pump();
    return !method.active;
  }));
}

}  // namespace
}  // namespace veyrune::ui
