// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// What a control is, is called and is set to: the basis for accessibility.
#pragma once

#include <optional>
#include <string>

#include "include/core/SkRect.h"

namespace veyrune::toolkit {

enum class Role {
  None,
  Text,
  Image,
  Button,
  Toggle,
  Slider,
  TextField,
  List,
  ListItem,
  Keyboard,
  Key,
};

// Whether a user acts on a control of this role by touching it.
constexpr bool isInteractive(Role role) {
  return role == Role::Button || role == Role::Toggle || role == Role::Slider ||
         role == Role::TextField || role == Role::ListItem || role == Role::Key;
}

struct Semantics {
  Role role = Role::None;
  std::string label = {};
  std::string value = {};  // never the text of a password
  std::optional<bool> checked = std::nullopt;
  bool enabled = true;
  bool focused = false;
};

struct SemanticNode {
  Semantics semantics;
  SkRect bounds;  // the touch target, in surface coordinates
};

}  // namespace veyrune::toolkit
