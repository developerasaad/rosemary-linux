// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The time and language of the system, through systemd's timedated and localed.
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Foundation/Completion.h"
#include "Foundation/Signal.h"

namespace veyrune::services {

struct SystemSettingsState {
  std::string timezone;
  bool canSyncTime = false;
  bool syncTime = false;
  std::string locale;  // the value of LANG

  bool operator==(const SystemSettingsState&) const = default;
};

class SystemSettings {
 public:
  SystemSettings();
  ~SystemSettings();

  // Empty until both services answered.
  const std::optional<SystemSettingsState>& state() const;
  Signal& changed();
  // Whether the first answer has come, whether or not the service is there;
  // changed() is emitted as it does.
  bool settled() const;

  // Each may make polkit ask for authentication.
  void setTimezone(const std::string& zone, Completion done);
  void setSyncTime(bool on, Completion done);
  void setLocale(const std::string& locale, Completion done);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

// The time zones of /usr/share/zoneinfo/zone1970.tab, sorted.
std::vector<std::string> timezones();

// The UTF-8 locales of /usr/share/i18n/SUPPORTED, sorted.
std::vector<std::string> locales();

}  // namespace veyrune::services
