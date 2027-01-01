// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// One file operation: what it does, how far it is and the controls it allows.
// Shared by the notification of transfers and Files; each presents it in its own
// place.

#pragma once

#include <functional>
#include <string>

#include "Interface/Toolkit/Layout/Layouts.h"
#include "Services/Storage/Operation.h"

namespace veyrune::toolkit {
class Button;
class Label;
class ProgressMeter;
}  // namespace veyrune::toolkit

namespace veyrune::interface {

// Such as "Copying photo.jpg" or "Moving 3 items".
std::string operationTitle(const services::OperationInfo& operation);
// How far it is, or why it stopped.
std::string operationDetail(const services::OperationInfo& operation);

class OperationRow final : public toolkit::Linear {
 public:
  struct Actions {
    std::function<void(services::OperationAction)> act;
    std::function<void()> resolve;  // asks the conflict's question again
  };
  explicit OperationRow(Actions actions);

  // Redraws for the operation as it is now; controls are rebuilt only when what
  // is allowed changes, so that a touch on one is not lost.
  void show(const services::OperationInfo& operation);

 private:
  void rebuildControls(const services::OperationInfo& operation);

  Actions actions_;
  toolkit::Label* title_ = nullptr;
  toolkit::Label* detail_ = nullptr;
  toolkit::ProgressMeter* meter_ = nullptr;
  toolkit::Linear* controls_ = nullptr;
  std::string shownControls_;
};

}  // namespace veyrune::interface
