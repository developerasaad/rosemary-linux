// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Services/Configuration/Theme.h"

#include <gio/gio.h>
#include <gio/gunixsocketaddress.h>
#include <glib.h>

#include <array>
#include <fstream>
#include <utility>

#include "Foundation/Gio.h"

namespace veyrune::services {
namespace {

// Longer than any theme's name.
constexpr std::size_t kLongestLine = 16;

bool read(const std::filesystem::path& file) {
  std::ifstream input(file);
  std::array<char, kLongestLine> text{};
  input.read(text.data(), text.size());
  return parseTheme({text.data(), static_cast<std::size_t>(input.gcount())}).value_or(true);
}

}  // namespace

std::optional<bool> parseTheme(std::string_view text) {
  if (text.ends_with('\n')) {
    text.remove_suffix(1);
  }
  if (text == "dark") {
    return true;
  }
  if (text == "light") {
    return false;
  }
  return std::nullopt;
}

std::string_view themeLine(bool dark) { return dark ? "dark\n" : "light\n"; }

struct SystemTheme::Impl {
  std::filesystem::path file;
  std::string socket;
  bool dark = true;
  Signal changed;
  foundation::GObjectPtr<GFileMonitor> monitor;

  // The request under way, and the theme asked for last.
  bool busy = false;
  bool sent = true;
  std::optional<bool> next;
  Completion done;
  std::array<char, kLongestLine> reply{};
  foundation::GObjectPtr<GSocketConnection> connection;
  Cancellable cancellable;

  void reload() {
    if (const bool now = read(file); now != dark) {
      dark = now;
      changed.emit();
    }
  }

  void send(bool wanted) {
    busy = true;
    sent = wanted;
    const foundation::GObjectPtr<GSocketClient> client(g_socket_client_new());
    const foundation::GObjectPtr<GSocketAddress> address(g_unix_socket_address_new(socket.c_str()));
    g_socket_client_connect_async(
        client.get(), G_SOCKET_CONNECTABLE(address.get()), cancellable.get(), finishAsync,
        pendingAsync(cancellable.get(), [this](GObject* source, GAsyncResult* result) {
          GError* error = nullptr;
          connection.reset(g_socket_client_connect_finish(G_SOCKET_CLIENT(source), result, &error));
          if (!connection) {
            finish(busError("theme", foundation::GErrorPtr(error)));
            return;
          }
          write();
        }));
  }

  void write() {
    const std::string_view line = themeLine(sent);
    GOutputStream* output = g_io_stream_get_output_stream(G_IO_STREAM(connection.get()));
    // The lines are literals, which outlive the write.
    g_output_stream_write_all_async(
        output, line.data(), line.size(), G_PRIORITY_DEFAULT, cancellable.get(), finishAsync,
        pendingAsync(cancellable.get(), [this](GObject* source, GAsyncResult* result) {
          GError* error = nullptr;
          if (!g_output_stream_write_all_finish(G_OUTPUT_STREAM(source), result, nullptr, &error)) {
            finish(busError("theme", foundation::GErrorPtr(error)));
            return;
          }
          awaitReply();
        }));
  }

  void awaitReply() {
    reply = {};
    GInputStream* input = g_io_stream_get_input_stream(G_IO_STREAM(connection.get()));
    g_input_stream_read_all_async(
        input, reply.data(), reply.size() - 1, G_PRIORITY_DEFAULT, cancellable.get(), finishAsync,
        pendingAsync(cancellable.get(), [this](GObject* source, GAsyncResult* result) {
          GError* error = nullptr;
          if (!g_input_stream_read_all_finish(G_INPUT_STREAM(source), result, nullptr, &error)) {
            finish(busError("theme", foundation::GErrorPtr(error)));
            return;
          }
          if (std::string_view(reply.data()) != "ok\n") {
            finish(foundation::Error{"theme", "the theme cannot be changed"});
            return;
          }
          finish({});
        }));
  }

  void finish(foundation::Result<void> outcome) {
    connection.reset();
    busy = false;
    // Without waiting for the monitor, which may be late or absent.
    reload();
    const std::optional<bool> wanted = std::exchange(next, std::nullopt);
    if (wanted && *wanted != dark) {
      send(*wanted);
      return;
    }
    if (const Completion answer = std::exchange(done, nullptr)) {
      answer(outcome);
    }
  }

  static void fileChanged(GFileMonitor*, GFile*, GFile*, GFileMonitorEvent, gpointer data) {
    static_cast<Impl*>(data)->reload();
  }
};

SystemTheme::SystemTheme(std::filesystem::path file, std::string socket)
    : impl_(std::make_unique<Impl>()) {
  impl_->file = std::move(file);
  impl_->socket = std::move(socket);
  impl_->dark = read(impl_->file);
}

SystemTheme::~SystemTheme() {
  if (impl_->monitor) {
    g_signal_handlers_disconnect_by_data(impl_->monitor.get(), impl_.get());
    g_file_monitor_cancel(impl_->monitor.get());
  }
}

bool SystemTheme::dark() const { return impl_->dark; }

Signal& SystemTheme::changed() { return impl_->changed; }

void SystemTheme::setDark(bool dark, Completion done) {
  impl_->done = std::move(done);
  if (impl_->busy) {
    impl_->next = dark;
    return;
  }
  if (dark != impl_->dark) {
    impl_->send(dark);
  }
}

void SystemTheme::watch() {
  const foundation::GObjectPtr<GFile> file(g_file_new_for_path(impl_->file.c_str()));
  // The file is replaced whole, which the monitor reports as a move into place.
  impl_->monitor.reset(
      g_file_monitor_file(file.get(), G_FILE_MONITOR_WATCH_MOVES, nullptr, nullptr));
  if (impl_->monitor) {
    g_signal_connect(impl_->monitor.get(), "changed", G_CALLBACK(&Impl::fileChanged), impl_.get());
    // The file may have changed before the monitor was there.
    impl_->reload();
  }
}

}  // namespace veyrune::services
