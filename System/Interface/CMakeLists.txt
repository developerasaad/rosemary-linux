# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
# The operating system's graphical experience: the root presentation, the screens
# it composes, and the system components. Applications do not use this library.
pkg_check_modules(Xkbcommon REQUIRED IMPORTED_TARGET xkbcommon)
add_subdirectory(Toolkit)
add_subdirectory(Components)
add_library(veyrune_interface STATIC
  Components/ApplicationHeader.cpp
  Components/Indicators.cpp
  Components/Network/NetworkList.cpp
  Components/Notifications/Banner.cpp
  Components/Notifications/NotificationList.cpp
  Components/PowerMenu.cpp
  Components/QuickSettings/NetworkContent.cpp
  Components/QuickSettings/QuickSettings.cpp
  Components/StatusBar.cpp
  Components/VolumePanel.cpp
  Presentation.cpp
  Presentation/Clock.cpp
  Presentation/Views.cpp
  Screens/Home/Home.cpp
  Screens/LockScreen/LockScreen.cpp
  Screens/SetupAssistant/SetupAssistant.cpp)
add_library(Veyrune::Interface ALIAS veyrune_interface)
target_compile_features(veyrune_interface PUBLIC cxx_std_20)
target_include_directories(veyrune_interface PUBLIC "${PROJECT_SOURCE_DIR}/System")
target_link_libraries(veyrune_interface
  PUBLIC Veyrune::Components Veyrune::Core Veyrune::Services
  PRIVATE veyrune_warnings PkgConfig::Xkbcommon)
