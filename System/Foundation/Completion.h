// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>

#include "Foundation/Result.h"

namespace veyrune::services {

// The outcome of an action on a service, delivered later on the loop's thread. It
// is not delivered if the service is destroyed first. A service never shows a
// state it has not confirmed, so after a failure it emits its change signal and
// its snapshot holds the actual state.
using Completion = std::function<void(const foundation::Result<void>&)>;

}  // namespace veyrune::services
