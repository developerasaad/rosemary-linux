// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// veyrune-theme: the one writer of the device's theme. systemd starts one for
// each connection to its socket, which every account may open; it acts only for
// the user of the session in front on the display, which is the login screen's
// account while that shows, and for root. It takes one word, "dark" or "light".

#include <glib.h>
#include <sys/socket.h>
#include <systemd/sd-login.h>
#include <unistd.h>

#include <array>
#include <iostream>
#include <string>

#include "Services/Configuration/Theme.h"

namespace veyrune::services {
namespace {

// The user at the other end of the connection, or an id that no user has.
uid_t peer(int socket) {
  ucred credentials{};
  socklen_t length = sizeof(credentials);
  if (getsockopt(socket, SOL_SOCKET, SO_PEERCRED, &credentials, &length) != 0) {
    return static_cast<uid_t>(-1);
  }
  return credentials.uid;
}

bool allowed(uid_t user) {
  if (user == 0) {
    return true;
  }
  uid_t front = static_cast<uid_t>(-1);
  return sd_seat_get_active("seat0", nullptr, &front) >= 0 && front == user;
}

int serve() {
  std::array<char, 16> text{};
  std::size_t length = 0;
  while (length < text.size() &&
         std::string_view(text.data(), length).find('\n') == std::string_view::npos) {
    const ssize_t count = read(STDIN_FILENO, text.data() + length, text.size() - length);
    if (count <= 0) {
      break;
    }
    length += static_cast<std::size_t>(count);
  }
  // Read first: closing with a request unread would reset the connection, and the
  // client would not learn why it was refused.
  if (!allowed(peer(STDIN_FILENO))) {
    std::cout << "error: only the user at the display may change the theme\n";
    return 1;
  }
  const std::optional<bool> dark = parseTheme({text.data(), length});
  if (!dark) {
    std::cout << "error: no theme\n";
    return 1;
  }
  const std::string_view line = themeLine(*dark);
  GError* error = nullptr;
  // Written beside the file and moved into place, so that readers see it whole.
  if (!g_file_set_contents_full(kThemeFile, line.data(), static_cast<gssize>(line.size()),
                                G_FILE_SET_CONTENTS_CONSISTENT, 0644, &error)) {
    std::cerr << "veyrune-theme: " << error->message << '\n';
    g_error_free(error);
    std::cout << "error: the theme cannot be kept\n";
    return 1;
  }
  std::cout << "ok\n";
  return 0;
}

}  // namespace
}  // namespace veyrune::services

int main() { return veyrune::services::serve(); }
