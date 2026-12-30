// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Display/Display.h"

#include <gtest/gtest.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <string>

#include "Bus.h"

namespace veyrune::services::test {
namespace {

constexpr const char* kSession = "/org/freedesktop/login1/session/auto";

// A sysfs-like backlight class directory.
class Backlights {
 public:
  Backlights()
      : root_(std::filesystem::temp_directory_path() /
              ("veyrune-backlight-" + std::to_string(getpid()))) {
    std::filesystem::create_directories(root_);
  }
  ~Backlights() { std::filesystem::remove_all(root_); }

  void add(const std::string& name, const std::string& type, int maximum, int brightness) {
    std::filesystem::create_directories(root_ / name);
    write(name, "type", type);
    write(name, "max_brightness", std::to_string(maximum));
    write(name, "brightness", std::to_string(brightness));
  }
  void write(const std::string& name, const std::string& file, const std::string& value) {
    std::ofstream(root_ / name / file) << value << '\n';
  }
  const std::filesystem::path& root() const { return root_; }

 private:
  std::filesystem::path root_;
};

TEST(Display, SetsBrightnessThroughLogindAboveTheFloor) {
  usePrivateBus();
  Mock logind("org.freedesktop.login1", "/org/freedesktop/login1", "org.freedesktop.login1.Manager",
              G_BUS_TYPE_SYSTEM);
  logind.addObject("/org/freedesktop/login1", kSession, "org.freedesktop.login1.Session");
  logind.addMethod(kSession, "org.freedesktop.login1.Session", "SetBrightness", "ssu", "", "");

  Backlights backlights;
  backlights.add("aaa-raw", "raw", 100, 1);
  backlights.add("panel", "firmware", 2000, 1000);

  Display display(backlights.root());
  EXPECT_TRUE(waitFor([&] { return display.state() == BrightnessState{50}; }));

  Outcome dark;
  display.setBrightness(0, dark.completion());
  EXPECT_TRUE(dark.succeeded());
  const auto call = logind.lastCall(kSession, "SetBrightness");
  ASSERT_TRUE(call);
  const foundation::GCharPtr arguments(g_variant_print(call.get(), FALSE));
  EXPECT_STREQ(arguments.get(), "[<'backlight'>, <'panel'>, <uint32 100>]");

  // Another program changes it.
  backlights.write("panel", "brightness", "500");
  EXPECT_TRUE(waitFor([&] { return display.state() == BrightnessState{25}; }));

  logind.addMethod(kSession, "org.freedesktop.login1.Session", "SetBrightness", "ssu", "",
                   "raise dbus.exceptions.DBusException('refused')");
  int changes = 0;
  const auto subscription = display.changed().connect([&] { ++changes; });
  Outcome refused;
  display.setBrightness(80, refused.completion());
  EXPECT_NE(refused.failure().find("refused"), std::string::npos);
  EXPECT_GE(changes, 1);
  EXPECT_EQ(display.state(), BrightnessState{25});
}

TEST(Display, IsAbsentWithoutABacklight) {
  usePrivateBus();
  Backlights backlights;
  Display display(backlights.root());
  runFor(std::chrono::milliseconds(200));
  EXPECT_FALSE(display.state().has_value());
  Outcome outcome;
  display.setBrightness(50, outcome.completion());
  EXPECT_FALSE(outcome.failure().empty());
}

}  // namespace
}  // namespace veyrune::services::test
