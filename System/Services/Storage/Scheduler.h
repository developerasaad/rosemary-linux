// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The operations of one user, run in the order they were asked for, several at
// once where they do not touch the same files. A few run on worker threads at a
// time; ones that are paused or wait for an answer hold no worker. Everything
// here is on the loop's thread.

#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "Foundation/MainLoop.h"
#include "Foundation/Result.h"
#include "Services/Storage/Operation.h"
#include "Services/Storage/Progress.h"
#include "Services/Storage/Transfer.h"

namespace veyrune::services {

class Scheduler {
 public:
  // At most this many transfers at once, and this many of them writing to one
  // storage; short operations have workers of their own.
  static constexpr std::size_t kTransferWorkers = 3;
  static constexpr std::size_t kPerStorage = 2;
  static constexpr std::size_t kQuickWorkers = 2;
  static constexpr std::size_t kMostOperations = 256;

  // changed is called after any change of list(), and now and then while work
  // runs. Records are kept in journals.
  Scheduler(foundation::MainLoop& loop, std::string journals, std::function<void()> changed);
  Scheduler(const Scheduler&) = delete;
  Scheduler& operator=(const Scheduler&) = delete;
  // Pauses what runs, waits for it to stop and keeps the records.
  ~Scheduler();

  // Takes up what an earlier run left: interrupted operations wait paused, and
  // staging of cancelled ones is removed.
  void recover();
  // Tries again to remove staging that was out of reach.
  void retryCleanups();

  foundation::Result<std::uint64_t> start(OperationRequest request);
  void act(std::uint64_t id, OperationAction action);
  void actAll(OperationAction action);
  // Refused unless the operation still asks the question of this serial.
  void resolve(std::uint64_t id, std::uint32_t serial, ConflictChoice choice, bool all);
  std::vector<OperationInfo> list() const;

 private:
  struct Operation {
    std::unique_ptr<Transfer> transfer;
    OperationInfo info;  // except what comes from the worker while it runs
    PathUse use;
    std::uint64_t storage = 0;  // the device written to
    std::unique_ptr<TransferControl> control = std::make_unique<TransferControl>();
    std::unique_ptr<TransferProgress> progress = std::make_unique<TransferProgress>();
    bool running = false;
    bool cleanupDue = false;
    std::uint64_t sampledBytes = 0;
    std::chrono::steady_clock::time_point sampledAt;
    double speed = 0;
    std::jthread worker;  // last, so that it is joined before the rest goes
  };

  void add(std::unique_ptr<Transfer> transfer, OperationState state, const std::string& error);
  void setState(Operation& operation, OperationState state);
  void schedule();
  void launch(std::uint64_t id, Operation& operation);
  void finished(std::uint64_t id, Transfer::Stop stop);
  void cancel(Operation& operation);
  void finishRecord(Operation& operation);
  void prune();
  void tick();
  // The operation as consumers see it now.
  static OperationInfo view(const Operation& operation);
  void notify();

  foundation::MainLoop& loop_;
  std::string journals_;
  std::function<void()> changed_;
  std::map<std::uint64_t, std::unique_ptr<Operation>> operations_;  // oldest first
  std::uint64_t nextId_;
  foundation::Source timer_;
  std::shared_ptr<const bool> alive_ = std::make_shared<const bool>(true);
};

}  // namespace veyrune::services
