// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Asks the question of an operation that waits for a decision, with the shared
// dialogs. The service owns the question: the dialog goes when the operation no
// longer asks it, wherever it was answered.

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <utility>

#include "Interface/Components/Dialog.h"
#include "Services/Storage/FileOperations.h"

namespace veyrune::interface {

class ConflictWatch {
 public:
  // Asks by itself for the operations that wanted accepts; ask() asks for any.
  ConflictWatch(services::FileOperations& operations, toolkit::Dialogs& dialogs,
                std::function<bool(const services::OperationInfo&)> wanted);
  ConflictWatch(const ConflictWatch&) = delete;
  ConflictWatch& operator=(const ConflictWatch&) = delete;

  void ask(std::uint64_t operation);
  // Called when a dialog is shown, such as to map the surface it is on.
  void setOnAsk(std::function<void()> callback) { asking_ = std::move(callback); }

 private:
  void refresh();
  void show(const services::OperationInfo& operation);

  services::FileOperations& operations_;
  toolkit::Dialogs& dialogs_;
  std::function<bool(const services::OperationInfo&)> wanted_;
  std::function<void()> asking_;
  // The question shown, and those already asked by themselves.
  std::uint64_t shownOperation_ = 0;
  std::uint32_t shownSerial_ = 0;
  std::uint64_t dialog_ = 0;
  std::set<std::pair<std::uint64_t, std::uint32_t>> asked_;
  std::shared_ptr<const bool> alive_ = std::make_shared<const bool>(true);
  services::Subscription subscription_;
};

}  // namespace veyrune::interface
