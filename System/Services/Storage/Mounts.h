// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Where filesystems that hold user data are mounted, as /proc/self/mounts says.

#pragma once

#include <string>
#include <vector>

namespace veyrune::services {

// The mount points of disk filesystems: no pseudo or network ones.
std::vector<std::string> dataMounts();
// Whether path is the root of a mounted filesystem.
bool isMountPoint(const std::string& path);

}  // namespace veyrune::services
