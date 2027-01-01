// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// How one of Veyrune's applications is asked to show something: the "present"
// action of its GApplication, with the destination, empty to keep what is shown,
// and an activation token. The application shows the destination before it comes
// to the front, so that what was asked for is what appears.
#pragma once
#include <string>
#include <string_view>

namespace veyrune::foundation {

inline constexpr const char* kPresentAction = "present";
inline constexpr const char* kPresentType = "(ss)";

// Where a GApplication of this id exports its actions.
inline std::string applicationObjectPath(std::string_view id) {
  std::string path = "/";
  for (const char c : id) {
    path += c == '.' ? '/' : c == '-' ? '_' : c;
  }
  return path;
}

}  // namespace veyrune::foundation
