// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

struct wl_seat;
struct zwlr_foreign_toplevel_handle_v1;
struct zwlr_foreign_toplevel_manager_v1;

namespace veyrune::graphics {

// A window of an application, as the compositor describes it.
struct Toplevel {
  std::uint64_t id = 0;  // never used again for another window
  std::string appId = {};
  std::string title = {};  // as the application sent it
  bool activated = false;
  std::uint64_t parent = 0;  // the window that this dialog belongs to, or 0

  bool operator==(const Toplevel&) const = default;
};

// The windows of all applications, through wlr-foreign-toplevel-management. It
// must not outlive its Display.
class Toplevels {
 public:
  Toplevels(const Toplevels&) = delete;
  Toplevels& operator=(const Toplevels&) = delete;
  ~Toplevels();

  // In the order they were opened.
  const std::vector<Toplevel>& list() const { return list_; }
  // Raises the window and gives it the keyboard.
  void activate(std::uint64_t id);
  // Asks the application to close the window, which it may refuse.
  void close(std::uint64_t id);

 private:
  friend class Display;
  struct Head;

  // Takes over the manager. changed is called after the list changed, and must
  // not destroy this object.
  Toplevels(zwlr_foreign_toplevel_manager_v1* manager, wl_seat* seat,
            std::function<void()> changed);

  void add(zwlr_foreign_toplevel_handle_v1* handle);
  void remove(Head& head);
  void publish();
  Head* find(std::uint64_t id) const;

  zwlr_foreign_toplevel_manager_v1* manager_;
  wl_seat* seat_;
  std::function<void()> changed_;
  std::vector<std::unique_ptr<Head>> heads_;
  std::vector<Toplevel> list_;
  std::uint64_t lastId_ = 0;
};

}  // namespace veyrune::graphics
