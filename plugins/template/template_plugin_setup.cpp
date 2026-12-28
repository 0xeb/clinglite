// Copyright (c) 2026 Elias Bachaalany
// SPDX-License-Identifier: LicenseRef-Human-Origin-Source-1.0
//
// This file is licensed under the Human-Origin Source License v1.0.
// See LICENSE.

// template_plugin_setup.cpp — rename to <plugin_name>_plugin_setup.cpp
#include "template_plugin_setup.h"
#include <clinglite/clinglite.h>

void template_plugin_setup(clinglite::Interpreter& interp, clinglite::PluginSetupOptions& /*opts*/) {
    // Example: load a shared library for JIT symbol resolution
    // interp.loadLibrary("/path/to/lib.so");

    // Example: add an include search path
    // interp.addIncludePath("/path/to/include");

    // Example: include a header
    // interp.includeHeader("mylib/mylib.h");
}
