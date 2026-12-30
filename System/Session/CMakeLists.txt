# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
pkg_check_modules(Session REQUIRED IMPORTED_TARGET gio-2.0 json-glib-1.0)
# Not through pam.pc, which would also need libaudit's development files.
find_library(PAM_LIBRARY pam REQUIRED)
pkg_check_modules(WaylandClient REQUIRED IMPORTED_TARGET wayland-client)
find_package(Threads REQUIRED)

# Where the session's files are installed; the files in Data/ name the same paths.
set(libexec_dir /usr/libexec/veyrune)

add_library(veyrune_session STATIC
  AccessScreen.cpp
  AccessSurface.cpp
  Config.cpp
  Greeter.cpp
  Greetd.cpp
  LockMachine.cpp
  LockService.cpp
  Pam.cpp)
add_library(Veyrune::Session ALIAS veyrune_session)
target_compile_features(veyrune_session PUBLIC cxx_std_20)
target_compile_definitions(veyrune_session PRIVATE G_LOG_DOMAIN="veyrune-session")
target_include_directories(veyrune_session PUBLIC "${PROJECT_SOURCE_DIR}/System")
target_link_libraries(veyrune_session
  PUBLIC Veyrune::Interface
  PRIVATE veyrune_warnings PkgConfig::Session ${PAM_LIBRARY} Threads::Threads)

add_executable(veyrune-session Main.cpp)
target_compile_definitions(veyrune-session PRIVATE
  G_LOG_DOMAIN="veyrune-session" VEYRUNE_LIBEXEC_DIR="${libexec_dir}")
target_link_libraries(veyrune-session
  PRIVATE veyrune_warnings Veyrune::Session Veyrune::Services PkgConfig::WaylandClient)

# Everything the veyrune-session package holds; install it with
# cmake --install BUILD --component veyrune-session. Nothing is enabled: greetd
# takes over only through veyrune-session-select.
function(install_session type destination)
  install(${type} ${ARGN} DESTINATION "${destination}" COMPONENT veyrune-session)
endfunction()
install(TARGETS veyrune-session RUNTIME DESTINATION "${libexec_dir}" COMPONENT veyrune-session)
install_session(PROGRAMS "${libexec_dir}"
  Data/veyrune-greeter-session Data/veyrune-session-services Data/veyrune-session-start)
install_session(PROGRAMS /usr/sbin Data/veyrune-session-select)
install_session(FILES /etc/veyrune Data/greetd.toml Data/session.ini)
install_session(FILES /etc/pam.d Data/veyrune-lock.pam RENAME veyrune-lock)
install_session(FILES /usr/lib/systemd/user
  Data/veyrune-session.target Data/veyrune-session.service Data/veyrune-shell.service
  Data/veyrune-keyboard.service)
install_session(FILES /usr/lib/systemd/system/greetd.service.d
  Data/greetd-veyrune.conf RENAME veyrune.conf)
install_session(FILES /usr/share/veyrune Data/logind-power-key.conf)
# The sound server must not start for the login screen's user: its WirePlumber
# would set the shared mixer to default volumes, which the session then adopts.
foreach(unit IN ITEMS pipewire.service pipewire.socket pipewire-pulse.service
    pipewire-pulse.socket wireplumber.service filter-chain.service)
  install_session(FILES /usr/lib/systemd/user/${unit}.d
    Data/greeter-audio.conf RENAME veyrune-greeter.conf)
endforeach()
# Defaults for what the session uses: the on-screen keyboard that opens by itself,
# the portal backend, and Chromium on Wayland with its input method.
install_session(FILES /usr/share/glib-2.0/schemas Data/50_veyrune-session.gschema.override)
install_session(FILES /usr/share/xdg-desktop-portal Data/veyrune-portals.conf)
install_session(FILES /etc/chromium.d Data/chromium-veyrune.sh RENAME veyrune)
