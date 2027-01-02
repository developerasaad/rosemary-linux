// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Audio/Audio.h"

#include <pulse/glib-mainloop.h>
#include <pulse/pulseaudio.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string_view>
#include <utility>

#include "Foundation/Gio.h"
#include "Foundation/SignalConnection.h"
#include "Services/Mapping.h"

namespace veyrune::services {
namespace {

using namespace std::chrono_literals;

static_assert(kNormalVolume == PA_VOLUME_NORM);

// A lost server is tried again this often. Later it is noticed by its socket.
constexpr std::array kRetries{250ms, 1000ms, 4000ms};

void drop(pa_operation* operation) {
  if (operation != nullptr) {
    pa_operation_unref(operation);
  }
}

// The socket of a local server, or nothing for a remote one.
std::string socketPath(const std::string& server) {
  std::string_view name = server;
  if (name.empty()) {
    if (const char* configured = std::getenv("PULSE_SERVER")) {
      name = configured;
    }
  }
  if (name.empty()) {
    const foundation::GCharPtr path(
        g_build_filename(g_get_user_runtime_dir(), "pulse", "native", nullptr));
    return path.get();
  }
  if (name.starts_with("unix:")) {
    name.remove_prefix(5);
  }
  return name.starts_with('/') ? std::string(name) : std::string();
}

}  // namespace

struct Audio::Impl {
  explicit Impl(foundation::MainLoop& mainLoop) : loop(mainLoop) {}

  // A change that the server has not answered yet.
  struct Pending {
    Impl* owner;
    std::uint64_t id;
    Completion done;
  };

  foundation::MainLoop& loop;
  std::string server;
  std::optional<VolumeState> state;
  Signal changed;
  bool settled = false;
  void settle() {
    if (!std::exchange(settled, true)) {
      changed.emit();
    }
  }
  foundation::Handle<pa_glib_mainloop, pa_glib_mainloop_free> mainloop;
  pa_context* context = nullptr;
  std::string sink;
  pa_cvolume volume{};
  std::string source;
  pa_cvolume sourceVolume{};
  std::optional<VolumeState> input;
  std::vector<OutputPort> ports;
  std::map<std::uint64_t, Pending> pending;
  std::uint64_t lastId = 0;
  std::size_t attempts = 0;
  foundation::Source retry;
  foundation::GObjectPtr<GFileMonitor> monitor;
  foundation::SignalConnection socketChanged;
  Cancellable cancellable;

  ~Impl() { disconnect(); }

  bool ready() const {
    return context != nullptr && pa_context_get_state(context) == PA_CONTEXT_READY;
  }

  void publish(std::optional<VolumeState> next) {
    if (next != state) {
      state = next;
      changed.emit();
    }
  }

  void publishInput(std::optional<VolumeState> next) {
    if (next != input) {
      input = next;
      changed.emit();
    }
  }

  void publishPorts(std::vector<OutputPort> next) {
    if (next != ports) {
      ports = std::move(next);
      changed.emit();
    }
  }

  void disconnect() {
    if (context == nullptr) {
      return;
    }
    // This drops the callbacks of the operations in flight.
    pa_context_set_state_callback(context, nullptr, nullptr);
    pa_context_set_subscribe_callback(context, nullptr, nullptr);
    pa_context_disconnect(context);
    pa_context_unref(context);
    context = nullptr;
  }

  void connect() {
    retry.reset();
    disconnect();
    context = pa_context_new(pa_glib_mainloop_get_api(mainloop.get()), "Veyrune");
    if (context == nullptr) {
      g_warning("audio: cannot create a PulseAudio context");
      return;
    }
    pa_context_set_state_callback(context, onState, this);
    if (pa_context_connect(context, server.empty() ? nullptr : server.c_str(),
                           PA_CONTEXT_NOAUTOSPAWN, nullptr) < 0) {
      lost();
    }
  }

  // The context must not be destroyed here, which may be one of its callbacks.
  void lost() {
    sink.clear();
    source.clear();
    publishInput(std::nullopt);
    publishPorts({});
    publish(std::nullopt);
    settle();
    auto unanswered = std::move(pending);
    pending.clear();
    for (auto& [id, waiting] : unanswered) {
      complete(cancellable.get(), std::move(waiting.done),
               foundation::Error{"audio", "the sound server stopped"});
    }
    if (!retry && attempts < kRetries.size()) {
      retry = loop.after(kRetries[attempts++], [this] { connect(); });
    }
  }

  // The server created its socket, so it has (re)started.
  void onSocket(GFileMonitorEvent event) {
    if (event == G_FILE_MONITOR_EVENT_CREATED && !ready()) {
      attempts = 0;
      retry = loop.after(100ms, [this] { connect(); });
    }
  }

  static void onState(pa_context* source, void* data) {
    auto* impl = static_cast<Impl*>(data);
    switch (pa_context_get_state(source)) {
      case PA_CONTEXT_READY:
        impl->attempts = 0;
        pa_context_set_subscribe_callback(source, onEvent, data);
        drop(pa_context_subscribe(
            source,
            static_cast<pa_subscription_mask_t>(static_cast<unsigned>(PA_SUBSCRIPTION_MASK_SINK) |
                                                static_cast<unsigned>(PA_SUBSCRIPTION_MASK_SOURCE) |
                                                static_cast<unsigned>(PA_SUBSCRIPTION_MASK_SERVER)),
            nullptr, nullptr));
        impl->refresh();
        break;
      case PA_CONTEXT_FAILED:
      case PA_CONTEXT_TERMINATED:
        impl->lost();
        break;
      default:
        break;
    }
  }

  static void onEvent(pa_context*, pa_subscription_event_type_t, std::uint32_t, void* data) {
    static_cast<Impl*>(data)->refresh();
  }

  // The default output, then its volume.
  void refresh() { drop(pa_context_get_server_info(context, onServer, this)); }

  static void onServer(pa_context* source, const pa_server_info* info, void* data) {
    auto* impl = static_cast<Impl*>(data);
    if (info == nullptr || info->default_sink_name == nullptr) {
      impl->sink.clear();
      impl->publish(std::nullopt);
      impl->settle();
      return;
    }
    impl->sink = info->default_sink_name;
    drop(pa_context_get_sink_info_by_name(source, impl->sink.c_str(), onSink, data));
    impl->source = info->default_source_name ? info->default_source_name : "";
    // The monitor of an output is not a microphone.
    if (impl->source.empty() || impl->source.ends_with(".monitor")) {
      impl->source.clear();
      impl->publishInput(std::nullopt);
    } else {
      drop(pa_context_get_source_info_by_name(source, impl->source.c_str(), onSource, data));
    }
  }

  static void onSource(pa_context*, const pa_source_info* info, int eol, void* data) {
    auto* impl = static_cast<Impl*>(data);
    if (eol < 0) {
      impl->source.clear();
      impl->publishInput(std::nullopt);
    } else if (eol == 0 && info != nullptr) {
      impl->sourceVolume = info->volume;
      impl->publishInput(VolumeState{volumeLevel(pa_cvolume_max(&info->volume)), info->mute != 0});
    }
  }

  static void onSink(pa_context*, const pa_sink_info* info, int eol, void* data) {
    auto* impl = static_cast<Impl*>(data);
    if (eol < 0) {
      impl->sink.clear();
      impl->publish(std::nullopt);
      impl->settle();
    } else if (eol == 0 && info != nullptr) {
      impl->volume = info->volume;
      std::vector<OutputPort> ports;
      for (std::uint32_t i = 0; i < info->n_ports; ++i) {
        const pa_sink_port_info* port = info->ports[i];
        if (port->available != PA_PORT_AVAILABLE_NO) {
          ports.push_back({port->name, port->description, port == info->active_port});
        }
      }
      impl->publishPorts(std::move(ports));
      impl->publish(VolumeState{volumeLevel(pa_cvolume_max(&info->volume)), info->mute != 0});
      impl->settle();
    }
  }

  static void onChanged(pa_context* source, int success, void* data) {
    auto* entry = static_cast<Pending*>(data);
    Impl* impl = entry->owner;
    Completion done = std::move(entry->done);
    impl->pending.erase(entry->id);
    foundation::Result<void> outcome;
    if (success == 0) {
      outcome = foundation::Error{"audio", pa_strerror(pa_context_errno(source))};
      impl->refresh();
      impl->changed.emit();
    }
    if (done) {
      done(outcome);
    }
  }

  // Starts an operation that reports success to done.
  template <typename Start>
  void change(Completion done, Start start) {
    if (!ready() || sink.empty()) {
      complete(cancellable.get(), std::move(done),
               foundation::Error{"audio", "there is no sound output"});
      return;
    }
    const std::uint64_t id = ++lastId;
    Pending& entry = pending.emplace(id, Pending{this, id, std::move(done)}).first->second;
    if (pa_operation* operation = start(static_cast<void*>(&entry))) {
      pa_operation_unref(operation);
    } else {
      complete(cancellable.get(), std::move(entry.done),
               foundation::Error{"audio", pa_strerror(pa_context_errno(context))});
      pending.erase(id);
    }
  }
};

Audio::Audio(foundation::MainLoop& loop, std::string server) : impl_(std::make_unique<Impl>(loop)) {
  Impl* impl = impl_.get();
  impl->server = std::move(server);
  impl->mainloop.reset(pa_glib_mainloop_new(loop.context()));

  const std::string path = socketPath(impl->server);
  if (!path.empty()) {
    const foundation::GObjectPtr<GFile> file(g_file_new_for_path(path.c_str()));
    impl->monitor.reset(g_file_monitor_file(file.get(), G_FILE_MONITOR_NONE, nullptr, nullptr));
    if (impl->monitor) {
      impl->socketChanged = foundation::SignalConnection(
          impl->monitor.get(), "changed",
          G_CALLBACK(+[](GFileMonitor*, GFile*, GFile*, GFileMonitorEvent event, gpointer data) {
            static_cast<Impl*>(data)->onSocket(event);
          }),
          impl);
    }
  }
  impl->connect();
}

Audio::~Audio() = default;

const std::optional<VolumeState>& Audio::state() const { return impl_->state; }

Signal& Audio::changed() { return impl_->changed; }
bool Audio::settled() const { return impl_->settled; }

void Audio::setVolume(double level, Completion done) {
  Impl* impl = impl_.get();
  impl->change(std::move(done), [impl, level](void* data) {
    // Scaled from the loudest channel, which keeps the balance.
    pa_cvolume next = impl->volume;
    pa_cvolume_scale(&next, volumeValue(level));
    return pa_context_set_sink_volume_by_name(impl->context, impl->sink.c_str(), &next,
                                              Impl::onChanged, data);
  });
}

void Audio::setMuted(bool muted, Completion done) {
  Impl* impl = impl_.get();
  impl->change(std::move(done), [impl, muted](void* data) {
    return pa_context_set_sink_mute_by_name(impl->context, impl->sink.c_str(), muted ? 1 : 0,
                                            Impl::onChanged, data);
  });
}

const std::optional<VolumeState>& Audio::input() const { return impl_->input; }

const std::vector<OutputPort>& Audio::ports() const { return impl_->ports; }

void Audio::setInputVolume(double level, Completion done) {
  Impl* impl = impl_.get();
  impl->change(std::move(done), [impl, level](void* data) {
    pa_cvolume next = impl->sourceVolume;
    pa_cvolume_scale(&next, volumeValue(level));
    return pa_context_set_source_volume_by_name(impl->context, impl->source.c_str(), &next,
                                                Impl::onChanged, data);
  });
}

void Audio::setInputMuted(bool muted, Completion done) {
  Impl* impl = impl_.get();
  impl->change(std::move(done), [impl, muted](void* data) {
    return pa_context_set_source_mute_by_name(impl->context, impl->source.c_str(), muted ? 1 : 0,
                                              Impl::onChanged, data);
  });
}

void Audio::setPort(const std::string& name, Completion done) {
  Impl* impl = impl_.get();
  impl->change(std::move(done), [impl, name](void* data) {
    return pa_context_set_sink_port_by_name(impl->context, impl->sink.c_str(), name.c_str(),
                                            Impl::onChanged, data);
  });
}

}  // namespace veyrune::services
