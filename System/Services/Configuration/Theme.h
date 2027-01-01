// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The theme of the device, light or dark: one setting for the login screen, the
// lock screen, every session and application, kept in a file that all may read.
// Only veyrune-theme writes it, which systemd runs for each request on its
// socket, for the user in front of the display.

#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "Foundation/Completion.h"
#include "Foundation/Signal.h"

namespace veyrune::services {

// The file of the setting and the socket of the helper that writes it.
inline constexpr const char* kThemeFile = "/var/lib/veyrune/theme";
inline constexpr const char* kThemeSocket = "/run/veyrune/theme.sock";

// The theme that a file or a request names, true for dark; nullopt for anything
// else.
std::optional<bool> parseTheme(std::string_view text);
// As the file and the requests name it, with the newline that ends it.
std::string_view themeLine(bool dark);

class SystemTheme {
 public:
  explicit SystemTheme(std::filesystem::path file = kThemeFile, std::string socket = kThemeSocket);
  ~SystemTheme();
  SystemTheme(const SystemTheme&) = delete;
  SystemTheme& operator=(const SystemTheme&) = delete;

  // As the file says; dark while there is none.
  bool dark() const;
  Signal& changed();

  // Asks the helper to keep this theme. The change is announced once the file
  // says so. One request is under way at a time; what is asked for meanwhile
  // follows it, the latest only.
  void setDark(bool dark, Completion done);
  // Follows the file, so that a change by any process is announced.
  void watch();

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::services
