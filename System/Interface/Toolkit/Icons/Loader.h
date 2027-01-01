// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Images for the owners of views: resolved and decoded on a worker thread, and
// kept in a byte-bounded cache. A Loader belongs to the thread of its main loop.
#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <thread>

#include "Foundation/MainLoop.h"
#include "Interface/Toolkit/Cache.h"
#include "Interface/Toolkit/Icons/Resolver.h"
#include "include/core/SkImage.h"
#include "include/core/SkRefCnt.h"

namespace veyrune::icons {

class Loader {
 public:
  // Gets the image, or null if no file of the icon can be decoded.
  using Done = std::function<void(sk_sp<SkImage>)>;

  // The loop must outlive the loader.
  Loader(foundation::MainLoop& loop, Resolver resolver,
         std::size_t budget = toolkit::ImageCache::kBytes);
  Loader(const Loader&) = delete;
  Loader& operator=(const Loader&) = delete;
  // Waits for the image being decoded. No Done is called afterwards, so a Done
  // may refer to whatever lives as long as the loader.
  ~Loader();

  // The cached image. Otherwise null, and done is called later on the loop.
  sk_sp<SkImage> load(const ApplicationIcon& icon, Done done);
  sk_sp<SkImage> load(const FileIcon& icon, Done done);
  sk_sp<SkImage> load(const PackagedIcon& icon, Done done);
  sk_sp<SkImage> load(const SymbolIcon& icon, Done done);

  // Forgets the cached images, as when applications were installed or removed.
  void clear();
  // Changes with each clear(), after which an image may differ.
  unsigned generation() const;

  const toolkit::ImageCache& cache() const;

 private:
  struct Impl;
  // Shared only with the posted results, which may outlive the loader.
  std::shared_ptr<Impl> impl_;
  std::jthread worker_;
};

}  // namespace veyrune::icons
