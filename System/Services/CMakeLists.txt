# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
# Every system capability, each owned by one object, in its functional domain.
# Nothing here depends on the graphical components.
pkg_check_modules(Services REQUIRED IMPORTED_TARGET
  libnm libpulse libpulse-mainloop-glib polkit-agent-1 polkit-gobject-1
  json-glib-1.0 libcrypt)
find_library(PAM_LIBRARY pam REQUIRED)
find_package(Threads REQUIRED)
add_library(veyrune_services STATIC
  Applications/Applications.cpp
  Audio/Audio.cpp
  Authentication/Authorization.cpp
  Authentication/Greetd.cpp
  Authentication/LockMachine.cpp
  Authentication/Pam.cpp
  Authentication/Password.cpp
  Configuration/Preferences.cpp
  Configuration/Setup/Setup.cpp
  Configuration/SystemInfo.cpp
  Configuration/SystemSettings.cpp
  Configuration/Theme.cpp
  Display/Display.cpp
  Flashlight/Flashlight.cpp
  Mapping.cpp
  Network/Bluetooth.cpp
  Network/Network.cpp
  Notifications/Notifications.cpp
  Power/Login.cpp
  Power/Power.cpp
  Storage/Actions.cpp
  Storage/CopyFile.cpp
  Storage/Entry.cpp
  Storage/FileOperations.cpp
  Storage/Folder.cpp
  Storage/Journal.cpp
  Storage/Mounts.cpp
  Storage/Operation.cpp
  Storage/Paths.cpp
  Storage/Places.cpp
  Storage/Scheduler.cpp
  Storage/Server.cpp
  Storage/Transfer.cpp
  Storage/Trash.cpp
  Storage/Tree.cpp
  Storage/Volumes.cpp
  Storage/Wire.cpp)
add_library(Veyrune::Services ALIAS veyrune_services)
# The public headers need the standard library and Foundation only.
target_link_libraries(veyrune_services
  PUBLIC Veyrune::Foundation
  PRIVATE veyrune_warnings PkgConfig::Services ${PAM_LIBRARY} Threads::Threads)
target_compile_definitions(veyrune_services PRIVATE
  POLKIT_AGENT_I_KNOW_API_IS_SUBJECT_TO_CHANGE G_LOG_DOMAIN="veyrune-services")
# The privileged half of first-run setup, run by systemd for the login screen.
add_executable(veyrune-setup Configuration/Setup/Helper.cpp)
target_link_libraries(veyrune-setup
  PRIVATE veyrune_warnings Veyrune::Services PkgConfig::Services)
install(TARGETS veyrune-setup RUNTIME DESTINATION ${VEYRUNE_LIBEXEC_DIR} COMPONENT veyrune)

# The one writer of the device's theme, run by systemd for each request.
pkg_check_modules(Systemd REQUIRED IMPORTED_TARGET libsystemd)
add_executable(veyrune-theme Configuration/Theme/Helper.cpp)
target_link_libraries(veyrune-theme
  PRIVATE veyrune_warnings Veyrune::Services PkgConfig::Services PkgConfig::Systemd)
install(TARGETS veyrune-theme RUNTIME DESTINATION ${VEYRUNE_LIBEXEC_DIR} COMPONENT veyrune)

# The user's file operations, run by systemd for the session's D-Bus calls.
add_executable(veyrune-file-operations Storage/Main.cpp)
target_link_libraries(veyrune-file-operations
  PRIVATE veyrune_warnings Veyrune::Services PkgConfig::Services)
target_compile_definitions(veyrune-file-operations PRIVATE G_LOG_DOMAIN="veyrune-files")
install(TARGETS veyrune-file-operations RUNTIME DESTINATION ${VEYRUNE_LIBEXEC_DIR}
  COMPONENT veyrune)
