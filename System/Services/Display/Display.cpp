// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Display/Display.h"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "Foundation/Gio.h"
#include "Foundation/SignalConnection.h"
#include "Services/Mapping.h"

namespace veyrune::services {
namespace {

struct Backlight {
  std::filesystem::path directory;  // empty if there is none
  std::uint32_t maximum = 0;
  std::uint32_t raw = 0;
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

// The order in which the kernel's backlight interface says to prefer them.
int rank(const std::string& type) { return type == "firmware" ? 0 : type == "platform" ? 1 : 2; }

Backlight find(const std::filesystem::path& backlights) {
  std::error_code error;
  std::vector<std::filesystem::path> directories;
  for (std::filesystem::directory_iterator entry(backlights, error), end; !error && entry != end;
       entry.increment(error)) {
    directories.push_back(entry->path());
  }
  std::ranges::sort(directories);
  std::ranges::stable_sort(directories, {}, [](const std::filesystem::path& directory) {
    return rank(readLine(directory / "type"));
  });
  for (const auto& directory : directories) {
    const auto maximum = readNumber(directory / "max_brightness");
    const auto raw = readNumber(directory / "brightness");
    if (maximum && *maximum > 0 && raw) {
      return {directory, *maximum, *raw};
    }
  }
  return {};
}

}  // namespace

struct Display::Impl {
  std::filesystem::path backlights;
  Backlight backlight;
  std::optional<BrightnessState> state;
  Signal changed;
  bool settled = false;
  void settle() {
    if (!std::exchange(settled, true)) {
      changed.emit();
    }
  }
  foundation::GObjectPtr<GFileMonitor> monitor;
  foundation::SignalConnection monitorChanged;
  foundation::GObjectPtr<GDBusConnection> bus;
  std::uint64_t reads = 0;
  Cancellable cancellable;

  // Reads on a worker thread, then calls done. The first read finds the device.
  void read(std::function<void()> done = {}) {
    runInThread<Backlight>(
        cancellable.get(),
        [root = backlights, known = backlight] {
          if (known.directory.empty()) {
            return find(root);
          }
          Backlight current = known;
          // A value that cannot be read, such as a half written one, is skipped.
          current.raw = readNumber(known.directory / "brightness").value_or(known.raw);
          return current;
        },
        [this, order = ++reads, done = std::move(done)](Backlight& found) {
          // Reads on different threads can finish out of order.
          if (order == reads) {
            apply(found);
          }
          if (done) {
            done();
          }
        });
  }

  void apply(const Backlight& found) {
    if (found.directory != backlight.directory) {
      watch(found.directory);
    }
    backlight = found;
    std::optional<BrightnessState> next;
    const bool first = !settled;
    settled = true;
    if (!found.directory.empty()) {
      next = BrightnessState{brightnessPercent(found.raw, found.maximum)};
    }
    if (next != state || first) {
      state = next;
      changed.emit();
    }
  }

  // Sees the writes of other programs. A change that the hardware makes by
  // itself is not reported by the file system.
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

  void set(int percent, Completion done) {
    if (backlight.directory.empty()) {
      complete(cancellable.get(), std::move(done),
               foundation::Error{"display", "there is no backlight"});
      return;
    }
    if (!bus) {
      complete(cancellable.get(), std::move(done),
               foundation::Error{"display", "the system bus is not connected"});
      return;
    }
    const std::string name = backlight.directory.filename().string();
    callMethod(
        bus.get(),
        {"org.freedesktop.login1", "/org/freedesktop/login1/session/auto",
         "org.freedesktop.login1.Session", "SetBrightness",
         g_variant_new("(ssu)", "backlight", name.c_str(),
                       brightnessRaw(percent, backlight.maximum))},
        cancellable.get(),
        [this, done = std::move(done)](const foundation::Result<foundation::GVariantPtr>& reply) {
          std::optional<foundation::Error> error;
          if (!reply) {
            error = reply.error();
          }
          read([this, done, error] {
            if (error) {
              // Views showing the requested value return to the actual one.
              changed.emit();
            }
            if (done) {
              done(error ? foundation::Result<void>(*error) : foundation::Result<void>());
            }
          });
        });
  }
};

Display::Display(std::filesystem::path backlights) : impl_(std::make_unique<Impl>()) {
  impl_->backlights = std::move(backlights);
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

Display::~Display() = default;

const std::optional<BrightnessState>& Display::state() const { return impl_->state; }

Signal& Display::changed() { return impl_->changed; }
bool Display::settled() const { return impl_->settled; }

void Display::setBrightness(int percent, Completion done) { impl_->set(percent, std::move(done)); }

}  // namespace veyrune::services
