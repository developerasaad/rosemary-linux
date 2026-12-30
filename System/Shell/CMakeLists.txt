# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
pkg_check_modules(Shell REQUIRED IMPORTED_TARGET gio-2.0)

add_library(veyrune_shell STATIC
  Banner.cpp
  Bars.cpp
  Clock.cpp
  ControlCenter.cpp
  Home.cpp
  Images.cpp
  Indicators.cpp
  Navigation.cpp
  Prompt.cpp
  Shell.cpp
  Switcher.cpp
  Window.cpp)
add_library(Veyrune::Shell ALIAS veyrune_shell)
target_compile_features(veyrune_shell PUBLIC cxx_std_20)
target_compile_definitions(veyrune_shell PRIVATE G_LOG_DOMAIN="veyrune-shell")
target_include_directories(veyrune_shell PUBLIC "${PROJECT_SOURCE_DIR}/System")
target_link_libraries(veyrune_shell
  PUBLIC Veyrune::Interface Veyrune::Icons Veyrune::Services
  PRIVATE veyrune_warnings PkgConfig::Shell)

add_executable(veyrune-shell Main.cpp)
target_compile_definitions(veyrune-shell PRIVATE G_LOG_DOMAIN="veyrune-shell")
target_link_libraries(veyrune-shell PRIVATE veyrune_warnings Veyrune::Shell)

# What the veyrune-shell package holds; install it with
# cmake --install BUILD --component veyrune-shell. Its unit is the session's.
install(TARGETS veyrune-shell RUNTIME DESTINATION /usr/libexec/veyrune COMPONENT veyrune-shell)
