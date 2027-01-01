// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Copying one regular file's content into a staging file, in steps that can be
// stopped and later continued from the offset reached.

#pragma once

#include <cstdint>
#include <string>

#include "Services/Storage/Progress.h"

namespace veyrune::services {

enum class CopyStop {
  Done,
  Paused,     // at offset; the staging file holds that much
  Cancelled,  // the staging file is left for the caller to remove
  Changed,    // the source is no longer what was planned
  Failed,     // error holds errno
};

// What the source looked like when it was planned; a copy is of exactly this.
struct SourceState {
  std::uint64_t device = 0;
  std::uint64_t inode = 0;
  std::uint64_t size = 0;
  std::int64_t modifiedSeconds = 0;
  std::int64_t modifiedNanoseconds = 0;
  bool operator==(const SourceState&) const = default;
};

struct CopyResult {
  CopyStop stop = CopyStop::Done;
  std::uint64_t offset = 0;  // bytes that the staging file holds
  int error = 0;
};

// Copies source, which must still match state, into staging from offset: a new
// file at offset 0, else the existing one cut back to offset. Bytes copied are
// added to progress. A finished copy has the source's mode (without set-user-ID
// bits) and modification time.
CopyResult copyFile(const std::string& source, const SourceState& state, const std::string& staging,
                    std::uint64_t offset, const TransferControl& control,
                    TransferProgress& progress);

// The state of a regular file, following no link; false if it is not one.
bool sourceState(const std::string& path, SourceState& state);

}  // namespace veyrune::services
