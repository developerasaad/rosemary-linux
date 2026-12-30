# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# C++ tests with GoogleTest and RapidCheck.

find_package(GTest REQUIRED)
find_package(rapidcheck REQUIRED)
find_package(Threads REQUIRED)
pkg_check_modules(GIO REQUIRED IMPORTED_TARGET gio-2.0)
include(GoogleTest)

# veyrune_add_test(NAME SOURCE... LIBRARIES TARGET...)
function(veyrune_add_test name)
  cmake_parse_arguments(PARSE_ARGV 1 TEST "" "" "LIBRARIES")
  add_executable(${name} ${TEST_UNPARSED_ARGUMENTS})
  target_link_libraries(${name}
    PRIVATE veyrune_warnings GTest::gtest_main rapidcheck ${TEST_LIBRARIES})
  gtest_discover_tests(${name} PROPERTIES TIMEOUT 60)
endfunction()

veyrune_add_test(foundation_tests
  Foundation/HandleTest.cpp
  Foundation/HarnessTest.cpp
  Foundation/MainLoopTest.cpp
  Foundation/ResultTest.cpp
  Foundation/SignalConnectionTest.cpp
  Foundation/UniqueFdTest.cpp
  LIBRARIES Veyrune::Foundation PkgConfig::GIO Threads::Threads)

veyrune_add_test(graphics_tests
  Graphics/DamageTest.cpp
  Graphics/FrameSchedulerTest.cpp
  Graphics/InputTest.cpp
  Graphics/SkiaTest.cpp
  LIBRARIES Veyrune::Graphics)

# Under a headless compositor, so it is not discovered case by case.
add_executable(graphics_smoke Graphics/Smoke.cpp)
target_link_libraries(graphics_smoke PRIVATE veyrune_warnings GTest::gtest_main Veyrune::Graphics)
add_test(NAME graphics_smoke
  COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/Graphics/smoke.sh" $<TARGET_FILE:graphics_smoke>)
set_tests_properties(graphics_smoke PROPERTIES TIMEOUT 300)

add_subdirectory(Services)
