# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause

# The integrated compositor: wlroots for the Wayland protocols and KMS, Skia for
# the layers of the built-in interface.
pkg_check_modules(Wlroots REQUIRED IMPORTED_TARGET wlroots-0.18)
pkg_check_modules(CompositorSystem REQUIRED IMPORTED_TARGET
  egl glesv2 glib-2.0 gio-2.0 libdrm pixman-1 wayland-server xcb xcb-ewmh xcb-icccm xkbcommon)
pkg_get_variable(wayland_scanner wayland-scanner wayland_scanner)
pkg_get_variable(wayland_protocols wayland-protocols pkgdatadir)

# wlroots' xdg-shell header includes the server header generated from this.
set(protocol_dir "${CMAKE_CURRENT_BINARY_DIR}/Protocols")
file(MAKE_DIRECTORY "${protocol_dir}")
set(xdg_shell "${wayland_protocols}/stable/xdg-shell/xdg-shell.xml")
add_custom_command(OUTPUT "${protocol_dir}/xdg-shell-protocol.h"
  COMMAND "${wayland_scanner}" server-header "${xdg_shell}" "${protocol_dir}/xdg-shell-protocol.h"
  DEPENDS "${xdg_shell}"
  VERBATIM)

add_library(veyrune_compositor STATIC
  Compositor/Compositor.cpp
  Compositor/LayerRenderer.cpp
  Compositor/Seat.cpp
  Compositor/Windows.cpp
  "${protocol_dir}/xdg-shell-protocol.h")
add_library(Veyrune::Compositor ALIAS veyrune_compositor)
target_compile_features(veyrune_compositor PUBLIC cxx_std_20)
# The default G_LOG_DOMAIN is a C cast, which the warning set rejects. Without
# EGL_NO_X11 the EGL headers include Xlib and its macros.
target_compile_definitions(veyrune_compositor PRIVATE
  G_LOG_DOMAIN="veyrune-compositor" EGL_NO_X11 WLR_USE_UNSTABLE)
target_include_directories(veyrune_compositor
  PUBLIC "${PROJECT_SOURCE_DIR}/System"
  PRIVATE "${protocol_dir}")
target_link_libraries(veyrune_compositor
  PUBLIC Veyrune::Foundation Veyrune::Skia
  PRIVATE veyrune_warnings PkgConfig::Wlroots PkgConfig::CompositorSystem)
