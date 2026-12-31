// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Flashlight/Flashlight.h"

#include <gtest/gtest.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <string>

#include "Bus.h"

namespace veyrune::services::test {
namespace {

constexpr const char* kSession = "/org/freedesktop/login1/session/auto";
constexpr const char* kInterface = "org.freedesktop.login1.Session";

// A sysfs-like LED with a flash, and the device file that names it.
class Leds {
 public:
  Leds()
      : root_(std::filesystem::temp_directory_path() /
              ("veyrune-leds-" + std::to_string(getpid()))) {
    std::filesystem::create_directories(root_ / "white:flash-1");
    write("max_brightness", "2");
    write("brightness", "0");
    write("flash_strobe", "0");
    write("flash_fault", "");
    std::ofstream(device()) << "[flashlight]\nled=white:flash-1\n";
  }
  ~Leds() { std::filesystem::remove_all(root_); }

  void write(const std::string& file, const std::string& value) {
    std::ofstream(root_ / "white:flash-1" / file) << value << '\n';
  }
  std::string read(const std::string& file) {
    std::ifstream stream(root_ / "white:flash-1" / file);
    std::string line;
    std::getline(stream, line);
    return line;
  }
  std::filesystem::path device() const { return root_ / "device.ini"; }
  const std::filesystem::path& root() const { return root_; }
  // Python that writes the LED as the kernel would, for the mock of logind.
  std::string writer() const {
    return "open('" + (root_ / "white:flash-1" / "brightness").string() +
           "', 'w').write('%d\\n' % args[2])";
  }

 private:
  std::filesystem::path root_;
};

class Flashlights : public testing::Test {
 protected:
  Flashlights() {
    usePrivateBus();
    logind_ = std::make_unique<Mock>("org.freedesktop.login1", "/org/freedesktop/login1",
                                     "org.freedesktop.login1.Manager", G_BUS_TYPE_SYSTEM);
    logind_->addObject("/org/freedesktop/login1", kSession, kInterface);
    answer(leds_.writer());
  }

  void answer(const std::string& code) {
    logind_->addMethod(kSession, kInterface, "SetBrightness", "ssu", "", code.c_str());
  }

  std::unique_ptr<Flashlight> open() {
    auto flashlight = std::make_unique<Flashlight>(leds_.device(), leds_.root());
    EXPECT_TRUE(waitFor([&] { return flashlight->state().has_value(); }));
    return flashlight;
  }

  Leds leds_;
  std::unique_ptr<Mock> logind_;
};

TEST_F(Flashlights, LightsTheLedAtItsLimitThroughLogind) {
  auto flashlight = open();
  EXPECT_EQ(flashlight->state(), FlashlightState{false});

  Outcome lit;
  flashlight->toggle(lit.completion());
  EXPECT_TRUE(lit.succeeded());
  EXPECT_EQ(flashlight->state(), FlashlightState{true});
  const auto call = logind_->lastCall(kSession, "SetBrightness");
  ASSERT_TRUE(call);
  const foundation::GCharPtr arguments(g_variant_print(call.get(), FALSE));
  EXPECT_STREQ(arguments.get(), "[<'leds'>, <'white:flash-1'>, <uint32 2>]");

  // Another program turns it off.
  leds_.write("brightness", "0");
  EXPECT_TRUE(waitFor([&] { return flashlight->state() == FlashlightState{false}; }));
}

TEST_F(Flashlights, CountsEveryQuickPress) {
  auto flashlight = open();
  Outcome first;
  Outcome second;
  Outcome third;
  flashlight->toggle(first.completion());
  flashlight->toggle(second.completion());
  flashlight->toggle(third.completion());
  EXPECT_TRUE(first.succeeded());
  EXPECT_TRUE(second.succeeded());
  EXPECT_TRUE(third.succeeded());
  EXPECT_EQ(flashlight->state(), FlashlightState{true});
  EXPECT_EQ(leds_.read("brightness"), "2");

  Outcome on;
  Outcome off;
  flashlight->set(true, on.completion());
  flashlight->set(false, off.completion());
  EXPECT_TRUE(on.succeeded());
  EXPECT_TRUE(off.succeeded());
  EXPECT_EQ(flashlight->state(), FlashlightState{false});
}

TEST_F(Flashlights, ReportsARefusalAndKeepsWhatIsThere) {
  auto flashlight = open();
  answer("raise dbus.exceptions.DBusException('refused')");
  int changes = 0;
  const auto subscription = flashlight->changed().connect([&] { ++changes; });
  Outcome refused;
  flashlight->toggle(refused.completion());
  EXPECT_NE(refused.failure().find("refused"), std::string::npos);
  EXPECT_GE(changes, 1);
  EXPECT_EQ(flashlight->state(), FlashlightState{false});
}

TEST_F(Flashlights, GoesOffAgainWhenTheDriverReportsAFault) {
  auto flashlight = open();
  leds_.write("flash_fault", "led-short-circuit-fault");
  Outcome faulty;
  flashlight->toggle(faulty.completion());
  EXPECT_NE(faulty.failure().find("short-circuit"), std::string::npos);
  EXPECT_EQ(leds_.read("brightness"), "0");
  EXPECT_EQ(flashlight->state(), FlashlightState{false});
}

TEST_F(Flashlights, LeavesTheFlashToACamera) {
  auto flashlight = open();
  leds_.write("flash_strobe", "1");
  Outcome busy;
  flashlight->toggle(busy.completion());
  EXPECT_NE(busy.failure().find("camera"), std::string::npos);
  EXPECT_EQ(logind_->calls(kSession, "SetBrightness"), 0U);
}

TEST_F(Flashlights, GoesOffWhenItsProcessEnds) {
  auto flashlight = open();
  Outcome lit;
  flashlight->toggle(lit.completion());
  EXPECT_TRUE(lit.succeeded());
  flashlight.reset();
  EXPECT_EQ(leds_.read("brightness"), "0");
}

TEST_F(Flashlights, IsAbsentWithoutTheLedAndNoticesItsRemoval) {
  auto flashlight = open();
  std::filesystem::remove_all(leds_.root() / "white:flash-1");
  flashlight->refresh();
  EXPECT_TRUE(waitFor([&] { return !flashlight->state().has_value(); }));
  Outcome gone;
  flashlight->toggle(gone.completion());
  EXPECT_FALSE(gone.failure().empty());

  std::ofstream(leds_.device()) << "[flashlight]\nled=../../etc\n";
  Flashlight outside(leds_.device(), leds_.root());
  runFor(std::chrono::milliseconds(200));
  EXPECT_FALSE(outside.state().has_value());
}

}  // namespace
}  // namespace veyrune::services::test
