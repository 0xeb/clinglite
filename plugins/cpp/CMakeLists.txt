# Copyright (c) 2026 Elias Bachaalany
# SPDX-License-Identifier: LicenseRef-Human-Origin-Source-1.0
#
# This file is licensed under the Human-Origin Source License v1.0.
# See LICENSE.

# cpp — extension plugin for clinglite.
#
# Preloads C++ STL headers (string, vector, map, optional, thread, etc.) into
# the REPL so users can reference standard C++ types and algorithms.
#
# Enable: -DPLUGIN_CPP=ON
# Cross-platform: meaningful on all builds.

include("${CMAKE_CURRENT_SOURCE_DIR}/../common/clinglite_plugin_helpers.cmake")

message(STATUS "cpp plugin: enabled")

# -- PCH bridge -----------------------------------------------------------
# Undo poison macros, then include C++ STL headers.
clinglite_plugin_generate_pch_bridge(
    "${CMAKE_CURRENT_BINARY_DIR}/cpp_pch_bridge.h"
    UNDEFS snprintf sprintf getenv
    HEADERS
        string
        string_view
        vector
        array
        map
        unordered_map
        set
        unordered_set
        deque
        list
        algorithm
        numeric
        memory
        functional
        utility
        tuple
        optional
        variant
        any
        type_traits
        iterator
        initializer_list
        limits
        stdexcept
        bitset
        iostream
        sstream
        fstream
        iomanip
        chrono
        thread
        mutex
        condition_variable
        atomic
        regex)

clinglite_plugin_extend_pch(
    FLAGS "-I${CMAKE_CURRENT_BINARY_DIR}"
    HEADERS cpp_pch_bridge.h)

# -- Setup source ---------------------------------------------------------
add_library(cpp_plugin_init OBJECT
    "${CMAKE_CURRENT_SOURCE_DIR}/cpp_plugin_setup.cpp")
# Include clinglite headers without linking (avoids circular dep since
# this OBJECT library's objects are added to clinglite via target_sources)
target_include_directories(cpp_plugin_init PRIVATE
    $<TARGET_PROPERTY:clinglite,INTERFACE_INCLUDE_DIRECTORIES>)

if(MSVC)
    target_compile_options(cpp_plugin_init PRIVATE /EHsc)
endif()

# -- Register -------------------------------------------------------------
clinglite_register_plugin(cpp
    cpp_plugin_setup
    "${CMAKE_CURRENT_SOURCE_DIR}/cpp_plugin_setup.h"
    "$<TARGET_OBJECTS:cpp_plugin_init>")
