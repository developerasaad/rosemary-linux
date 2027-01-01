# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# The services against fakes of the system services (python3-dbusmock) on a
# private D-Bus daemon, and against a PulseAudio server with a null sink.
pkg_check_modules(LibNM REQUIRED IMPORTED_TARGET libnm)

veyrune_add_test(services_tests
  Bus.cpp
  ActionsTest.cpp
  ApplicationsTest.cpp
  AudioTest.cpp
  AuthorizationTest.cpp
  BluetoothTest.cpp
  DisplayTest.cpp
  FlashlightTest.cpp
  LoginTest.cpp
  MappingTest.cpp
  NetworkTest.cpp
  NotificationsTest.cpp
  PowerTest.cpp
  StorageTest.cpp
  ThemeTest.cpp
  LIBRARIES Veyrune::Services PkgConfig::GIO PkgConfig::LibNM)
