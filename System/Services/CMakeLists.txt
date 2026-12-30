# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause

# Every system capability, each owned by one object, and authentication. Nothing
# here depends on the graphical components.
pkg_check_modules(Services REQUIRED IMPORTED_TARGET
  gio-2.0 gio-unix-2.0 libnm libpulse libpulse-mainloop-glib polkit-agent-1 polkit-gobject-1
  json-glib-1.0 libcrypt)
find_library(PAM_LIBRARY pam REQUIRED)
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
  Power.cpp
  Preferences.cpp
  SystemInfo.cpp
  SystemSettings.cpp
  Text.cpp
  Authentication/Greetd.cpp
  Authentication/LockMachine.cpp
  Authentication/Pam.cpp
  Authentication/Password.cpp
  Setup/Setup.cpp)
add_library(Veyrune::Services ALIAS veyrune_services)
# The public headers need the standard library and Foundation only.
target_link_libraries(veyrune_services
  PUBLIC Veyrune::Foundation
  PRIVATE veyrune_warnings PkgConfig::Services ${PAM_LIBRARY} Threads::Threads)
target_compile_definitions(veyrune_services PRIVATE
  POLKIT_AGENT_I_KNOW_API_IS_SUBJECT_TO_CHANGE G_LOG_DOMAIN="veyrune-services")

# The privileged half of first-run setup, run by systemd for the login screen.
add_executable(veyrune-setup Setup/Helper.cpp)
target_link_libraries(veyrune-setup
  PRIVATE veyrune_warnings Veyrune::Services PkgConfig::Services)
install(TARGETS veyrune-setup RUNTIME DESTINATION ${VEYRUNE_LIBEXEC_DIR} COMPONENT veyrune)
