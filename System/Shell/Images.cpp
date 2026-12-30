// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Shell/Images.h"

#include <utility>

namespace veyrune::shell {

template <typename Icon>
void Images::load(const ImageSlot& slot, const Icon& icon, Set set) {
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

void Images::application(const ImageSlot& slot, const std::string& iconName, float size, bool dark,
                         Set set) {
  load(slot,
       icons::ApplicationIcon{.name = iconName, .size = size, .scale = scale_, .dark = dark},
       std::move(set));
}

void Images::symbol(const ImageSlot& slot, const std::string& id, const std::string& state,
                    float size, SkColor color, Set set) {
  load(slot,
       icons::SymbolIcon{.id = id, .state = state, .size = size, .scale = scale_, .color = color},
       std::move(set));
}

}  // namespace veyrune::shell
