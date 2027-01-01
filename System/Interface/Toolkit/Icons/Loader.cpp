// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Icons/Loader.h"

#include <glib.h>

#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "Interface/Toolkit/Icons/Raster.h"

namespace veyrune::icons {
namespace {

using Request = std::variant<ApplicationIcon, FileIcon, PackagedIcon, SymbolIcon>;

struct Job {
  std::string key;
  Request request;
};

// Everything that changes the image. The names come last, so that no name can
// make two different requests look alike.
std::string keyOf(const ApplicationIcon& icon) {
  return "a " + std::to_string(pixelsFor(icon.size, icon.scale)) + ' ' +
         std::to_string(static_cast<int>(icon.size <= kCompactSize)) + ' ' +
         std::to_string(static_cast<int>(icon.dark)) + ' ' + icon.name;
}

std::string keyOf(const FileIcon& icon) {
  std::string key = "f " + std::to_string(pixelsFor(icon.size, icon.scale)) + ' ' +
                    std::to_string(static_cast<int>(icon.size <= kCompactSize)) + ' ' +
                    std::to_string(static_cast<int>(icon.dark));
  for (const std::string& name : icon.names) {
    key += '\n' + name;
  }
  return key;
}
std::string keyOf(const PackagedIcon& icon) {
  return "p " + std::to_string(pixelsFor(icon.size, icon.scale)) + ' ' +
         std::to_string(static_cast<int>(icon.size <= kCompactSize)) + ' ' +
         std::to_string(static_cast<int>(icon.dark)) + ' ' + icon.id;
}

std::string keyOf(const SymbolIcon& icon) {
  return "s " + std::to_string(pixelsFor(icon.size, icon.scale)) + ' ' +
         std::to_string(icon.color) + ' ' + icon.id + '\n' + icon.state;
}

// The image of the first file that can be decoded.
sk_sp<SkImage> decodeFirst(const Resolver& resolver, const Request& request) {
  return std::visit(
      [&resolver](const auto& icon) -> sk_sp<SkImage> {
        const int pixels = pixelsFor(icon.size, icon.scale);
        for (const Candidate& candidate : resolver.resolve(icon)) {
          std::optional<SkColor> tint;
          // Only the shell's symbols are recoloured.
          if constexpr (std::is_same_v<std::decay_t<decltype(icon)>, SymbolIcon>) {
            if (candidate.origin != Origin::Generic) {
              tint = icon.color;
            }
          }
          foundation::Result<sk_sp<SkImage>> image = decodeIcon(candidate.path, pixels, tint);
          if (image && image.value()) {
            return std::move(image).value();
          }
          if (!image) {
            g_warning("%s", image.error().describe().c_str());
          }
        }
        return nullptr;
      },
      request);
}

}  // namespace

struct Loader::Impl {
  struct Pending {
    unsigned generation = 0;
    std::vector<Done> waiting;
  };

  Impl(foundation::MainLoop& owner, Resolver files, std::size_t budget)
      : loop(owner), resolver(std::move(files)), cache(budget) {}

  foundation::MainLoop& loop;
  const Resolver resolver;

  // Used on the loop's thread only.
  toolkit::ImageCache cache;
  std::map<std::string, Pending> pending;  // by key
  unsigned generation = 0;                 // of the cache
  bool closed = false;

  // Shared with the worker.
  std::mutex mutex;
  std::condition_variable_any ready;
  std::deque<Job> jobs;

  sk_sp<SkImage> load(std::string key, Request request, Done done) {
    if (sk_sp<SkImage> image = cache.find(key)) {
      return image;
    }
    const auto [entry, added] = pending.try_emplace(key);
    entry->second.waiting.push_back(std::move(done));
    if (added) {
      entry->second.generation = generation;
      {
        const std::lock_guard lock(mutex);
        jobs.push_back({std::move(key), std::move(request)});
      }
      ready.notify_one();
    }
    return nullptr;
  }

  void finish(const std::string& key, const sk_sp<SkImage>& image) {
    const auto entry = pending.extract(key);
    if (!entry) {
      return;
    }
    // An image resolved before the cache was cleared may be out of date.
    if (entry.mapped().generation == generation) {
      cache.insert(key, image);
    }
    for (const Done& done : entry.mapped().waiting) {
      if (closed) {  // a callback destroyed the loader
        return;
      }
      if (done) {
        done(image);
      }
    }
  }
};

Loader::Loader(foundation::MainLoop& loop, Resolver resolver, std::size_t budget)
    : impl_(std::make_shared<Impl>(loop, std::move(resolver), budget)) {
  worker_ = std::jthread(
      [impl = impl_.get(), owner = std::weak_ptr<Impl>(impl_)](const std::stop_token& stop) {
        while (true) {
          std::optional<Job> job;
          {
            std::unique_lock lock(impl->mutex);
            impl->ready.wait(lock, stop, [impl] { return !impl->jobs.empty(); });
            if (stop.stop_requested()) {
              return;
            }
            job = std::move(impl->jobs.front());
            impl->jobs.pop_front();
          }
          sk_sp<SkImage> image = decodeFirst(impl->resolver, job->request);
          impl->loop.post([owner, key = std::move(job->key), image = std::move(image)] {
            if (const std::shared_ptr<Impl> loader = owner.lock()) {
              loader->finish(key, image);
            }
          });
        }
      });
}

// The worker, declared last, is stopped and joined before the rest goes.
Loader::~Loader() { impl_->closed = true; }

sk_sp<SkImage> Loader::load(const ApplicationIcon& icon, Done done) {
  return impl_->load(keyOf(icon), icon, std::move(done));
}

sk_sp<SkImage> Loader::load(const FileIcon& icon, Done done) {
  return impl_->load(keyOf(icon), icon, std::move(done));
}
sk_sp<SkImage> Loader::load(const PackagedIcon& icon, Done done) {
  return impl_->load(keyOf(icon), icon, std::move(done));
}

sk_sp<SkImage> Loader::load(const SymbolIcon& icon, Done done) {
  return impl_->load(keyOf(icon), icon, std::move(done));
}

void Loader::clear() {
  impl_->cache.clear();
  ++impl_->generation;
}

unsigned Loader::generation() const { return impl_->generation; }
const toolkit::ImageCache& Loader::cache() const { return impl_->cache; }

}  // namespace veyrune::icons
