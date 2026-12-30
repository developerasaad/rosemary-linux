// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Graphics/Toplevels.h"

#include <algorithm>
#include <cstddef>
#include <utility>

#include "Graphics/Connection.h"

namespace veyrune::graphics {

// One window: what was sent about it, and what was last complete.
struct Toplevels::Head {
  Toplevels* owner = nullptr;
  zwlr_foreign_toplevel_handle_v1* handle = nullptr;
  Toplevel pending = {};
  Toplevel current = {};
  bool listed = false;  // its first done event arrived
};

Toplevels::Toplevels(zwlr_foreign_toplevel_manager_v1* manager, wl_seat* seat,
                     std::function<void()> changed)
    : manager_(manager), seat_(seat), changed_(std::move(changed)) {
  static const zwlr_foreign_toplevel_manager_v1_listener listener = {
      .toplevel =
          [](void* data, zwlr_foreign_toplevel_manager_v1*,
             zwlr_foreign_toplevel_handle_v1* handle) {
            static_cast<Toplevels*>(data)->add(handle);
          },
      .finished =
          [](void* data, zwlr_foreign_toplevel_manager_v1* finished) {
            zwlr_foreign_toplevel_manager_v1_destroy(finished);
            static_cast<Toplevels*>(data)->manager_ = nullptr;
          }};
  zwlr_foreign_toplevel_manager_v1_add_listener(manager_, &listener, this);
}

Toplevels::~Toplevels() {
  for (const auto& head : heads_) {
    zwlr_foreign_toplevel_handle_v1_destroy(head->handle);
  }
  if (manager_) {
    zwlr_foreign_toplevel_manager_v1_stop(manager_);
    zwlr_foreign_toplevel_manager_v1_destroy(manager_);
  }
}

void Toplevels::add(zwlr_foreign_toplevel_handle_v1* handle) {
  auto head = std::make_unique<Head>();
  head->owner = this;
  head->handle = handle;
  head->pending.id = ++lastId_;
  static const zwlr_foreign_toplevel_handle_v1_listener listener = {
      .title =
          [](void* data, zwlr_foreign_toplevel_handle_v1*, const char* title) {
            static_cast<Head*>(data)->pending.title = title;
          },
      .app_id =
          [](void* data, zwlr_foreign_toplevel_handle_v1*, const char* appId) {
            static_cast<Head*>(data)->pending.appId = appId;
          },
      .output_enter = [](void*, zwlr_foreign_toplevel_handle_v1*, wl_output*) {},
      .output_leave = [](void*, zwlr_foreign_toplevel_handle_v1*, wl_output*) {},
      .state =
          [](void* data, zwlr_foreign_toplevel_handle_v1*, wl_array* states) {
            auto* self = static_cast<Head*>(data);
            const auto* values = static_cast<const std::uint32_t*>(states->data);
            const std::size_t count = states->size / sizeof(std::uint32_t);
            self->pending.activated =
                std::find(values, values + count,
                          static_cast<std::uint32_t>(
                              ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_ACTIVATED)) != values + count;
          },
      .done =
          [](void* data, zwlr_foreign_toplevel_handle_v1*) {
            auto* self = static_cast<Head*>(data);
            if (self->listed && self->current == self->pending) {
              return;
            }
            self->current = self->pending;
            self->listed = true;
            self->owner->publish();
          },
      .closed =
          [](void* data, zwlr_foreign_toplevel_handle_v1*) {
            auto* self = static_cast<Head*>(data);
            self->owner->remove(*self);
          },
      .parent =
          [](void* data, zwlr_foreign_toplevel_handle_v1*,
             zwlr_foreign_toplevel_handle_v1* parent) {
            static_cast<Head*>(data)->pending.parent =
                parent ? static_cast<Head*>(zwlr_foreign_toplevel_handle_v1_get_user_data(parent))
                             ->pending.id
                       : 0;
          }};
  zwlr_foreign_toplevel_handle_v1_add_listener(handle, &listener, head.get());
  heads_.push_back(std::move(head));
}

void Toplevels::remove(Head& head) {
  const bool listed = head.listed;
  zwlr_foreign_toplevel_handle_v1_destroy(head.handle);
  std::erase_if(heads_, [&head](const auto& entry) { return entry.get() == &head; });
  if (listed) {
    publish();
  }
}

void Toplevels::publish() {
  list_.clear();
  for (const auto& head : heads_) {
    if (head->listed) {
      list_.push_back(head->current);
    }
  }
  if (changed_) {
    changed_();
  }
}

Toplevels::Head* Toplevels::find(std::uint64_t id) const {
  const auto found = std::find_if(heads_.begin(), heads_.end(),
                                  [id](const auto& head) { return head->pending.id == id; });
  return found == heads_.end() ? nullptr : found->get();
}

void Toplevels::activate(std::uint64_t id) {
  if (const Head* head = find(id)) {
    zwlr_foreign_toplevel_handle_v1_activate(head->handle, seat_);
  }
}

void Toplevels::close(std::uint64_t id) {
  if (const Head* head = find(id)) {
    zwlr_foreign_toplevel_handle_v1_close(head->handle);
  }
}

}  // namespace veyrune::graphics
