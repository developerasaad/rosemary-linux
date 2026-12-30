# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause

# The graphical primitives of every screen: components, layout, typography, theme,
# animation, presentation and icons.
pkg_check_modules(Xkbcommon REQUIRED IMPORTED_TARGET xkbcommon)

add_library(veyrune_interface STATIC
  Animation/Animator.cpp
  Components/Controls.cpp
  Components/Gestures.cpp
  Components/Glyphs.cpp
  Components/Keyboard.cpp
  Components/Scrolling.cpp
  Components/Shapes.cpp
  Components/TextField.cpp
  Components/View.cpp
  Components/Widgets.cpp
  Layout/Layouts.cpp
  Presentation/Dialogs.cpp
  Presentation/Scene.cpp
  Presentation/ScreenStack.cpp
  Presentation/Transient.cpp
  Theme/Appearance.cpp
  Theme/Wallpaper.cpp
  Typography/Text.cpp)
add_library(Veyrune::Interface ALIAS veyrune_interface)
target_compile_features(veyrune_interface PUBLIC cxx_std_20)
target_include_directories(veyrune_interface PUBLIC "${PROJECT_SOURCE_DIR}/System")
target_link_libraries(veyrune_interface
  PUBLIC Veyrune::Foundation Veyrune::Skia PkgConfig::Xkbcommon
  PRIVATE veyrune_warnings)

add_subdirectory(Icons)
