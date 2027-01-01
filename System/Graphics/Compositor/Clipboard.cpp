// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Graphics/Compositor/Clipboard.h"

#include <fcntl.h>
#include <glib-unix.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <string_view>
#include <utility>

#include "Graphics/Compositor/Wlroots.h"

namespace veyrune::graphics {
namespace {

// A larger format is not kept; what held it stays only while its client does.
constexpr std::size_t kLargest = std::size_t{4} << 20;
constexpr std::string_view kSecretHint = "x-kde-passwordManagerHint";
constexpr const char* kKept[] = {foundation::kCopiedFilesType,
                                 foundation::kUriListType,
                                 foundation::kCutType,
                                 "text/plain;charset=utf-8",
                                 "UTF8_STRING",
                                 "text/plain"};

struct Writing {
  std::string data;
  std::size_t sent = 0;
  int fd = -1;
};

gboolean writeMore(int fd, GIOCondition condition, gpointer user) {
  auto* writing = static_cast<Writing*>(user);
  if ((condition & (G_IO_ERR | G_IO_HUP)) != 0) {
    return G_SOURCE_REMOVE;
  }
  const ssize_t count =
      write(fd, writing->data.data() + writing->sent, writing->data.size() - writing->sent);
  if (count > 0) {
    writing->sent += static_cast<std::size_t>(count);
  }
  const bool again = count >= 0 || errno == EAGAIN;
  return again && writing->sent < writing->data.size() ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
}

}  // namespace

struct ClipboardKeeper::Reading {
  ClipboardKeeper* keeper = nullptr;
  std::string mime;
  foundation::UniqueFd fd;
  std::string data;
  bool done = false;
  bool whole = false;
  foundation::Source source;

  // Takes what is there without blocking; true at the end.
  bool drain() {
    char buffer[65536];
    while (!done) {
      const ssize_t count = read(fd.get(), buffer, sizeof(buffer));
      if (count > 0) {
        if (data.size() + static_cast<std::size_t>(count) > kLargest) {
          done = true;
          whole = false;
        } else {
          data.append(buffer, static_cast<std::size_t>(count));
        }
        continue;
      }
      if (count < 0 && (errno == EAGAIN || errno == EINTR)) {
        return false;
      }
      done = true;
      whole = count == 0 && !data.empty();
    }
    return true;
  }
};

// A selection that the compositor offers, with what it kept.
struct ClipboardKeeper::Source : wlr_data_source {
  ClipboardKeeper* keeper = nullptr;
  std::map<std::string, std::string> data;

  static void send(wlr_data_source* source, const char* mime, std::int32_t fd) {
    const auto* self = static_cast<Source*>(source);
    const auto found = self->data.find(mime);
    if (found == self->data.end()) {
      ::close(fd);
      return;
    }
    fcntl(fd, F_SETFL, O_NONBLOCK);
    auto* writing = new Writing{found->second, 0, fd};
    GSource* out =
        g_unix_fd_source_new(fd, static_cast<GIOCondition>(G_IO_OUT | G_IO_ERR | G_IO_HUP));
    g_source_set_callback(out, G_SOURCE_FUNC(writeMore), writing, [](gpointer done) {
      auto* finished = static_cast<Writing*>(done);
      ::close(finished->fd);
      delete finished;
    });
    g_source_attach(out, g_main_context_get_thread_default());
    g_source_unref(out);
  }

  static void destroy(wlr_data_source* source) {
    auto* self = static_cast<Source*>(source);
    if (self->keeper && self->keeper->ownSource_ == source) {
      self->keeper->ownSource_ = nullptr;
    }
    delete self;
  }
};

ClipboardKeeper::ClipboardKeeper(foundation::MainLoop& loop, wl_display* display, wlr_seat* seat,
                                 FilesChanged filesChanged)
    : loop_(loop), display_(display), seat_(seat), filesChanged_(std::move(filesChanged)) {}

ClipboardKeeper::~ClipboardKeeper() {
  // The seat destroys the selection later, after this is gone.
  if (ownSource_) {
    static_cast<Source*>(ownSource_)->keeper = nullptr;
  }
}

void ClipboardKeeper::requested(wlr_data_source* source) {
  if (!source) {
    cleared_ = true;
  }
}

void ClipboardKeeper::changed() {
  wlr_data_source* source = seat_->selection_source;
  if (source && source == ownSource_) {
    return;
  }
  if (source) {
    ownSource_ = nullptr;
    ++generation_;
    held_.clear();
    readings_.clear();
    cleared_ = false;
    keep(source);
    announce();
    return;
  }
  // The client that filled it has gone, or it was cleared on purpose.
  ownSource_ = nullptr;
  for (const auto& reading : readings_) {
    reading->drain();
  }
  if (!cleared_) {
    for (const auto& reading : readings_) {
      if (reading->done && reading->whole) {
        held_[reading->mime] = reading->data;
      }
    }
  }
  readings_.clear();
  if (cleared_ || held_.empty()) {
    ++generation_;
    held_.clear();
    announce();
    return;
  }
  restoring_ = loop_.after(std::chrono::milliseconds(0), [this, generation = generation_] {
    restoring_.reset();
    restore(generation);
  });
}

void ClipboardKeeper::keep(wlr_data_source* source) {
  std::vector<std::string> offered;
  char** mimes = static_cast<char**>(source->mime_types.data);
  const std::size_t count = source->mime_types.size / sizeof(char*);
  for (std::size_t i = 0; i < count; ++i) {
    offered.emplace_back(mimes[i]);
  }
  if (std::find(offered.begin(), offered.end(), kSecretHint) != offered.end()) {
    return;
  }
  for (const char* mime : kKept) {
    if (std::find(offered.begin(), offered.end(), mime) == offered.end()) {
      continue;
    }
    int ends[2] = {-1, -1};
    if (pipe2(ends, O_CLOEXEC) != 0) {
      continue;
    }
    auto reading = std::make_unique<Reading>();
    reading->keeper = this;
    reading->mime = mime;
    reading->fd.reset(ends[0]);
    fcntl(ends[0], F_SETFL, O_NONBLOCK);
    // The source takes the writing end.
    wlr_data_source_send(source, mime, ends[1]);
    GSource* in = g_unix_fd_source_new(ends[0], static_cast<GIOCondition>(G_IO_IN | G_IO_HUP));
    GUnixFDSourceFunc readable = [](int, GIOCondition, gpointer user) -> gboolean {
      auto* each = static_cast<Reading*>(user);
      if (!each->drain()) {
        return G_SOURCE_CONTINUE;
      }
      // The reading may be destroyed by this.
      each->keeper->finished(*each);
      return G_SOURCE_REMOVE;
    };
    g_source_set_callback(in, G_SOURCE_FUNC(readable), reading.get(), nullptr);
    g_source_attach(in, loop_.context());
    reading->source.reset(in);
    readings_.push_back(std::move(reading));
  }
}

void ClipboardKeeper::finished(Reading&) {
  if (!std::all_of(readings_.begin(), readings_.end(),
                   [](const auto& reading) { return reading->done; })) {
    return;
  }
  for (const auto& reading : readings_) {
    if (reading->whole) {
      held_[reading->mime] = reading->data;
    }
  }
  readings_.clear();
  announce();
}

void ClipboardKeeper::restore(std::uint32_t generation) {
  if (generation != generation_ || seat_->selection_source || held_.empty()) {
    return;
  }
  own(held_);
}

void ClipboardKeeper::own(std::map<std::string, std::string> data) {
  static const wlr_data_source_impl impl = {
      .send = &Source::send,
      .accept = nullptr,
      .destroy = &Source::destroy,
      .dnd_drop = nullptr,
      .dnd_finish = nullptr,
      .dnd_action = nullptr,
  };
  auto* source = new Source();
  wlr_data_source_init(source, &impl);
  source->keeper = this;
  source->data = std::move(data);
  for (const auto& [mime, value] : source->data) {
    auto* added = static_cast<char**>(wl_array_add(&source->mime_types, sizeof(char*)));
    if (added) {
      *added = strdup(mime.c_str());
    }
  }
  ownSource_ = source;
  wlr_seat_set_selection(seat_, source, wl_display_next_serial(display_));
}

void ClipboardKeeper::offer(const foundation::FileSelection& selection) {
  std::string paths;
  for (const std::string& uri : selection.uris) {
    gchar* path = g_filename_from_uri(uri.c_str(), nullptr, nullptr);
    if (path) {
      paths += paths.empty() ? "" : "\n";
      paths += path;
      g_free(path);
    }
  }
  ++generation_;
  readings_.clear();
  cleared_ = false;
  held_ = {{foundation::kCopiedFilesType, foundation::copiedFilesText(selection)},
           {foundation::kUriListType, foundation::uriListText(selection)},
           {foundation::kCutType, selection.cut ? "1" : "0"},
           {"text/plain;charset=utf-8", paths},
           {"UTF8_STRING", paths}};
  own(held_);
  announce();
}

void ClipboardKeeper::clear(std::uint32_t generation) {
  if (generation != generation_) {
    return;
  }
  cleared_ = true;
  if (seat_->selection_source) {
    wlr_seat_set_selection(seat_, nullptr, wl_display_next_serial(display_));
    return;
  }
  ++generation_;
  held_.clear();
  announce();
}

void ClipboardKeeper::announce() {
  std::string files;
  if (const auto found = held_.find(foundation::kCopiedFilesType); found != held_.end()) {
    if (const auto selection = foundation::parseCopiedFiles(found->second)) {
      files = foundation::copiedFilesText(*selection);
    }
  } else if (const auto list = held_.find(foundation::kUriListType); list != held_.end()) {
    const auto cut = held_.find(foundation::kCutType);
    if (const auto selection = foundation::parseUriList(
            list->second, cut != held_.end() && cut->second.starts_with('1'))) {
      files = foundation::copiedFilesText(*selection);
    }
  }
  if (filesChanged_) {
    filesChanged_(generation_, files);
  }
}

}  // namespace veyrune::graphics
