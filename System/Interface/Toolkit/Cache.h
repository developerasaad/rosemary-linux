// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Caches bounded in bytes. They belong to one thread.
#pragma once

#include <cstddef>
#include <iterator>
#include <list>
#include <string>
#include <unordered_map>
#include <utility>

#include "include/core/SkImage.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkRefCnt.h"

namespace veyrune::toolkit {

// Keeps the most recently used values whose sizes add up to at most the budget.
template <typename Key, typename Value>
class ByteCache {
 public:
  explicit ByteCache(std::size_t budget) : budget_(budget) {}

  // The value, now the most recently used one; null if it is not cached. The
  // pointer holds until the cache next changes.
  const Value* find(const Key& key) {
    const auto found = index_.find(key);
    if (found == index_.end()) {
      return nullptr;
    }
    entries_.splice(entries_.begin(), entries_, found->second);
    return &found->second->value;
  }

  // Replaces the value of key and evicts the least recently used values until the
  // budget holds. A value larger than the budget is not kept.
  void insert(const Key& key, Value value, std::size_t bytes) {
    erase(key);
    if (bytes > budget_) {
      return;
    }
    entries_.push_front({key, std::move(value), bytes});
    index_.emplace(key, entries_.begin());
    bytes_ += bytes;
    while (bytes_ > budget_) {
      erase(Key(std::prev(entries_.end())->key));
    }
  }

  void erase(const Key& key) {
    const auto found = index_.find(key);
    if (found != index_.end()) {
      bytes_ -= found->second->bytes;
      entries_.erase(found->second);
      index_.erase(found);
    }
  }

  void clear() {
    entries_.clear();
    index_.clear();
    bytes_ = 0;
  }

  std::size_t bytes() const { return bytes_; }
  std::size_t budget() const { return budget_; }
  std::size_t size() const { return entries_.size(); }

 private:
  struct Entry {
    Key key;
    Value value;
    std::size_t bytes;
  };

  std::size_t budget_;
  std::size_t bytes_ = 0;
  std::list<Entry> entries_;  // most recently used first
  std::unordered_map<Key, typename std::list<Entry>::iterator> index_;
};

// Decoded images by name, for the owners that hand them to views.
class ImageCache {
 public:
  static constexpr std::size_t kBytes = 32 * 1024 * 1024;

  explicit ImageCache(std::size_t budget = kBytes) : images_(budget) {}

  sk_sp<SkImage> find(const std::string& name) {
    const sk_sp<SkImage>* image = images_.find(name);
    return image ? *image : nullptr;
  }

  void insert(const std::string& name, sk_sp<SkImage> image) {
    if (image) {
      const std::size_t bytes = image->imageInfo().computeMinByteSize();
      images_.insert(name, std::move(image), bytes);
    }
  }

  void clear() { images_.clear(); }
  std::size_t bytes() const { return images_.bytes(); }
  std::size_t size() const { return images_.size(); }

 private:
  ByteCache<std::string, sk_sp<SkImage>> images_;
};

}  // namespace veyrune::toolkit
