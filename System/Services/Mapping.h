// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The rules that turn what the system services report into what is shown, and
// requests into what they are sent. No I/O, so that they can be tested alone.
#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace veyrune::services {

// Display brightness never goes below this, so that the screen stays visible.
inline constexpr int kMinimumBrightnessPercent = 5;

// The backlight value for a percentage, clamped to the floor and to 100. It is
// never zero.
std::uint32_t brightnessRaw(int percent, std::uint32_t maximum);
int brightnessPercent(std::uint32_t raw, std::uint32_t maximum);

// PulseAudio's volume scale, on which 1 is the unamplified volume. Levels are
// kept between 0 and 1.
inline constexpr std::uint32_t kNormalVolume = 0x10000;
double volumeLevel(std::uint32_t volume);
std::uint32_t volumeValue(double level);

enum class ChargeState { Unknown, Charging, Discharging, Full };

// From the State property of a UPower device.
ChargeState chargeState(std::uint32_t upowerState);
int batteryPercent(double percentage);

enum class WifiSecurity { Open, Wep, Wpa2, Wpa3, Enterprise };

// From the Flags, WpaFlags and RsnFlags of a NetworkManager access point.
WifiSecurity wifiSecurity(std::uint32_t flags, std::uint32_t wpa, std::uint32_t rsn);

// Whether a password can be one for a network of this security.
bool acceptsPassword(WifiSecurity security, std::string_view password);

// One access point of one Wi-Fi device.
struct AccessPoint {
  std::string ssid;  // the bytes as broadcast, not necessarily text
  int strength = 0;
  WifiSecurity security = WifiSecurity::Open;
  bool active = false;
  bool connecting = false;
};

struct WifiNetwork {
  std::string ssid;  // identifies the network; not necessarily text
  std::string name;  // the SSID made safe to show
  int strength = 0;
  WifiSecurity security = WifiSecurity::Open;
  bool known = false;  // there is a saved profile for it
  bool active = false;
  bool connecting = false;

  bool operator==(const WifiNetwork&) const = default;
};

// One network per SSID, as strong as its best access point. Hidden networks are
// left out. The connected network comes first, then the stronger ones.
std::vector<WifiNetwork> mergeNetworks(const std::vector<AccessPoint>& accessPoints,
                                       const std::set<std::string>& knownSsids);

// How long a banner stays, from the expire_timeout of a notification. Without a
// value it stays until it is dismissed.
std::optional<std::chrono::milliseconds> notificationTimeout(std::int32_t requested, bool critical);

// The name of the transient systemd scope of a launched application, after the
// XDG convention app-LAUNCHER-ID-RANDOM.scope.
std::string scopeName(std::string_view applicationId, int pid);

}  // namespace veyrune::services
