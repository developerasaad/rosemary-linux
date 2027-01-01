// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// A list of files that follows the filesystem: one folder, the Trash or the
// recently used files. It is read on a worker thread and read again when what
// it watches changes, whoever changed it.

#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Foundation/MainLoop.h"
#include "Foundation/Signal.h"
#include "Services/Storage/Entry.h"

namespace veyrune::services {

class Folder {
 public:
  enum class Kind { Directory, Trash, Recent };
  // uri is the folder's, for a directory; the others need none.
  Folder(foundation::MainLoop& loop, Kind kind, std::string uri = {});
  Folder(const Folder&) = delete;
  Folder& operator=(const Folder&) = delete;
  ~Folder();

  Kind kind() const;
  const std::string& uri() const;
  // Nothing until first read.
  const std::optional<FolderContents>& contents() const;
  Signal& changed();
  void reload();

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::services
