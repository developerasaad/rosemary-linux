// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The Wi-Fi networks in range, as QuickSettings, Settings and the setup
// assistant show them: one component over the one network service.
#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "Interface/Components/Context.h"
#include "Interface/Components/GroupedList.h"
#include "Interface/Components/ListRow.h"
#include "Services/Network/Network.h"

namespace veyrune::interface {

class NetworkList final : public toolkit::GroupedList {
 public:
  struct Actions {
    // The connected network was chosen; empty to do nothing then.
    std::function<void(const std::string&)> details = {};
    // An enterprise network without a saved profile was chosen.
    std::function<void(const std::string&)> enterprise = {};
  };

  NetworkList(Context& context, Actions actions);
  // Shows the service's state now, as when it comes back into view.
  void refresh();
  // The signal images are tinted for the appearance.
  void appearanceChanged() override { refresh(); }

 private:
  void choose(const std::string& ssid);

  Context& context_;
  Actions actions_;
  std::vector<std::string> shown_;  // the networks listed, sorted
  std::string joined_;              // the one joined or being joined
  std::map<std::string, toolkit::ListRow*> rows_;
  std::map<std::string, ImageSlot> icons_;
  services::Subscription subscription_;
  bool gaveUp_ = false;
  foundation::Source deadline_;
};

}  // namespace veyrune::interface
