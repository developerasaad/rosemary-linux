// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Foundation/Completion.h"
#include "Foundation/Role.h"
#include "Foundation/Signal.h"

namespace veyrune::services {

struct BluetoothDevice {
  std::string path;  // identifies the device
  std::string name;
  std::string address;
  std::string kind;  // BlueZ's icon name, such as audio-headset
  bool paired = false;
  bool connected = false;

  bool operator==(const BluetoothDevice&) const = default;
};

// A device that wants the user to confirm pairing. Answer with confirm().
struct PairingRequest {
  std::uint64_t id = 0;
  std::string deviceName;
  std::string passkey;  // empty when there is none to compare

  bool operator==(const PairingRequest&) const = default;
};

struct BluetoothState {
  bool adapter = false;  // without one the control is left out
  bool powered = false;
  // Where the radio was last asked to go, until BlueZ has answered.
  std::optional<bool> requestedPower = {};
  bool discovering = false;
  std::vector<BluetoothDevice> devices = {};  // paired first, then by name
  std::optional<PairingRequest> pairing = {};

  bool operator==(const BluetoothState&) const = default;
};

// The Bluetooth adapter and its devices, through BlueZ, and the pairing agent of
// the session. With several adapters the first one is used.
class Bluetooth {
 public:
  // Only the system's process is the pairing agent.
  explicit Bluetooth(Role role = Role::System);
  ~Bluetooth();

  // Empty while BlueZ is unavailable.
  const std::optional<BluetoothState>& state() const;
  Signal& changed();
  // Whether the first answer has come, whether or not the service is there;
  // changed() is emitted as it does.
  bool settled() const;

  void setPowered(bool powered, Completion done);
  // Looks for devices to pair until it is stopped.
  void setDiscovering(bool discovering, Completion done);
  // Pairs, trusts and connects.
  void pair(const std::string& path, Completion done);
  void connect(const std::string& path, Completion done);
  void disconnect(const std::string& path, Completion done);
  // Forgets the device.
  void remove(const std::string& path, Completion done);
  void confirm(std::uint64_t request, bool accepted);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::services
