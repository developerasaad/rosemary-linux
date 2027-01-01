// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The one clipboard of the seat, kept past the client that filled it: its text
// and file formats are read when it is set and offered again if the client goes
// while it is still the selection. Secrets that their client marks are never
// read, and nothing older than the current selection is kept.
//
// The interface, which has no keyboard focus to read the clipboard with, is told
// only what files it holds, and may put files on it.

#pragma once

#include <wayland-server-core.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Foundation/FileSelection.h"
#include "Foundation/MainLoop.h"
#include "Foundation/UniqueFd.h"

struct wlr_data_source;
struct wlr_seat;

namespace veyrune::graphics {

class ClipboardKeeper {
 public:
  // filesChanged is called when the files on the clipboard change, with the
  // generation of the selection and x-special/gnome-copied-files text, empty for
  // a selection that holds no files.
  using FilesChanged = std::function<void(std::uint32_t generation, const std::string& files)>;
  ClipboardKeeper(foundation::MainLoop& loop, wl_display* display, wlr_seat* seat,
                  FilesChanged filesChanged);
  ClipboardKeeper(const ClipboardKeeper&) = delete;
  ClipboardKeeper& operator=(const ClipboardKeeper&) = delete;
  ~ClipboardKeeper();

  // A client asks to set the selection; a null source clears it on purpose.
  void requested(wlr_data_source* source);
  // The seat's selection changed.
  void changed();
  // Puts files on the clipboard on the interface's behalf.
  void offer(const foundation::FileSelection& selection);
  // Empties the clipboard if it is still the selection of this generation.
  void clear(std::uint32_t generation);
  // Tells the files again, as to an interface that has just started.
  void announce();

 private:
  struct Reading;
  struct Source;
  // Starts reading the formats of a client's selection.
  void keep(wlr_data_source* source);
  void finished(Reading& reading);
  // Puts what was kept back on the seat.
  void restore(std::uint32_t generation);
  // Offers data as the selection.
  void own(std::map<std::string, std::string> data);

  foundation::MainLoop& loop_;
  wl_display* display_;
  wlr_seat* seat_;
  FilesChanged filesChanged_;
  std::uint32_t generation_ = 0;
  std::map<std::string, std::string> held_;  // by MIME type, of this generation
  std::vector<std::unique_ptr<Reading>> readings_;
  wlr_data_source* ownSource_ = nullptr;  // the seat's, while it is ours
  bool cleared_ = false;                  // on purpose, so nothing comes back
  foundation::Source restoring_;
};

}  // namespace veyrune::graphics
