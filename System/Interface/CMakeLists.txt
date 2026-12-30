# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause

add_library(veyrune_interface STATIC
  Animator.cpp
  Appearance.cpp
  Controls.cpp
  Gestures.cpp
  Keyboard.cpp
  Layouts.cpp
  Scene.cpp
  Scrolling.cpp
  Shapes.cpp
  Text.cpp
  TextField.cpp
  View.cpp)
add_library(Veyrune::Interface ALIAS veyrune_interface)
target_compile_features(veyrune_interface PUBLIC cxx_std_20)
target_include_directories(veyrune_interface PUBLIC "${PROJECT_SOURCE_DIR}/System")
target_link_libraries(veyrune_interface
  PUBLIC Veyrune::Graphics
  PRIVATE veyrune_warnings)
