// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Foundation/Completion.h"
#include "Foundation/MainLoop.h"
#include "Foundation/Signal.h"

namespace veyrune::services {

struct VolumeState {
  double level = 0.0;  // 0 to 1, where 1 is the unamplified volume
  bool muted = false;

  bool operator==(const VolumeState&) const = default;
};

// A socket of the default output, such as the speaker or the earpiece.
struct OutputPort {
  std::string name;  // identifies the port
  std::string description;
  bool active = false;

  bool operator==(const OutputPort&) const = default;
};

// The volume of the default output and input, through the PulseAudio protocol, which
// pipewire-pulse serves.
class Audio {
 public:
  // server is a PulseAudio server string. Without one the usual server is used.
  explicit Audio(foundation::MainLoop& loop, std::string server = {});
  ~Audio();

  // Empty while there is no server or no output.
  const std::optional<VolumeState>& state() const;
  Signal& changed();
  // Whether the first answer has come, whether or not the service is there;
  // changed() is emitted as it does.
  bool settled() const;
  // Empty while there is no microphone.
  const std::optional<VolumeState>& input() const;
  const std::vector<OutputPort>& ports() const;
  void setInputVolume(double level, Completion done);
  void setInputMuted(bool muted, Completion done);
  void setPort(const std::string& name, Completion done);

  void setVolume(double level, Completion done);
  void setMuted(bool muted, Completion done);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::services
