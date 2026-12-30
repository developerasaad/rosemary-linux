# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# The Icon_Resolver: the images that the owners of views hand to them.
pkg_check_modules(Rsvg REQUIRED IMPORTED_TARGET librsvg-2.0 cairo)
find_package(Threads REQUIRED)

add_library(veyrune_icons STATIC
  Loader.cpp
  Raster.cpp
  Resolver.cpp
  Vetrio.cpp)
add_library(Veyrune::Icons ALIAS veyrune_icons)
target_compile_definitions(veyrune_icons PRIVATE G_LOG_DOMAIN="veyrune-icons")
target_link_libraries(veyrune_icons
  PUBLIC Veyrune::Interface
  PRIVATE veyrune_warnings PkgConfig::Rsvg Threads::Threads)
