// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The images that the interface hands to its views, from the Icon_Resolver at
// the scale of the output.
//
// A view asks through a slot: one place for one image. The slot's latest request
// decides what the place shows. Every request calls its set, at once when the
// image is known, so that a view made anew for the same icon gets it too; a
// request replaced before its image arrived is never called.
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

// The place of one image in a view. Nothing is set after the slot is destroyed.
class ImageSlot {
 private:
  friend class Images;
  struct State {
    std::string asked;  // what the last request was for
    std::uint64_t request = 0;
    bool known = false;  // image holds the answer, which may be none
    sk_sp<SkImage> image;
    std::function<void(sk_sp<SkImage>)> set;  // of the last request, until known
  };
  std::shared_ptr<State> state_ = std::make_shared<State>();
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

  // set is called at once if the image is known, otherwise once it is decoded,
  // with null if it cannot be.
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
