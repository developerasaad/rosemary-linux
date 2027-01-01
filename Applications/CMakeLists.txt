# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# First-party applications bundled with Veyrune: independent Wayland clients. They
# use the Toolkit, the Components and the services; they do not link the
# operating system's interface or its compositor.
pkg_check_modules(VTerm REQUIRED IMPORTED_TARGET vterm)

add_library(veyrune_application STATIC Shared/Application.cpp)
target_compile_features(veyrune_application PUBLIC cxx_std_20)
target_include_directories(veyrune_application PUBLIC
  "${PROJECT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/System")
target_link_libraries(veyrune_application
  PUBLIC Veyrune::Window Veyrune::Components
  PRIVATE veyrune_warnings)

add_executable(veyrune-settings
  Settings/DeviceScreens.cpp
  Settings/Main.cpp
  Settings/NetworkScreens.cpp
  Settings/Settings.cpp
  Settings/SystemScreens.cpp)
target_link_libraries(veyrune-settings
  PRIVATE veyrune_warnings veyrune_application Veyrune::SystemComponents)

add_executable(veyrune-terminal
  Terminal/Main.cpp
  Terminal/Pty.cpp
  Terminal/TerminalView.cpp)
target_link_libraries(veyrune-terminal
  PRIVATE veyrune_warnings veyrune_application Veyrune::Services PkgConfig::VTerm)

add_executable(veyrune-files
  Files/Components/FileList.cpp
  Files/Components/Thumbnails.cpp
  Files/Components/ToolButton.cpp
  Files/Files.cpp
  Files/Main.cpp
  Files/Screens/FolderScreen.cpp
  Files/Screens/PlacesScreen.cpp
  Files/Screens/PropertiesScreen.cpp
  Files/Screens/TransfersScreen.cpp)
target_link_libraries(veyrune-files
  PRIVATE veyrune_warnings veyrune_application Veyrune::SystemComponents)

install(TARGETS veyrune-files veyrune-settings veyrune-terminal
  RUNTIME DESTINATION "${VEYRUNE_LIBEXEC_DIR}" COMPONENT veyrune)
