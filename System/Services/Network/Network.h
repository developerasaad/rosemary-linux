// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Foundation/Completion.h"
#include "Foundation/MainLoop.h"
#include "Foundation/Result.h"
#include "Foundation/Role.h"
#include "Foundation/Signal.h"
#include "Services/Mapping.h"

namespace veyrune::services {

enum class Connectivity { Disconnected, Connecting, Limited, Connected };

// NetworkManager needs a password to connect. Answer with providePassword() or
// cancelPassword().
struct SecretRequest {
  std::uint64_t id = 0;
  std::string networkName;
  WifiSecurity security = WifiSecurity::Wpa2;
  bool retry = false;  // the previous password was not accepted

  bool operator==(const SecretRequest&) const = default;
};

enum class Metered { Automatic, Yes, No };

// Which hardware address the connection uses.
enum class MacPrivacy { Default, Permanent, Random, Stable };

struct IpSettings {
  bool automatic = true;  // DHCP
  // Of a static configuration, or the DNS servers that replace DHCP's.
  std::string address = {};
  int prefix = 24;
  std::string gateway = {};
  std::string dns = {};  // comma separated

  bool operator==(const IpSettings&) const = default;
};

// What is saved for a network.
struct ProfileSettings {
  bool autoconnect = true;
  Metered metered = Metered::Automatic;
  MacPrivacy mac = MacPrivacy::Default;
  IpSettings ip = {};

  bool operator==(const ProfileSettings&) const = default;
};

struct NetworkDetails {
  std::string ssid;
  std::string name;
  bool connected = false;
  // Of the access point, while in range.
  std::optional<int> strength;
  std::uint32_t frequency = 0;  // MHz
  std::optional<WifiSecurity> security;
  // Of the connection, while connected.
  std::uint32_t speed = 0;  // Mbit/s
  std::string macAddress;
  std::vector<std::string> addresses;  // with their prefix lengths
  std::string gateway;
  std::vector<std::string> dns;
  std::optional<ProfileSettings> profile;  // empty while nothing is saved
};

struct SavedNetwork {
  std::string ssid;
  std::string name;

  bool operator==(const SavedNetwork&) const = default;
};

enum class EapMethod { Peap, Ttls };

// A network to join that is not necessarily in range or visible.
struct NewNetwork {
  std::string ssid;
  WifiSecurity security = WifiSecurity::Wpa2;
  std::string identity = {};  // of an enterprise network
  std::string password = {};
  EapMethod eap = EapMethod::Peap;
  bool hidden = false;
};

struct NetworkState {
  Connectivity connectivity = Connectivity::Disconnected;
  bool wifiPresent = false;  // without a Wi-Fi device the control is left out
  bool wifiEnabled = false;
  bool wifiHardwareEnabled = false;  // false while a hardware switch blocks it
  // Where Wi-Fi was last asked to go, until NetworkManager has answered.
  std::optional<bool> wifiRequested;
  std::vector<WifiNetwork> networks;
  std::optional<SecretRequest> secretRequest;

  bool operator==(const NetworkState&) const = default;
};

// Wi-Fi and connectivity, through NetworkManager. Also its secret agent, so that
// it can ask for the passwords of the networks that are connected here.
class Network {
 public:
  // Only the system's process answers NetworkManager's requests for passwords.
  explicit Network(foundation::MainLoop& loop, Role role = Role::System);
  ~Network();

  // Empty while NetworkManager is unavailable.
  const std::optional<NetworkState>& state() const;
  Signal& changed();
  // Whether the first answer has come, whether or not the service is there;
  // changed() is emitted as it does.
  bool settled() const;

  void setWifiEnabled(bool enabled, Completion done);
  void scan(Completion done);

  // Connects to the network with this SSID, with its saved profile or a new one.
  // done reports whether the connection came up.
  void connect(const std::string& ssid, Completion done);

  // Saves and joins a network. The password is handed to NetworkManager, which
  // stores it.
  void add(const NewNetwork& network, Completion done);
  void disconnect(Completion done);
  void forget(const std::string& ssid, Completion done);
  std::vector<SavedNetwork> saved() const;
  std::optional<NetworkDetails> details(const std::string& ssid) const;
  // Changes the saved profile of the network, and applies it if it is connected.
  void configure(const std::string& ssid, const ProfileSettings& settings, Completion done);

  // Fails, and leaves the request open, if this cannot be a password for the
  // network. The password is not logged or kept.
  foundation::Result<void> providePassword(std::uint64_t request, std::string_view password);
  void cancelPassword(std::uint64_t request);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::services
