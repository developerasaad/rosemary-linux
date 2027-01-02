// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Removable storage, through UDisks2: memory cards and drives that can be
// mounted and unmounted. The system's own partitions are not listed.

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Foundation/Completion.h"
#include "Foundation/MainLoop.h"
#include "Foundation/Signal.h"

namespace veyrune::services {

struct Volume {
  std::string object;  // its UDisks2 object path
  std::string name;
  std::string mountUri;  // empty while not mounted
  std::uint64_t size = 0;
  bool readOnly = false;
  bool card = false;  // a memory card rather than a drive
  bool operator==(const Volume&) const = default;
};

class Volumes {
 public:
  explicit Volumes(foundation::MainLoop& loop);
  Volumes(const Volumes&) = delete;
  Volumes& operator=(const Volumes&) = delete;
  ~Volumes();

  const std::vector<Volume>& list() const;
  Signal& changed();
  // Whether the first answer has come, whether or not the service is there;
  // changed() is emitted as it does.
  bool settled() const;
  // done receives the mounted folder's URI.
  using Mounted = std::function<void(const std::string& uri)>;
  void mount(const std::string& object, Mounted mounted, Completion done);
  void unmount(const std::string& object, Completion done);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::services
