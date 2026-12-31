# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause

# The session's lifecycle, and the compositor process that enforces it: the core
# decides, the compositor shows and hides, and the interface draws as its client.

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
  PRIVATE veyrune_warnings Veyrune::Compositor Veyrune::Core)

install(TARGETS veyrune RUNTIME DESTINATION "${VEYRUNE_LIBEXEC_DIR}" COMPONENT veyrune)
