// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Configuration/SystemInfo.h"

#include <sys/statvfs.h>
#include <sys/utsname.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "Foundation/Text.h"

namespace veyrune::services {
namespace {

std::string line(const std::filesystem::path& file) {
  std::ifstream input(file);
  std::string text;
  std::getline(input, text);
  // Device tree strings end in a null byte.
  text.erase(std::find(text.begin(), text.end(), '\0'), text.end());
  return displayText(text, 200);
}

std::string keyed(const std::filesystem::path& file, const std::string& key, char separator) {
  std::ifstream input(file);
  std::string each;
  while (std::getline(input, each)) {
    if (each.rfind(key, 0) == 0) {
      const std::size_t at = each.find(separator);
      if (at == std::string::npos) {
        continue;
      }
      std::string value = each.substr(at + 1);
      value.erase(0, value.find_first_not_of(" \t\""));
      value.erase(value.find_last_not_of(" \t\"") + 1);
      return displayText(value, 200);
    }
  }
  return {};
}

std::string gibibytes(double bytes) {
  char text[32];
  std::snprintf(text, sizeof(text), "%.1f GB", bytes / (1024.0 * 1024.0 * 1024.0));
  return text;
}

std::optional<double> number(const std::filesystem::path& file, double unit) {
  std::ifstream input(file);
  double value = 0;
  if (!(input >> value)) {
    return std::nullopt;
  }
  return value / unit;
}

}  // namespace

std::vector<Fact> aboutSystem() {
  std::vector<Fact> facts;
  const auto add = [&facts](const char* name, std::string value) {
    if (!value.empty()) {
      facts.push_back({name, std::move(value)});
    }
  };
  add("Device name", line("/etc/hostname"));
  add("Model", line("/proc/device-tree/model"));
  add("Operating system", keyed("/etc/os-release", "PRETTY_NAME=", '='));
  add("Debian version", line("/etc/debian_version"));
  utsname system{};
  if (uname(&system) == 0) {
    add("Kernel", system.release);
    add("Architecture", system.machine);
  }
  if (const std::string memory = keyed("/proc/meminfo", "MemTotal", ':'); !memory.empty()) {
    add("Memory", gibibytes(std::stod(memory) * 1024));
  }
  struct statvfs root{};
  if (statvfs("/", &root) == 0) {
    const auto block = static_cast<double>(root.f_frsize);
    add("Storage", gibibytes(static_cast<double>(root.f_bavail) * block) + " free of " +
                       gibibytes(static_cast<double>(root.f_blocks) * block));
  }
  if (const auto seconds = number("/proc/uptime", 1)) {
    const long total = std::lround(*seconds);
    add("Uptime", std::to_string(total / 3600) + " h " + std::to_string(total / 60 % 60) + " min");
  }
  return facts;
}

std::optional<BatteryDetails> batteryDetails() {
  std::error_code error;
  for (const auto& entry : std::filesystem::directory_iterator("/sys/class/power_supply", error)) {
    const std::filesystem::path& supply = entry.path();
    if (line(supply / "type") != "Battery" || line(supply / "scope") == "Device") {
      continue;
    }
    return BatteryDetails{.status = line(supply / "status"),
                          .health = line(supply / "health"),
                          .technology = line(supply / "technology"),
                          .temperature = number(supply / "temp", 10),
                          .voltage = number(supply / "voltage_now", 1e6),
                          .current = number(supply / "current_now", 1e6)};
  }
  return std::nullopt;
}

}  // namespace veyrune::services
