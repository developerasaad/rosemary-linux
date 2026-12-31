// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Network & internet: Wi-Fi, saved networks, a network's details and IP
// settings, and joining a network by name.
#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <utility>

#include "Applications/Settings/Settings.h"
#include "Interface/Components/Button.h"
#include "Interface/Components/ListRow.h"
#include "Interface/Components/Network/NetworkList.h"
#include "Interface/Components/TextField.h"

namespace veyrune::interface {
namespace {

using services::IpSettings;
using services::MacPrivacy;
using services::Metered;
using services::ProfileSettings;
using services::WifiSecurity;

constexpr std::array<const char*, 5> kSecurityNames = {"None (open)", "WEP", "WPA2 Personal",
                                                       "WPA3 Personal", "Enterprise (802.1X)"};
constexpr std::array<const char*, 3> kMeteredNames = {"Detect automatically", "Metered",
                                                      "Not metered"};
constexpr std::array<const char*, 4> kMacNames = {
    "System default", "Device address", "New random address each time", "Stable private address"};

Settings::Factory detailScreen(std::string ssid);
Settings::Factory ipScreen(std::string ssid);
Settings::Factory savedScreen();
Settings::Factory addScreen(std::string ssid, WifiSecurity security);

class WifiScreen final : public SettingsScreen {
 public:
  explicit WifiScreen(Settings& settings) : SettingsScreen(settings, "Network & internet") {
    watch(context_.network.changed());
    context_.network.scan({});
  }

  void populate() override {
    const auto& state = context_.network.state();
    switch_ = &toggle("Wi-Fi", state && state->wifiEnabled, [this](bool) {
      const auto& current = context_.network.state();
      context_.network.setWifiEnabled(!(current && current->wifiEnabled), context_.report("Wi-Fi"));
    });
    rows().emplace<NetworkList>(
        context_,
        NetworkList::Actions{
            .details = [this](const std::string& ssid) { settings_.push(detailScreen(ssid)); },
            .enterprise =
                [this](const std::string& ssid) {
                  settings_.push(addScreen(ssid, WifiSecurity::Enterprise));
                }});
    auto& add = row("Add network", "Join a hidden or new network");
    add.setOnClick([this] { settings_.push(addScreen({}, WifiSecurity::Wpa2)); });
    add.setTrailing(toolkit::Trailing::Chevron);
    link("Saved networks", {}, [this] { settings_.push(savedScreen()); });
    auto& scan = row("Search again");
    scan.setOnClick([this] { context_.network.scan(context_.report("Search failed")); });
  }

  // Only the switch: the list follows the service itself.
  void update() override {
    const auto& state = context_.network.state();
    const bool on = state && state->wifiEnabled;
    switch_->setTrailing(on ? toolkit::Trailing::SwitchOn : toolkit::Trailing::SwitchOff);
  }

 private:
  toolkit::ListRow* switch_ = nullptr;
};

class SavedScreen final : public SettingsScreen {
 public:
  explicit SavedScreen(Settings& settings) : SettingsScreen(settings, "Saved networks") {
    watch(context_.network.changed());
  }

  void populate() override {
    const std::vector<services::SavedNetwork> saved = context_.network.saved();
    if (saved.empty()) {
      note("No networks are saved");
      return;
    }
    for (const services::SavedNetwork& network : saved) {
      link(network.name, {}, [this, ssid = network.ssid] { settings_.push(detailScreen(ssid)); });
    }
  }
};

class DetailScreen final : public SettingsScreen {
 public:
  DetailScreen(Settings& settings, std::string ssid)
      : SettingsScreen(settings, "Network details"), ssid_(std::move(ssid)) {
    watch(context_.network.changed());
  }

  void populate() override {
    const auto details = context_.network.details(ssid_);
    if (!details) {
      note("Networking is not available");
      return;
    }
    section(details->name);
    row("Status", details->connected ? "Connected" : "Not connected");
    if (details->connected) {
      auto& leave = row("Disconnect");
      leave.setOnClick([this] { context_.network.disconnect(context_.report("Disconnect")); });
    } else if (details->strength) {
      auto& join = row("Connect");
      join.setOnClick(
          [this] { context_.network.connect(ssid_, context_.report("Could not connect")); });
    }
    if (details->profile) {
      auto& forget = row("Forget network");
      forget.setOnClick([this, name = details->name] {
        context_.dialogs.show({.title = "Forget " + name + "?",
                               .message = "The saved password and settings are removed.",
                               .accept = "Forget",
                               .accepted = [this](const auto&) {
                                 context_.network.forget(ssid_, context_.report("Forget"));
                                 settings_.pop();
                               }});
      });
    }
    section("Details");
    if (details->strength) {
      row("Signal strength", std::to_string(*details->strength) + "%");
    }
    if (details->security) {
      static constexpr std::array<const char*, 5> kShort = {"Open", "WEP", "WPA2", "WPA3",
                                                            "Enterprise"};
      row("Security", kShort.at(static_cast<std::size_t>(*details->security)));
    }
    if (details->frequency != 0) {
      row("Frequency", details->frequency < 3000   ? "2.4 GHz"
                       : details->frequency < 5925 ? "5 GHz"
                                                   : "6 GHz");
    }
    if (details->speed != 0) {
      row("Link speed", std::to_string(details->speed) + " Mbit/s");
    }
    if (!details->macAddress.empty()) {
      row("MAC address", details->macAddress);
    }
    for (const std::string& address : details->addresses) {
      row("IP address", address);
    }
    if (!details->gateway.empty()) {
      row("Gateway", details->gateway);
    }
    for (const std::string& server : details->dns) {
      row("DNS server", server);
    }
    if (details->profile) {
      advanced(*details->profile);
    }
  }

 private:
  void apply(const ProfileSettings& settings) {
    context_.network.configure(ssid_, settings, context_.report("Could not save"));
  }

  void advanced(const ProfileSettings& profile) {
    section("Advanced");
    toggle("Connect automatically", profile.autoconnect, [this, profile](bool on) {
      ProfileSettings next = profile;
      next.autoconnect = on;
      apply(next);
    });
    const auto metered = static_cast<std::size_t>(profile.metered);
    link("Metered connection", kMeteredNames.at(metered), [this, profile, metered] {
      choose("Metered connection", {kMeteredNames.begin(), kMeteredNames.end()}, metered,
             [this, profile](std::size_t chosen) {
               ProfileSettings next = profile;
               next.metered = static_cast<Metered>(chosen);
               apply(next);
             });
    });
    const auto mac = static_cast<std::size_t>(profile.mac);
    link("Privacy (MAC address)", kMacNames.at(mac), [this, profile, mac] {
      choose("MAC address", {kMacNames.begin(), kMacNames.end()}, mac,
             [this, profile](std::size_t chosen) {
               ProfileSettings next = profile;
               next.mac = static_cast<MacPrivacy>(chosen);
               apply(next);
             });
    });
    link("IP settings", profile.ip.automatic ? "Automatic (DHCP)" : "Static",
         [this] { settings_.push(ipScreen(ssid_)); });
  }

  std::string ssid_;
};

// Not rebuilt as the network changes, so that typing is not lost.
class IpScreen final : public SettingsScreen {
 public:
  IpScreen(Settings& settings, std::string ssid)
      : SettingsScreen(settings, "IP settings"), ssid_(std::move(ssid)) {
    if (const auto details = context_.network.details(ssid_); details && details->profile) {
      profile_ = *details->profile;
    }
  }

  void populate() override {
    IpSettings& ip = profile_.ip;
    toggle("Automatic address (DHCP)", ip.automatic, [this](bool on) {
      profile_.ip.automatic = on;
      repopulate();
    });
    if (!ip.automatic) {
      field("Address, such as 192.168.1.20", ip.address);
      auto& prefix = rows().emplace<toolkit::TextField>("Prefix length, such as 24");
      prefix.setText(std::to_string(ip.prefix));
      prefix.setOnChange([this](const std::string& text) {
        const bool digits = !text.empty() && text.size() <= 2 &&
                            text.find_first_not_of("0123456789") == std::string::npos;
        profile_.ip.prefix = digits ? std::stoi(text) : 0;
      });
      field("Gateway", ip.gateway);
    }
    field("DNS servers, separated by commas", ip.dns);
    note("Leave DNS empty to use the servers of the network.");
    auto& save = rows().emplace<toolkit::Button>("Save", toolkit::ButtonStyle::Filled);
    save.setOnClick([this] {
      context_.network.configure(ssid_, profile_, context_.report("Could not save"));
      settings_.pop();
    });
  }

 private:
  void field(const char* placeholder, std::string& value) {
    auto& added = rows().emplace<toolkit::TextField>(placeholder);
    added.setText(value);
    added.setOnChange([&value](const std::string& text) { value = text; });
  }

  std::string ssid_;
  ProfileSettings profile_;
};

class AddScreen final : public SettingsScreen {
 public:
  AddScreen(Settings& settings, std::string ssid, WifiSecurity security)
      : SettingsScreen(settings, "Add network") {
    network_.ssid = std::move(ssid);
    network_.security = security;
    network_.hidden = network_.ssid.empty();
  }

  void populate() override {
    auto& name = rows().emplace<toolkit::TextField>("Network name (SSID)");
    name.setText(network_.ssid);
    name.setOnChange([this](const std::string& text) { network_.ssid = text; });
    const auto security = static_cast<std::size_t>(network_.security);
    link("Security", kSecurityNames.at(security), [this, security] {
      choose("Security", {kSecurityNames.begin(), kSecurityNames.end()}, security,
             [this](std::size_t chosen) {
               network_.security = static_cast<WifiSecurity>(chosen);
               repopulate();
             });
    });
    if (network_.security == WifiSecurity::Enterprise) {
      const bool ttls = network_.eap == services::EapMethod::Ttls;
      link("EAP method", ttls ? "TTLS / MSCHAPv2" : "PEAP / MSCHAPv2", [this, ttls] {
        choose("EAP method", {"PEAP / MSCHAPv2", "TTLS / MSCHAPv2"}, ttls ? 1 : 0,
               [this](std::size_t chosen) {
                 network_.eap = chosen == 1 ? services::EapMethod::Ttls : services::EapMethod::Peap;
                 repopulate();
               });
      });
      auto& identity = rows().emplace<toolkit::TextField>("Identity");
      identity.setText(network_.identity);
      identity.setOnChange([this](const std::string& text) { network_.identity = text; });
    }
    toolkit::TextField* password = nullptr;
    if (network_.security != WifiSecurity::Open) {
      password = &rows().emplace<toolkit::TextField>("Password", toolkit::TextFieldKind::Password);
    }
    toggle("Hidden network", network_.hidden, [this](bool on) {
      network_.hidden = on;
      repopulate();
    });
    auto& save = rows().emplace<toolkit::Button>("Connect", toolkit::ButtonStyle::Filled);
    save.setOnClick([this, password] {
      services::NewNetwork network = network_;
      network.password = password ? password->text() : std::string();
      context_.network.add(network, context_.report("Could not connect"));
      settings_.pop();
    });
  }

 private:
  services::NewNetwork network_;
};

Settings::Factory detailScreen(std::string ssid) {
  return [ssid = std::move(ssid)](Settings& settings) {
    return std::make_unique<DetailScreen>(settings, ssid);
  };
}

Settings::Factory ipScreen(std::string ssid) {
  return [ssid = std::move(ssid)](Settings& settings) {
    return std::make_unique<IpScreen>(settings, ssid);
  };
}

Settings::Factory savedScreen() {
  return [](Settings& settings) { return std::make_unique<SavedScreen>(settings); };
}

Settings::Factory addScreen(std::string ssid, WifiSecurity security) {
  return [ssid = std::move(ssid), security](Settings& settings) {
    return std::make_unique<AddScreen>(settings, ssid, security);
  };
}

}  // namespace

Settings::Factory wifiScreen() {
  return [](Settings& settings) { return std::make_unique<WifiScreen>(settings); };
}

}  // namespace veyrune::interface
