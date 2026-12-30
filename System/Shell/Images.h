// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The images that the shell hands to its views, from the Icon_Resolver at the
// scale of the output.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "Icons/Loader.h"
#include "include/core/SkColor.h"
#include "include/core/SkImage.h"
#include "include/core/SkRefCnt.h"

namespace veyrune::shell {

// The place of one image in a view. Only the image asked for last is set, and
// none after the slot is destroyed.
class ImageSlot {
 private:
  friend class Images;
  std::shared_ptr<std::uint64_t> latest_ = std::make_shared<std::uint64_t>(0);
};

class Images {
 public:
  using Set = std::function<void(sk_sp<SkImage>)>;

  explicit Images(icons::Loader& loader) : loader_(loader) {}

  // Pixels for each logical pixel. Images are asked for again after it changes.
  float scale() const { return scale_; }
  void setScale(float scale) { scale_ = scale; }

  // set is called at once if the image is cached, otherwise once it is decoded,
  // with null if it cannot be.
  void application(const ImageSlot& slot, const std::string& iconName, float size, bool dark,
                   Set set);
  void symbol(const ImageSlot& slot, const std::string& id, const std::string& state, float size,
              SkColor color, Set set);

 private:
  template <typename Icon>
  void load(const ImageSlot& slot, const Icon& icon, Set set);

  icons::Loader& loader_;
  float scale_ = 1;
};

}  // namespace veyrune::shell
