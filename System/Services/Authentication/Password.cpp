// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Authentication/Password.h"

#include <crypt.h>
#include <gio/gio.h>
#include <string.h>
#include <unistd.h>

#include <memory>
#include <string>
#include <utility>

#include "Services/Authentication/Pam.h"
#include "Foundation/Gio.h"

namespace veyrune::auth {
namespace {

std::string setPassword(const std::string& user, const std::string& hash) {
  GError* error = nullptr;
  const foundation::GObjectPtr<GDBusConnection> bus(
      g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, &error));
  if (!bus) {
    return services::busError("password", foundation::GErrorPtr(error)).message;
  }
  const foundation::GVariantPtr found(g_dbus_connection_call_sync(
      bus.get(), "org.freedesktop.Accounts", "/org/freedesktop/Accounts",
      "org.freedesktop.Accounts", "FindUserByName", g_variant_new("(s)", user.c_str()),
      G_VARIANT_TYPE("(o)"), G_DBUS_CALL_FLAGS_NONE, -1, nullptr, &error));
  if (!found) {
    return services::busError("password", foundation::GErrorPtr(error)).message;
  }
  const char* path = nullptr;
  g_variant_get(found.get(), "(&o)", &path);
  const foundation::GVariantPtr set(g_dbus_connection_call_sync(
      bus.get(), "org.freedesktop.Accounts", path, "org.freedesktop.Accounts.User", "SetPassword",
      g_variant_new("(ss)", hash.c_str(), ""), nullptr,
      G_DBUS_CALL_FLAGS_ALLOW_INTERACTIVE_AUTHORIZATION, 120000, nullptr, &error));
  if (!set) {
    return services::busError("password", foundation::GErrorPtr(error)).message;
  }
  return {};
}

std::string run(const Secret& current, const Secret& next) {
  const std::string user = currentUser();
  if (user.empty() || pamCheck(kPamService, user, current) != Verdict::Success) {
    return "the current password is wrong";
  }
  char salt[CRYPT_GENSALT_OUTPUT_SIZE] = {};
  if (!crypt_gensalt_rn("$y$", 0, nullptr, 0, salt, sizeof(salt))) {
    return "cannot hash the password";
  }
  const auto data = std::make_unique<crypt_data>();
  const char* hash = crypt_r(next.data(), salt, data.get());
  std::string failure = "cannot hash the password";
  if (hash && hash[0] != '*') {
    failure = setPassword(user, hash);
  }
  explicit_bzero(data.get(), sizeof(crypt_data));
  return failure;
}

}  // namespace

struct PasswordChange::Impl {
  services::Cancellable cancellable;
};

PasswordChange::PasswordChange() : impl_(std::make_unique<Impl>()) {}

PasswordChange::~PasswordChange() = default;

void PasswordChange::change(Secret current, Secret next, services::Completion done) {
  struct Secrets {
    Secret current;
    Secret next;
  };
  auto secrets = std::make_shared<Secrets>(Secrets{std::move(current), std::move(next)});
  services::runInThread<std::string>(
      impl_->cancellable.get(), [secrets] { return run(secrets->current, secrets->next); },
      [done = std::move(done)](std::string& failure) {
        if (done) {
          done(failure.empty() ? foundation::Result<void>()
                               : foundation::Result<void>(foundation::Error{"password", failure}));
        }
      });
}

}  // namespace veyrune::auth
