// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/Network/NetworkList.h"

#include <algorithm>
#include <memory>
#include <utility>

#include "Interface/Components/Indicators.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/ListRow.h"
#include "Interface/Components/Skeleton.h"
#include "Interface/Toolkit/Typography/Text.h"

namespace veyrune::interface {
namespace {

std::string describe(const services::WifiNetwork& network, services::Connectivity connectivity) {
  if (network.active) {
    return connectivity == services::Connectivity::Limited ? "Connected, no internet" : "Connected";
  }
  if (network.connecting) {
    return "Connecting\u2026";
  }
  std::string security;
  switch (network.security) {
    case services::WifiSecurity::Open:
      security = "Open";
      break;
    case services::WifiSecurity::Wep:
      security = "WEP";
      break;
    case services::WifiSecurity::Wpa2:
      security = "WPA2";
      break;
    case services::WifiSecurity::Wpa3:
      security = "WPA3";
      break;
    case services::WifiSecurity::Enterprise:
      security = "Enterprise";
      break;
  }
  return network.known ? "Saved \u00b7 " + security : security;
}

}  // namespace

NetworkList::NetworkList(Context& context, Actions actions)
    : toolkit::GroupedList(false), context_(context), actions_(std::move(actions)) {
  subscription_ = context_.network.changed().connect([this] { refresh(); });
  refresh();
}

void NetworkList::refresh() {
  const auto& state = context_.network.state();
  std::vector<std::string> ssids;
  if (state && state->wifiEnabled) {
    for (const services::WifiNetwork& network : state->networks) {
      ssids.push_back(network.ssid);
    }
  }
  if (ssids.empty()) {
    clearChildren();
    rows_.clear();
    icons_.clear();
    shown_.clear();
    if (!state && !gaveUp_) {
      emplace<toolkit::Skeleton>(4);
      if (!deadline_) {
        deadline_ = context_.loop.after(std::chrono::seconds(5), [this] {
          gaveUp_ = true;
          refresh();
        });
      }
      return;
    }
    toolkit::Label& empty = emplace<toolkit::Label>(
        !state                ? "Networking is not available"
        : !state->wifiPresent ? "No Wi-Fi hardware found"
        : !state->wifiEnabled
            ? (state->wifiRequested.value_or(false) ? "Turning on Wi-Fi\u2026"
                                                    : "Turn on Wi-Fi to see networks")
            : "Searching for networks\u2026",
        toolkit::TextRole::Label, toolkit::ColorRole::TextSecondary);
    empty.setAlignment(toolkit::TextAlignment::Center);
    empty.setPreferredSize({0, 72});
    return;
  }
  // Rows stay where they are while the same networks are in range and the same
  // one is joined, so that the list does not reorder under a finger as signal
  // strengths change.
  std::string joined;
  for (const services::WifiNetwork& network : state->networks) {
    if (network.active || network.connecting) {
      joined = network.ssid;
    }
  }
  std::vector<std::string> members = ssids;
  std::sort(members.begin(), members.end());
  if (members != shown_ || joined != joined_) {
    clearChildren();
    rows_.clear();
    icons_.clear();
    shown_ = std::move(members);
    joined_ = std::move(joined);
    for (const std::string& ssid : ssids) {
      toolkit::ListRow& row = emplace<toolkit::ListRow>(std::string());
      row.setOnClick([this, ssid] { choose(ssid); });
      rows_[ssid] = &row;
    }
  }
  for (const services::WifiNetwork& network : state->networks) {
    toolkit::ListRow* row = rows_[network.ssid];
    if (!row) {
      continue;
    }
    row->setTitle(network.name);
    row->setSubtitle(describe(network, state->connectivity));
    row->setSelected(network.active);
    row->setTrailing(network.active && actions_.details ? toolkit::Trailing::Chevron
                                                        : toolkit::Trailing::None);
    context_.images.symbol(icons_[network.ssid], "status/wifi", signalState(network.strength), 24,
                           appearance().color(network.active ? toolkit::ColorRole::Accent
                                                             : toolkit::ColorRole::TextPrimary),
                           [this, ssid = network.ssid](sk_sp<SkImage> image) {
                             if (const auto found = rows_.find(ssid);
                                 found != rows_.end() && found->second) {
                               found->second->setIcon(std::move(image));
                             }
                           });
  }
}

void NetworkList::choose(const std::string& ssid) {
  const auto& state = context_.network.state();
  if (!state) {
    return;
  }
  const auto found = std::find_if(state->networks.begin(), state->networks.end(),
                                  [&ssid](const auto& each) { return each.ssid == ssid; });
  if (found == state->networks.end()) {
    return;
  }
  if (found->active) {
    if (actions_.details) {
      // Copied, as it may destroy this list.
      const auto details = actions_.details;
      details(ssid);
    }
    return;
  }
  if (!found->known && found->security == services::WifiSecurity::Enterprise) {
    if (actions_.enterprise) {
      const auto enterprise = actions_.enterprise;
      enterprise(ssid);
    } else {
      context_.message("Set up " + found->name + " in Settings");
    }
    return;
  }
  // NetworkManager asks for a password through the secret agent; the root shows
  // that request wherever the connection was started.
  context_.network.connect(ssid, context_.report("Could not connect to " + found->name));
}

}  // namespace veyrune::interface
