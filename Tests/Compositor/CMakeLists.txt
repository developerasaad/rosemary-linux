# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Session lock tests of the patched compositor, a project of its own so that it
# needs nothing else of the repository. Build/test-compositor.sh builds it.
# PROTOCOL_FILES lists the protocol XML files of the test client.
cmake_minimum_required(VERSION 3.31)
project(VeyruneCompositorTests LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

include(${CMAKE_CURRENT_SOURCE_DIR}/../../Toolchain/Warnings.cmake)

find_package(GTest REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(CLIENT REQUIRED IMPORTED_TARGET wayland-client xkbcommon xcb)

set(generated)
foreach(xml IN LISTS PROTOCOL_FILES)
  cmake_path(GET xml STEM name)
  set(header ${CMAKE_CURRENT_BINARY_DIR}/protocols/${name}-client-protocol.h)
  set(code ${CMAKE_CURRENT_BINARY_DIR}/protocols/${name}-protocol.c)
  add_custom_command(OUTPUT ${header} ${code}
    COMMAND wayland-scanner client-header ${xml} ${header}
    COMMAND wayland-scanner private-code ${xml} ${code}
    DEPENDS ${xml}
    VERBATIM)
  list(APPEND generated ${header} ${code})
endforeach()
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/protocols)

add_library(protocols STATIC ${generated})
target_include_directories(protocols SYSTEM PUBLIC ${CMAKE_CURRENT_BINARY_DIR}/protocols)
target_link_libraries(protocols PUBLIC PkgConfig::CLIENT)

add_executable(compositor_lock_test Client.cpp LockTest.cpp)
target_link_libraries(compositor_lock_test PRIVATE veyrune_warnings protocols GTest::gtest_main)
