# Copyright (c) 2026 Asaad Khan
# SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
# SPDX-License-Identifier: BSD-3-Clause
#
# Veyrune::Skia: the static Skia that build.sh produced, adapted from
# cutefish-toolkit's cmake/Skia.cmake.
set(VEYRUNE_SKIA_DIR "" CACHE PATH "Output of Build/Dependencies/Skia/build.sh")
if(NOT EXISTS "${VEYRUNE_SKIA_DIR}/lib/libskia.a")
  message(FATAL_ERROR "VEYRUNE_SKIA_DIR has no Skia; run Build/Dependencies/Skia/build.sh")
endif()
pkg_check_modules(SkiaSystem REQUIRED IMPORTED_TARGET
  egl glesv2 fontconfig freetype2 harfbuzz icu-uc icu-i18n libjpeg libpng zlib)
# lld resolves references between static libraries in any order.
file(GLOB skia_libraries "${VEYRUNE_SKIA_DIR}/lib/*.a")
add_library(veyrune_skia INTERFACE)
add_library(Veyrune::Skia ALIAS veyrune_skia)
target_include_directories(veyrune_skia SYSTEM INTERFACE "${VEYRUNE_SKIA_DIR}")
# The public defines of the GN build (args.gn). Some of them change class layouts.
target_compile_definitions(veyrune_skia INTERFACE
  SK_RELEASE
  SK_GANESH
  SK_GL
  SK_ASSUME_GL_ES=1
  SK_R32_SHIFT=16
  SK_DISABLE_TRACING
  SK_ENABLE_PRECOMPILE
  SK_CODEC_DECODES_BMP
  SK_CODEC_DECODES_JPEG
  SK_CODEC_DECODES_PNG
  SK_CODEC_DECODES_PNG_WITH_LIBPNG
  SK_CODEC_DECODES_WBMP
  SK_TYPEFACE_FACTORY_FREETYPE
  SK_FONTMGR_FONTCONFIG_AVAILABLE
  SK_ENABLE_PARAGRAPH
  SK_UNICODE_AVAILABLE
  SK_UNICODE_ICU_IMPLEMENTATION
  SK_SHAPER_PRIMITIVE_AVAILABLE
  SK_SHAPER_HARFBUZZ_AVAILABLE
  SK_SHAPER_UNICODE_AVAILABLE)
target_link_libraries(veyrune_skia INTERFACE
  ${skia_libraries}
  PkgConfig::SkiaSystem
  ${CMAKE_DL_LIBS})
