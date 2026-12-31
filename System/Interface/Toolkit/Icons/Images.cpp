// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Icons/Images.h"

#include <utility>

namespace veyrune::interface {

template <typename Icon>
void Images::load(ImageSlot& slot, std::string what, const Icon& icon, Set set) {
  what += ' ' + std::to_string(icon.size) + ' ' + std::to_string(icon.scale);
  if (what == slot.asked_) {
    return;
  }
  slot.asked_ = std::move(what);
  const std::uint64_t request = ++*slot.latest_;
  const std::weak_ptr<std::uint64_t> latest = slot.latest_;
  // Shared, because the loader keeps its callback only when it must decode.
  const auto apply = std::make_shared<Set>(std::move(set));
  sk_sp<SkImage> cached = loader_.load(icon, [latest, request, apply](sk_sp<SkImage> image) {
    const std::shared_ptr<std::uint64_t> current = latest.lock();
    if (current && *current == request) {
      (*apply)(std::move(image));
    }
  });
  if (cached) {
    (*apply)(std::move(cached));
  }
}

void Images::application(ImageSlot& slot, const std::string& iconName, float size, bool dark,
                         Set set) {
  load(slot, (dark ? "dark " : "light ") + iconName,
       icons::ApplicationIcon{.name = iconName, .size = size, .scale = scale_, .dark = dark},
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
