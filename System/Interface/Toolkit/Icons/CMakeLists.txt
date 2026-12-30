# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
# The icon pipeline: the Icon_Resolver, the Vetrio icon set, raster loading and the
# glyphs of the built-in controls.
pkg_check_modules(Rsvg REQUIRED IMPORTED_TARGET librsvg-2.0 cairo)
find_package(Threads REQUIRED)
add_library(veyrune_icons STATIC
  Glyphs.cpp
  Images.cpp
  Loader.cpp
  Raster.cpp
  Resolver.cpp
  Vetrio.cpp)
add_library(Veyrune::Icons ALIAS veyrune_icons)
target_compile_definitions(veyrune_icons PRIVATE G_LOG_DOMAIN="veyrune-icons")
target_link_libraries(veyrune_icons
  PUBLIC Veyrune::Toolkit
  PRIVATE veyrune_warnings PkgConfig::Rsvg Threads::Threads)
