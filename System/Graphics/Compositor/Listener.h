// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <wayland-server-core.h>

#include <functional>
#include <memory>
#include <utility>

namespace veyrune::graphics {

// A wl_signal listener that is removed when this object is destroyed. The handler
// may destroy it.
class Listener {
 public:
  Listener() = default;
  Listener(const Listener&) = delete;
  Listener& operator=(const Listener&) = delete;
  ~Listener() { disconnect(); }

  void connect(wl_signal& signal, std::function<void(void*)> handler) {
    disconnect();
    node_.owner = this;
    node_.listener.notify = &Listener::notify;
    handler_ = std::make_shared<std::function<void(void*)>>(std::move(handler));
    wl_signal_add(&signal, &node_.listener);
    connected_ = true;
  }

  void disconnect() {
    if (std::exchange(connected_, false)) {
      wl_list_remove(&node_.listener.link);
    }
  }

 private:
  // Standard layout, with the listener first, so that it can be converted back.
  struct Node {
    wl_listener listener;
    Listener* owner;
  };

  static void notify(wl_listener* listener, void* data) {
    const auto handler = reinterpret_cast<Node*>(listener)->owner->handler_;
    (*handler)(data);
  }

  Node node_{};
  std::shared_ptr<std::function<void(void*)>> handler_;
  bool connected_ = false;
};

}  // namespace veyrune::graphics
