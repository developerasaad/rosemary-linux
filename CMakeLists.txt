# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# The project's C++ code. GitHub Actions builds it with Build/test.sh, using
# Toolchain/Userspace.cmake.

cmake_minimum_required(VERSION 3.31)
# C is for the generated Wayland protocol code only.
project(Veyrune LANGUAGES C CXX)

set(CMAKE_CXX_EXTENSIONS OFF)
# The project uses headers only, so there are no C++20 modules to scan for.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

find_package(PkgConfig REQUIRED)

include(Toolchain/Warnings.cmake)

add_subdirectory(System/Foundation)
add_subdirectory(System/Services)
include(Build/Dependencies/Skia/Skia.cmake)
add_subdirectory(System/Graphics)
add_subdirectory(System/Interface)
add_subdirectory(System/Icons)
add_subdirectory(System/Session)
add_subdirectory(System/Shell)

include(CTest)
if(BUILD_TESTING)
  add_subdirectory(Tests)
endif()
