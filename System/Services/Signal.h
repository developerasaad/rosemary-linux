// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace veyrune::services {

// Keeps a listener registered. Destroying or resetting it removes the listener.
using Subscription = std::shared_ptr<const std::function<void()>>;

// The change signal of a service. Listeners run on the loop's thread, and may
// add or remove listeners while they run.
class Signal {
 public:
  [[nodiscard]] Subscription connect(std::function<void()> listener) {
    std::erase_if(listeners_, [](const auto& entry) { return entry.expired(); });
    auto owned = std::make_shared<const std::function<void()>>(std::move(listener));
    listeners_.emplace_back(owned);
    return owned;
  }

  void emit() const {
    const auto listeners = listeners_;
    for (const auto& entry : listeners) {
      if (const Subscription listener = entry.lock()) {
        (*listener)();
      }
    }
  }

 private:
  std::vector<std::weak_ptr<const std::function<void()>>> listeners_;
};

}  // namespace veyrune::services
