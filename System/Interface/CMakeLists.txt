# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
# The operating system's graphical experience: the root presentation, the screens
# it composes, and the system components. Applications do not use this library.
pkg_check_modules(Xkbcommon REQUIRED IMPORTED_TARGET xkbcommon)
add_subdirectory(Toolkit)
add_subdirectory(Components)
# The system components that Settings shows as well: they need the services, not
# the operating system's interface.
add_library(veyrune_system_components STATIC
  Components/Indicators.cpp
  Components/Network/NetworkList.cpp
  Components/Notifications/NotificationList.cpp
  Components/Notifications/TransferCard.cpp
  Components/Transfers/ConflictWatch.cpp
  Components/Transfers/FileActions.cpp
  Components/Transfers/FileCommands.cpp
  Components/Transfers/OperationRow.cpp)
add_library(Veyrune::SystemComponents ALIAS veyrune_system_components)
target_compile_features(veyrune_system_components PUBLIC cxx_std_20)
target_link_libraries(veyrune_system_components
  PUBLIC Veyrune::Components Veyrune::Services
  PRIVATE veyrune_warnings)

add_library(veyrune_interface STATIC
  Components/NavigationBar.cpp
  Components/Notifications/Banner.cpp
  Components/Notifications/NotificationPanel.cpp
  Components/PowerMenu.cpp
  Components/QuickSettings/NetworkContent.cpp
  Components/QuickSettings/QuickSettings.cpp
  Components/Shade.cpp
  Components/QuickSettings/Tile.cpp
  Components/StatusBar.cpp
  Components/VolumePanel.cpp
  Presentation.cpp
  Presentation/Activation.cpp
  Presentation/Clock.cpp
  Presentation/CompositorLink.cpp
  Presentation/InputMethod.cpp
  Presentation/Views.cpp
  Screens/Home/Home.cpp
  Screens/LockScreen/LockScreen.cpp
  Screens/Recents/Recents.cpp
  Screens/SetupAssistant/SetupAssistant.cpp)
add_library(Veyrune::Interface ALIAS veyrune_interface)
target_compile_features(veyrune_interface PUBLIC cxx_std_20)
target_include_directories(veyrune_interface PUBLIC "${PROJECT_SOURCE_DIR}/System")
target_link_libraries(veyrune_interface
  PUBLIC Veyrune::SystemComponents Veyrune::Window
  PRIVATE veyrune_warnings veyrune_protocols PkgConfig::Xkbcommon)

# The interface is a process of its own, which the compositor starts.
add_executable(veyrune-interface Main.cpp)
target_compile_features(veyrune-interface PRIVATE cxx_std_20)
target_compile_definitions(veyrune-interface PRIVATE
  G_LOG_DOMAIN="veyrune-interface" VEYRUNE_LIBEXEC_DIR="${VEYRUNE_LIBEXEC_DIR}")
target_link_libraries(veyrune-interface PRIVATE veyrune_warnings Veyrune::Interface)
install(TARGETS veyrune-interface RUNTIME DESTINATION "${VEYRUNE_LIBEXEC_DIR}"
  COMPONENT veyrune)
