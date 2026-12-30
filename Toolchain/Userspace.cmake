# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Userspace compiler and linker: clang-19 and lld from the Debian snapshot in
# Sysroots/Trixie.lock, inside an arm64 build root.

set(CMAKE_C_COMPILER clang-19)
set(CMAKE_CXX_COMPILER clang++-19)
set(CMAKE_LINKER_TYPE LLD)
