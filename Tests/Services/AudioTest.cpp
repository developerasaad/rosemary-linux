// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Against a real PulseAudio server with a null sink, which speaks the protocol
// that pipewire-pulse serves on the device.
#include "Services/Audio/Audio.h"

#include <gtest/gtest.h>
#include <unistd.h>

#include <cmath>
#include <filesystem>
#include <memory>
#include <string>

#include "Bus.h"
#include "Foundation/Handle.h"
#include "Foundation/MainLoop.h"

namespace veyrune::services::test {
namespace {

class Runtime {
 public:
  Runtime()
      : root_(std::filesystem::temp_directory_path() /
              ("veyrune-audio-" + std::to_string(getpid()))) {
    std::filesystem::create_directories(root_ / "pulse");
    g_setenv("HOME", root_.c_str(), TRUE);
    g_setenv("XDG_RUNTIME_DIR", root_.c_str(), TRUE);
  }
  ~Runtime() { std::filesystem::remove_all(root_); }

  std::string socket() const { return (root_ / "pulse" / "native").string(); }

 private:
  std::filesystem::path root_;
};

class SoundServer {
 public:
  explicit SoundServer(const std::string& socket) {
    const std::string protocol =
        "--load=module-native-protocol-unix auth-anonymous=1 socket=" + socket;
    const char* command[] = {"pulseaudio",
                             "-n",
                             "--daemonize=no",
                             "--exit-idle-time=-1",
                             "--use-pid-file=false",
                             "--disable-shm=true",
                             protocol.c_str(),
                             "--load=module-null-sink sink_name=test",
                             nullptr};
    GError* error = nullptr;
    process_.reset(g_subprocess_newv(command, G_SUBPROCESS_FLAGS_NONE, &error));
    EXPECT_TRUE(process_) << (error != nullptr ? error->message : "");
    g_clear_error(&error);
  }
  ~SoundServer() {
    if (process_) {
      g_subprocess_force_exit(process_.get());
      g_subprocess_wait(process_.get(), nullptr, nullptr);
    }
  }

 private:
  foundation::GObjectPtr<GSubprocess> process_;
};

bool at(const Audio& audio, double level, bool muted) {
  return audio.state() && std::abs(audio.state()->level - level) < 0.005 &&
         audio.state()->muted == muted;
}

TEST(Audio, ControlsTheDefaultOutputAndReconnects) {
  usePrivateBus();
  const Runtime runtime;
  foundation::MainLoop loop;
  Audio audio(loop, "unix:" + runtime.socket());
  runFor(std::chrono::milliseconds(200));
  EXPECT_FALSE(audio.state().has_value());
  Outcome early;
  audio.setVolume(0.5, early.completion());
  EXPECT_FALSE(early.failure().empty());

  auto server = std::make_unique<SoundServer>(runtime.socket());
  ASSERT_TRUE(waitFor([&] { return audio.state().has_value(); }));

  Outcome volume;
  audio.setVolume(0.5, volume.completion());
  EXPECT_TRUE(volume.succeeded());
  EXPECT_TRUE(waitFor([&] { return at(audio, 0.5, false); }));
  Outcome mute;
  audio.setMuted(true, mute.completion());
  EXPECT_TRUE(mute.succeeded());
  EXPECT_TRUE(waitFor([&] { return at(audio, 0.5, true); }));

  // A change made by another program.
  Audio other(loop, "unix:" + runtime.socket());
  ASSERT_TRUE(waitFor([&] { return other.state().has_value(); }));
  Outcome louder;
  other.setVolume(2.0, louder.completion());
  EXPECT_TRUE(louder.succeeded());
  EXPECT_TRUE(waitFor([&] { return at(audio, 1.0, true); }));

  server.reset();
  EXPECT_TRUE(waitFor([&] { return !audio.state(); }));
  // Longer than the retries, so only the new socket brings it back.
  runFor(std::chrono::seconds(6));
  server = std::make_unique<SoundServer>(runtime.socket());
  EXPECT_TRUE(waitFor([&] { return audio.state().has_value(); }));
}

}  // namespace
}  // namespace veyrune::services::test
