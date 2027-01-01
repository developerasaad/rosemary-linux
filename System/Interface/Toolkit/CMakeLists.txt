# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
# Mechanisms for building graphical interfaces: views, layout, animation, input,
# typography, theme, rendering primitives and the icon pipeline. Nothing here
# depends on Components, Screens or the system's presentation.
add_library(veyrune_toolkit STATIC
  Backdrop.cpp
  Drag.cpp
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
  PUBLIC Veyrune::Foundation Veyrune::Skia
  PRIVATE veyrune_warnings PkgConfig::Xkbcommon)
add_subdirectory(Icons)

# The Wayland client side of the Toolkit: a window of its own for applications,
# and the surfaces of the system's interface.
pkg_check_modules(Client REQUIRED IMPORTED_TARGET
  egl glesv2 glib-2.0 wayland-client wayland-egl xkbcommon)
pkg_get_variable(wayland_scanner wayland-scanner wayland_scanner)
pkg_get_variable(wayland_protocols wayland-protocols pkgdatadir)
set(protocol_dir "${CMAKE_CURRENT_BINARY_DIR}/Protocols")
file(MAKE_DIRECTORY "${protocol_dir}")
set(protocol_sources)
set(protocols_of_veyrune "${PROJECT_SOURCE_DIR}/System/Foundation/Protocols")
foreach(xml
    "${wayland_protocols}/stable/xdg-shell/xdg-shell.xml"
    "${wayland_protocols}/stable/viewporter/viewporter.xml"
    "${wayland_protocols}/staging/ext-session-lock/ext-session-lock-v1.xml"
    "${wayland_protocols}/staging/fractional-scale/fractional-scale-v1.xml"
    "${wayland_protocols}/staging/xdg-activation/xdg-activation-v1.xml"
    "${wayland_protocols}/unstable/text-input/text-input-unstable-v3.xml"
    "${protocols_of_veyrune}/input-method-unstable-v2.xml"
    "${protocols_of_veyrune}/veyrune-interface-v1.xml"
    "${protocols_of_veyrune}/veyrune-safe-area-v1.xml"
    "${protocols_of_veyrune}/virtual-keyboard-unstable-v1.xml"
    "${protocols_of_veyrune}/wlr-layer-shell-unstable-v1.xml")
  get_filename_component(name "${xml}" NAME_WE)
  add_custom_command(
    OUTPUT "${protocol_dir}/${name}-client-protocol.h" "${protocol_dir}/${name}-protocol.c"
    COMMAND "${wayland_scanner}" client-header "${xml}" "${protocol_dir}/${name}-client-protocol.h"
    COMMAND "${wayland_scanner}" private-code "${xml}" "${protocol_dir}/${name}-protocol.c"
    DEPENDS "${xml}"
    VERBATIM)
  list(APPEND protocol_sources "${protocol_dir}/${name}-protocol.c")
endforeach()
add_library(veyrune_protocols STATIC ${protocol_sources})
target_include_directories(veyrune_protocols SYSTEM PUBLIC "${protocol_dir}")
target_link_libraries(veyrune_protocols PUBLIC PkgConfig::Client)
add_library(veyrune_window STATIC Display.cpp Surface.cpp Window.cpp)
add_library(Veyrune::Window ALIAS veyrune_window)
target_compile_definitions(veyrune_window PRIVATE G_LOG_DOMAIN="veyrune-window" EGL_NO_X11)
target_link_libraries(veyrune_window
  PUBLIC Veyrune::Toolkit
  PRIVATE veyrune_warnings veyrune_protocols)
