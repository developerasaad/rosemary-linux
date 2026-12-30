# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
pkg_check_modules(Services REQUIRED IMPORTED_TARGET
  gio-2.0 gio-unix-2.0 libnm libpulse libpulse-mainloop-glib polkit-agent-1 polkit-gobject-1)
find_package(Threads REQUIRED)
add_library(veyrune_services STATIC
  Applications.cpp
  Audio.cpp
  Authorization.cpp
  Bluetooth.cpp
  Display.cpp
  Gio.cpp
  Login.cpp
  Mapping.cpp
  Network.cpp
  Notifications.cpp
  OnScreenKeyboard.cpp
  Power.cpp
  Text.cpp)
add_library(Veyrune::Services ALIAS veyrune_services)
# The public headers need the standard library and Foundation only.
target_link_libraries(veyrune_services
  PUBLIC Veyrune::Foundation
  PRIVATE veyrune_warnings PkgConfig::Services Threads::Threads)
target_compile_definitions(veyrune_services PRIVATE POLKIT_AGENT_I_KNOW_API_IS_SUBJECT_TO_CHANGE)
