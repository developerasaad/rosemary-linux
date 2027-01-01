# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
# Shared low-level mechanisms: the GLib main loop, signal connections, GIO wrappers
# for the services, and text helpers.
pkg_check_modules(GObject REQUIRED IMPORTED_TARGET gobject-2.0 gio-2.0 gio-unix-2.0)
add_library(veyrune_foundation STATIC
  Animator.cpp
  DisplayConfig.cpp
  FileSelection.cpp
  Gio.cpp
  MainLoop.cpp
  SignalConnection.cpp
  Text.cpp)
add_library(Veyrune::Foundation ALIAS veyrune_foundation)
target_compile_features(veyrune_foundation PUBLIC cxx_std_20)
target_include_directories(veyrune_foundation PUBLIC "${PROJECT_SOURCE_DIR}/System")
target_link_libraries(veyrune_foundation
  PUBLIC PkgConfig::GObject
  PRIVATE veyrune_warnings)
