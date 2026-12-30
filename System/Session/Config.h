// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <chrono>
#include <string>

namespace veyrune::session {

// The settings of /etc/veyrune/session.ini.
struct Config {
  // How long the user is idle before the display turns off and locks.
  std::chrono::seconds idleTimeout{60};
};

// A missing file or setting keeps the default; an invalid one is logged and
// keeps it too.
Config loadConfig(const std::string& path);

}  // namespace veyrune::session
