// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/OnScreenKeyboard.h"

#include <gtest/gtest.h>

#include <memory>

#include "Bus.h"

namespace veyrune::services::test {
namespace {

constexpr const char* kName = "sm.puri.OSK0";
constexpr const char* kPath = "/sm/puri/OSK0";

TEST(OnScreenKeyboard, ShowsAndHidesTheKeyboard) {
  usePrivateBus();
  OnScreenKeyboard keyboard;
  runFor(std::chrono::milliseconds(200));
  Outcome unavailable;
  keyboard.setVisible(true, unavailable.completion());
  EXPECT_FALSE(unavailable.failure().empty());

  auto squeekboard = std::make_unique<Mock>(kName, kPath, kName, G_BUS_TYPE_SESSION);
  squeekboard->mock(kPath, "AddProperty",
                    g_variant_new("(ssv)", kName, "Visible", g_variant_new_boolean(FALSE)));
  squeekboard->addMethod(kPath, kName, "SetVisible", "b", "",
                         "self.UpdateProperties('sm.puri.OSK0', {'Visible': args[0]})");
  ASSERT_TRUE(waitFor([&] { return keyboard.state().has_value(); }));

  Outcome show;
  keyboard.setVisible(true, show.completion());
  EXPECT_TRUE(show.succeeded());
  EXPECT_TRUE(waitFor([&] { return keyboard.state() == OnScreenKeyboardState{true}; }));

  squeekboard.reset();
  EXPECT_TRUE(waitFor([&] { return !keyboard.state(); }));
}

}  // namespace
}  // namespace veyrune::services::test
