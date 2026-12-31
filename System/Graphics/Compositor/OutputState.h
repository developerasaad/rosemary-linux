// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The one output that shows the system. Internal to the compositor.
#pragma once

#include "Graphics/Compositor/Listener.h"
#include "Graphics/Compositor/Wlroots.h"

namespace veyrune::graphics {

struct OutputState {
  wlr_output* output = nullptr;
  wlr_scene_output* sceneOutput = nullptr;
  Listener frame;
  Listener requestState;
  Listener present;
  Listener destroy;
};

}  // namespace veyrune::graphics
