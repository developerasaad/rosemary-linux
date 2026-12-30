// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Foundation/MainLoop.h"
#include "Foundation/Result.h"
#include "Services/Completion.h"
#include "Services/Mapping.h"
#include "Services/Signal.h"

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

struct NetworkState {
  Connectivity connectivity = Connectivity::Disconnected;
  bool wifiPresent = false;  // without a Wi-Fi device the control is left out
  bool wifiEnabled = false;
  bool wifiHardwareEnabled = false;  // false while a hardware switch blocks it
  std::vector<WifiNetwork> networks;
  std::optional<SecretRequest> secretRequest;

  bool operator==(const NetworkState&) const = default;
};

// Wi-Fi and connectivity, through NetworkManager. Also its secret agent, so that
// it can ask for the passwords of the networks that are connected here.
class Network {
 public:
  explicit Network(foundation::MainLoop& loop);
  ~Network();

  // Empty while NetworkManager is unavailable.
  const std::optional<NetworkState>& state() const;
  Signal& changed();

  void setWifiEnabled(bool enabled, Completion done);
  void scan(Completion done);

  // Connects to the network with this SSID, with its saved profile or a new one.
  // done reports whether the connection came up.
  void connect(const std::string& ssid, Completion done);

  // Fails, and leaves the request open, if this cannot be a password for the
  // network. The password is not logged or kept.
  foundation::Result<void> providePassword(std::uint64_t request, std::string_view password);
  void cancelPassword(std::uint64_t request);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::services
