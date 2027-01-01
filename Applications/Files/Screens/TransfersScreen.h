// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Files' own view of the file operations: each with its progress and controls.
// They are the service's, and go on whether or not this screen or Files is open.

#pragma once

#include <cstdint>
#include <map>

#include "Applications/Files/Screens/Screen.h"
#include "Foundation/Signal.h"

namespace veyrune::interface {
class OperationRow;
}  // namespace veyrune::interface

namespace veyrune::toolkit {
class Label;
class Linear;
}  // namespace veyrune::toolkit

namespace veyrune::files {

class FilesApp;

class TransfersScreen final : public Screen {
 public:
  explicit TransfersScreen(FilesApp& app);
  std::string destination() const override { return "transfers:"; }
  void update() override { refresh(); }

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  void refresh();

  FilesApp& app_;
  toolkit::Linear* column_ = nullptr;
  toolkit::Label* empty_ = nullptr;
  toolkit::Linear* rows_ = nullptr;
  std::map<std::uint64_t, interface::OperationRow*> shown_;
  services::Subscription subscription_;
};

}  // namespace veyrune::files
