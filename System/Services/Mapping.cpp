// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Mapping.h"

#include <NetworkManager.h>

#include <algorithm>
#include <cmath>
#include <map>

#include "Foundation/Text.h"

namespace veyrune::services {

std::uint32_t brightnessRaw(int percent, std::uint32_t maximum) {
  const auto clamped =
      static_cast<std::uint64_t>(std::clamp(percent, kMinimumBrightnessPercent, 100));
  // Rounded up, so that a coarse backlight cannot fall below the floor.
  const std::uint64_t raw = (clamped * maximum + 99) / 100;
  return static_cast<std::uint32_t>(std::max<std::uint64_t>(raw, 1));
}

int brightnessPercent(std::uint32_t raw, std::uint32_t maximum) {
  if (maximum == 0) {
    return 0;
  }
  const std::uint64_t value = std::min(raw, maximum);
  return static_cast<int>((value * 100 + maximum / 2) / maximum);
}

double volumeLevel(std::uint32_t volume) {
  return std::min(static_cast<double>(volume) / kNormalVolume, 1.0);
}

std::uint32_t volumeValue(double level) {
  // Written so that NaN is silence rather than undefined.
  const double clamped = level > 0.0 ? std::min(level, 1.0) : 0.0;
  return static_cast<std::uint32_t>(std::lround(clamped * kNormalVolume));
}

ChargeState chargeState(std::uint32_t upowerState) {
  switch (upowerState) {
    case 1:  // charging
    case 5:  // pending charge
      return ChargeState::Charging;
    case 2:  // discharging
    case 3:  // empty
    case 6:  // pending discharge
      return ChargeState::Discharging;
    case 4:  // fully charged
      return ChargeState::Full;
    default:
      return ChargeState::Unknown;
  }
}

int batteryPercent(double percentage) {
  return percentage > 0.0 ? static_cast<int>(std::lround(std::min(percentage, 100.0))) : 0;
}

WifiSecurity wifiSecurity(std::uint32_t flags, std::uint32_t wpa, std::uint32_t rsn) {
  const std::uint32_t keys = wpa | rsn;
  const auto has = [keys](NM80211ApSecurityFlags flag) {
    return (keys & static_cast<std::uint32_t>(flag)) != 0;
  };
  // A network in WPA2/WPA3 transition mode takes either kind of password.
  if (has(NM_802_11_AP_SEC_KEY_MGMT_PSK)) {
    return WifiSecurity::Wpa2;
  }
  if (has(NM_802_11_AP_SEC_KEY_MGMT_SAE)) {
    return WifiSecurity::Wpa3;
  }
  if (has(NM_802_11_AP_SEC_KEY_MGMT_802_1X) || has(NM_802_11_AP_SEC_KEY_MGMT_EAP_SUITE_B_192)) {
    return WifiSecurity::Enterprise;
  }
  // Opportunistic encryption asks the user for nothing.
  if (has(NM_802_11_AP_SEC_KEY_MGMT_OWE) || has(NM_802_11_AP_SEC_KEY_MGMT_OWE_TM)) {
    return WifiSecurity::Open;
  }
  return (flags & static_cast<std::uint32_t>(NM_802_11_AP_FLAGS_PRIVACY)) != 0 ? WifiSecurity::Wep
                                                                               : WifiSecurity::Open;
}

bool acceptsPassword(WifiSecurity security, std::string_view password) {
  if (!g_utf8_validate(password.data(), static_cast<gssize>(password.size()), nullptr) ||
      std::ranges::any_of(password, [](char c) { return g_ascii_iscntrl(c); })) {
    return false;
  }
  const auto size = password.size();
  const bool hex = std::ranges::all_of(password, [](char c) { return g_ascii_isxdigit(c); });
  switch (security) {
    case WifiSecurity::Wep:
      return size == 5 || size == 13 || (hex && (size == 10 || size == 26));
    case WifiSecurity::Wpa2:
      return (size >= 8 && size <= 63) || (hex && size == 64);
    case WifiSecurity::Wpa3:
      return size >= 1 && size <= 128;
    case WifiSecurity::Open:
    case WifiSecurity::Enterprise:
      return false;
  }
  return false;
}

std::vector<WifiNetwork> mergeNetworks(const std::vector<AccessPoint>& accessPoints,
                                       const std::set<std::string>& knownSsids) {
  std::map<std::string, WifiNetwork> bySsid;
  for (const AccessPoint& point : accessPoints) {
    // A hidden network broadcasts no name, or zeros.
    if (std::ranges::all_of(point.ssid, [](char c) { return c == '\0'; })) {
      continue;
    }
    auto [entry, added] = bySsid.try_emplace(point.ssid);
    WifiNetwork& network = entry->second;
    if (added || point.strength > network.strength) {
      network.strength = point.strength;
      network.security = point.security;
    }
    network.active = network.active || point.active;
    network.connecting = network.connecting || point.connecting;
  }

  std::vector<WifiNetwork> networks;
  for (auto& [ssid, network] : bySsid) {
    network.ssid = ssid;
    network.name = displayText(ssid, 128);
    network.known = knownSsids.contains(ssid);
    networks.push_back(std::move(network));
  }
  std::ranges::stable_sort(networks, [](const WifiNetwork& a, const WifiNetwork& b) {
    if (a.active != b.active) {
      return a.active;
    }
    return a.strength > b.strength;
  });
  return networks;
}

std::optional<std::chrono::milliseconds> notificationTimeout(std::int32_t requested,
                                                             bool critical) {
  // A negative value leaves it to the server, which keeps the notification until
  // it is dismissed, as QuickSettings lists those that are waiting.
  if (critical || requested <= 0) {
    return std::nullopt;
  }
  // Long enough to be read.
  return std::chrono::milliseconds(std::clamp(requested, 1000, 30000));
}

std::string scopeName(std::string_view applicationId, int pid) {
  if (applicationId.ends_with(".desktop")) {
    applicationId.remove_suffix(8);
  }
  std::string escaped;
  for (const char c : applicationId) {
    std::string next;
    if (g_ascii_isalnum(c) || c == '_' || c == '.' || c == ':') {
      next = c;
    } else {
      // systemd's escaping. "-" separates the parts of the name.
      constexpr std::string_view kHex = "0123456789abcdef";
      const auto byte = static_cast<unsigned char>(c);
      next = {'\\', 'x', kHex[byte / 16U], kHex[byte % 16U]};
    }
    // Unit names are at most 255 characters.
    if (escaped.size() + next.size() > 200) {
      break;
    }
    escaped += next;
  }
  return "app-veyrune-" + escaped + "-" + std::to_string(pid) + ".scope";
}

}  // namespace veyrune::services
