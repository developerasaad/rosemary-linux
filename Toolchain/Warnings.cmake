# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# The warning set of project-owned C++. Every project target links it privately.
add_library(veyrune_warnings INTERFACE)
target_compile_options(veyrune_warnings INTERFACE
  -Werror
  -Wall
  -Wextra
  -Wpedantic
  -Wconversion
  -Wsign-conversion
  -Wshadow
  -Wold-style-cast
  -Wnon-virtual-dtor
  -Woverloaded-virtual
  -Wimplicit-fallthrough
  -Wnull-dereference
  -Wdouble-promotion
  -Wformat=2)
