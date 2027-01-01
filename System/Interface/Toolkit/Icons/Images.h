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
#include <vector>

#include "Interface/Toolkit/Icons/Loader.h"
#include "include/core/SkColor.h"
#include "include/core/SkImage.h"
#include "include/core/SkRefCnt.h"

namespace veyrune::interface {

// The place of one image in a view. Only the image asked for last is set, and
// none after the slot is destroyed. Asking for the same image again does
// nothing, so that views are not redrawn for nothing.
class ImageSlot {
 private:
  friend class Images;
  std::shared_ptr<std::uint64_t> latest_ = std::make_shared<std::uint64_t>(0);
  std::string asked_;  // what the last request was for
};

class Images {
 public:
  using Set = std::function<void(sk_sp<SkImage>)>;

  explicit Images(icons::Loader& loader) : loader_(loader) {}

  // Calls done once no image that was asked for is still being decoded, at once
  // when none is; so that a change of appearance can be shown with all of its
  // images. A later call replaces one that still waits.
  void whenSettled(std::function<void()> done);

  // Pixels for each logical pixel. Images are asked for again after it changes.
  float scale() const { return scale_; }
  void setScale(float scale) { scale_ = scale; }

  // Unless the slot has this image already, set is called at once if it is
  // cached, otherwise once it is decoded, with null if it cannot be.
  void application(ImageSlot& slot, const std::string& iconName, float size, bool dark, Set set);
  // The icon of a file or folder, by its theme names.
  void file(ImageSlot& slot, const std::vector<std::string>& names, float size, bool dark, Set set);
  // An icon of Vetrio by identifier, in its own colours.
  void packaged(ImageSlot& slot, const std::string& id, float size, bool dark, Set set);
  void symbol(ImageSlot& slot, const std::string& id, const std::string& state, float size,
              SkColor color, Set set);

 private:
  template <typename Icon>
  void load(ImageSlot& slot, std::string what, const Icon& icon, Set set);

  // What the loader's callbacks share with this, which they may outlive.
  struct Waiting {
    int pending = 0;
    std::function<void()> settled;
  };

  icons::Loader& loader_;
  std::shared_ptr<Waiting> waiting_ = std::make_shared<Waiting>();
  float scale_ = 1;
};

}  // namespace veyrune::interface
