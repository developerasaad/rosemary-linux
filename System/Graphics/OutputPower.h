// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

struct wl_output;
struct zwlr_output_power_manager_v1;
struct zwlr_output_power_v1;

namespace veyrune::graphics {

class Display;

// Turns the displays off and on through wlr-output-power-management. There is one
// for each Display, which it must not outlive.
class OutputPower {
 public:
  // Whether any display is on, once the compositor said so and on each change.
  // It may not destroy the OutputPower.
  using Changed = std::function<void(bool on)>;

  OutputPower(const OutputPower&) = delete;
  OutputPower& operator=(const OutputPower&) = delete;
  ~OutputPower();

  // Empty until the compositor said, or without an output that can be switched.
  std::optional<bool> on() const;
  void set(bool enable);

 private:
  friend class Display;

  struct Head {
    OutputPower* owner;
    std::uint32_t name;  // the registry name of the output
    zwlr_output_power_v1* power;
    std::optional<bool> on;
  };

  OutputPower(Display& display, zwlr_output_power_manager_v1* manager, Changed changed);
  void addOutput(std::uint32_t name, wl_output* output);
  void removeOutput(std::uint32_t name);
  void report();

  Display& display_;
  zwlr_output_power_manager_v1* manager_;
  Changed changed_;
  std::vector<std::unique_ptr<Head>> heads_;
  std::optional<bool> reported_;
};

}  // namespace veyrune::graphics
