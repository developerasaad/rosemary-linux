// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

namespace veyrune::services {

// Who uses a service. The system's process answers for the session: it holds the
// agents and owns the bus names. An application only reads and asks.
enum class Role { System, Application };

}  // namespace veyrune::services
