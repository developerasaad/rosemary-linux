// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// A private D-Bus daemon and fake services on it for the service tests.
#pragma once

#include <gio/gio.h>

#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "Foundation/Handle.h"
#include "Foundation/Result.h"
#include "Foundation/Completion.h"

namespace veyrune::services::test {

// Starts the daemon of this test process, once. It is both the system and the
// session bus, so call this before anything connects to either.
void usePrivateBus();

// Runs the main context until done() holds; false if it does not in time.
bool waitFor(const std::function<bool()>& done,
             std::chrono::milliseconds limit = std::chrono::seconds(10));

// Runs the main context for a while, for what should not happen.
void runFor(std::chrono::milliseconds time);

// Records the outcome of an action.
struct Outcome {
  std::optional<foundation::Result<void>> result;

  Completion completion() {
    return [this](const foundation::Result<void>& value) { result = value; };
  }
  // Waits, then tells whether the action succeeded.
  bool succeeded();
  // Waits, then returns why it failed, or nothing if it did not.
  std::string failure();
};

// A process that owns a bus name until it is destroyed.
class Service {
 public:
  Service(const std::vector<std::string>& command, const char* name, GBusType bus);
  Service(const Service&) = delete;
  Service& operator=(const Service&) = delete;
  ~Service();

 protected:
  foundation::GObjectPtr<GDBusConnection> bus_;
  std::string name_;

 private:
  foundation::GObjectPtr<GSubprocess> process_;
};

// A python-dbusmock process.
class Mock : public Service {
 public:
  // With one of dbusmock's templates, such as "upower".
  Mock(const char* templateName, const char* name, GBusType bus = G_BUS_TYPE_SYSTEM);
  // Empty, with one object.
  Mock(const char* name, const char* path, const char* interface, GBusType bus);

  // Calls a method; arguments is GVariant text format. Fails the test on error.
  foundation::GVariantPtr call(const std::string& path, const char* interface, const char* method,
                               GVariant* arguments);
  // A method of dbusmock's own interface on an object.
  foundation::GVariantPtr mock(const std::string& path, const char* method, GVariant* arguments);

  void addObject(const char* mainPath, const std::string& path, const char* interface);
  void addMethod(const std::string& path, const char* interface, const char* name, const char* in,
                 const char* out, const char* code);
  void update(const std::string& path, const char* interface, const char* properties);
  // How often a method of an object was called.
  std::size_t calls(const std::string& path, const char* method);
  // The arguments of the last such call, as an av.
  foundation::GVariantPtr lastCall(const std::string& path, const char* method);
};

}  // namespace veyrune::services::test
