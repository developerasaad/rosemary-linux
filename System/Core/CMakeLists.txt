# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# The composition root: the core owns the services and the system lifecycle, and
# the one process starts it with the compositor and the graphical presentation.
add_library(veyrune_core STATIC Core.cpp)
add_library(Veyrune::Core ALIAS veyrune_core)
target_compile_features(veyrune_core PUBLIC cxx_std_20)
target_include_directories(veyrune_core PUBLIC "${PROJECT_SOURCE_DIR}/System")
target_link_libraries(veyrune_core
  PUBLIC Veyrune::Services
  PRIVATE veyrune_warnings)
add_executable(veyrune Main.cpp)
target_compile_features(veyrune PRIVATE cxx_std_20)
target_compile_definitions(veyrune PRIVATE
  G_LOG_DOMAIN="veyrune" VEYRUNE_LIBEXEC_DIR="${VEYRUNE_LIBEXEC_DIR}")
target_include_directories(veyrune PRIVATE "${PROJECT_SOURCE_DIR}/System")
target_link_libraries(veyrune
  PRIVATE veyrune_warnings Veyrune::Applications Veyrune::Compositor Veyrune::Core
    Veyrune::Icons Veyrune::Interface Veyrune::Services)
install(TARGETS veyrune RUNTIME DESTINATION "${VEYRUNE_LIBEXEC_DIR}" COMPONENT veyrune)
