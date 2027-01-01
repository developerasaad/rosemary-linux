// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Applications/Applications.h"

#include <gio/gdesktopappinfo.h>

#include <algorithm>
#include <map>
#include <tuple>
#include <utility>

#include "Foundation/Gio.h"
#include "Foundation/SignalConnection.h"
#include "Foundation/Text.h"
#include "Services/Mapping.h"

namespace veyrune::services {
namespace {

// Longer values come from a broken or hostile desktop file.
constexpr std::size_t kNameBytes = 256;
constexpr std::size_t kValueBytes = 4096;

struct Scan {
  std::vector<ApplicationEntry> entries;
  std::map<std::string, foundation::GObjectPtr<GDesktopAppInfo>> infos;
};

std::string value(GDesktopAppInfo* info, const char* key) {
  const foundation::GCharPtr text(g_desktop_app_info_get_string(info, key));
  if (!text) {
    return {};
  }
  return displayText(text.get(), kValueBytes);
}

// Reads every desktop file, so it runs on a worker thread.
Scan scan() {
  Scan found;
  std::vector<std::pair<std::string, ApplicationEntry>> sorted;
  GList* all = g_app_info_get_all();
  for (GList* item = all; item != nullptr; item = item->next) {
    foundation::GObjectPtr<GAppInfo> info(static_cast<GAppInfo*>(item->data));
    // Applies NoDisplay, OnlyShowIn and NotShowIn. Hidden entries and failed
    // TryExec checks are not listed at all.
    const char* id = g_app_info_get_id(info.get());
    if (id == nullptr || !G_IS_DESKTOP_APP_INFO(info.get())) {
      continue;
    }
    auto* desktop = G_DESKTOP_APP_INFO(info.get());
    // One that is not listed may still be the one that opens a kind of file.
    found.infos.emplace(
        id, foundation::GObjectPtr<GDesktopAppInfo>(G_DESKTOP_APP_INFO(g_object_ref(desktop))));
    if (!g_app_info_should_show(info.get())) {
      continue;
    }
    ApplicationEntry entry;
    entry.id = id;
    entry.name = displayText(g_app_info_get_display_name(info.get()), kNameBytes);
    entry.iconName = value(desktop, "Icon");
    entry.startupClass = value(desktop, "StartupWMClass");
    entry.presents = g_desktop_app_info_get_boolean(desktop, "X-Veyrune-Present") != FALSE;
    entry.application = value(desktop, "X-Veyrune-Application");
    entry.destination = value(desktop, "X-Veyrune-Destination");
    const foundation::GCharPtr key(g_utf8_collate_key(entry.name.c_str(), -1));
    sorted.emplace_back(key.get(), std::move(entry));
  }
  g_list_free(all);
  std::ranges::sort(sorted, [](const auto& a, const auto& b) {
    return std::tie(a.first, a.second.id) < std::tie(b.first, b.second.id);
  });
  for (auto& [key, entry] : sorted) {
    found.entries.push_back(std::move(entry));
  }
  return found;
}

}  // namespace

struct Applications::Impl {
  std::optional<std::vector<ApplicationEntry>> entries;
  std::map<std::string, foundation::GObjectPtr<GDesktopAppInfo>> infos;
  Signal changed;
  foundation::GObjectPtr<GAppInfoMonitor> monitor;
  foundation::SignalConnection monitorChanged;
  bool scanning = false;
  bool outdated = false;
  Cancellable cancellable;

  void reload() {
    if (scanning) {
      outdated = true;
      return;
    }
    scanning = true;
    runInThread<Scan>(cancellable.get(), scan, [this](Scan& found) {
      scanning = false;
      infos = std::move(found.infos);
      if (entries != found.entries) {
        entries = std::move(found.entries);
        changed.emit();
      }
      if (std::exchange(outdated, false)) {
        reload();
      }
    });
  }

  // Keeps the launched process from becoming a zombie.
  static void reap(GPid pid) {
    const foundation::Handle<GSource, g_source_unref> source(g_child_watch_source_new(pid));
    g_source_set_callback(
        source.get(), G_SOURCE_FUNC(+[](GPid child, gint, gpointer) { g_spawn_close_pid(child); }),
        nullptr, nullptr);
    g_source_attach(source.get(), g_main_context_get_thread_default());
  }

  // Moves the process out of the launcher's cgroup, which systemd empties when
  // the launcher's service stops.
  void enclose(const std::string& id, const std::string& name, GPid pid, Completion done) {
    connectBus(
        G_BUS_TYPE_SESSION, cancellable.get(),
        [this, id, name, pid,
         done = std::move(done)](foundation::Result<foundation::GObjectPtr<GDBusConnection>> bus) {
          if (!bus) {
            unenclosed(id, bus.error(), done);
            return;
          }
          GVariantBuilder properties;
          g_variant_builder_init(&properties, G_VARIANT_TYPE("a(sv)"));
          const auto process = static_cast<guint32>(pid);
          g_variant_builder_add(
              &properties, "(sv)", "PIDs",
              g_variant_new_fixed_array(G_VARIANT_TYPE_UINT32, &process, 1, sizeof(process)));
          g_variant_builder_add(&properties, "(sv)", "Slice", g_variant_new_string("app.slice"));
          // Ends with the graphical session, and only with it.
          const char* const session[] = {"graphical-session.target", nullptr};
          g_variant_builder_add(&properties, "(sv)", "PartOf", g_variant_new_strv(session, -1));
          g_variant_builder_add(&properties, "(sv)", "CollectMode",
                                g_variant_new_string("inactive-or-failed"));
          g_variant_builder_add(&properties, "(sv)", "Description",
                                g_variant_new_string(name.c_str()));
          GVariantBuilder units;
          g_variant_builder_init(&units, G_VARIANT_TYPE("a(sa(sv))"));
          callMethod(bus.value().get(),
                     {"org.freedesktop.systemd1", "/org/freedesktop/systemd1",
                      "org.freedesktop.systemd1.Manager", "StartTransientUnit",
                      g_variant_new("(ssa(sv)a(sa(sv)))", scopeName(id, pid).c_str(), "fail",
                                    &properties, &units)},
                     cancellable.get(),
                     [id, done](const foundation::Result<foundation::GVariantPtr>& reply) {
                       if (!reply) {
                         unenclosed(id, reply.error(), done);
                       } else if (done) {
                         done({});
                       }
                     });
        });
  }

  // The application was started all the same, so this is not a launch failure.
  static void unenclosed(const std::string& id, const foundation::Error& error,
                         const Completion& done) {
    g_warning("applications: %s has no scope of its own: %s", id.c_str(), error.describe().c_str());
    if (done) {
      done({});
    }
  }

  static foundation::GObjectPtr<GAppLaunchContext> contextFor(const std::string& token) {
    foundation::GObjectPtr<GAppLaunchContext> context(g_app_launch_context_new());
    if (!token.empty()) {
      g_app_launch_context_setenv(context.get(), "XDG_ACTIVATION_TOKEN", token.c_str());
      g_app_launch_context_setenv(context.get(), "DESKTOP_STARTUP_ID", token.c_str());
    }
    return context;
  }

  void run(const std::string& id, const std::string& name, const std::vector<std::string>& command,
           const std::string& token, Completion done) {
    std::vector<const char*> arguments;
    for (const std::string& argument : command) {
      arguments.push_back(argument.c_str());
    }
    arguments.push_back(nullptr);
    gchar** environment = g_get_environ();
    if (!token.empty()) {
      environment = g_environ_setenv(environment, "XDG_ACTIVATION_TOKEN", token.c_str(), TRUE);
    }
    GPid pid = 0;
    GError* error = nullptr;
    const gboolean started = g_spawn_async(
        nullptr, const_cast<char**>(arguments.data()), environment,
        static_cast<GSpawnFlags>(G_SPAWN_DO_NOT_REAP_CHILD), nullptr, nullptr, &pid, &error);
    g_strfreev(environment);
    if (!started) {
      const foundation::GErrorPtr reason(error);
      complete(cancellable.get(), std::move(done),
               foundation::Error{"applications", "Could not open " + name + ": " +
                                                     (reason ? reason->message : "unknown error")});
      return;
    }
    reap(pid);
    enclose(id, name, pid, std::move(done));
  }

  void launch(const std::string& id, const std::string& token, const std::vector<std::string>& uris,
              Completion done) {
    const auto info = infos.find(id);
    if (info == infos.end()) {
      complete(cancellable.get(), std::move(done),
               foundation::Error{"applications", "Could not open " + displayText(id, kNameBytes) +
                                                     ": it is not installed"});
      return;
    }
    const std::string name =
        displayText(g_app_info_get_display_name(G_APP_INFO(info->second.get())), kNameBytes);
    std::vector<GPid> processes;
    GError* error = nullptr;
    const auto context = contextFor(token);
    GList* list = nullptr;
    for (const std::string& uri : uris) {
      list = g_list_append(list, const_cast<char*>(uri.c_str()));
    }
    const gboolean started = g_desktop_app_info_launch_uris_as_manager(
        info->second.get(), list, context.get(),
        static_cast<GSpawnFlags>(static_cast<unsigned>(G_SPAWN_SEARCH_PATH) |
                                 static_cast<unsigned>(G_SPAWN_DO_NOT_REAP_CHILD)),
        nullptr, nullptr,
        [](GDesktopAppInfo*, GPid pid, gpointer data) {
          static_cast<std::vector<GPid>*>(data)->push_back(pid);
        },
        &processes, &error);
    g_list_free(list);
    for (const GPid pid : processes) {
      reap(pid);
    }
    if (!started) {
      const foundation::GErrorPtr reason(error);
      complete(cancellable.get(), std::move(done),
               foundation::Error{"applications", "Could not open " + name + ": " +
                                                     (reason ? reason->message : "unknown error")});
    } else if (processes.empty()) {
      complete(cancellable.get(), std::move(done), {});
    } else {
      enclose(id, name, processes.front(), std::move(done));
    }
  }
};

Applications::Applications() : impl_(std::make_unique<Impl>()) {
  Impl* impl = impl_.get();
  // Reports changes once the files have been read, which the scan does.
  impl->monitor.reset(g_app_info_monitor_get());
  impl->monitorChanged = foundation::SignalConnection(
      impl->monitor.get(), "changed", G_CALLBACK((onSignal0<Impl, &Impl::reload>)), impl);
  impl->reload();
}

Applications::~Applications() = default;

const std::optional<std::vector<ApplicationEntry>>& Applications::entries() const {
  return impl_->entries;
}

Signal& Applications::changed() { return impl_->changed; }

void Applications::launch(const std::string& id, Completion done, const std::string& token) {
  impl_->launch(id, token, {}, std::move(done));
}

void Applications::open(const std::string& id, const std::vector<std::string>& uris,
                        Completion done, const std::string& token) {
  impl_->launch(id, token, uris, std::move(done));
}

std::vector<FileHandler> Applications::handlersFor(const std::string& mime) const {
  std::vector<FileHandler> handlers;
  const auto add = [&handlers](GAppInfo* info) {
    const char* id = g_app_info_get_id(info);
    if (id == nullptr || std::any_of(handlers.begin(), handlers.end(),
                                     [id](const FileHandler& each) { return each.id == id; })) {
      return;
    }
    FileHandler handler;
    handler.id = id;
    handler.name = displayText(g_app_info_get_display_name(info), kNameBytes);
    if (G_IS_DESKTOP_APP_INFO(info)) {
      handler.iconName = value(G_DESKTOP_APP_INFO(info), "Icon");
    }
    handlers.push_back(std::move(handler));
  };
  const foundation::GObjectPtr<GAppInfo> preferred(
      g_app_info_get_default_for_type(mime.c_str(), FALSE));
  if (preferred) {
    add(preferred.get());
  }
  GList* all = g_app_info_get_all_for_type(mime.c_str());
  for (GList* item = all; item != nullptr; item = item->next) {
    add(G_APP_INFO(item->data));
  }
  g_list_free_full(all, g_object_unref);
  return handlers;
}

std::optional<FileHandler> Applications::defaultFor(const std::string& mime) const {
  const foundation::GObjectPtr<GAppInfo> preferred(
      g_app_info_get_default_for_type(mime.c_str(), FALSE));
  if (!preferred || g_app_info_get_id(preferred.get()) == nullptr) {
    return std::nullopt;
  }
  return FileHandler{.id = g_app_info_get_id(preferred.get()),
                     .name = displayText(g_app_info_get_display_name(preferred.get()), kNameBytes),
                     .iconName = {}};
}

void Applications::run(const std::string& id, const std::string& name,
                       const std::vector<std::string>& command, const std::string& token,
                       Completion done) {
  impl_->run(id, name, command, token, std::move(done));
}

}  // namespace veyrune::services
