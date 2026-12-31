// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Applications/Terminal/Pty.h"

#include <fcntl.h>
#include <glib-unix.h>
#include <glib.h>
#include <pty.h>
#include <pwd.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace veyrune::interface {
namespace {

// A terminal that stops reading is not buffered for without end.
constexpr std::size_t kMaxPending = 1024 * 1024;

// Shared with the watch, which outlives the Pty so that the shell is always reaped.
void reap(GPid pid, gint, gpointer reaped) {
  **static_cast<std::shared_ptr<bool>*>(reaped) = true;
  g_spawn_close_pid(pid);
}

void release(gpointer reaped) { delete static_cast<std::shared_ptr<bool>*>(reaped); }

}  // namespace

foundation::Result<std::unique_ptr<Pty>> Pty::spawn(foundation::MainLoop& loop, int rows,
                                                    int columns, Callbacks callbacks) {
  // Everything that the child needs is made before the fork.
  const passwd* account = getpwuid(getuid());
  const std::string shell =
      account && account->pw_shell && *account->pw_shell ? account->pw_shell : "/bin/bash";
  const std::string home = account && account->pw_dir ? account->pw_dir : "/";
  const std::string login = "-" + shell.substr(shell.find_last_of('/') + 1);
  gchar** environment = g_get_environ();
  environment = g_environ_setenv(environment, "TERM", "xterm-256color", TRUE);
  environment = g_environ_setenv(environment, "COLORTERM", "truecolor", TRUE);
  winsize size{};
  size.ws_row = static_cast<unsigned short>(rows);
  size.ws_col = static_cast<unsigned short>(columns);
  int master = -1;
  const pid_t child = forkpty(&master, nullptr, nullptr, &size);
  if (child == 0) {
    // Only async-signal-safe calls from here.
    std::signal(SIGPIPE, SIG_DFL);
    if (chdir(home.c_str()) != 0) {
      _exit(126);
    }
    char* const arguments[] = {const_cast<char*>(login.c_str()), nullptr};
    execve(shell.c_str(), arguments, environment);
    _exit(127);
  }
  g_strfreev(environment);
  if (child < 0) {
    return foundation::Error{"terminal", g_strerror(errno)};
  }
  foundation::UniqueFd descriptor(master);
  fcntl(descriptor.get(), F_SETFD, FD_CLOEXEC);
  g_unix_set_fd_nonblocking(descriptor.get(), TRUE, nullptr);
  return std::unique_ptr<Pty>(new Pty(loop, std::move(descriptor), child, std::move(callbacks)));
}

Pty::Pty(foundation::MainLoop& loop, foundation::UniqueFd master, pid_t child, Callbacks callbacks)
    : loop_(loop), master_(std::move(master)), child_(child), callbacks_(std::move(callbacks)) {
  g_child_watch_add_full(G_PRIORITY_DEFAULT, child_, reap, new std::shared_ptr<bool>(reaped_),
                         release);
  readWatch_.reset(g_unix_fd_source_new(master_.get(),
                                        static_cast<GIOCondition>(G_IO_IN | G_IO_HUP | G_IO_ERR)));
  g_source_set_callback(
      readWatch_.get(),
      reinterpret_cast<GSourceFunc>(
          reinterpret_cast<void (*)()>(+[](int, GIOCondition, gpointer self) -> gboolean {
            return static_cast<Pty*>(self)->read() ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
          })),
      this, nullptr);
  g_source_attach(readWatch_.get(), loop_.context());
}

Pty::~Pty() {
  // After the shell was reaped, its process ID may belong to another process.
  if (!*reaped_) {
    kill(child_, SIGHUP);
  }
}

bool Pty::read() {
  char buffer[4096];
  const ssize_t count = ::read(master_.get(), buffer, sizeof(buffer));
  if (count > 0) {
    callbacks_.output({buffer, static_cast<std::size_t>(count)});
    return true;
  }
  if (count < 0 && (errno == EAGAIN || errno == EINTR)) {
    return true;
  }
  // Copied: the callback may destroy the Pty.
  const auto exited = callbacks_.exited;
  loop_.post(exited);
  return false;
}

void Pty::write(std::string_view bytes) {
  if (pending_.size() + bytes.size() > kMaxPending) {
    return;
  }
  pending_.append(bytes);
  flush();
}

void Pty::flush() {
  while (!pending_.empty()) {
    const ssize_t written = ::write(master_.get(), pending_.data(), pending_.size());
    if (written <= 0) {
      break;
    }
    pending_.erase(0, static_cast<std::size_t>(written));
  }
  if (pending_.empty()) {
    writeWatch_.reset();
  } else if (!writeWatch_) {
    writeWatch_ = loop_.after(std::chrono::milliseconds(10), [this] {
      writeWatch_.reset();
      flush();
    });
  }
}

void Pty::resize(int rows, int columns) {
  winsize size{};
  size.ws_row = static_cast<unsigned short>(rows);
  size.ws_col = static_cast<unsigned short>(columns);
  ioctl(master_.get(), TIOCSWINSZ, &size);
}

}  // namespace veyrune::interface
