// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <memory>
#include <optional>
#include <string>

#include "Foundation/MainLoop.h"
#include "Services/Completion.h"
#include "Services/Signal.h"

namespace veyrune::services {

struct VolumeState {
  double level = 0.0;  // 0 to 1, where 1 is the unamplified volume
  bool muted = false;

  bool operator==(const VolumeState&) const = default;
};

// The volume of the default output, through the PulseAudio protocol, which
// pipewire-pulse serves.
class Audio {
 public:
  // server is a PulseAudio server string. Without one the usual server is used.
  explicit Audio(foundation::MainLoop& loop, std::string server = {});
  ~Audio();

  // Empty while there is no server or no output.
  const std::optional<VolumeState>& state() const;
  Signal& changed();

  void setVolume(double level, Completion done);
  void setMuted(bool muted, Completion done);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::services
