// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Session/Config.h"

#include <glib.h>

#include "Foundation/Handle.h"

namespace veyrune::session {
namespace {

// An hour; longer would leave the phone unlocked in a pocket all day.
constexpr int kMaxIdleSeconds = 3600;
constexpr int kMinIdleSeconds = 10;

}  // namespace

Config loadConfig(const std::string& path) {
  Config config;
  const foundation::Handle<GKeyFile, g_key_file_unref> file(g_key_file_new());
  GError* error = nullptr;
  if (!g_key_file_load_from_file(file.get(), path.c_str(), G_KEY_FILE_NONE, &error)) {
    const foundation::GErrorPtr owned(error);
    if (!g_error_matches(owned.get(), G_FILE_ERROR, G_FILE_ERROR_NOENT)) {
      g_warning("config: %s: %s", path.c_str(), owned->message);
    }
    return config;
  }
  const int seconds = g_key_file_get_integer(file.get(), "session", "idle-timeout", &error);
  if (error) {
    const foundation::GErrorPtr owned(error);
    if (!g_error_matches(owned.get(), G_KEY_FILE_ERROR, G_KEY_FILE_ERROR_KEY_NOT_FOUND) &&
        !g_error_matches(owned.get(), G_KEY_FILE_ERROR, G_KEY_FILE_ERROR_GROUP_NOT_FOUND)) {
      g_warning("config: %s: %s", path.c_str(), owned->message);
    }
  } else if (seconds < kMinIdleSeconds || seconds > kMaxIdleSeconds) {
    g_warning("config: %s: idle-timeout must be %d to %d seconds", path.c_str(), kMinIdleSeconds,
              kMaxIdleSeconds);
  } else {
    config.idleTimeout = std::chrono::seconds(seconds);
  }
  return config;
}

}  // namespace veyrune::session
