# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# The project's C++ code. GitHub Actions builds it with Build/test.sh, using
# Toolchain/Userspace.cmake.
cmake_minimum_required(VERSION 3.31)

project(Veyrune LANGUAGES C CXX)

set(CMAKE_CXX_EXTENSIONS OFF)
# The project uses headers only, so there are no C++20 modules to scan for.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
# Where the package installs its programs; the files of Packaging/System name
# the same path.
set(VEYRUNE_LIBEXEC_DIR "/usr/libexec/veyrune")

find_package(PkgConfig REQUIRED)
include(Toolchain/Warnings.cmake)

# Owners, from the bottom up: each uses only those above it.
add_subdirectory(System/Foundation)
add_subdirectory(System/Services)
include(Build/Dependencies/Skia/Skia.cmake)
add_subdirectory(System/Graphics)
add_subdirectory(System/Interface)
add_subdirectory(Applications)
add_subdirectory(System/Core)

include(CTest)
if(BUILD_TESTING)
  add_subdirectory(Tests)
endif()
