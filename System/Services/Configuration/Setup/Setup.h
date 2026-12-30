// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// First-run setup. Whether it is needed, and the request to the privileged setup
// service that creates the account.
#pragma once

#include <filesystem>
#include <string>

#include "Services/Authentication/Secret.h"

namespace veyrune::setup {

inline constexpr const char* kSocket = "/run/veyrune/setup.sock";
inline constexpr const char* kStateDirectory = "/var/lib/veyrune";
// Files in the state directory: setup finished, or an account is being made.
inline constexpr const char* kComplete = "setup-complete";
inline constexpr const char* kPending = "setup-pending";

// The first account of a person: a user ID from 1000 to 59999 with a login shell.
// Empty if there is none.
std::string firstRegularUser();

// Setup runs on a system without such an account, or one whose setup was
// interrupted. A system that was configured before Veyrune keeps its account.
bool needed(const std::filesystem::path& state = kStateDirectory);

struct Request {
  std::string locale = {};
  std::string timezone = {};
  std::string username = {};
  std::string fullName = {};
};

// Sends the request with the password and waits for the answer. Empty on
// success, else why it failed. Blocks.
std::string apply(const Request& request, const auth::Secret& password,
                  const std::string& socket = kSocket);

// Why the values cannot be used, or empty. The service checks them again.
std::string checkUsername(const std::string& username);
std::string checkFullName(const std::string& fullName);
std::string checkPassword(std::string_view password);

}  // namespace veyrune::setup
