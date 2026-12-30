// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Configuration/Preferences.h"

#include <glib.h>

#include <algorithm>
#include <system_error>

#include "Foundation/Handle.h"

namespace veyrune::services {
namespace {

constexpr const char* kGroup = "interface";

using KeyFile = foundation::Handle<GKeyFile, g_key_file_unref>;

void readBool(GKeyFile* file, const char* key, bool& value) {
  GError* error = nullptr;
  const gboolean read = g_key_file_get_boolean(file, kGroup, key, &error);
  if (error) {
    g_error_free(error);
  } else {
    value = read != FALSE;
  }
}

void readInt(GKeyFile* file, const char* key, int& value, int low, int high) {
  GError* error = nullptr;
  const int read = g_key_file_get_integer(file, kGroup, key, &error);
  if (error) {
    g_error_free(error);
  } else {
    value = std::clamp(read, low, high);
  }
}

}  // namespace

Preferences::Preferences(std::filesystem::path file) : file_(std::move(file)) {
  const KeyFile keys(g_key_file_new());
  if (!g_key_file_load_from_file(keys.get(), file_.c_str(), G_KEY_FILE_NONE, nullptr)) {
    return;
  }
  readBool(keys.get(), "dark", state_.dark);
  readInt(keys.get(), "wallpaper", state_.wallpaper, 0, 3);
  readInt(keys.get(), "lock-seconds", state_.lockSeconds, 15, 3600);
  readBool(keys.get(), "hour24", state_.hour24);
  readBool(keys.get(), "lock-notifications", state_.lockNotifications);
}

std::filesystem::path Preferences::userFile() {
  return std::filesystem::path(g_get_user_config_dir()) / "veyrune" / "preferences.ini";
}

void Preferences::set(const PreferenceState& state) {
  if (state == state_) {
    return;
  }
  state_ = state;
  const KeyFile keys(g_key_file_new());
  g_key_file_set_boolean(keys.get(), kGroup, "dark", state_.dark);
  g_key_file_set_integer(keys.get(), kGroup, "wallpaper", state_.wallpaper);
  g_key_file_set_integer(keys.get(), kGroup, "lock-seconds", state_.lockSeconds);
  g_key_file_set_boolean(keys.get(), kGroup, "hour24", state_.hour24);
  g_key_file_set_boolean(keys.get(), kGroup, "lock-notifications", state_.lockNotifications);
  std::error_code ignored;
  std::filesystem::create_directories(file_.parent_path(), ignored);
  GError* error = nullptr;
  if (!g_key_file_save_to_file(keys.get(), file_.c_str(), &error)) {
    g_warning("preferences: %s", error->message);
    g_error_free(error);
  }
  changed_.emit();
}

}  // namespace veyrune::services
