# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause

# The system's screens and the one graphical process that shows them.
pkg_check_modules(VTerm REQUIRED IMPORTED_TARGET vterm)

add_executable(veyrune
  Clock.cpp
  Images.cpp
  Indicators.cpp
  Main.cpp
  NetworkList.cpp
  NotificationList.cpp
  Presentation.cpp
  Views.cpp
  Home/Home.cpp
  LockScreen/LockScreen.cpp
  Notifications/Banner.cpp
  PowerMenu/PowerMenu.cpp
  QuickSettings/QuickSettings.cpp
  Settings/DeviceScreens.cpp
  Settings/NetworkScreens.cpp
  Settings/Settings.cpp
  Settings/SystemScreens.cpp
  SetupAssistant/SetupAssistant.cpp
  StatusBar/StatusBar.cpp
  Terminal/Pty.cpp
  Terminal/TerminalView.cpp
  VolumePanel/VolumePanel.cpp)
target_compile_features(veyrune PRIVATE cxx_std_20)
target_compile_definitions(veyrune PRIVATE
  G_LOG_DOMAIN="veyrune" VEYRUNE_LIBEXEC_DIR="${VEYRUNE_LIBEXEC_DIR}")
target_include_directories(veyrune PRIVATE "${PROJECT_SOURCE_DIR}/System")
target_link_libraries(veyrune
  PRIVATE veyrune_warnings Veyrune::Compositor Veyrune::Icons Veyrune::Interface
    Veyrune::Services PkgConfig::VTerm)
install(TARGETS veyrune RUNTIME DESTINATION "${VEYRUNE_LIBEXEC_DIR}" COMPONENT veyrune)
