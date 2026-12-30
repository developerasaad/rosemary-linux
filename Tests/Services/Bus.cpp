// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Bus.h"

#include <gtest/gtest.h>

#include <stdexcept>
#include <thread>

namespace veyrune::services::test {
namespace {

using namespace std::chrono_literals;

// Stops the daemon at the end of the process.
class BusEnvironment : public ::testing::Environment {
 public:
  void TearDown() override {
    if (daemon != nullptr) {
      g_test_dbus_stop(daemon);
    }
  }

  GTestDBus* daemon = nullptr;
};

BusEnvironment* const environment =
    static_cast<BusEnvironment*>(::testing::AddGlobalTestEnvironment(new BusEnvironment));

foundation::GObjectPtr<GDBusConnection> connection(GBusType type) {
  GError* error = nullptr;
  foundation::GObjectPtr<GDBusConnection> bus(g_bus_get_sync(type, nullptr, &error));
  if (!bus) {
    const foundation::GErrorPtr owned(error);
    throw std::runtime_error(owned->message);
  }
  // Stopping the daemon must not end the test process.
  g_dbus_connection_set_exit_on_close(bus.get(), FALSE);
  return bus;
}

bool owned(GDBusConnection* bus, const std::string& name) {
  const foundation::GVariantPtr reply(g_dbus_connection_call_sync(
      bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "NameHasOwner",
      g_variant_new("(s)", name.c_str()), G_VARIANT_TYPE("(b)"), G_DBUS_CALL_FLAGS_NONE, -1,
      nullptr, nullptr));
  gboolean has = FALSE;
  if (reply) {
    g_variant_get(reply.get(), "(b)", &has);
  }
  return has != FALSE;
}

std::vector<std::string> dbusmock(GBusType bus) {
  return {"python3", "-m", "dbusmock", bus == G_BUS_TYPE_SYSTEM ? "--system" : "--session"};
}

std::vector<std::string> fromTemplate(const char* name, GBusType bus) {
  auto command = dbusmock(bus);
  command.insert(command.end(), {"--template", name});
  return command;
}

std::vector<std::string> empty(const char* name, const char* path, const char* interface,
                               GBusType bus) {
  auto command = dbusmock(bus);
  command.insert(command.end(), {name, path, interface});
  return command;
}

}  // namespace

void usePrivateBus() {
  if (environment->daemon != nullptr) {
    return;
  }
  environment->daemon = g_test_dbus_new(G_TEST_DBUS_NONE);
  g_test_dbus_up(environment->daemon);
  g_setenv("DBUS_SYSTEM_BUS_ADDRESS", g_test_dbus_get_bus_address(environment->daemon), TRUE);
  // Held for the process, so that everything shares these connections.
  [[maybe_unused]] static const auto system = connection(G_BUS_TYPE_SYSTEM);
  [[maybe_unused]] static const auto session = connection(G_BUS_TYPE_SESSION);
}

bool waitFor(const std::function<bool()>& done, std::chrono::milliseconds limit) {
  const auto end = std::chrono::steady_clock::now() + limit;
  while (!done()) {
    if (std::chrono::steady_clock::now() > end) {
      return false;
    }
    if (!g_main_context_iteration(nullptr, FALSE)) {
      std::this_thread::sleep_for(2ms);
    }
  }
  return true;
}

void runFor(std::chrono::milliseconds time) {
  waitFor([] { return false; }, time);
}

bool Outcome::succeeded() {
  return waitFor([this] { return result.has_value(); }) && static_cast<bool>(*result);
}

std::string Outcome::failure() {
  if (!waitFor([this] { return result.has_value(); })) {
    ADD_FAILURE() << "the action did not finish";
    return {};
  }
  return *result ? std::string() : result->error().message;
}

Service::Service(const std::vector<std::string>& command, const char* name, GBusType bus)
    : name_(name) {
  usePrivateBus();
  bus_ = connection(bus);
  std::vector<const char*> argv;
  for (const auto& argument : command) {
    argv.push_back(argument.c_str());
  }
  argv.push_back(nullptr);
  GError* error = nullptr;
  process_.reset(g_subprocess_newv(argv.data(), G_SUBPROCESS_FLAGS_STDOUT_SILENCE, &error));
  if (!process_) {
    const foundation::GErrorPtr reason(error);
    throw std::runtime_error(reason->message);
  }
  if (!waitFor([this] { return owned(bus_.get(), name_); })) {
    throw std::runtime_error(name_ + " did not appear on the bus");
  }
}

Service::~Service() {
  g_subprocess_force_exit(process_.get());
  g_subprocess_wait(process_.get(), nullptr, nullptr);
  // The bus may take a moment to drop the name of the dead process.
  const auto end = std::chrono::steady_clock::now() + 5s;
  while (owned(bus_.get(), name_) && std::chrono::steady_clock::now() < end) {
    std::this_thread::sleep_for(2ms);
  }
}

Mock::Mock(const char* templateName, const char* name, GBusType bus)
    : Service(fromTemplate(templateName, bus), name, bus) {}

Mock::Mock(const char* name, const char* path, const char* interface, GBusType bus)
    : Service(empty(name, path, interface, bus), name, bus) {}

foundation::GVariantPtr Mock::call(const std::string& path, const char* interface,
                                   const char* method, GVariant* arguments) {
  GError* error = nullptr;
  foundation::GVariantPtr reply(
      g_dbus_connection_call_sync(bus_.get(), name_.c_str(), path.c_str(), interface, method,
                                  arguments, nullptr, G_DBUS_CALL_FLAGS_NONE, -1, nullptr, &error));
  if (!reply) {
    const foundation::GErrorPtr reason(error);
    ADD_FAILURE() << method << ": " << reason->message;
  }
  return reply;
}

foundation::GVariantPtr Mock::mock(const std::string& path, const char* method,
                                   GVariant* arguments) {
  return call(path, "org.freedesktop.DBus.Mock", method, arguments);
}

void Mock::addObject(const char* mainPath, const std::string& path, const char* interface) {
  mock(mainPath, "AddObject",
       g_variant_new_parsed("(%s, %s, @a{sv} {}, @a(ssss) [])", path.c_str(), interface));
}

void Mock::addMethod(const std::string& path, const char* interface, const char* name,
                     const char* in, const char* out, const char* code) {
  mock(path, "AddMethod", g_variant_new("(sssss)", interface, name, in, out, code));
}

void Mock::update(const std::string& path, const char* interface, const char* properties) {
  mock(path, "UpdateProperties",
       g_variant_new("(s@a{sv})", interface, g_variant_new_parsed(properties)));
}

std::size_t Mock::calls(const std::string& path, const char* method) {
  const auto reply = mock(path, "GetMethodCalls", g_variant_new("(s)", method));
  if (!reply) {
    return 0;
  }
  const foundation::GVariantPtr list(g_variant_get_child_value(reply.get(), 0));
  return g_variant_n_children(list.get());
}

foundation::GVariantPtr Mock::lastCall(const std::string& path, const char* method) {
  const auto reply = mock(path, "GetMethodCalls", g_variant_new("(s)", method));
  if (!reply) {
    return nullptr;
  }
  const foundation::GVariantPtr list(g_variant_get_child_value(reply.get(), 0));
  const gsize count = g_variant_n_children(list.get());
  if (count == 0) {
    return nullptr;
  }
  const foundation::GVariantPtr entry(g_variant_get_child_value(list.get(), count - 1));
  return foundation::GVariantPtr(g_variant_get_child_value(entry.get(), 1));
}

}  // namespace veyrune::services::test
