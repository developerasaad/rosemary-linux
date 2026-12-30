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
add_subdirectory(Icons)

# The sample screens' reference images, written by interface_tests.
set(VEYRUNE_GALLERY_DIR "${CMAKE_CURRENT_BINARY_DIR}/Reference" CACHE PATH
  "Where the tests write reference images")
pkg_check_modules(Png REQUIRED IMPORTED_TARGET libpng)
add_executable(interface_tests
  Interface/AnimatorTest.cpp
  Interface/CacheTest.cpp
  Interface/GesturesTest.cpp
  Interface/LayoutTest.cpp
  Interface/SceneTest.cpp
  Interface/Screens.cpp
  Interface/ScreensTest.cpp
  Interface/TextEntryTest.cpp)
target_link_libraries(interface_tests
  PRIVATE veyrune_warnings GTest::gtest_main rapidcheck Veyrune::Interface PkgConfig::Png)
gtest_discover_tests(interface_tests
  PROPERTIES TIMEOUT 60 ENVIRONMENT "VEYRUNE_GALLERY_DIR=${VEYRUNE_GALLERY_DIR}")

# The session: the lock state machine and greetd's protocol, then the screens,
# which add to the reference images.
pkg_check_modules(JsonGlib REQUIRED IMPORTED_TARGET json-glib-1.0)
veyrune_add_test(session_tests
  Session/GreetdTest.cpp
  Session/LockMachineTest.cpp
  LIBRARIES Veyrune::Session PkgConfig::JsonGlib)
add_executable(session_screen_tests Session/ScreenTest.cpp)
target_link_libraries(session_screen_tests
  PRIVATE veyrune_warnings GTest::gtest_main Veyrune::Session PkgConfig::Png)
gtest_discover_tests(session_screen_tests
  PROPERTIES TIMEOUT 60 ENVIRONMENT "VEYRUNE_GALLERY_DIR=${VEYRUNE_GALLERY_DIR}")
# PAM as the unprivileged user of Build/test.sh.
add_executable(session_pam_tests Session/PamTest.cpp)
target_link_libraries(session_pam_tests PRIVATE veyrune_warnings GTest::gtest_main Veyrune::Session)
add_test(NAME session_pam
  COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/Session/pam.sh" $<TARGET_FILE:session_pam_tests>)
set_tests_properties(session_pam PROPERTIES TIMEOUT 120)
# Under the patched phoc, which Build/test.sh runs with Session/compositor.sh.
add_executable(session_compositor_tests Session/CompositorTest.cpp)
target_link_libraries(session_compositor_tests
  PRIVATE veyrune_warnings GTest::gtest_main Veyrune::Session PkgConfig::JsonGlib PkgConfig::GIO)

# The shell: navigation, indicators and views, then its screens with Vetrio's
# icons, which add to the reference images.
add_executable(shell_tests
  Shell/IndicatorsTest.cpp
  Shell/NavigationTest.cpp
  Shell/ScreensTest.cpp
  Shell/ViewsTest.cpp)
target_link_libraries(shell_tests
  PRIVATE veyrune_warnings GTest::gtest_main Veyrune::Shell PkgConfig::Png)
target_compile_definitions(shell_tests PRIVATE VEYRUNE_VETRIO_DIR="${VEYRUNE_VETRIO_DIR}")
gtest_discover_tests(shell_tests
  PROPERTIES TIMEOUT 60 ENVIRONMENT "VEYRUNE_GALLERY_DIR=${VEYRUNE_GALLERY_DIR}")

# Under the patched phoc, which Build/test.sh runs with Session/compositor.sh.
# The test window is an application of its own.
add_executable(shell_test_window Shell/TestWindow.cpp)
target_link_libraries(shell_test_window PRIVATE veyrune_warnings veyrune_protocols)
add_executable(shell_compositor_tests Shell/CompositorTest.cpp Services/Bus.cpp)
target_link_libraries(shell_compositor_tests
  PRIVATE veyrune_warnings GTest::gtest_main Veyrune::Shell PkgConfig::GIO)
target_compile_definitions(shell_compositor_tests PRIVATE
  VEYRUNE_VETRIO_DIR="${VEYRUNE_VETRIO_DIR}"
  VEYRUNE_TEST_WINDOW="$<TARGET_FILE:shell_test_window>")
add_dependencies(shell_compositor_tests shell_test_window)

# The smoke test plays the input method with wlroots' copy of the protocol, which
# wayland-protocols does not include.
set(VEYRUNE_INPUT_METHOD_XML "" CACHE FILEPATH "input-method-unstable-v2.xml of wlroots")
if(NOT EXISTS "${VEYRUNE_INPUT_METHOD_XML}")
  message(FATAL_ERROR "VEYRUNE_INPUT_METHOD_XML is not set")
endif()
pkg_check_modules(WaylandClient REQUIRED IMPORTED_TARGET wayland-client)
pkg_get_variable(wayland_scanner wayland-scanner wayland_scanner)
set(input_method "${CMAKE_CURRENT_BINARY_DIR}/input-method-unstable-v2")
add_custom_command(OUTPUT "${input_method}-client-protocol.h" "${input_method}-protocol.c"
  COMMAND "${wayland_scanner}" client-header "${VEYRUNE_INPUT_METHOD_XML}"
          "${input_method}-client-protocol.h"
  COMMAND "${wayland_scanner}" private-code "${VEYRUNE_INPUT_METHOD_XML}"
          "${input_method}-protocol.c"
  DEPENDS "${VEYRUNE_INPUT_METHOD_XML}"
  VERBATIM)
# A library of its own, so that the warnings do not apply to generated code.
add_library(input_method_protocol STATIC "${input_method}-protocol.c"
  "${input_method}-client-protocol.h")
target_include_directories(input_method_protocol SYSTEM PUBLIC "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(input_method_protocol PUBLIC PkgConfig::WaylandClient)
add_executable(interface_smoke Interface/Smoke.cpp)
target_link_libraries(interface_smoke
  PRIVATE veyrune_warnings GTest::gtest_main Veyrune::Interface input_method_protocol)
add_test(NAME interface_smoke
  COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/Graphics/smoke.sh" $<TARGET_FILE:interface_smoke>)
set_tests_properties(interface_smoke PROPERTIES TIMEOUT 300)
