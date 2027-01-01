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

add_subdirectory(Services)
add_subdirectory(Icons)

# The sample screens' reference images, written by interface_tests.
set(VEYRUNE_GALLERY_DIR "${CMAKE_CURRENT_BINARY_DIR}/Reference" CACHE PATH
  "Where the tests write reference images")
pkg_check_modules(Png REQUIRED IMPORTED_TARGET libpng)
add_executable(interface_tests
  Interface/AnimatorTest.cpp
  Interface/CacheTest.cpp
  Interface/DialogTest.cpp
  Interface/GeometryTest.cpp
  Interface/GesturesTest.cpp
  Interface/LayoutTest.cpp
  Interface/MenuTest.cpp
  Interface/SceneTest.cpp
  Interface/ScreenStackTest.cpp
  Interface/Screens.cpp
  Interface/ScreensTest.cpp
  Interface/TextEntryTest.cpp)
target_link_libraries(interface_tests
  PRIVATE veyrune_warnings GTest::gtest_main rapidcheck Veyrune::Interface PkgConfig::Png)
gtest_discover_tests(interface_tests
  PROPERTIES TIMEOUT 60 ENVIRONMENT "VEYRUNE_GALLERY_DIR=${VEYRUNE_GALLERY_DIR}")

# The compositor's gesture recognizers, recents geometry and transition items.
veyrune_add_test(compositor_tests
  Compositor/GesturesTest.cpp
  Compositor/StageTest.cpp
  LIBRARIES Veyrune::Compositor)

# Authentication: the lock state machine and greetd's protocol.
pkg_check_modules(JsonGlib REQUIRED IMPORTED_TARGET json-glib-1.0)
veyrune_add_test(authentication_tests
  Authentication/GreetdTest.cpp
  Authentication/LockMachineTest.cpp
  LIBRARIES Veyrune::Services PkgConfig::JsonGlib)

# PAM as the unprivileged user of Build/test.sh.
add_executable(pam_tests Authentication/PamTest.cpp)
target_link_libraries(pam_tests PRIVATE veyrune_warnings GTest::gtest_main Veyrune::Services)
add_test(NAME pam
  COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/Authentication/pam.sh" $<TARGET_FILE:pam_tests>)
set_tests_properties(pam PROPERTIES TIMEOUT 120)
