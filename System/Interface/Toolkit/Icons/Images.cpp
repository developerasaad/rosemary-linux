// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Icons/Images.h"

#include <utility>

namespace veyrune::interface {

template <typename Icon>
void Images::load(ImageSlot& slot, std::string what, const Icon& icon, Set set) {
  what += ' ' + std::to_string(icon.size) + ' ' + std::to_string(icon.scale) + ' ' +
          std::to_string(loader_.generation());
  // Held, as set may destroy the slot.
  const std::shared_ptr<ImageSlot::State> state = slot.state_;
  if (what == state->asked) {
    if (state->known) {
      const sk_sp<SkImage> image = state->image;
      set(image);
    } else {
      state->set = std::move(set);
    }
    return;
  }
  state->asked = std::move(what);
  state->known = false;
  state->image.reset();
  state->set = std::move(set);
  const std::uint64_t request = ++state->request;
  const std::weak_ptr<ImageSlot::State> asked = state;

  const auto deliver = [](ImageSlot::State& into, sk_sp<SkImage> image) {
    into.known = true;
    into.image = image;
    if (const Set wanted = std::exchange(into.set, nullptr)) {
      wanted(std::move(image));
    }
  };
  sk_sp<SkImage> cached =
      loader_.load(icon, [asked, request, deliver, waiting = waiting_](sk_sp<SkImage> image) {
        const std::shared_ptr<ImageSlot::State> current = asked.lock();
        if (current && current->request == request) {
          deliver(*current, std::move(image));
        }
        if (--waiting->pending == 0) {
          if (const auto settled = std::exchange(waiting->settled, nullptr)) {
            settled();
          }
        }
      });
  if (cached) {
    deliver(*state, std::move(cached));
  } else {
    ++waiting_->pending;
  }
}

void Images::whenSettled(std::function<void()> done) {
  if (waiting_->pending == 0) {
    waiting_->settled = nullptr;
    done();
  } else {
    waiting_->settled = std::move(done);
  }
}

void Images::application(ImageSlot& slot, const std::string& iconName, float size, bool dark,
                         Set set) {
  load(slot, (dark ? "dark " : "light ") + iconName,
       icons::ApplicationIcon{.name = iconName, .size = size, .scale = scale_, .dark = dark},
       std::move(set));
}

void Images::file(ImageSlot& slot, const std::vector<std::string>& names, float size, bool dark,
                  Set set) {
  std::string what = dark ? "dark file" : "light file";
  for (const std::string& name : names) {
    what += ' ' + name;
  }
  load(slot, std::move(what),
       icons::FileIcon{.names = names, .size = size, .scale = scale_, .dark = dark},
       std::move(set));
}

void Images::packaged(ImageSlot& slot, const std::string& id, float size, bool dark, Set set) {
  load(slot, (dark ? "dark " : "light ") + id,
       icons::PackagedIcon{.id = id, .size = size, .scale = scale_, .dark = dark}, std::move(set));
}

void Images::symbol(ImageSlot& slot, const std::string& id, const std::string& state, float size,
                    SkColor color, Set set) {
  load(slot, id + ' ' + state + ' ' + std::to_string(color),
       icons::SymbolIcon{.id = id, .state = state, .size = size, .scale = scale_, .color = color},
       std::move(set));
}

}  // namespace veyrune::interface
