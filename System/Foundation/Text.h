// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace veyrune::services {

enum class Newlines { Remove, Keep };

// Text from outside the system, such as a network name or a notification, made
// safe to show: valid UTF-8 of at most maxBytes, with control characters turned
// into spaces and direction overrides removed.
std::string displayText(std::string_view raw, std::size_t maxBytes,
                        Newlines newlines = Newlines::Remove);

}  // namespace veyrune::services
