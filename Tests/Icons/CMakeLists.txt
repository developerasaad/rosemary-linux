# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# The Icon_Resolver against the icons of the built veyrune-vetrio package and
# icon themes that the tests write.
set(VEYRUNE_VETRIO_DIR "" CACHE PATH "usr/share/veyrune-vetrio of the built package")
if(NOT EXISTS "${VEYRUNE_VETRIO_DIR}/index.tsv")
  message(FATAL_ERROR "VEYRUNE_VETRIO_DIR has no veyrune-vetrio")
endif()

veyrune_add_test(icons_tests
  LoaderTest.cpp
  RasterTest.cpp
  ResolverTest.cpp
  LIBRARIES Veyrune::Icons)
target_compile_definitions(icons_tests PRIVATE VEYRUNE_VETRIO_DIR="${VEYRUNE_VETRIO_DIR}")
