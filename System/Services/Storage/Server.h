// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The file-operation service on the session bus: requests for the scheduler,
// its changes announced, and one consolidated notification for the transfers
// under way.

#pragma once

#include <gio/gio.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "Foundation/Gio.h"
#include "Foundation/Handle.h"
#include "Foundation/MainLoop.h"
#include "Services/Storage/Scheduler.h"

namespace veyrune::services {

// What the operation notification shows, as the scheduler's list has it.
struct TransferNotice {
  std::string summary;
  std::string body;
  int percent = -1;  // -1 while not known
  bool canPause = false;
  bool canResume = false;
  bool operator==(const TransferNotice&) const = default;
};
// Nothing when no transfer is under way. It names no files: notifications can
// be seen on the lock screen.
std::optional<TransferNotice> transferNotice(const std::vector<OperationInfo>& operations);

class OperationServer {
 public:
  // Takes the service's name; ready is called once it has it, lost if it
  // cannot.
  OperationServer(foundation::MainLoop& loop, Scheduler& scheduler, std::function<void()> ready,
                  std::function<void()> lost);
  OperationServer(const OperationServer&) = delete;
  OperationServer& operator=(const OperationServer&) = delete;
  ~OperationServer();

  // The scheduler's list changed.
  void changed();

 private:
  struct Bus;
  void announce();
  // Counts a transfer in the batch that is summed up when all are over.
  void follow(std::uint64_t id);
  void showTransfers(const std::vector<OperationInfo>& operations);
  void showConflicts(const std::vector<OperationInfo>& operations);
  void summarize(const std::vector<OperationInfo>& operations);
  void notify(std::uint32_t replaces, const std::string& summary, const std::string& body,
              const std::vector<std::pair<std::string, std::string>>& actions, const char* kind,
              int percent, bool ongoing, std::function<void(std::uint32_t)> sent);
  void closeNotification(std::uint32_t id);
  void invoked(std::uint32_t id, const std::string& action);

  foundation::MainLoop& loop_;
  Scheduler& scheduler_;
  std::function<void()> ready_;
  std::function<void()> lost_;
  std::unique_ptr<Bus> bus_;
  foundation::Source pending_;
  // The transfer notification, as sent.
  std::uint32_t transferId_ = 0;
  bool sending_ = false;
  std::optional<TransferNotice> shown_;
  // Notifications asking about a conflict, by operation and question.
  std::map<std::pair<std::uint64_t, std::uint32_t>, std::uint32_t> conflicts_;
  // The transfers of this batch, for the summary when all are over.
  std::set<std::uint64_t> batch_;
  std::chrono::steady_clock::time_point batchStart_;
  Cancellable cancellable_;  // last: cancels before the rest goes
};

}  // namespace veyrune::services
