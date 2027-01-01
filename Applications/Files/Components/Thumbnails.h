// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Small previews of image files, decoded one at a time on a worker thread and
// kept in memory, the most recently shown, up to a bounded number. Nothing is
// written to disk.

#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <string>
#include <utility>

#include "Foundation/Gio.h"
#include "include/core/SkImage.h"
#include "include/core/SkRefCnt.h"

namespace veyrune::files {

class Thumbnails {
 public:
  static constexpr int kPixels = 128;
  static constexpr std::size_t kKept = 128;
  static constexpr std::size_t kLargestFile = std::size_t{32} << 20;
  static constexpr int kLargestSide = 12000;

  // ready is called after previews that were asked for arrive, until another
  // owner takes its place or this one is forgotten.
  void setOnReady(const void* owner, std::function<void()> ready) {
    owner_ = owner;
    ready_ = std::move(ready);
  }
  void forget(const void* owner) {
    if (owner_ == owner) {
      owner_ = nullptr;
      ready_ = {};
    }
  }
  // Whether a file of this content type has a preview.
  static bool supports(const std::string& mime);
  // The preview, or null while it is being made or when there is none.
  sk_sp<SkImage> get(const std::string& uri, std::int64_t modified);

 private:
  using Key = std::pair<std::string, std::int64_t>;
  void next();

  std::function<void()> ready_;
  const void* owner_ = nullptr;
  std::map<Key, sk_sp<SkImage>> images_;  // null: no preview
  std::list<Key> recent_;                 // the front shown last
  std::deque<Key> wanted_;
  bool decoding_ = false;
  services::Cancellable cancellable_;  // last: cancels before the rest goes
};

}  // namespace veyrune::files
