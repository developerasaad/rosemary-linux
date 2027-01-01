// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Services/Configuration/Theme.h"

#include <gio/gio.h>
#include <gio/gunixsocketaddress.h>
#include <gtest/gtest.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "Foundation/Handle.h"
#include "Services/Configuration/Preferences.h"

namespace veyrune::services::test {
namespace {

// A helper that keeps what it is asked for, as veyrune-theme does.
class Helper {
 public:
  Helper(const std::filesystem::path& socket, std::filesystem::path file)
      : file_(std::move(file)), service_(g_socket_service_new()) {
    const foundation::GObjectPtr<GSocketAddress> address(g_unix_socket_address_new(socket.c_str()));
    EXPECT_TRUE(g_socket_listener_add_address(G_SOCKET_LISTENER(service_.get()), address.get(),
                                              G_SOCKET_TYPE_STREAM, G_SOCKET_PROTOCOL_DEFAULT,
                                              nullptr, nullptr, nullptr));
    g_signal_connect(service_.get(), "incoming", G_CALLBACK(&Helper::incoming), this);
  }
  ~Helper() { g_socket_service_stop(service_.get()); }

  const std::vector<std::string>& requests() const { return requests_; }

 private:
  // Read from the loop, which the client needs to write from, then answered as
  // the helper does: one reply, and the connection closed.
  struct Exchange {
    Helper* helper;
    foundation::GObjectPtr<GSocketConnection> connection;
    char buffer[16] = {};
  };

  static gboolean incoming(GSocketService*, GSocketConnection* connection, GObject*,
                           gpointer data) {
    auto* exchange = new Exchange{
        static_cast<Helper*>(data),
        foundation::GObjectPtr<GSocketConnection>(G_SOCKET_CONNECTION(g_object_ref(connection)))};
    g_input_stream_read_async(g_io_stream_get_input_stream(G_IO_STREAM(connection)),
                              exchange->buffer, sizeof(exchange->buffer), G_PRIORITY_DEFAULT,
                              nullptr, &Helper::received, exchange);
    return TRUE;
  }

  static void received(GObject* source, GAsyncResult* result, gpointer data) {
    const std::unique_ptr<Exchange> exchange(static_cast<Exchange*>(data));
    const gssize count = g_input_stream_read_finish(G_INPUT_STREAM(source), result, nullptr);
    const std::string request(exchange->buffer, count > 0 ? static_cast<std::size_t>(count) : 0);
    exchange->helper->requests_.push_back(request);
    std::ofstream(exchange->helper->file_) << request;
    GIOStream* stream = G_IO_STREAM(exchange->connection.get());
    g_output_stream_write_all(g_io_stream_get_output_stream(stream), "ok\n", 3, nullptr, nullptr,
                              nullptr);
    g_io_stream_close(stream, nullptr, nullptr);
  }

  std::filesystem::path file_;
  foundation::GObjectPtr<GSocketService> service_;
  std::vector<std::string> requests_;
};

class Themes : public testing::Test {
 protected:
  Themes()
      : root_(std::filesystem::temp_directory_path() /
              ("veyrune-theme-" + std::to_string(getpid()))) {
    std::filesystem::remove_all(root_);
    std::filesystem::create_directories(root_);
  }
  ~Themes() override { std::filesystem::remove_all(root_); }

  std::filesystem::path root_;
};

template <typename Condition>
bool waitUntil(const Condition& done) {
  const gint64 deadline = g_get_monotonic_time() + 5 * G_USEC_PER_SEC;
  while (!done() && g_get_monotonic_time() < deadline) {
    if (!g_main_context_iteration(nullptr, FALSE)) {
      g_usleep(1000);
    }
  }
  return done();
}

TEST_F(Themes, IsDarkUnlessTheFileSaysLight) {
  EXPECT_TRUE(SystemTheme(root_ / "theme", "").dark());
  std::ofstream(root_ / "theme") << "nonsense\n";
  EXPECT_TRUE(SystemTheme(root_ / "theme", "").dark());
  std::ofstream(root_ / "theme") << "light\n";
  EXPECT_FALSE(SystemTheme(root_ / "theme", "").dark());
}

TEST_F(Themes, AsksTheHelperAndAnnouncesWhatItKept) {
  Helper helper(root_ / "socket", root_ / "theme");
  SystemTheme theme(root_ / "theme", (root_ / "socket").string());
  int announced = 0;
  const Subscription subscription = theme.changed().connect([&announced] { ++announced; });
  std::optional<bool> answered;
  theme.setDark(false,
                [&answered](const foundation::Result<void>& result) { answered = bool(result); });
  ASSERT_TRUE(waitUntil([&answered] { return answered.has_value(); }));
  EXPECT_TRUE(*answered);
  EXPECT_FALSE(theme.dark());
  EXPECT_EQ(announced, 1);
}

TEST_F(Themes, SendsOnlyTheLatestOfWhatIsAskedWhileARequestIsUnderWay) {
  Helper helper(root_ / "socket", root_ / "theme");
  SystemTheme theme(root_ / "theme", (root_ / "socket").string());
  bool answered = false;
  const auto done = [&answered](const foundation::Result<void>&) { answered = true; };
  theme.setDark(false, done);
  theme.setDark(true, done);
  theme.setDark(false, done);
  ASSERT_TRUE(waitUntil([&answered] { return answered; }));
  EXPECT_FALSE(theme.dark());
  EXPECT_EQ(helper.requests(), std::vector<std::string>{"light\n"});
}

TEST_F(Themes, ReportsAMissingHelper) {
  SystemTheme theme(root_ / "theme", (root_ / "nobody").string());
  std::optional<bool> answered;
  theme.setDark(false,
                [&answered](const foundation::Result<void>& result) { answered = bool(result); });
  ASSERT_TRUE(waitUntil([&answered] { return answered.has_value(); }));
  EXPECT_FALSE(*answered);
  EXPECT_TRUE(theme.dark());
}

TEST_F(Themes, PreferencesKeepWhatAnotherProcessChose) {
  Preferences first(root_ / "preferences.ini");
  Preferences second(root_ / "preferences.ini");
  first.update([](PreferenceState& state) { state.hour24 = false; });
  // second still holds what it read before first wrote.
  second.update([](PreferenceState& state) { state.wallpaper = 2; });
  const Preferences read(root_ / "preferences.ini");
  EXPECT_FALSE(read.state().hour24);
  EXPECT_EQ(read.state().wallpaper, 2);
}

}  // namespace
}  // namespace veyrune::services::test
