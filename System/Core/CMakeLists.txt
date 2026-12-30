# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
# The composition root: the one process that starts the services, the compositor
# and the graphical presentation, and orchestrates them.
add_executable(veyrune Main.cpp)
target_compile_features(veyrune PRIVATE cxx_std_20)
target_compile_definitions(veyrune PRIVATE
  G_LOG_DOMAIN="veyrune" VEYRUNE_LIBEXEC_DIR="${VEYRUNE_LIBEXEC_DIR}")
target_include_directories(veyrune PRIVATE "${PROJECT_SOURCE_DIR}/System")
target_link_libraries(veyrune
  PRIVATE veyrune_warnings Veyrune::Applications Veyrune::Compositor Veyrune::Icons
    Veyrune::Interface Veyrune::Services)
install(TARGETS veyrune RUNTIME DESTINATION "${VEYRUNE_LIBEXEC_DIR}" COMPONENT veyrune)
