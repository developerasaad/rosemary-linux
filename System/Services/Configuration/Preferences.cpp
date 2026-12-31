// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Configuration/Preferences.h"

#include <gio/gio.h>
#include <glib.h>

#include <algorithm>
#include <system_error>

#include "Foundation/Gio.h"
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

struct Preferences::Monitor {
  foundation::GObjectPtr<GFileMonitor> monitor;
  ~Monitor() {
    if (monitor) {
      g_signal_handlers_disconnect_matched(monitor.get(), G_SIGNAL_MATCH_FUNC, 0, 0, nullptr,
                                           reinterpret_cast<gpointer>(&Monitor::changed), nullptr);
      g_file_monitor_cancel(monitor.get());
    }
  }
  static void changed(GFileMonitor*, GFile*, GFile*, GFileMonitorEvent, gpointer data) {
    auto* preferences = static_cast<Preferences*>(data);
    const PreferenceState next = preferences->read();
    if (next != preferences->state_) {
      preferences->state_ = next;
      preferences->changed_.emit();
    }
  }
};

Preferences::Preferences(std::filesystem::path file) : file_(std::move(file)) { state_ = read(); }

PreferenceState Preferences::read() const {
  PreferenceState state;
  const KeyFile keys(g_key_file_new());
  if (!g_key_file_load_from_file(keys.get(), file_.c_str(), G_KEY_FILE_NONE, nullptr)) {
    return state;
  }
  readBool(keys.get(), "dark", state.dark);
  readInt(keys.get(), "wallpaper", state.wallpaper, 0, 3);
  readInt(keys.get(), "lock-seconds", state.lockSeconds, 15, 3600);
  readBool(keys.get(), "hour24", state.hour24);
  readBool(keys.get(), "lock-notifications", state.lockNotifications);
  return state;
}

void Preferences::watch() {
  std::error_code ignored;
  std::filesystem::create_directories(file_.parent_path(), ignored);
  const foundation::GObjectPtr<GFile> file(g_file_new_for_path(file_.c_str()));
  monitor_ = std::make_shared<Monitor>();
  monitor_->monitor.reset(g_file_monitor_file(file.get(), G_FILE_MONITOR_NONE, nullptr, nullptr));
  if (monitor_->monitor) {
    g_signal_connect(monitor_->monitor.get(), "changed", G_CALLBACK(&Monitor::changed), this);
  }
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
