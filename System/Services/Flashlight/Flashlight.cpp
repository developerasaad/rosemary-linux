// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Flashlight/Flashlight.h"

#include <glib.h>

#include <charconv>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include "Foundation/Gio.h"
#include "Foundation/Handle.h"
#include "Foundation/SignalConnection.h"

namespace veyrune::services {
namespace {

constexpr const char* kLogin = "org.freedesktop.login1";
constexpr const char* kSession = "/org/freedesktop/login1/session/auto";
constexpr const char* kSessionInterface = "org.freedesktop.login1.Session";
// The longest a process that ends waits for the light to go off.
constexpr int kLastWriteMilliseconds = 1000;

struct Led {
  std::filesystem::path directory;  // empty if there is none
  std::uint32_t maximum = 0;
  std::uint32_t brightness = 0;
  std::string fault;  // what the driver reports is wrong, if anything
};

std::string readLine(const std::filesystem::path& file) {
  std::ifstream stream(file);
  std::string line;
  std::getline(stream, line);
  return line;
}

std::optional<std::uint32_t> readNumber(const std::filesystem::path& file) {
  const std::string line = readLine(file);
  std::uint32_t value = 0;
  const auto [end, error] = std::from_chars(line.data(), line.data() + line.size(), value);
  if (error != std::errc{} || end != line.data() + line.size()) {
    return std::nullopt;
  }
  return value;
}

// The LED that the device file names, if the kernel has it.
Led readLed(const std::filesystem::path& device, const std::filesystem::path& leds) {
  const foundation::Handle<GKeyFile, g_key_file_unref> file(g_key_file_new());
  if (!g_key_file_load_from_file(file.get(), device.c_str(), G_KEY_FILE_NONE, nullptr)) {
    return {};
  }
  const foundation::GCharPtr value(g_key_file_get_string(file.get(), "flashlight", "led", nullptr));
  const std::string name = value ? value.get() : "";
  // One name in the class directory, so that nothing else can be written.
  if (name.empty() || name == "." || name == ".." || name.find('/') != std::string::npos) {
    return {};
  }
  const std::filesystem::path directory = leds / name;
  const auto maximum = readNumber(directory / "max_brightness");
  const auto brightness = readNumber(directory / "brightness");
  if (!maximum || *maximum == 0 || !brightness) {
    return {};
  }
  // Only LEDs of a flash have this file.
  return {directory, *maximum, *brightness, readLine(directory / "flash_fault")};
}

}  // namespace

struct Flashlight::Impl {
  std::filesystem::path device;
  std::filesystem::path leds;
  Led led;
  std::optional<FlashlightState> state;
  Signal changed;
  foundation::GObjectPtr<GFileMonitor> monitor;
  foundation::SignalConnection monitorChanged;
  foundation::GObjectPtr<GDBusConnection> bus;
  std::uint64_t reads = 0;
  std::uint64_t applied = 0;
  // While a write is on its way, what was asked for since, and who waits.
  std::optional<bool> writing;
  std::optional<bool> next;
  std::vector<Completion> waiting;
  // Why the light was turned off again, told once that is done.
  std::optional<foundation::Error> fault;
  Cancellable cancellable;

  // Reads on a worker thread, then calls done with what it found.
  void read(std::function<void(const Led&)> done = {}) {
    runInThread<Led>(
        cancellable.get(), [file = device, root = leds] { return readLed(file, root); },
        [this, order = ++reads, done = std::move(done)](Led& found) {
          // Reads on different threads can finish out of order: an older one is
          // dropped, but not for a newer one that has not finished.
          if (order > applied) {
            applied = order;
            apply(found);
          }
          if (done) {
            done(found);
          }
        });
  }

  void apply(const Led& found) {
    if (found.directory != led.directory) {
      watch(found.directory);
    }
    led = found;
    std::optional<FlashlightState> now;
    if (!found.directory.empty()) {
      now = FlashlightState{found.brightness > 0};
    }
    if (now != state) {
      state = now;
      changed.emit();
    }
  }

  // Sees the writes of other programs.
  void watch(const std::filesystem::path& directory) {
    monitorChanged = {};
    monitor.reset();
    if (directory.empty()) {
      return;
    }
    const foundation::GObjectPtr<GFile> file(
        g_file_new_for_path((directory / "brightness").c_str()));
    monitor.reset(g_file_monitor_file(file.get(), G_FILE_MONITOR_NONE, nullptr, nullptr));
    if (monitor) {
      monitorChanged = foundation::SignalConnection(
          monitor.get(), "changed", G_CALLBACK((onSignal3<Impl, &Impl::onWritten>)), this);
    }
  }

  void onWritten() { read(); }

  // The arguments of the logind call that writes the LED.
  GVariant* brightness(bool on) const {
    return g_variant_new("(ssu)", "leds", led.directory.filename().c_str(), on ? led.maximum : 0U);
  }

  void set(bool on, Completion done) {
    if (led.directory.empty()) {
      complete(cancellable.get(), std::move(done),
               foundation::Error{"flashlight", "there is no flashlight"});
      return;
    }
    if (!bus) {
      complete(cancellable.get(), std::move(done),
               foundation::Error{"flashlight", "the system bus is not connected"});
      return;
    }
    waiting.push_back(std::move(done));
    if (writing) {
      next = on;
      return;
    }
    write(on);
  }

  void write(bool on) {
    writing = on;
    // The flash in use by a camera would keep the torch from lighting.
    if (on && readLine(led.directory / "flash_strobe") == "1") {
      complete(
          cancellable.get(), [this](const foundation::Result<void>& outcome) { finished(outcome); },
          foundation::Error{"flashlight", "the camera is using the flash"});
      return;
    }
    callMethod(bus.get(), {kLogin, kSession, kSessionInterface, "SetBrightness", brightness(on)},
               cancellable.get(),
               [this, on](const foundation::Result<foundation::GVariantPtr>& reply) {
                 std::optional<foundation::Error> error;
                 if (!reply) {
                   error = reply.error();
                 }
                 read([this, on, error](const Led& found) { verify(on, error, found); });
               });
  }

  // What the LED reads after a write: the kernel does not report a failed one.
  void verify(bool on, const std::optional<foundation::Error>& error, const Led& found) {
    if (error) {
      finished(*error);
    } else if (on && !found.fault.empty()) {
      // Not left on with a short or a failing supply.
      fault = foundation::Error{"flashlight", found.fault};
      next = false;
      finished({});
    } else if (found.directory.empty() || (found.brightness > 0) != on) {
      finished(foundation::Error{"flashlight", "the LED did not change"});
    } else {
      finished({});
    }
  }

  void finished(foundation::Result<void> outcome) {
    writing.reset();
    if (next) {
      const bool wanted = *std::exchange(next, std::nullopt);
      // What was asked for since decides; its outcome is the one reported.
      if (!state || state->on != wanted) {
        write(wanted);
        return;
      }
    }
    if (fault) {
      outcome = *std::exchange(fault, std::nullopt);
    }
    if (!outcome) {
      // Views showing what was asked for return to what is there.
      changed.emit();
    }
    for (const Completion& done : std::exchange(waiting, {})) {
      if (done) {
        done(outcome);
      }
    }
  }
};

Flashlight::Flashlight(std::filesystem::path device, std::filesystem::path leds)
    : impl_(std::make_unique<Impl>()) {
  impl_->device = std::move(device);
  impl_->leds = std::move(leds);
  connectBus(G_BUS_TYPE_SYSTEM, impl_->cancellable.get(),
             [impl = impl_.get()](foundation::Result<foundation::GObjectPtr<GDBusConnection>> bus) {
               if (bus) {
                 impl->bus = std::move(bus).value();
               } else {
                 g_warning("%s", bus.error().describe().c_str());
               }
             });
  impl_->read();
}

Flashlight::~Flashlight() {
  const bool lit =
      impl_->writing.value_or(impl_->state && impl_->state->on) || impl_->next.value_or(false);
  if (!lit || !impl_->bus || impl_->led.directory.empty()) {
    return;
  }
  // The loop has stopped: waited for here, once, at the end of the process.
  GError* error = nullptr;
  const foundation::GVariantPtr reply(
      g_dbus_connection_call_sync(impl_->bus.get(), kLogin, kSession, kSessionInterface,
                                  "SetBrightness", impl_->brightness(false), nullptr,
                                  G_DBUS_CALL_FLAGS_NONE, kLastWriteMilliseconds, nullptr, &error));
  if (!reply) {
    const foundation::GErrorPtr owned(error);
    g_warning("flashlight: cannot turn it off: %s", owned->message);
  }
}

const std::optional<FlashlightState>& Flashlight::state() const { return impl_->state; }

Signal& Flashlight::changed() { return impl_->changed; }

void Flashlight::set(bool on, Completion done) { impl_->set(on, std::move(done)); }

void Flashlight::toggle(Completion done) {
  const bool asked = impl_->next      ? *impl_->next
                     : impl_->writing ? *impl_->writing
                                      : impl_->state && impl_->state->on;
  impl_->set(!asked, std::move(done));
}

void Flashlight::refresh() { impl_->read(); }

}  // namespace veyrune::services
