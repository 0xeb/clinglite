# clinglite remote — HTTP client/server for clinglite interpreters.
# Copyright (c) 2026 Elias Bachaalany
# SPDX-License-Identifier: LicenseRef-Human-Origin-Source-1.0
#
# This file is licensed under the Human-Origin Source License v1.0.
# See LICENSE.
#
# Targets:
#   clinglite_remote_server_lib  (STATIC, links clinglite)
#   clinglite_remote_server      (SHARED injectable DLL)
#   clinglite_remote_client      (STATIC, no LLVM)
#   clinglite_remote_cli         (EXE)

set(_3RDPARTY "${CMAKE_CURRENT_SOURCE_DIR}/3rdparty")

# Platform socket dependencies (cpp-httplib needs these)
if(WIN32)
  set(_HTTPLIB_DEPS ws2_32)
else()
  set(_HTTPLIB_DEPS pthread)
endif()

# -- Server core library (static, links clinglite) -------------------------
add_library(clinglite_remote_server_lib STATIC src/server.cpp)
add_library(clinglite::remote_server_lib ALIAS clinglite_remote_server_lib)
target_include_directories(clinglite_remote_server_lib PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_include_directories(clinglite_remote_server_lib PRIVATE "${_3RDPARTY}")
target_link_libraries(clinglite_remote_server_lib PUBLIC clinglite)
target_link_libraries(clinglite_remote_server_lib PRIVATE ${_HTTPLIB_DEPS})
# GET /info reports the clinglite version this server was built from.
target_compile_definitions(clinglite_remote_server_lib PRIVATE
  CLINGLITE_VERSION_STRING="${clinglite_VERSION}")

if(MSVC)
  target_compile_options(clinglite_remote_server_lib PRIVATE /EHsc)
endif()

# -- Injectable server (shared library, self-contained) --------------------
add_library(clinglite_remote_server SHARED src/inject.cpp)
add_library(clinglite::remote_server ALIAS clinglite_remote_server)
target_link_libraries(clinglite_remote_server PRIVATE clinglite_remote_server_lib ${CMAKE_DL_LIBS})  # dladdr
set_target_properties(clinglite_remote_server PROPERTIES ENABLE_EXPORTS ON)

if(MSVC)
  target_compile_options(clinglite_remote_server PRIVATE /EHsc)
endif()

# -- Client library (standalone, no LLVM) ----------------------------------
add_library(clinglite_remote_client STATIC src/client.cpp)
add_library(clinglite::remote_client ALIAS clinglite_remote_client)
target_include_directories(clinglite_remote_client PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_include_directories(clinglite_remote_client PRIVATE "${_3RDPARTY}")
target_link_libraries(clinglite_remote_client PRIVATE ${_HTTPLIB_DEPS})

if(MSVC)
  target_compile_options(clinglite_remote_client PRIVATE /EHsc)
endif()

# -- CLI executable (links client only) ------------------------------------
add_executable(clinglite_remote_cli tools/cli.cpp)
target_link_libraries(clinglite_remote_cli PRIVATE clinglite_remote_client)

if(MSVC)
  target_compile_options(clinglite_remote_cli PRIVATE /EHsc)
endif()

# -- Examples --------------------------------------------------------------
option(CLINGLITE_BUILD_REMOTE_EXAMPLES "Build remote example programs" OFF)
if(CLINGLITE_BUILD_REMOTE_EXAMPLES)
  add_executable(clinglite_remote_server_basic examples/server_basic.cpp)
  target_link_libraries(clinglite_remote_server_basic PRIVATE clinglite_remote_server_lib)
  set_target_properties(clinglite_remote_server_basic PROPERTIES ENABLE_EXPORTS ON)
  if(MSVC)
    target_compile_options(clinglite_remote_server_basic PRIVATE /EHsc)
  endif()
endif()
