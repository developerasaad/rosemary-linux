# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause

pkg_check_modules(GObject REQUIRED IMPORTED_TARGET gobject-2.0)

add_library(veyrune_foundation STATIC MainLoop.cpp SignalConnection.cpp)
add_library(Veyrune::Foundation ALIAS veyrune_foundation)
target_compile_features(veyrune_foundation PUBLIC cxx_std_20)
target_include_directories(veyrune_foundation PUBLIC "${PROJECT_SOURCE_DIR}/System")
target_link_libraries(veyrune_foundation
  PUBLIC PkgConfig::GObject
  PRIVATE veyrune_warnings)
