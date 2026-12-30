# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
# Mechanisms for building graphical interfaces: views, layout, animation, input,
# typography, theme, rendering primitives and the icon pipeline. Nothing here
# depends on Components, Screens or the system's presentation.
add_library(veyrune_toolkit STATIC
  Animation/Animator.cpp
  Input.cpp
  Layout/Layouts.cpp
  Scene.cpp
  ScreenStack.cpp
  Shapes.cpp
  Theme/Appearance.cpp
  Theme/Wallpaper.cpp
  Transient.cpp
  Typography/Text.cpp
  View.cpp)
add_library(Veyrune::Toolkit ALIAS veyrune_toolkit)
target_compile_features(veyrune_toolkit PUBLIC cxx_std_20)
target_include_directories(veyrune_toolkit PUBLIC "${PROJECT_SOURCE_DIR}/System")
target_link_libraries(veyrune_toolkit
  PUBLIC Veyrune::Foundation Veyrune::Compositor Veyrune::Skia
  PRIVATE veyrune_warnings PkgConfig::Xkbcommon)
add_subdirectory(Icons)
