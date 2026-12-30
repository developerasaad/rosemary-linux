// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Graphics/OutputPower.h"

#include <glib.h>

#include <algorithm>
#include <utility>

#include "Graphics/Connection.h"
#include "Graphics/Display.h"

namespace veyrune::graphics {

OutputPower::OutputPower(Display& display, zwlr_output_power_manager_v1* manager, Changed changed)
    : display_(display), manager_(manager), changed_(std::move(changed)) {}

OutputPower::~OutputPower() {
  for (const auto& head : heads_) {
    if (head->power) {
      zwlr_output_power_v1_destroy(head->power);
    }
  }
  display_.outputPower_ = nullptr;
}

std::optional<bool> OutputPower::on() const {
  std::optional<bool> result;
  for (const auto& head : heads_) {
    if (head->on) {
      result = result.value_or(false) || *head->on;
    }
  }
  return result;
}

void OutputPower::set(bool enable) {
  for (const auto& head : heads_) {
    if (head->power) {
      zwlr_output_power_v1_set_mode(
          head->power, enable ? ZWLR_OUTPUT_POWER_V1_MODE_ON : ZWLR_OUTPUT_POWER_V1_MODE_OFF);
    }
  }
}

void OutputPower::addOutput(std::uint32_t name, wl_output* output) {
  auto head = std::make_unique<Head>(
      Head{this, name, zwlr_output_power_manager_v1_get_output_power(manager_, output), {}});
  static const zwlr_output_power_v1_listener listener = {
      .mode =
          [](void* data, zwlr_output_power_v1*, std::uint32_t mode) {
            Head* self = static_cast<Head*>(data);
            self->on = mode == ZWLR_OUTPUT_POWER_V1_MODE_ON;
            self->owner->report();
          },
      // The output cannot be switched, or another client switches it.
      .failed =
          [](void* data, zwlr_output_power_v1* power) {
            Head* self = static_cast<Head*>(data);
            g_warning("the power of a display cannot be switched");
            zwlr_output_power_v1_destroy(power);
            self->power = nullptr;
            self->on.reset();
          }};
  zwlr_output_power_v1_add_listener(head->power, &listener, head.get());
  heads_.push_back(std::move(head));
}

void OutputPower::removeOutput(std::uint32_t name) {
  std::erase_if(heads_, [name](const auto& head) {
    if (head->name != name) {
      return false;
    }
    if (head->power) {
      zwlr_output_power_v1_destroy(head->power);
    }
    return true;
  });
}

void OutputPower::report() {
  const std::optional<bool> now = on();
  if (now && now != reported_) {
    reported_ = now;
    if (changed_) {
      changed_(*now);
    }
  }
}

}  // namespace veyrune::graphics
