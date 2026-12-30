// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Configuration/Setup/Setup.h"

#include <pwd.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>

#include "Foundation/UniqueFd.h"

namespace veyrune::setup {

std::string firstRegularUser() {
  std::string name;
  uid_t lowest = 60000;
  setpwent();
  while (const passwd* entry = getpwent()) {
    const std::string shell = entry->pw_shell ? entry->pw_shell : "";
    if (entry->pw_uid >= 1000 && entry->pw_uid < lowest && !shell.ends_with("nologin") &&
        !shell.ends_with("/false")) {
      lowest = entry->pw_uid;
      name = entry->pw_name;
    }
  }
  endpwent();
  return name;
}

bool needed(const std::filesystem::path& state) {
  std::error_code error;
  if (std::filesystem::exists(state / kPending, error)) {
    return true;
  }
  return !std::filesystem::exists(state / kComplete, error) && firstRegularUser().empty();
}

std::string checkUsername(const std::string& username) {
  if (username.empty() || username.size() > 32) {
    return "A user name has 1 to 32 characters";
  }
  if (username.front() < 'a' || username.front() > 'z') {
    return "A user name starts with a lowercase letter";
  }
  const bool valid = std::all_of(username.begin(), username.end(), [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
  });
  return valid ? "" : "Use lowercase letters, digits, - and _";
}

std::string checkFullName(const std::string& fullName) {
  const bool valid =
      fullName.size() <= 64 && std::none_of(fullName.begin(), fullName.end(), [](char c) {
        return static_cast<unsigned char>(c) < 0x20 || c == ':' || c == ',' || c == '=';
      });
  return valid ? "" : "The name cannot contain : , or =";
}

std::string checkPassword(std::string_view password) {
  if (password.size() < 4) {
    return "Use at least 4 characters";
  }
  if (password.size() > 512 ||
      password.find_first_of(std::string_view("\n\r\0", 3)) != std::string_view::npos) {
    return "This password cannot be used";
  }
  return {};
}

std::string apply(const Request& request, const auth::Secret& password, const std::string& socket) {
  const foundation::UniqueFd fd(::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0));
  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  if (!fd || socket.size() >= sizeof(address.sun_path)) {
    return "The setup service is not available";
  }
  std::memcpy(address.sun_path, socket.c_str(), socket.size() + 1);
  if (connect(fd.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
    return "The setup service is not available";
  }
  std::string message = "locale=" + request.locale + "\ntimezone=" + request.timezone +
                        "\nusername=" + request.username + "\nfullname=" + request.fullName +
                        "\npassword=";
  message.reserve(message.size() + password.size() + 2);
  message.append(password.view());
  message += "\n\n";
  std::size_t sent = 0;
  while (sent < message.size()) {
    const ssize_t written =
        send(fd.get(), message.data() + sent, message.size() - sent, MSG_NOSIGNAL);
    if (written <= 0) {
      break;
    }
    sent += static_cast<std::size_t>(written);
  }
  const bool complete = sent == message.size();
  explicit_bzero(message.data(), message.size());
  if (!complete) {
    return "The setup service stopped";
  }
  std::string reply;
  char buffer[256];
  ssize_t count = 0;
  while ((count = read(fd.get(), buffer, sizeof(buffer))) > 0 && reply.size() < 1024) {
    reply.append(buffer, static_cast<std::size_t>(count));
  }
  if (reply == "ok\n") {
    return {};
  }
  if (reply.starts_with("error: ")) {
    return reply.substr(7, reply.find('\n') - 7);
  }
  return "The setup service gave no answer";
}

}  // namespace veyrune::setup
