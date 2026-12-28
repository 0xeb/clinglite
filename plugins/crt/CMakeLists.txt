# Copyright (c) 2026 Elias Bachaalany
# SPDX-License-Identifier: LicenseRef-Human-Origin-Source-1.0
#
# This file is licensed under the Human-Origin Source License v1.0.
# See LICENSE.

# crt — extension plugin for clinglite.
#
# Preloads C runtime headers (cstdio, cstdlib, cstdint, etc.) into the REPL
# so users can reference C library types and functions.
#
# Enable: -DPLUGIN_CRT=ON
# Cross-platform: meaningful on all builds.

include("${CMAKE_CURRENT_SOURCE_DIR}/../common/clinglite_plugin_helpers.cmake")

message(STATUS "crt plugin: enabled")

# -- PCH bridge -----------------------------------------------------------
# Undo poison macros, then include C runtime headers (C++ wrappers).
clinglite_plugin_generate_pch_bridge(
    "${CMAKE_CURRENT_BINARY_DIR}/crt_pch_bridge.h"
    UNDEFS snprintf sprintf getenv
    HEADERS
        cstdio
        cstdlib
        cstring
        cmath
        cerrno
        cassert
        cstdint
        climits
        cfloat
        cstddef
        ctime
        cctype
        cstdarg
        cinttypes)

clinglite_plugin_extend_pch(
    FLAGS "-I${CMAKE_CURRENT_BINARY_DIR}"
    HEADERS crt_pch_bridge.h)

# -- Setup source ---------------------------------------------------------
add_library(crt_plugin_init OBJECT
    "${CMAKE_CURRENT_SOURCE_DIR}/crt_plugin_setup.cpp")
# Include clinglite headers without linking (avoids circular dep since
# this OBJECT library's objects are added to clinglite via target_sources)
target_include_directories(crt_plugin_init PRIVATE
    $<TARGET_PROPERTY:clinglite,INTERFACE_INCLUDE_DIRECTORIES>)

if(MSVC)
    target_compile_options(crt_plugin_init PRIVATE /EHsc)
endif()

# -- Register -------------------------------------------------------------
clinglite_register_plugin(crt
    crt_plugin_setup
    "${CMAKE_CURRENT_SOURCE_DIR}/crt_plugin_setup.h"
    "$<TARGET_OBJECTS:crt_plugin_init>")
