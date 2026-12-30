# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
# Generic components built on the Toolkit. They know nothing of the system: an
# application may use them without the operating system's interface.
add_library(veyrune_components STATIC
  Controls.cpp
  Dialogs.cpp
  Keyboard.cpp
  Scrolling.cpp
  TextField.cpp
  Widgets.cpp)
add_library(Veyrune::Components ALIAS veyrune_components)
target_compile_features(veyrune_components PUBLIC cxx_std_20)
target_include_directories(veyrune_components PUBLIC "${PROJECT_SOURCE_DIR}/System")
target_link_libraries(veyrune_components
  PUBLIC Veyrune::Toolkit Veyrune::Icons
  PRIVATE veyrune_warnings)
