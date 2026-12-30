# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
# First-party applications bundled with Veyrune. They use the Toolkit and generic
# Components, and the Interface for the shared context of system services.
pkg_check_modules(VTerm REQUIRED IMPORTED_TARGET vterm)
add_library(veyrune_applications STATIC
  Settings/DeviceScreens.cpp
  Settings/NetworkScreens.cpp
  Settings/Settings.cpp
  Settings/SystemScreens.cpp
  Terminal/Pty.cpp
  Terminal/TerminalView.cpp)
add_library(Veyrune::Applications ALIAS veyrune_applications)
target_compile_features(veyrune_applications PUBLIC cxx_std_20)
target_include_directories(veyrune_applications PUBLIC
  "${PROJECT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/System")
target_link_libraries(veyrune_applications
  PUBLIC Veyrune::Interface
  PRIVATE veyrune_warnings PkgConfig::VTerm)
