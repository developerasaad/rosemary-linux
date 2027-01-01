// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The file operations of the session, as every consumer uses them: the shell,
// Files and any other. The work is done by veyrune-file-operations; this shows
// its operations and asks it for changes.

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Foundation/Completion.h"
#include "Foundation/MainLoop.h"
#include "Foundation/Result.h"
#include "Foundation/Signal.h"
#include "Services/Storage/Operation.h"

namespace veyrune::services {

class FileOperations {
 public:
  // Starts the service if it is not running, unless only following it, as for
  // the login screen, whose account has no files.
  explicit FileOperations(foundation::MainLoop& loop, bool start = true);
  FileOperations(const FileOperations&) = delete;
  FileOperations& operator=(const FileOperations&) = delete;
  ~FileOperations();
  // Starts the service, for a follower that did not at first.
  void activate();

  // Oldest first, as the service last said; empty while it is not running.
  const std::vector<OperationInfo>& list() const;
  const OperationInfo* find(std::uint64_t id) const;
  Signal& changed();

  using Started = std::function<void(const foundation::Result<std::uint64_t>&)>;
  void start(OperationRequest request, Started done = {});
  // The operation and its outcome once it has finished, or its refusal.
  using Finished = std::function<void(const OperationInfo&)>;
  void run(OperationRequest request, Completion refused, Finished finished);

  void act(std::uint64_t id, OperationAction action);
  void actAll(OperationAction action);
  void resolve(std::uint64_t id, std::uint32_t serial, ConflictChoice choice, bool all);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::services
