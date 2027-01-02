# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause

# The compositor: wlroots for the Wayland protocols and KMS, Skia for the windows
# in transition. It starts the graphical interface as a client of its own.

pkg_check_modules(Wlroots REQUIRED IMPORTED_TARGET wlroots-0.18)
pkg_check_modules(CompositorSystem REQUIRED IMPORTED_TARGET
  egl glesv2 glib-2.0 gio-2.0 libdrm pixman-1 wayland-server xcb xcb-ewmh xcb-icccm xkbcommon)
pkg_get_variable(wayland_scanner wayland-scanner wayland_scanner)
pkg_get_variable(wayland_protocols wayland-protocols pkgdatadir)

# wlroots' headers include the server headers generated from these.
set(protocol_dir "${CMAKE_CURRENT_BINARY_DIR}/Protocols")
file(MAKE_DIRECTORY "${protocol_dir}")
set(protocol_headers)
foreach(xml
    "${wayland_protocols}/stable/xdg-shell/xdg-shell.xml"
    "${PROJECT_SOURCE_DIR}/System/Foundation/Protocols/wlr-layer-shell-unstable-v1.xml"
    "${PROJECT_SOURCE_DIR}/System/Foundation/Protocols/veyrune-interface-v1.xml"
    "${PROJECT_SOURCE_DIR}/System/Foundation/Protocols/veyrune-safe-area-v1.xml")
  get_filename_component(name "${xml}" NAME_WE)
  set(header "${protocol_dir}/${name}-protocol.h")
  add_custom_command(OUTPUT "${header}"
    COMMAND "${wayland_scanner}" server-header "${xml}" "${header}"
    DEPENDS "${xml}"
    VERBATIM)
  list(APPEND protocol_headers "${header}")
endforeach()

# The message signatures of Veyrune's own protocols, without the warnings of
# project code, which C does not take.
set(protocol_code)
foreach(name veyrune-interface-v1 veyrune-safe-area-v1)
  set(xml "${PROJECT_SOURCE_DIR}/System/Foundation/Protocols/${name}.xml")
  add_custom_command(OUTPUT "${protocol_dir}/${name}-protocol.c"
    COMMAND "${wayland_scanner}" private-code "${xml}" "${protocol_dir}/${name}-protocol.c"
    DEPENDS "${xml}"
    VERBATIM)
  list(APPEND protocol_code "${protocol_dir}/${name}-protocol.c")
endforeach()
add_library(veyrune_server_protocols STATIC ${protocol_code})
target_link_libraries(veyrune_server_protocols PUBLIC PkgConfig::CompositorSystem)

add_library(veyrune_compositor STATIC
  Compositor/BackPanel.cpp
  Compositor/BackdropBlur.cpp
  Compositor/Clipboard.cpp
  Compositor/Compositor.cpp
  Compositor/DragAndDrop.cpp
  Compositor/Gestures.cpp
  Compositor/InputMethod.cpp
  Compositor/InterfaceChannel.cpp
  Compositor/LayerRenderer.cpp
  Compositor/Layers.cpp
  Compositor/Lock.cpp
  Compositor/Navigation.cpp
  Compositor/Seat.cpp
  Compositor/Stage.cpp
  Compositor/SystemBars.cpp
  Compositor/Windows.cpp
  ${protocol_headers})
add_library(Veyrune::Compositor ALIAS veyrune_compositor)
target_compile_features(veyrune_compositor PUBLIC cxx_std_20)
# The default G_LOG_DOMAIN is a C cast, which the warning set rejects. Without
# EGL_NO_X11 the EGL headers include Xlib and its macros.
target_compile_definitions(veyrune_compositor PRIVATE
  G_LOG_DOMAIN="veyrune-compositor" EGL_NO_X11 WLR_USE_UNSTABLE)
target_include_directories(veyrune_compositor
  PUBLIC "${PROJECT_SOURCE_DIR}/System")
target_include_directories(veyrune_compositor SYSTEM PRIVATE "${protocol_dir}")
target_link_libraries(veyrune_compositor
  PUBLIC Veyrune::Foundation Veyrune::Skia
  PRIVATE veyrune_warnings veyrune_server_protocols PkgConfig::Wlroots PkgConfig::CompositorSystem)
