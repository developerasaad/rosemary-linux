// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The one notification of file transfers: its summary and progress, and on a tap
// each operation with its controls. It is the system's own presentation of the
// transfers, there whether or not Files runs.

#pragma once

#include <cstdint>
#include <map>
#include <string>

#include "Interface/Components/Context.h"
#include "Interface/Components/Panel.h"
#include "Services/Notifications/Notifications.h"

namespace veyrune::toolkit {
class Button;
class SymbolButton;
class Linear;
class ListRow;
class ProgressMeter;
}  // namespace veyrune::toolkit

namespace veyrune::interface {

class OperationRow;

// The kinds of notification that the file-operation service sends.
inline constexpr const char* kTransfersKind = "file-operations";
inline constexpr const char* kTransferResultKind = "file-result";
inline constexpr const char* kConflictKind = "file-conflict";

class TransferCard final : public toolkit::Panel {
 public:
  explicit TransferCard(Context& context);
  // The notification that the card stands for.
  void show(const services::Notification& notification);

 private:
  void refresh();
  void setExpanded(bool expanded);

  Context& context_;
  toolkit::ListRow* header_ = nullptr;
  toolkit::SymbolButton* dismiss_ = nullptr;
  toolkit::ProgressMeter* meter_ = nullptr;
  toolkit::Linear* details_ = nullptr;
  toolkit::Linear* group_ = nullptr;
  toolkit::Button* pauseAll_ = nullptr;
  toolkit::Button* resumeAll_ = nullptr;
  toolkit::Button* cancelAll_ = nullptr;
  toolkit::Linear* rows_ = nullptr;
  std::map<std::uint64_t, OperationRow*> shown_;
  std::uint32_t id_ = 0;
  bool results_ = false;
  bool expanded_ = false;
  services::Subscription subscription_;
};

}  // namespace veyrune::interface
